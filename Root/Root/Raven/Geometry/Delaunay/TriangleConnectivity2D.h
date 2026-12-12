#pragma once
#include "Raven/Geometry/Core/GeometryIndex.h"
#include "Raven/Geometry/Core/GeometryResult.h"
#include "Raven/Geometry/Topology/QuadEdgeMesh.h"
#include <array>
#include <cstdint>
#include <span>
#include <vector>

// Computational Geometry ロードマップ CG07: 2 次元三角形分割の接続構造（三角形と隣接三角形）です。
// 2D Delaunay（CG08–11）の正本の構造で、位相だけを扱い座標は持ちません。
//
// 規約:
// - 三角形 t は頂点 v[0], v[1], v[2] を反時計回りに持ちます（向きは呼び出し側が述語で保証します）。
//   辺 i は v[i] の対辺 (v[i+1], v[i+2])（添字は 3 を法とする）で、隣接三角形 n[i] はその辺を共有する三角形です。
// - 凸包の外側は「無限遠頂点」InfiniteVertex を頂点に持つゴースト三角形で覆います。凸包の辺 p→q（内側が左）に対して、
//   ゴースト三角形 (q, p, ∞) を置きます。これにより構造は境界のない閉曲面（球面）になり、全三角形の全隣接が有効になります。
//   凸包の外の点の挿入、凸包上の頂点の削除を、内側と同じ局所操作で扱うためです（数値的な super triangle は使いません）。
// - TriangleIndex はスロット番号です。DestroyTriangle で解放したスロットは次の生成で再利用されます（LIFO、決定的）。
//   古い番号が別の三角形を指し得るため、変更をまたいで保持する場合は IsAlive と頂点の照合で確認してください。
// - 各頂点に、その頂点を含む三角形を 1 つ記録します（頂点の星の巡回と、点位置探索の開始点に使います）。
// - 変更関数は失敗時に何も変更しません（GeometryResult.h の原子性の規約）。
namespace Raven::geometry
{
struct TriangleTag;
using TriangleIndex = Index<TriangleTag>;

// 三角形の頂点番号の組です（入力・出力用）。
using TriangleVertices = std::array<std::uint32_t, 3>;

class TriangleConnectivity2D
{
public:
    // 無限遠頂点です。通常の頂点番号としては使えません（頂点数の上限は InvalidValue - 1 未満です）。
    static constexpr VertexIndex InfiniteVertex{VertexIndex::InvalidValue - 1u};

    // 三角形を作ります。隣接は無効値で初期化されます。同じ頂点が繰り返される場合は DegenerateElement、
    // 頂点番号が無効値の場合は IndexOutOfRange、三角形数が上限に達した場合は CapacityExceeded です。
    [[nodiscard]] GeometryResult<TriangleIndex> CreateTriangle(VertexIndex a, VertexIndex b, VertexIndex c);
    // 三角形を解放します。隣接側の参照は変更しません（呼び出し側が付け替えます）。生存していない場合は InvalidHandle です。
    [[nodiscard]] GeometryResult<void> DestroyTriangle(TriangleIndex t);
    // t の辺 i の隣接を n にします（片側だけ）。t が生存していない、または i が 0〜2 でない場合は何もしません。
    void SetNeighbor(TriangleIndex t, int i, TriangleIndex n);

    [[nodiscard]] bool IsAlive(TriangleIndex t) const;
    // 無限遠頂点を含む三角形なら true です。
    [[nodiscard]] bool IsGhost(TriangleIndex t) const;
    [[nodiscard]] VertexIndex GetVertex(TriangleIndex t, int i) const;
    [[nodiscard]] TriangleIndex GetNeighbor(TriangleIndex t, int i) const;
    // t における頂点 v の位置（0〜2）です。含まなければ -1 です。
    [[nodiscard]] int FindVertex(TriangleIndex t, VertexIndex v) const;
    // t における隣接 n の位置（0〜2）です。隣接していなければ -1 です。
    [[nodiscard]] int FindNeighbor(TriangleIndex t, TriangleIndex n) const;

    // 頂点 v を含む三角形の記録です。未記録なら無効値です（無限遠頂点も記録されます）。
    [[nodiscard]] TriangleIndex GetVertexTriangle(VertexIndex v) const;
    void SetVertexTriangle(VertexIndex v, TriangleIndex t);

    // 頂点 v の周りの三角形を反時計回りに返します（先頭は GetVertexTriangle(v)）。
    // 構造が閉じている（全隣接が有効）ことが前提で、記録がない・巡回が閉じない場合は BrokenConnectivity です。
    [[nodiscard]] GeometryResult<std::vector<TriangleIndex>> CollectVertexStar(VertexIndex v) const;

