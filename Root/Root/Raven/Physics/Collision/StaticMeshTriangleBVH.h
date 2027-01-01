#pragma once

#include <memory>

#include "Raven/Physics/Collision/Geometry/TriangleBVH.h"
#include "Raven/Physics/Collision/Geometry/TriangleMeshView.h"

namespace Raven
{
class MeshGeometry;
}

namespace Raven::ph
{

// geometryの頂点とIndexを借用します。geometryを解放・更新するまでの間だけ使用してください。
TriangleMeshView MakeTriangleMeshView(const MeshGeometry& geometry);

// ============================================================================
// StaticMeshTriangleBVH
// ============================================================================
// StaticMesh ColliderのTriangle候補数を削減するためのローカル空間BVHです。
// 構築とQueryの実体はMeshGeometryに依存しないTriangleBVHにあり、この型は
// MeshGeometryを受け取る入口と、Geometry単位のCacheだけを加えます。
class StaticMeshTriangleBVH : public TriangleBVH
{
public:
    bool Build(
        const MeshGeometry& geometry,
        uint32_t maxTrianglesPerLeaf = DefaultMaxTrianglesPerLeaf);

    // Static Geometry単位でBVHを共有します。Dynamic GeometryはCache対象外です。
    static std::shared_ptr<const StaticMeshTriangleBVH> GetOrBuildCached(
        const std::shared_ptr<const MeshGeometry>& geometry);
};

} // namespace Raven::ph
