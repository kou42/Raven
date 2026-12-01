#include "Raven/Renderer/Compute/GPUUniformGrid.h"

#include <algorithm>
#include <bit>
#include <cmath>
#include <limits>

namespace Raven
{
namespace
{
constexpr std::uint32_t WorkgroupSize = 64;
constexpr std::uint32_t MaxExactFloatDimension = 1u << 24;
constexpr std::size_t WordBytes = sizeof(std::uint32_t);
enum GridPass : std::uint32_t { Clear, Count, DenseRanges, Scatter, Keys, Mark, SparseRanges };
static_assert(sizeof(GPUGridPosition) == 16);
static_assert(sizeof(GPUGridRange) == 12);
}

GPUUniformGrid::GPUUniformGrid(Ref<GPUComputeResources> resources, const RHIComputeCapabilities& capabilities)
    : m_Resources(std::move(resources)), m_Capabilities(capabilities)
{
}

bool GPUUniformGrid::Prepare(GPUGridShaders shaders, const GPUGridDescription& description, std::uint32_t count)
{
    if (m_Pipeline != nullptr || m_Resources == nullptr || m_Capabilities.Supported == false ||
        (description.m_Storage != GPUGridStorage::Dense && description.m_Storage != GPUGridStorage::Sparse) ||
        std::isfinite(description.m_CellSize) == false || description.m_CellSize <= 0.0f ||
        m_Capabilities.MaxLocalSize[0] < WorkgroupSize || m_Capabilities.MaxInvocations < WorkgroupSize ||
        m_Capabilities.MaxStorageBufferSlots < 6 || m_Capabilities.MaxGroups[0] == 0)
    {
        return false;
    }
    constexpr auto InvalidCell = std::numeric_limits<std::uint32_t>::max();
    std::uint32_t cells = 1;
    for (std::size_t axis = 0; axis < description.m_Dimensions.size(); ++axis)
    {
        const auto dimension = description.m_Dimensions[axis];
        if (dimension == 0 || dimension > MaxExactFloatDimension || cells > InvalidCell / dimension ||
            std::isfinite(description.m_Origin[axis]) == false)
        {
            return false;
        }
        cells *= dimension;
    }
    const bool isDense = description.m_Storage == GPUGridStorage::Dense;
    const auto pointCapacity = std::max(1u, count);
    const auto indicesBytes = m_Resources->QueryScratchBytes(pointCapacity, WordBytes);
    const auto rangesBytes = m_Resources->QueryScratchBytes(isDense ? cells : pointCapacity, sizeof(GPUGridRange));
    const auto phaseBytes = isDense ? m_Resources->QueryScratchBytes(cells, WordBytes) :
        m_Resources->QueryScratchBytes(pointCapacity, sizeof(GPURadixPair));
    if (indicesBytes == 0 || rangesBytes == 0 || phaseBytes == 0 ||
        m_Resources->QueryScratchBytes(pointCapacity, sizeof(GPUGridPosition)) == 0)
    {
        return false;
    }
    shaders.m_Grid.LocalSize = {WorkgroupSize, 1, 1};
    shaders.m_Grid.Layout.clear();
    for (std::uint32_t slot = 0; slot < 6; ++slot)
    {
        shaders.m_Grid.Layout.push_back({slot, RHIComputeBindingType::StorageBuffer,
            slot == 5 ? RHIComputeAccess::Read : RHIComputeAccess::ReadWrite});
    }
    auto pipeline = m_Resources->AcquirePipeline(shaders.m_Grid);
    if (pipeline == nullptr)
    {
        return false;
    }
    const auto& encoder = m_Resources->GetEncoder();
    auto ranges = encoder->CreateStorageBuffer(rangesBytes, nullptr);
    auto indices = encoder->CreateStorageBuffer(indicesBytes, nullptr);
    auto phase = encoder->CreateStorageBuffer(phaseBytes, nullptr);
    auto pointData = encoder->CreateStorageBuffer(indicesBytes, nullptr);
    auto countBuffer = encoder->CreateStorageBuffer(WordBytes, nullptr);
    auto emptyInput = count == 0 ? encoder->CreateStorageBuffer(sizeof(GPUGridPosition), nullptr) : nullptr;
    if (ranges == nullptr || indices == nullptr || phase == nullptr || pointData == nullptr ||
        countBuffer == nullptr || (count == 0 && emptyInput == nullptr))
    {
        return false;
    }
    const auto groups = [&](std::uint32_t work)
    {
        return std::min({1u + (std::max(1u, work) - 1u) / WorkgroupSize, m_Capabilities.MaxGroups[0],
            InvalidCell / WorkgroupSize});
    };
    const auto pointGroups = groups(count);
    const auto cellGroups = groups(cells);
    std::array<Ref<RHIComputeResource>, 7> parameters;
    for (std::uint32_t pass = isDense ? Clear : Keys; pass <= (isDense ? Scatter : SparseRanges); ++pass)
    {
        const auto stride = (pass == Clear || pass == DenseRanges ? cellGroups : pointGroups) * WorkgroupSize;
        const std::uint32_t values[] = {count, cells, stride, pass, description.m_Dimensions[0],
            description.m_Dimensions[1], description.m_Dimensions[2], std::bit_cast<std::uint32_t>(description.m_CellSize),
            std::bit_cast<std::uint32_t>(description.m_Origin[0]), std::bit_cast<std::uint32_t>(description.m_Origin[1]),
            std::bit_cast<std::uint32_t>(description.m_Origin[2])};
        parameters[pass] = encoder->CreateStorageBuffer(sizeof(values), values);
        if (parameters[pass] == nullptr)
        {
            return false;
        }
    }
    if (isDense)
    {
        auto scan = std::make_unique<GPUExclusiveScan>(m_Resources, m_Capabilities);
        if (scan->Prepare(shaders.m_Scan, cells, WorkgroupSize) == false)
        {
            return false;
        }
        m_DenseScan = std::move(scan);
    }
    else
    {
        auto sort = std::make_unique<GPURadixSort>(m_Resources, m_Capabilities);
        auto starts = std::make_unique<GPUStreamCompaction>(m_Resources, m_Capabilities);
        if (sort->Prepare(shaders.m_Radix, shaders.m_Scan, count, 4) == false ||
            starts->Prepare(shaders.m_Compaction, shaders.m_Scan, count, count, WorkgroupSize) == false)
        {
            return false;
        }
        m_SparseSort = std::move(sort);
        m_SparseStarts = std::move(starts);
    }
    m_Pipeline = std::move(pipeline);
    m_Ranges = std::move(ranges);
    m_Indices = std::move(indices);
    m_PhaseData = std::move(phase);
    m_PointData = std::move(pointData);
    m_CellOrValidCount = std::move(countBuffer);
    m_EmptyInput = std::move(emptyInput);
    m_Parameters = std::move(parameters);
    m_Count = count;
    m_PointGroups = pointGroups;
    m_CellGroups = cellGroups;
    return true;
}

bool GPUUniformGrid::PrepareScratch()
{
    if (m_Pipeline == nullptr || m_IsScratchPrepared)
    {
        return false;
    }
    m_IsScratchPrepared = m_DenseScan != nullptr ? m_DenseScan->PrepareScratch() :
        m_SparseStarts->PrepareScratch() && m_SparseSort->PrepareScratch();
    return m_IsScratchPrepared;
}

bool GPUUniformGrid::Record(RHIComputeCommandEncoder& encoder, const Ref<RHIComputeResource>& positions)
{
    if (m_IsScratchPrepared == false || m_Resources->GetEncoder().get() != &encoder ||
        (positions == nullptr) != (m_Count == 0) || positions == m_Ranges || positions == m_Indices ||
        positions == GetValidCount() || positions == GetRangeCount())
    {
        return false;
    }
    const auto& source = positions != nullptr ? positions : m_EmptyInput;
    // スロットは段ごとに役割が変わる。呼び出し側で入出力を明示し、Scan の Prefix を次段へ渡す。
    const auto dispatch = [&](GridPass pass, std::uint32_t groups, const Ref<RHIComputeResource>& a,
        const Ref<RHIComputeResource>& b, const Ref<RHIComputeResource>& c, const Ref<RHIComputeResource>& d,
        const Ref<RHIComputeResource>& e)
    {
        const RHIComputeBinding bindings[] = {{0, a}, {1, b}, {2, c}, {3, d}, {4, e}, {5, m_Parameters[pass]}};
        return encoder.Dispatch(m_Pipeline, bindings, {groups, 1, 1}) && encoder.Barrier(RHIComputeConsumer::Storage);
    };
    if (m_DenseScan != nullptr)
    {
        if (dispatch(Clear, m_CellGroups, source, m_PhaseData, m_CellOrValidCount, m_Ranges, m_Indices) == false ||
            (m_Count != 0 && dispatch(Count, m_PointGroups, source, m_PhaseData, m_PointData, m_Ranges, m_Indices) == false))
        {
            return false;
        }
        m_IsScratchPrepared = false;
        const auto& prefix = m_DenseScan->GetPrefix();
        return m_DenseScan->Record(encoder, m_PhaseData) &&
            dispatch(DenseRanges, m_CellGroups, prefix, m_PhaseData, m_DenseScan->GetTotal(), m_Ranges, m_Indices) &&
            (m_Count == 0 || dispatch(Scatter, m_PointGroups, m_PointData, m_PhaseData, prefix, m_Ranges, m_Indices));
    }
    if (m_Count != 0 && dispatch(Keys, m_PointGroups, source, m_PhaseData, m_PointData, m_Ranges, m_Indices) == false)
    {
        return false;
    }
    m_IsScratchPrepared = false;
    const auto& sorted = m_SparseSort->GetResult();
    // UINT32_MAX は除外点専用で、並び替え後は有効位置の末尾より後ろに集まる。
    return m_SparseSort->Record(encoder, m_Count == 0 ? nullptr : m_PhaseData) &&
        dispatch(Mark, m_PointGroups, sorted, m_PointData, m_CellOrValidCount, m_Ranges, m_Indices) &&
        m_SparseStarts->Record(encoder, m_Count == 0 ? nullptr : m_PointData) &&
        dispatch(SparseRanges, m_PointGroups, sorted, m_SparseStarts->GetIndices(), m_SparseStarts->GetWrittenCount(),
            m_Ranges, m_Indices);
}

const Ref<RHIComputeResource>& GPUUniformGrid::GetRanges() const { return m_Ranges; }
const Ref<RHIComputeResource>& GPUUniformGrid::GetIndices() const { return m_Indices; }

Ref<RHIComputeResource> GPUUniformGrid::GetValidCount() const
{
    return m_DenseScan != nullptr ? m_DenseScan->GetTotal() : m_CellOrValidCount;
}

Ref<RHIComputeResource> GPUUniformGrid::GetRangeCount() const
{
    return m_SparseStarts != nullptr ? m_SparseStarts->GetWrittenCount() : m_CellOrValidCount;
}
} // namespace Raven
