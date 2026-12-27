#pragma once

#include <vector>

#include "Raven/Core/Base.h"
#include "Raven/Renderer/Mesh/MeshGeometry.h"
#include "Raven/Renderer/RHI/RHIResource.h"

namespace Raven
{

class RHIBuffer;
class RHIDevice;
class VertexArray;

struct MeshBufferSet
{
    Ref<RHIBuffer> Vertex;
    Ref<RHIBuffer> Index;
    RHIContextIdentity Owner;
    uint32_t IndexCount = 0;
    uint64_t UploadedRevision = 0;
    uint64_t TopologyRevision = 0;
};

enum class LegacyMeshResourceCreation
{
    Immediate,
    Deferred
};

// ============================================================================
// Mesh
// ============================================================================
// MeshGeometry(CPU側の論理形状)とVertexArray(GPU側の描画リソース)を結び付けます。
//
// Scene / Renderer側から見たMesh APIは従来どおり維持しつつ、形状データを独立させることで
// 将来のSkeletal / SoftBody / Morph変形をMeshGeometry側へ接続できる土台にします。
class Mesh
{
public:
    explicit Mesh(
        Ref<MeshGeometry> geometry,
        LegacyMeshResourceCreation legacyResourceCreation =
            LegacyMeshResourceCreation::Immediate);

    // PhysicsDebugRendererのように、そのフレームだけ使うGPUデータを直接組み立てる
    // 低レベル描画経路との互換用です。通常のScene MeshはMeshGeometry経由を使用します。
    Mesh(Ref<VertexArray> vertexArray, int32_t indexCount);

    void Draw() const;

    // Explicit-only起動では構築をDeferredにし、OpenGL Contextへ触れずCPU Geometryだけを保持します。
    // Backend切替などで後からLegacy描画が必要になった場合は、この関数で安全に構築できます。
    bool BuildLegacyResources();

    // ========================================================================
    // Dynamic Geometry synchronization
    // ========================================================================
    // 即時Legacy描画に使うVAOを同期します。Explicit描画はPrepareResourcesで
    // 対象Deviceを指定し、Deformerから異なるDeviceのBufferを更新しないようにします。
    bool SyncGeometry();

    // 生成、更新、構造変更を同じDevice境界で扱います。同期済みならUploadしません。
    bool PrepareResources(RHIDevice& device);
    bool BuildRHIResources(RHIDevice& device);
    bool SyncRHIResources();

    const MeshBufferSet* GetSynchronizedBuffers(const RHIDevice* pDevice = nullptr) const;
    const Ref<RHIBuffer>& GetRHIVertexBuffer() const;
    const Ref<RHIBuffer>& GetRHIIndexBuffer() const;
    bool AreRHIResourcesSynchronized() const;

    const Ref<MeshGeometry>& GetGeometry() const
    {
        return m_Geometry;
    }

    const Ref<VertexArray>& GetVertexArray() const
    {
        return m_VertexArray;
    }

    uint32_t GetIndexCount() const;

private:
    bool PrepareResources(RHIDevice& device, bool legacy);
    void PackVertices();
    const MeshBufferSet* FindBuffers(const RHIContextIdentity& identity) const;
    MeshBufferSet* FindBuffers(const RHIContextIdentity& identity);

    Ref<MeshGeometry> m_Geometry;
    Ref<VertexArray> m_VertexArray;
    MeshBufferSet m_LegacyBuffers;
    std::vector<MeshBufferSet> m_DeviceBuffers;
    RHIContextIdentity m_SelectedDevice;
    uint32_t m_LowLevelIndexCount = 0;
    uint64_t m_PackedRevision = 0;

    // Dynamic Geometryの毎frame uploadでcapacityを再利用する変換先です。
    // MeshVertexの論理LayoutとGPUの11-float Layoutを分離したままHeap allocationを避けます。
    std::vector<float> m_VertexUploadData;
};

} // namespace Raven
