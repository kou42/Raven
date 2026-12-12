#pragma once
#include "Raven/Geometry/Core/GeometryResult.h"
#include "Raven/Geometry/Topology/HalfEdgeMesh.h"
#include "Raven/Geometry/Topology/QuadEdgeMesh.h"
#include <cstdint>
#include <vector>

// Computational Geometry ロードマップ CG02: Half-Edge と Quad-Edge の相互変換です。
//
// 対応関係:
// - 半辺 h ↔ 主辺 q(h)（r = 0 または 2）。twin(h) ↔ Sym(q(h))。GetOrigin(q(h)) = GetOrigin(h)。
// - 面は辺の左側: GetLeft(q(h)) = GetFace(h)。境界半辺の左は「面なし」（無効値）で、Quad-Edge 側では外側の面として
//   1 つの Lnext の輪（境界ループ）になります。境界ループが複数あっても、それぞれ別の輪です。
// - 頂点の周りの回転: Onext(q(h)) = q(twin(prev(h)))、面の周り: Lnext(q(h)) = q(next(h))。
namespace Raven::geometry
{
struct QuadEdgeConversion
{
    QuadEdgeMesh m_Mesh;
    // 半辺の番号 → 対応する主辺です（Half-Edge の半辺数と同じ個数）。
    std::vector<QuadEdgeRef> m_HalfEdgeToQuadEdge;
};

// Half-Edge から Quad-Edge を作ります。辺 {h, twin(h)}（h < twin(h)）ごとに、h の番号順にレコードを 1 つ作ります。
[[nodiscard]] GeometryResult<QuadEdgeConversion> ConvertToQuadEdge(const HalfEdgeMesh& mesh);

// Quad-Edge から Half-Edge を作ります。左の面が有効な Lnext の輪を面とし、無効な輪は境界として扱います。
// 面 f の頂点列は、その輪の中で番号が最小の向き付き辺の始点から始まります（元の Half-Edge とは開始頂点が異なり得ます）。
// 失敗: 始点データが無効または vertexCount 以上（BrokenConnectivity、m_Element はレコード番号）、
// 面番号が 0 〜 面数-1 を一度ずつ使っていない（BrokenConnectivity、m_Element は面番号）、および HalfEdgeMesh::Build の失敗。
[[nodiscard]] GeometryResult<HalfEdgeMesh> ConvertToHalfEdge(const QuadEdgeMesh& mesh, std::uint32_t vertexCount);
}
