#pragma once
#include "Raven/Geometry/Core/GeometryIndex.h"
#include "Raven/Geometry/Core/GeometryResult.h"
#include "Raven/Geometry/Core/PolygonList.h"
#include <cstdint>
#include <vector>

// Computational Geometry ロードマップ CG02: 向き付け可能な 2 次元多様体（境界あり可）の Half-Edge 接続構造です。
// 座標は持たず、接続だけを表します。座標・属性は呼び出し側が頂点番号・面番号で対応付けます（Geometry と Physics/Renderer の分離）。
//
// 規約:
// - 各面の半辺は面の頂点順に next でつながり、面は半辺の左側にあります（面の頂点が反時計回りなら表向きの法線が手前）。
// - 境界の辺にも「面なし」（GetFace が無効値）の境界半辺を置きます。境界半辺は next で境界ループを作り、内部の面とは逆向きに回ります。
//   これにより、頂点の周りの回転 Rotate(h) = twin(prev(h)) が境界頂点でも閉じた輪になります。
// - 頂点の周りの回転 twin(prev(h)) は、面が反時計回りなら頂点の周りを反時計回りに進みます。
// - GetVertexHalfEdge(v) は v から出る半辺で、境界頂点では境界半辺を返します。孤立頂点（どの面にも使われない）は無効値です。
// - 構築後は不変です。編集操作（split / collapse / flip）は CG47 で別途追加します。
// - 構築関数は失敗時に何も返さず（GeometryResult のエラー）、部分的な構造は作りません。
namespace Raven::geometry
{
// Half-Edge 構造の生の配列です。シリアライズの入出力と、破損した接続の検出（FromArrays）に使います。
struct HalfEdgeArrays
{
    // 半辺ごと（すべて同じ個数）です。
    std::vector<HalfEdgeIndex> m_Twin;
    std::vector<HalfEdgeIndex> m_Next;
    std::vector<VertexIndex> m_Origin;
    // 境界半辺は無効値です。
    std::vector<FaceIndex> m_Face;
    // 頂点ごとの出ていく半辺です（孤立頂点は無効値）。
    std::vector<HalfEdgeIndex> m_VertexHalfEdge;
    // 面ごとの代表半辺です。
    std::vector<HalfEdgeIndex> m_FaceHalfEdge;
};

class HalfEdgeMesh
{
public:
    // 面の列から構築します。失敗時の状態と m_Element:
    // - ValidatePolygonList と同じ入力検証の失敗。
    // - NonManifoldEdge: 3 枚以上の面が共有する辺（m_Element はその辺を 3 番目に使った面）。
    // - InconsistentOrientation: 2 面が共有辺を同じ向きに使う（m_Element は 2 番目の面）。同じ向きの重複面もこれになります。
    // - NonManifoldVertex: 頂点の周りの面が複数の扇に分かれる（m_Element は頂点番号）。
    // 孤立頂点は許容します。半辺の番号は「入力の m_Indices 上の位置」が内部半辺の番号になり、境界半辺はその後に続きます。
    [[nodiscard]] static GeometryResult<HalfEdgeMesh> Build(std::uint32_t vertexCount, const PolygonList& polygons);

    // 生の配列を検証して構築します。矛盾は BrokenConnectivity（m_Element は矛盾を見つけた半辺、または頂点・面の番号）、
    // 頂点の周りが 1 つの輪にならない場合は NonManifoldVertex です。検証項目は .cpp の ValidateArrays を参照してください。
    [[nodiscard]] static GeometryResult<HalfEdgeMesh> FromArrays(HalfEdgeArrays arrays);

    [[nodiscard]] std::uint32_t GetVertexCount() const;
    [[nodiscard]] std::uint32_t GetHalfEdgeCount() const;
    [[nodiscard]] std::uint32_t GetEdgeCount() const;
    [[nodiscard]] std::uint32_t GetFaceCount() const;

    // 以下の参照関数は有効な番号を前提とします（範囲外は未定義動作）。番号の検証が必要な入力は FromArrays を通してください。
    [[nodiscard]] HalfEdgeIndex GetTwin(HalfEdgeIndex halfEdge) const;
    [[nodiscard]] HalfEdgeIndex GetNext(HalfEdgeIndex halfEdge) const;
    [[nodiscard]] HalfEdgeIndex GetPrev(HalfEdgeIndex halfEdge) const;
    [[nodiscard]] VertexIndex GetOrigin(HalfEdgeIndex halfEdge) const;
    [[nodiscard]] VertexIndex GetTarget(HalfEdgeIndex halfEdge) const;
    [[nodiscard]] FaceIndex GetFace(HalfEdgeIndex halfEdge) const;
    [[nodiscard]] bool IsBoundary(HalfEdgeIndex halfEdge) const;
    // 同じ始点を持つ次の半辺（頂点の周りを反時計回りに 1 つ進む）= twin(prev(h)) です。
    [[nodiscard]] HalfEdgeIndex RotateAroundOrigin(HalfEdgeIndex halfEdge) const;

    [[nodiscard]] HalfEdgeIndex GetVertexHalfEdge(VertexIndex vertex) const;
    [[nodiscard]] bool IsBoundaryVertex(VertexIndex vertex) const;
    [[nodiscard]] bool IsIsolatedVertex(VertexIndex vertex) const;
    [[nodiscard]] HalfEdgeIndex GetFaceHalfEdge(FaceIndex face) const;

    // 境界ループごとの代表半辺（ループ内で最小の番号）を、番号の昇順で返します。閉曲面なら空です。
    [[nodiscard]] std::vector<HalfEdgeIndex> GetBoundaryLoops() const;

    // 面の頂点列を返します。Build で作った場合、元の PolygonList と同じ順序・同じ開始頂点です。
    [[nodiscard]] PolygonList ToPolygonList() const;

    [[nodiscard]] const HalfEdgeArrays& GetArrays() const;

private:
    HalfEdgeMesh() = default;

    HalfEdgeArrays m_Arrays;
    // next の逆写像です。FromArrays の検証後に計算します。
    std::vector<HalfEdgeIndex> m_Prev;
};
}