    // キャビティ（三角形の集合）を取り除き、その境界の各辺と頂点 v を結ぶ三角形で埋めます（Bowyer–Watson の位相操作）。
    // 条件: cavity の三角形は生存していて重複がなく、和集合が円板と同相（境界がちょうど 1 本の閉路）であること。
    // 境界の頂点に v が含まれないこと。幾何的な条件（境界が v から見えること）は検査しません。
    // 条件を満たさない場合は InvalidArgument（重複・死んだ三角形は InvalidHandle）で、何も変更しません。
    // 戻り値は新しい三角形で、境界辺の閉路の順（反時計回り）に並びます。各三角形は v を v[0] に持ちます。
    [[nodiscard]] GeometryResult<std::vector<TriangleIndex>> ReplaceCavity(std::span<const TriangleIndex> cavity, VertexIndex v);

    // 三角形 t の辺 i を、隣接三角形との四辺形のもう一方の対角線へ付け替えます（Lawson flip の位相操作）。
    // t = (p, a, b)（p = v[i]）、隣接 n が辺 (b, a) と頂点 q を持つとき、結果は t = (p, a, q)、n = (p, q, b) です
    // （どちらも p を v[0] に持ちます）。凸性は検査しません。t または n が生存していない、同じ三角形、
    // 対辺の照合に失敗した場合は BrokenConnectivity で、何も変更しません。
    [[nodiscard]] GeometryResult<void> Flip(TriangleIndex t, int i);

    // 頂点の記録を count 個分確保します（減らしません）。
    void ReserveVertices(std::uint32_t count);
    void Clear();

    // 確保済みスロット数（解放済みを含む）、生存している三角形の数、そのうち無限遠頂点を含まない三角形の数です。
    [[nodiscard]] std::uint32_t GetSlotCount() const;
    [[nodiscard]] std::uint32_t GetLiveTriangleCount() const;
    [[nodiscard]] std::uint32_t GetLiveRealTriangleCount() const;
    // 生存している三角形を番号の昇順で返します。
    [[nodiscard]] std::vector<TriangleIndex> GetLiveTriangles() const;
    // 頂点の記録数です（ReserveVertices / SetVertexTriangle で増えます）。
    [[nodiscard]] std::uint32_t GetVertexRecordCount() const;

    // 反時計回りの三角形の列から、隣接とゴースト三角形を含む閉じた構造を作ります。
    // 頂点番号は vertexCount 未満でなければなりません（IndexOutOfRange、m_Element は三角形の位置）。
    // 同じ頂点の繰り返しは DegenerateElement、同じ向きの辺が 2 回現れる場合（非多様体、または向きの不一致）は
    // NonManifoldEdge、境界の頂点から出る（入る）境界辺が 2 本以上の場合は NonManifoldVertex（m_Element は頂点）です。
    // 内部の蝶ネクタイ型の頂点は検出しません（ValidateTriangleConnectivity で星が閉じないことから検出できます）。
    [[nodiscard]] static GeometryResult<TriangleConnectivity2D> Build(std::uint32_t vertexCount, std::span<const TriangleVertices> triangles);

private:
    struct Triangle
    {
        std::array<VertexIndex, 3> m_Vertices{};
        std::array<TriangleIndex, 3> m_Neighbors{};
        bool m_IsAlive = false;
    };

    std::vector<Triangle> m_Triangles;
    std::vector<std::uint32_t> m_FreeTriangles;
    std::vector<TriangleIndex> m_VertexTriangles;
    TriangleIndex m_InfiniteVertexTriangle;
    std::uint32_t m_LiveTriangleCount = 0;
    std::uint32_t m_LiveRealTriangleCount = 0;
    // ReplaceCavity でキャビティの所属を判定する印です（世代番号で毎回の初期化を省きます）。
    std::vector<std::uint32_t> m_Marks;
    std::uint32_t m_MarkStamp = 0;
};

// 接続の整合性を検査します。生存している各三角形について、頂点が互いに異なり無限遠頂点は高々 1 つ、
// 隣接が生存していて相手側も自分を指し、共有辺が逆向きに一致することを確認します。
// 頂点の記録があればその三角形が生存していて頂点を含むこと、各頂点の星が閉じることも確認します。
// 違反は BrokenConnectivity（m_Element は三角形番号。頂点の記録の違反は頂点番号）です。
[[nodiscard]] GeometryResult<void> ValidateTriangleConnectivity(const TriangleConnectivity2D& connectivity);

struct TriangleQuadEdgeConversion
{
    QuadEdgeMesh m_Mesh;
    // 三角形スロットごとの、辺 v[0]→v[1] を左に持つ向き付き辺です（Left = その三角形）。ゴースト・解放済みは無効値です。
    std::vector<QuadEdgeRef> m_TriangleEdges;
};

// 三角形接続を Quad-Edge に変換します。無限遠頂点を含む辺は作らず、凸包の外側は 1 つの面（面データは無効値）になります。
// 主辺のデータは頂点番号、双対側のデータは三角形番号です。各頂点の Onext の輪は星の反時計回りの順です。
// 接続が閉じていない場合は ValidateTriangleConnectivity の失敗をそのまま返します。
[[nodiscard]] GeometryResult<TriangleQuadEdgeConversion> ConvertToQuadEdge(const TriangleConnectivity2D& connectivity);
}
