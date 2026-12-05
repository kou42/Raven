#include "Raven/Physics/Numerical/Execution/GPUGridPoisson.h"

#include <cmath>
#include <limits>
#include <utility>

namespace Raven::ph::numerical
{
namespace
{
constexpr std::uint32_t LocalSize = 64;
struct PackedRow
{
    std::array<std::uint32_t, 6> m_Neighbors{};
    std::array<float, 6> m_Weights{};
    float m_Shift = 0.0f;
    float m_Diagonal = 0.0f;
    float m_Rhs = 0.0f;
};
static_assert(sizeof(PackedRow) == 15 * sizeof(std::uint32_t));

bool TryPackFloat(double value, float& output)
{
    if (std::isfinite(value) == false || std::abs(value) > (std::numeric_limits<float>::max)())
    {
        return false;
    }
    output = static_cast<float>(value);
    return value == 0.0 || std::isnormal(output);
}
}

GPUGridPoisson::PreparedResources::PreparedResources(const Ref<GPUComputeResources>& resources,
    const RHIComputeCapabilities& capabilities)
    : m_Reduction(resources, capabilities)
{
}

GPUGridPoisson::GPUGridPoisson(Ref<GPUComputeResources> resources, const RHIComputeCapabilities& capabilities)
    : m_Resources(std::move(resources)), m_Capabilities(capabilities)
{
}

bool GPUGridPoisson::Prepare(const PoissonOperator& op, std::span<const double> rhs,
    RHIComputePipelineSpecification stencilShader, RHIComputePipelineSpecification reductionShader)
{
    const auto count = op.GetSize();
    if (m_Resources == nullptr || m_State != State::Empty || count == 0 || rhs.size() != count ||
        count > (std::numeric_limits<std::uint32_t>::max)() / sizeof(PackedRow) ||
        m_Capabilities.Supported == false || m_Capabilities.MaxStorageBufferSlots < 4 ||
        count > m_Capabilities.MaxStorageBufferBytes / sizeof(PackedRow) ||
        m_Capabilities.MaxLocalSize[0] < LocalSize || m_Capabilities.MaxInvocations < LocalSize)
    {
        return false;
    }
    const auto groups = static_cast<std::uint32_t>((count + LocalSize - 1) / LocalSize);
    const auto& encoder = m_Resources->GetEncoder();
    if (encoder == nullptr || encoder->CanPrepareResources() == false || groups > m_Capabilities.MaxGroups[0])
    {
        return false;
    }

    std::vector<PackedRow> rows(count);
    auto shift = op.m_DirichletDiagonal;
    const bool hasReference = op.m_ReferenceValue.has_value();
    for (std::size_t cell = 0; cell < count; ++cell)
    {
        rows[cell].m_Neighbors.fill(static_cast<std::uint32_t>(cell));
    }
    for (std::size_t cell = 0; cell < count; ++cell)
    {
        for (std::size_t axis = 0; axis < 3; ++axis)
        {
            const double weight = op.m_PositiveWeights[cell][axis];
            if (weight == 0.0)
            {
                continue;
            }
            const auto neighbor = op.PositiveNeighbor(cell, axis);
            if (hasReference && (cell == 0 || neighbor == 0))
            {
                // CPU と同じ列消去を行い、残る対角寄与は変換前に加える。
                shift[cell == 0 ? neighbor : cell] += weight;
                continue;
            }
            auto& lower = rows[cell];
            auto& upper = rows[neighbor];
            if (TryPackFloat(weight, lower.m_Weights[2 * axis]) == false)
            {
                return false;
            }
            lower.m_Neighbors[2 * axis] = static_cast<std::uint32_t>(neighbor);
            upper.m_Neighbors[2 * axis + 1] = static_cast<std::uint32_t>(cell);
            upper.m_Weights[2 * axis + 1] = lower.m_Weights[2 * axis];
        }
    }
    if (hasReference)
    {
        shift[0] = 1.0;
    }
    for (std::size_t cell = 0; cell < count; ++cell)
    {
        auto& row = rows[cell];
        if (TryPackFloat(shift[cell], row.m_Shift) == false ||
            TryPackFloat(op.m_Diagonal[cell], row.m_Diagonal) == false ||
            TryPackFloat(rhs[cell], row.m_Rhs) == false)
        {
            return false;
        }
    }

    using Type = RHIComputeBindingType;
    using Access = RHIComputeAccess;
    stencilShader.LocalSize = { LocalSize, 1, 1 };
    stencilShader.Layout = { { 0, Type::StorageBuffer, Access::Read }, { 1, Type::StorageBuffer, Access::Read },
        { 2, Type::StorageBuffer, Access::Write }, { 3, Type::StorageBuffer, Access::Read } };
    // 一時所有にして、確保または縮約準備に失敗したときは未準備のまま再試行できるようにする。
    auto prepared = std::make_unique<PreparedResources>(m_Resources, m_Capabilities);
    prepared->m_Pipeline = m_Resources->AcquirePipeline(stencilShader);
    if (prepared->m_Pipeline == nullptr)
    {
        return false;
    }
    const std::vector<float> initial(count);
    const auto valueBytes = count * sizeof(float);
    const auto rowBytes = count * sizeof(PackedRow);
    prepared->m_Rows = encoder->CreateStorageBuffer(rowBytes, rows.data());
    prepared->m_Values[0] = encoder->CreateStorageBuffer(valueBytes, initial.data());
    prepared->m_Values[1] = encoder->CreateStorageBuffer(valueBytes, nullptr);
    prepared->m_Residual = encoder->CreateStorageBuffer(valueBytes, nullptr);
    for (std::uint32_t mode = 0; mode < prepared->m_Parameters.size(); ++mode)
    {
        const std::array parameters{ static_cast<std::uint32_t>(count), mode };
        prepared->m_Parameters[mode] = encoder->CreateStorageBuffer(sizeof(parameters), parameters.data());
    }
    if (prepared->m_Rows == nullptr || prepared->m_Values[0] == nullptr || prepared->m_Values[1] == nullptr ||
        prepared->m_Residual == nullptr || prepared->m_Parameters[0] == nullptr || prepared->m_Parameters[1] == nullptr ||
        prepared->m_Reduction.Prepare(std::move(reductionShader), static_cast<std::uint32_t>(count),
            GPUReductionType::Float32, GPUReductionOperation::Max) == false ||
        prepared->m_Reduction.PrepareScratch() == false)
    {
        return false;
    }

    prepared->m_Groups = groups;
    prepared->m_UploadBytes = rowBytes + valueBytes + 4 * sizeof(std::uint32_t);
    m_Prepared = std::move(prepared);
    m_State = State::Prepared;
    return true;
}

bool GPUGridPoisson::Record(RHIComputeCommandEncoder& encoder, std::uint32_t iterations)
{
    if (m_State != State::Prepared || m_Resources->GetEncoder().get() != &encoder)
    {
        return false;
    }
    // Dispatch や Barrier の失敗時も記録済みコマンドが残り得る。リソースを保持し、再記録を防ぐ。
    m_State = State::RecordFailed;
    auto& prepared = *m_Prepared;
    std::uint32_t current = 0;
    const auto dispatch = [&](const Ref<RHIComputeResource>& output, std::uint32_t mode)
    {
        const std::array bindings{ RHIComputeBinding{ 0, prepared.m_Rows }, RHIComputeBinding{ 1, prepared.m_Values[current] },
            RHIComputeBinding{ 2, output }, RHIComputeBinding{ 3, prepared.m_Parameters[mode] } };
        return encoder.Dispatch(prepared.m_Pipeline, bindings, { prepared.m_Groups, 1, 1 }) && encoder.Barrier(RHIComputeConsumer::Storage);
    };
    for (std::uint32_t step = 0; step < iterations; ++step)
    {
        const auto next = 1u - current;
        if (dispatch(prepared.m_Values[next], 0) == false)
        {
            return false;
        }
        current = next;
    }
    if (dispatch(prepared.m_Residual, 1) == false || prepared.m_Reduction.Record(encoder, prepared.m_Residual) == false)
    {
        return false;
    }
    m_Solution = prepared.m_Values[current];
    m_MaximumResidual = prepared.m_Reduction.GetResult();
    m_State = State::Recorded;
    return true;
}

const Ref<RHIComputeResource>& GPUGridPoisson::GetSolution() const { return m_Solution; }
const Ref<RHIComputeResource>& GPUGridPoisson::GetMaximumResidual() const { return m_MaximumResidual; }
std::size_t GPUGridPoisson::GetUploadBytes() const { return m_Prepared != nullptr ? m_Prepared->m_UploadBytes : 0; }

} // namespace Raven::ph::numerical
