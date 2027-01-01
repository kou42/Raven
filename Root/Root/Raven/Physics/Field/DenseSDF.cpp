#include "Raven/Physics/Field/DenseSDF.h"

#include <array>
#include <bit>
#include <limits>
#include <utility>

namespace Raven::ph
{
namespace
{
using math::Vec3;

using ShaderWord = std::array<float, 4>;
ShaderWord Pack(Vec3 value, float w)
{
    return {value.x, value.y, value.z, w};
}
} // namespace

bool DenseSDFGenerator::Prepare(RHIComputeCommandEncoder& encoder, RHIComputePipelineSpecification shader,
    const DenseSDFSource& source, const DenseSDFGrid& grid)
{
    constexpr std::uint32_t groupWidth = 4;
    const auto voxels = grid.GetVoxelCount();
    const auto vertices = source.GetTriangleVertices();
    constexpr std::size_t headerWords = 4;
    if (voxels == 0 || vertices.size() > std::numeric_limits<std::uint32_t>::max() / sizeof(ShaderWord) - headerWords)
    {
        return false;
    }
    std::vector<ShaderWord> input;
    input.reserve(headerWords + vertices.size());
    input.push_back(Pack(grid.Origin, static_cast<float>(source.GetMode())));
    input.push_back(Pack(grid.Spacing, std::bit_cast<float>(static_cast<std::uint32_t>(vertices.size() / 3))));
    // サイズの各成分もuintビット列にしてfloat丸めを避けます。
    input.push_back({std::bit_cast<float>(grid.Size[0]), std::bit_cast<float>(grid.Size[1]),
        std::bit_cast<float>(grid.Size[2]), 0.0f});
    input.push_back(Pack(source.GetCenter(), source.GetRadius()));
    for (const auto& vertex : vertices)
    {
        input.push_back(Pack(vertex, 0.0f));
    }
    shader.LocalSize = {groupWidth, groupWidth, groupWidth};
    shader.Layout = {{0, RHIComputeBindingType::StorageBuffer, RHIComputeAccess::Read},
        {1, RHIComputeBindingType::StorageBuffer, RHIComputeAccess::Write},
        {2, RHIComputeBindingType::StorageImage3D, RHIComputeAccess::Write}};
    // 以前の Frame が参照している Texture/Buffer は保持されたまま、新しい出力を作る。
    // Pipeline は不変なので、同じ Encoder と Shader の場合のみ共有できる。
    const auto identity = encoder.GetIdentity().lock();
    auto pipeline = m_Pipeline != nullptr && m_EncoderIdentity.lock() == identity && m_Shader == shader
        ? m_Pipeline : encoder.CreatePipeline(shader);
    auto parameters = encoder.CreateStorageBuffer(input.size() * sizeof(ShaderWord), input.data());
    auto distances = encoder.CreateStorageBuffer(voxels * sizeof(float), nullptr);
    auto texture = encoder.CreateStorageImage3D(grid.Size);
    if (pipeline == nullptr || parameters == nullptr || distances == nullptr || texture == nullptr)
    {
        return false;
    }
    m_Pipeline = std::move(pipeline);
    m_EncoderIdentity = identity;
    m_Shader = std::move(shader);
    m_Input = std::move(parameters);
    m_Distances = std::move(distances);
    m_Texture = std::move(texture);
    m_Grid = grid;
    m_Signed = source.GetMode() != DenseSDFSource::Mode::UnsignedMesh;
    m_Bytes = voxels * sizeof(float);
    for (std::size_t axis = 0; axis < m_Groups.size(); ++axis)
    {
        m_Groups[axis] = (grid.Size[axis] - 1) / groupWidth + 1;
    }
    return true;
}

Ref<RHIComputeReadback> DenseSDFGenerator::Record(RHIComputeCommandEncoder& encoder) const
{
    if (RecordTexture(encoder) == false || encoder.Barrier(RHIComputeConsumer::BufferReadback) == false)
    {
        return nullptr;
    }
    return encoder.RequestBufferReadback(m_Distances, 0, m_Bytes);
}

bool DenseSDFGenerator::RecordTexture(RHIComputeCommandEncoder& encoder) const
{
    const RHIComputeBinding bindings[] = {{0, m_Input}, {1, m_Distances}, {2, m_Texture}};
    return m_Pipeline != nullptr && encoder.Barrier(RHIComputeConsumer::Storage) &&
        encoder.Dispatch(m_Pipeline, bindings, m_Groups) && encoder.Barrier(RHIComputeConsumer::TextureSampling);
}

const Ref<RHIComputeResource>& DenseSDFGenerator::GetTexture() const { return m_Texture; }
const DenseSDFGrid& DenseSDFGenerator::GetGrid() const { return m_Grid; }
bool DenseSDFGenerator::IsSigned() const { return m_Signed; }

} // namespace Raven::ph
