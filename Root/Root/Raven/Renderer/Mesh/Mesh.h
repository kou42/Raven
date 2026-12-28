#pragma once

#include <vector>

#include "Raven/Core/Base.h"
#include "Raven/Renderer/Mesh/MeshGeometry.h"
#include "Raven/Renderer/RHI/RHIResource.h"

namespace Raven
{

class RHIBuffer;
class RHIDevice;

struct MeshBufferSet
{
    Ref<RHIBuffer> Vertex;
    Ref<RHIBuffer> Index;
    RHIContextIdentity Owner;
    uint32_t IndexCount = 0;
    uint64_t UploadedRevision = 0;
    uint64_t TopologyRevision = 0;
};

// ============================================================================
// Mesh
// ============================================================================
// MeshGeometry(CPU側の論理形状)と、それをDeviceごとに転送したGPU Bufferを結び付けます。
//
// 構築時はGPUへ触れません。描画準備がPrepareResources()を呼び、Skeletal / SoftBody等が
// 更新した頂点も、MeshGeometryのRevisionの違いからまとめて転送します。
class Mesh
{
public:
    explicit Mesh(Ref<MeshGeometry> geometry);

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

    uint32_t GetIndexCount() const;

private:
    void PackVertices();
    const MeshBufferSet* FindBuffers(const RHIContextIdentity& identity) const;
    MeshBufferSet* FindBuffers(const RHIContextIdentity& identity);

    Ref<MeshGeometry> m_Geometry;
    std::vector<MeshBufferSet> m_DeviceBuffers;
    RHIContextIdentity m_SelectedDevice;
    uint64_t m_PackedRevision = 0;

    // Dynamic Geometryの毎frame uploadでcapacityを再利用する変換先です。
    // MeshVertexの論理LayoutとGPUの11-float Layoutを分離したままHeap allocationを避けます。
    std::vector<float> m_VertexUploadData;
};

} // namespace Raven
