#include "Raven/Physics/Collision/StaticMeshTriangleBVH.h"

#include <mutex>
#include <unordered_map>
#include <utility>

#include "Raven/Renderer/Mesh/MeshGeometry.h"

namespace Raven::ph
{
namespace
{
struct CachedBVHEntry
{
    std::weak_ptr<const MeshGeometry> Geometry;
    std::shared_ptr<const StaticMeshTriangleBVH> BVH;
};

std::mutex& GetBVHCacheMutex()
{
    static std::mutex mutex;
    return mutex;
}

std::unordered_map<const MeshGeometry*, CachedBVHEntry>& GetBVHCache()
{
    static std::unordered_map<const MeshGeometry*, CachedBVHEntry> cache;
    return cache;
}
} // namespace

TriangleMeshView MakeTriangleMeshView(const MeshGeometry& geometry)
{
    return TriangleMeshView::FromVertices<MeshVertex>(
        geometry.GetVertices(),
        &MeshVertex::Position,
        geometry.GetIndices());
}

bool StaticMeshTriangleBVH::Build(const MeshGeometry& geometry, uint32_t maxTrianglesPerLeaf)
{
    return BuildWithoutFiniteCheck(MakeTriangleMeshView(geometry), maxTrianglesPerLeaf);
}

std::shared_ptr<const StaticMeshTriangleBVH> StaticMeshTriangleBVH::GetOrBuildCached(
    const std::shared_ptr<const MeshGeometry>& geometry)
{
    if (geometry == nullptr || geometry->GetGeometryUsage() != GeometryUsage::Static)
    {
        return nullptr;
    }

    std::lock_guard<std::mutex> lock(GetBVHCacheMutex());
    auto& cache = GetBVHCache();
    const MeshGeometry* geometryKey = geometry.get();
    auto found = cache.find(geometryKey);
    if (found != cache.end())
    {
        const std::shared_ptr<const MeshGeometry> cachedGeometry = found->second.Geometry.lock();
        if (cachedGeometry != nullptr && cachedGeometry.get() == geometryKey && found->second.BVH != nullptr)
        {
            return found->second.BVH;
        }
        cache.erase(found);
    }

    auto bvh = std::make_shared<StaticMeshTriangleBVH>();
    if (bvh->Build(*geometry) == false)
    {
        return nullptr;
    }

    CachedBVHEntry entry{};
    entry.Geometry = geometry;
    entry.BVH = bvh;
    cache.emplace(geometryKey, std::move(entry));

    for (auto iterator = cache.begin(); iterator != cache.end();)
    {
        if (iterator->second.Geometry.expired())
        {
            iterator = cache.erase(iterator);
        }
        else
        {
            ++iterator;
        }
    }
    return bvh;
}

} // namespace Raven::ph
