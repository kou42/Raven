#include "Raven/Renderer/Mesh/Mesh.h"

#include <algorithm>
#include <cstddef>
#include <limits>
#include <utility>
#include <vector>

#include "Raven/Renderer/Buffer/VertexArray.h"
#include "Raven/Renderer/Mesh/MeshGeometry.h"
#include "Raven/Renderer/RHI/RHIDevice.h"
#include "Raven/Renderer/RHI/RHITypes.h"
#include "Raven/Renderer/RenderCommand.h"

namespace Raven
{
namespace
{
void BuildVertexUploadData(
    const std::vector<MeshVertex>& vertices,
    std::vector<float>& outVertexData)
{
    // ========================================================================
    // MeshVertex -> GPU upload data
    // ========================================================================
    // 現在のVertexBuffer APIはfloat配列を受け取るため、MeshVertexを直接reinterpret_castせず
    // 明示的にfloat列へ展開します。Math型にpadding/alignmentが追加されてもGPU strideを
    // 安定させられ、初期UploadとDynamic更新で同じレイアウト規約を共有できます。
    //
    // glTFのHuman Meshで利用するNormalもここで明示的に転送します。
    // 1頂点 = Position(3) + Color(3) + TexCoord(2) + Normal(3) = 11 floatです。
    outVertexData.resize(vertices.size() * MeshVertex::UploadFloatCount);

    for (std::size_t vertexIndex = 0u; vertexIndex < vertices.size(); ++vertexIndex)
    {
        const MeshVertex& vertex = vertices[vertexIndex];
        const std::size_t outputIndex = vertexIndex * MeshVertex::UploadFloatCount;
        outVertexData[outputIndex] = vertex.Position.x;
        outVertexData[outputIndex + 1u] = vertex.Position.y;
        outVertexData[outputIndex + 2u] = vertex.Position.z;
        outVertexData[outputIndex + 3u] = vertex.Color.x;
        outVertexData[outputIndex + 4u] = vertex.Color.y;
        outVertexData[outputIndex + 5u] = vertex.Color.z;
        outVertexData[outputIndex + 6u] = vertex.TexCoord.x;
        outVertexData[outputIndex + 7u] = vertex.TexCoord.y;
        outVertexData[outputIndex + 8u] = vertex.Normal.x;
        outVertexData[outputIndex + 9u] = vertex.Normal.y;
        outVertexData[outputIndex + 10u] = vertex.Normal.z;
    }
}
Ref<VertexArray> CreateLegacyBinding(const MeshBufferSet& buffers)
{
    auto vertex = VertexBuffer::FromRHIBuffer(buffers.Vertex);
    auto index = IndexBuffer::FromRHIBuffer(buffers.Index);
    if (vertex == nullptr || index == nullptr)
    {
        return nullptr;
    }
    auto array = VertexArray::Create();
    if (array == nullptr || array->IsUsable() == false)
    {
        return nullptr;
    }

    // Attributeの並びは共通Upload Layoutと一致させます。
    vertex->SetLayout({
        {ShaderDataType::Float3, "a_Position"},
        {ShaderDataType::Float3, "a_Color"},
        {ShaderDataType::Float2, "a_Texcord"},
        {ShaderDataType::Float3, "a_Normal"}
    });
    array->AddVertexBuffer(vertex);
    array->SetIndexBuffer(index);
    return array;
}

bool MatchesDevice(const MeshBufferSet& buffers, const RHIContextIdentity& identity)
{
    const auto domain = identity.SharingDomain.lock();
    return identity.IsLive() && domain != nullptr && buffers.Owner.SharingDomain.lock() == domain &&
        buffers.Vertex->IsCompatibleWith(identity) && buffers.Index->IsCompatibleWith(identity);
}
} // namespace

Mesh::Mesh(Ref<MeshGeometry> geometry, LegacyMeshResourceCreation legacyResourceCreation)
    : m_Geometry(std::move(geometry))
{
    // ImmediateはCPU Geometry構築に続けて、現在のOpenGL DeviceとContextでVAOまで準備します。
    if (legacyResourceCreation == LegacyMeshResourceCreation::Immediate &&
        GetRHIBackend() == RHIBackend::OpenGL)
    {
        BuildLegacyResources();
    }
}

Mesh::Mesh(Ref<VertexArray> vertexArray, int32_t indexCount)
    : m_VertexArray(std::move(vertexArray)),
      m_LowLevelIndexCount(indexCount > 0 ? static_cast<uint32_t>(indexCount) : 0u)
{
}

bool Mesh::BuildLegacyResources()
{
    auto* pDevice = RenderCommand::GetDevice();
    return pDevice != nullptr && pDevice->GetBackend() == RHIBackend::OpenGL &&
        PrepareResources(*pDevice, true);
}

bool Mesh::SyncGeometry()
{
    if (m_Geometry == nullptr || m_VertexArray == nullptr ||
        (m_LegacyBuffers.UploadedRevision == m_Geometry->GetRevision() &&
            m_VertexArray->IsUsable() == true))
    {
        return false;
    }
    return BuildLegacyResources();
}

bool Mesh::BuildRHIResources(RHIDevice& device)
{
    return PrepareResources(device);
}

bool Mesh::PrepareResources(RHIDevice& device)
{
    return PrepareResources(device, false);
}

const MeshBufferSet* Mesh::FindBuffers(const RHIContextIdentity& identity) const
{
    const auto found = std::find_if(m_DeviceBuffers.begin(), m_DeviceBuffers.end(),
        [&identity](const MeshBufferSet& entry) { return MatchesDevice(entry, identity); });
    return found != m_DeviceBuffers.end() ? &*found : nullptr;
}

MeshBufferSet* Mesh::FindBuffers(const RHIContextIdentity& identity)
{
    return const_cast<MeshBufferSet*>(std::as_const(*this).FindBuffers(identity));
}

void Mesh::PackVertices()
{
    if (m_VertexUploadData.empty() || m_PackedRevision != m_Geometry->GetRevision())
    {
        BuildVertexUploadData(m_Geometry->GetVertices(), m_VertexUploadData);
        m_PackedRevision = m_Geometry->GetRevision();
    }
}

bool Mesh::PrepareResources(RHIDevice& device, bool legacy)
{
    const auto identity = device.GetIdentity();
    const bool tracked = identity.IsLive();
    if (m_Geometry == nullptr || (tracked == false && legacy == false))
    {
        return false;
    }

    const auto domain = identity.SharingDomain.lock();
    std::erase_if(m_DeviceBuffers, [&identity, &domain](const MeshBufferSet& entry)
    {
        const auto owner = entry.Owner.SharingDomain.lock();
        return owner == nullptr || (owner == domain && entry.Owner.Context.expired() &&
            MatchesDevice(entry, identity) == false);
    });
    auto* pExisting = FindBuffers(identity);
    // 外部GLFW Contextの互換経路では、そのVAOを利用できる間だけBufferを保持します。
    if (tracked == false && m_VertexArray != nullptr && m_VertexArray->IsUsable() == true &&
        m_LegacyBuffers.Vertex != nullptr && m_LegacyBuffers.Owner.Context.expired())
    {
        pExisting = &m_LegacyBuffers;
    }

    const uint64_t revision = m_Geometry->GetRevision();
    const uint64_t topology = m_Geometry->GetTopologyRevision();
    const bool topologyMatches = pExisting != nullptr && pExisting->TopologyRevision == topology;
    const bool needsUpload = topologyMatches == false || pExisting->UploadedRevision != revision;
    if (topologyMatches == false && m_Geometry->CanUpload() == false)
    {
        return false;
    }

    MeshBufferSet candidate = pExisting != nullptr ? *pExisting : MeshBufferSet{};
    candidate.Owner = identity;
    const bool updateInPlace = needsUpload && topologyMatches &&
        candidate.Vertex->SupportsInPlaceUpdate();
    if (needsUpload)
    {
        PackVertices();
    }
    if (needsUpload && updateInPlace == false)
    {
        RHIBufferSpecification vertex{};
        vertex.Size = m_VertexUploadData.size() * sizeof(float);
        vertex.Usage = RHIBufferUsage::Vertex;
        vertex.MemoryUsage = m_Geometry->GetGeometryUsage() == GeometryUsage::Dynamic ?
            RHIMemoryUsage::Dynamic : RHIMemoryUsage::Static;
        vertex.DebugName = "Mesh Vertex Buffer";
        candidate.Vertex = device.CreateBuffer(vertex, m_VertexUploadData.data());
        if (candidate.Vertex == nullptr)
        {
            return false;
        }
        if (topologyMatches == false)
        {
            const auto& indices = m_Geometry->GetIndices();
            RHIBufferSpecification index{};
            index.Size = indices.size() * sizeof(uint32_t);
            index.Usage = RHIBufferUsage::Index;
            index.DebugName = "Mesh Index Buffer";
            candidate.Index = device.CreateBuffer(index, indices.data());
            if (candidate.Index == nullptr)
            {
                return false;
            }
            candidate.IndexCount = static_cast<uint32_t>(indices.size());
        }
    }

    Ref<VertexArray> binding;
    if (legacy)
    {
        const bool reuse = m_VertexArray != nullptr && m_VertexArray->IsUsable() == true &&
            m_LegacyBuffers.Vertex == candidate.Vertex && m_LegacyBuffers.Index == candidate.Index;
        binding = reuse ? m_VertexArray : CreateLegacyBinding(candidate);
        if (binding == nullptr)
        {
            return false;
        }
    }

    // 同じ接続の頂点更新はBackendの同期付き操作を使います。失敗時は
    // Revisionを進めず、DX12のように更新非対応の場合だけ新しいVBOを構築します。
    if (updateInPlace && candidate.Vertex->TrySetData(
        m_VertexUploadData.data(), m_VertexUploadData.size() * sizeof(float)) == false)
    {
        return false;
    }

    candidate.UploadedRevision = revision;
    candidate.TopologyRevision = topology;
    if (tracked)
    {
        if (pExisting != nullptr)
        {
            *pExisting = candidate;
        }
        else
        {
            m_DeviceBuffers.push_back(candidate);
        }
        m_SelectedDevice = identity;
    }
    if (legacy)
    {
        m_VertexArray = std::move(binding);
        m_LegacyBuffers = std::move(candidate);
    }
    return true;
}

bool Mesh::SyncRHIResources()
{
    auto* pBuffers = FindBuffers(m_SelectedDevice);
    if (pBuffers == nullptr || m_Geometry == nullptr ||
        pBuffers->TopologyRevision != m_Geometry->GetTopologyRevision() ||
        pBuffers->UploadedRevision == m_Geometry->GetRevision() ||
        pBuffers->Vertex->SupportsInPlaceUpdate() == false)
    {
        return false;
    }
    PackVertices();
    if (pBuffers->Vertex->TrySetData(
        m_VertexUploadData.data(), m_VertexUploadData.size() * sizeof(float)) == false)
    {
        return false;
    }
    pBuffers->UploadedRevision = m_Geometry->GetRevision();
    return true;
}

const MeshBufferSet* Mesh::GetSynchronizedBuffers(const RHIDevice* pDevice) const
{
    const auto* pBuffers = FindBuffers(pDevice != nullptr ? pDevice->GetIdentity() : m_SelectedDevice);
    return m_Geometry != nullptr && pBuffers != nullptr &&
        pBuffers->UploadedRevision == m_Geometry->GetRevision() ? pBuffers : nullptr;
}

const Ref<RHIBuffer>& Mesh::GetRHIVertexBuffer() const
{
    const auto* pBuffers = FindBuffers(m_SelectedDevice);
    static const Ref<RHIBuffer> empty;
    return pBuffers != nullptr ? pBuffers->Vertex : empty;
}

const Ref<RHIBuffer>& Mesh::GetRHIIndexBuffer() const
{
    const auto* pBuffers = FindBuffers(m_SelectedDevice);
    static const Ref<RHIBuffer> empty;
    return pBuffers != nullptr ? pBuffers->Index : empty;
}

bool Mesh::AreRHIResourcesSynchronized() const
{
    return GetSynchronizedBuffers() != nullptr;
}

uint32_t Mesh::GetIndexCount() const
{
    if (m_Geometry == nullptr)
    {
        return m_LowLevelIndexCount;
    }
    const auto count = m_Geometry->GetIndices().size();
    return count <= (std::numeric_limits<uint32_t>::max)() ? static_cast<uint32_t>(count) : 0u;
}

void Mesh::Draw() const
{
    if (m_VertexArray == nullptr || m_VertexArray->IsUsable() == false)
    {
        return;
    }
    const uint32_t count = m_Geometry != nullptr ? m_LegacyBuffers.IndexCount : m_LowLevelIndexCount;
    RenderCommand::DrawIndexed(m_VertexArray, count);
}

} // namespace Raven
