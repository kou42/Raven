#pragma once
#include "Raven/Geometry/Core/GeometryIndex.h"
#include "Raven/Geometry/Core/GeometryResult.h"
#include "Raven/Geometry/Delaunay/DelaunayTriangulation2D.h"
#include "Raven/Geometry/Delaunay/TriangleConnectivity2D.h"
#include "Raven/Math/MathVector.h"
#include <concepts>
#include <cstdint>
#include <span>
#include <vector>

// Computational Geometry ロードマップ CG17: 2 次元 regular triangulation（重み付き Delaunay 三角形分割）です。
// 重み w の点 p の power distance を |x - p|² - w とし、点を p̂ = (p, |p|² - w) に持ち上げると、regular triangulation は
// 持ち上げた点の下側凸包の射影です（F. Aurenhammer, "Power diagrams: properties, algorithms and applications",
// SIAM J. Comput. 16(1), 1987）。重みがすべて等しければ Delaunay 三角形分割と一致します。
//
// 挿入方式:
// - 計画時は Edelsbrunner–Shah の flip 挿入（H. Edelsbrunner, N. R. Shah, "Incremental topological flipping works for
//   regular triangulations", Algorithmica 15, 1996）としていましたが、実装は Bowyer–Watson と同じキャビティ置換にしました。
//   持ち上げた空間では、点の挿入は 3 次元凸包への点の追加（新しい点から見える面を取り除き、地平線の辺と新しい点を結ぶ）と同じで、
//   見える面 = power test > 0 の三角形の集合は連結な円板になり、射影すると新しい点から見て星形になります。
//   キャビティの内部にある既存の頂点（周りの三角形がすべて見える頂点）は、新しい下側凸包に載らないため hidden になります。
//   この方式では 3→1 flip（次数 3 の頂点の除去）が不要で、TriangleConnectivity2D の既存の操作（ReplaceCavity）だけで済みます。
//
// 規約:
// - 述語は厳密な Orient2D と power test（Math/Precision/RobustPredicate.h）だけを使い、固定の許容値は使いません。
// - hidden site: 挿入する点の持ち上げが、その位置の持ち上げ面より下にない（PowerTest <= 0、面の上を含む）場合、その点は hidden で
//   三角形分割の頂点になりません。既存の頂点は、新しい点の挿入で持ち上げ面より厳密に上になった場合だけ hidden になります
//   （面の上に載る場合は残ります）。重みがすべて等しい場合、hidden になるのは座標が完全に一致する点（後から入れた方）だけです。
// - 座標が一致する点は、重みが大きい方を頂点にします。重みも等しい場合は先に入れた方を残します。
// - 挿入だけを扱う場合、一度 hidden になった点は以後の挿入で再び現れません（下側凸包は点の追加で下にしか動かないため）。
// - 重みの変更（SetWeight）は全頂点を入れ直す全再構築です（O(n log n)）。重み付きの頂点削除は、hidden 点が再び現れる処理が
//   必要になるため実装していません。
// - 凸包の外側は TriangleConnectivity2D のゴースト三角形で表します。ゴースト (a, b, ∞) は、点が直線 ab の外側に厳密にあるか、
//   直線上で持ち上げが直線 âb̂ より厳密に下（1D power test > 0）のとき衝突します。凸包の辺上の点の hidden 判定もこの 1D 判定と一致します。
// - 頂点番号は ReserveVertex / InsertPoint の順に割り当て、hidden になっても再利用しません。
// - 全頂点が一致・同一直線上の間は三角形を作らず（GetDimension が Point / Collinear）、直線上の hidden は 1D power test で決めます。
// - 入力の座標・重みは有限値でなければなりません（非有限値は NonFiniteInput）。
namespace Raven::geometry
{
enum class RegularVertexState : std::uint8_t
{
    // ReserveVertex で登録しただけで、まだ挿入していません。
    Reserved,
    // 三角形分割（Point / Collinear では頂点の列）の頂点です。
    Vertex,
    // hidden site です（三角形分割の頂点ではありません）。
    Hidden,
};

struct RegularBuildOptions
{
    DelaunayInsertionOrder m_Order = DelaunayInsertionOrder::SpatialBrio;
    std::uint64_t m_Seed = 0;
};

// 計測用の統計です。述語の評価段ごとの回数から fallback 率を求められます。
struct RegularTriangulationStatistics
{
    std::uint64_t m_Insertions = 0;
    // 挿入した点自身が hidden になった回数です。
    std::uint64_t m_HiddenInsertions = 0;
    // 挿入により既存の頂点が hidden になった数です。
    std::uint64_t m_HiddenByInsertion = 0;
    std::uint64_t m_Orient2DTests = 0;
    std::uint64_t m_Orient2DFallbacks = 0;
    // 1D / 2D の power test の回数と、静的フィルタで符号が確定せず大整数へ進んだ回数です。
    std::uint64_t m_PowerTests = 0;
    std::uint64_t m_PowerTestFallbacks = 0;
    // 点位置探索で通過した三角形の数（開始三角形を含まない）と、歩行が上限に達して全走査に切り替えた回数です。
    std::uint64_t m_WalkSteps = 0;
    std::uint64_t m_LinearScanFallbacks = 0;
    std::uint64_t m_CavityTriangles = 0;
    std::uint64_t m_MaxCavityTriangles = 0;
    // SetWeight による全再構築の回数です。
    std::uint64_t m_Rebuilds = 0;
};

template<std::floating_point T>
class RegularTriangulation2D
{
public:
    using Point = Raven::math::Vector<T, 2>;

    explicit RegularTriangulation2D(const RegularBuildOptions& options = {});

    // 重み付き点を挿入し、頂点番号を返します。点が hidden になった場合も頂点番号を返します（GetVertexState で区別します）。
    // 非有限値は NonFiniteInput、頂点数が上限に達した場合は CapacityExceeded です。
    [[nodiscard]] GeometryResult<VertexIndex> InsertPoint(const Point& point, T weight);

    // 頂点の重みを変更し、全頂点を入れ直します（hidden の頂点も対象です）。Reserved・範囲外の頂点は InvalidHandle、
    // 非有限値は NonFiniteInput です。挿入順序はコンストラクタの RegularBuildOptions に従います。
    [[nodiscard]] GeometryResult<void> SetWeight(VertexIndex vertex, T weight);

    // 点を含む三角形（閉三角形）を返します。点が凸包の外なら、点が厳密に外側にある凸包の辺のゴースト三角形です。
    // 三角形分割がない場合は EmptyInput、非有限値は NonFiniteInput です。
    [[nodiscard]] GeometryResult<TriangleIndex> LocatePoint(const Point& point);

    [[nodiscard]] DelaunayDimension GetDimension() const;
    // 三角形分割の頂点の数、hidden の数、割り当て済みの頂点番号の数です。
    [[nodiscard]] std::uint32_t GetVertexCount() const;
    [[nodiscard]] std::uint32_t GetHiddenCount() const;
    [[nodiscard]] std::uint32_t GetVertexSlotCount() const;
    // 範囲外の番号は Reserved を返します。
    [[nodiscard]] RegularVertexState GetVertexState(VertexIndex vertex) const;
    // 範囲外の番号は未定義動作です。
    [[nodiscard]] const Point& GetPoint(VertexIndex vertex) const;
    [[nodiscard]] T GetWeight(VertexIndex vertex) const;

    // ゴーストを除く三角形を、反時計回りの頂点番号で返します。並びは三角形スロットの順です。
    [[nodiscard]] std::vector<TriangleVertices> GetTriangles() const;
    // 凸包上の頂点を反時計回りに返します（辺上の頂点も含みます）。Point では 1 点、Collinear では両端の 2 点です。
    [[nodiscard]] std::vector<std::uint32_t> GetHullVertices() const;
    // Point / Collinear のときの頂点の列（座標の辞書式順）です。Triangulated では空です。
    [[nodiscard]] const std::vector<VertexIndex>& GetDegenerateVertices() const;
    // hidden の頂点番号を昇順で返します。
    [[nodiscard]] std::vector<std::uint32_t> GetHiddenVertices() const;
    [[nodiscard]] const TriangleConnectivity2D& GetConnectivity() const;

    [[nodiscard]] const RegularTriangulationStatistics& GetStatistics() const;
    void ResetStatistics();

    // 接続の整合性、実三角形の向き（Orient2D > 0）、凸包の凸性、全頂点の参照（hidden は参照なし）、全内部辺の局所 regular 条件
    // （隣の三角形の対頂点の power test <= 0）、凸包の辺上の頂点が直線より厳密に上でないこと（1D power test >= 0）を検査します。
    // 局所条件と凸包の条件が成り立てば、持ち上げ面は凸で下側凸包と一致します。違反は BrokenConnectivity です。
    // hidden の頂点が本当に持ち上げ面より上にあるかは検査しません（全三角形との総当たりが必要なため、テストで確認します）。
    [[nodiscard]] GeometryResult<void> Validate() const;

    void Clear();

    // 頂点番号を指定して点を登録します（まだ挿入しません）。BuildRegularTriangulation2D が、入力の添字と頂点番号を一致させたまま
    // 任意の順に挿入するために使います。
    [[nodiscard]] GeometryResult<VertexIndex> ReserveVertex(const Point& point, T weight);
    // Reserved の頂点を挿入します。Reserved でない・範囲外の頂点は InvalidHandle です。
    [[nodiscard]] GeometryResult<void> InsertReservedVertex(VertexIndex vertex);

private:
    [[nodiscard]] int Orient(VertexIndex a, VertexIndex b, const Point& c);
    [[nodiscard]] int Power(VertexIndex a, VertexIndex b, VertexIndex c, const Point& d, T weightD);
    [[nodiscard]] int Power1D(VertexIndex a, VertexIndex c, const Point& b, T weightB);
    [[nodiscard]] bool IsInConflict(TriangleIndex t, const Point& point, T weight);
    [[nodiscard]] TriangleIndex Locate(const Point& point);
    [[nodiscard]] TriangleIndex LocateByScan(const Point& point);
    [[nodiscard]] GeometryResult<void> InsertDegenerate(VertexIndex vertex);
    [[nodiscard]] GeometryResult<void> InsertIntoTriangulation(VertexIndex vertex);
    void HideDegenerateNeighbors(std::size_t position);
    void HideVertex(VertexIndex vertex);
    [[nodiscard]] std::uint32_t NextVisitStamp();
    [[nodiscard]] std::uint32_t NextVertexStamp();

    std::vector<Point> m_Points;
    std::vector<T> m_Weights;
    std::vector<RegularVertexState> m_States;
    std::uint32_t m_VertexCount = 0;
    std::uint32_t m_HiddenCount = 0;
    TriangleConnectivity2D m_Connectivity;
    DelaunayDimension m_Dimension = DelaunayDimension::Empty;
    // 三角形分割がない間（Point / Collinear）の頂点です。座標の辞書式順に並べます。
    std::vector<VertexIndex> m_DegenerateVertices;
    TriangleIndex m_LastTriangle;
    RegularBuildOptions m_Options;
    RegularTriangulationStatistics m_Statistics;
    std::vector<std::uint32_t> m_VisitStamps;
    std::uint32_t m_VisitStamp = 0;
    std::vector<std::uint32_t> m_VertexStamps;
    std::uint32_t m_VertexStamp = 0;
    std::uint32_t m_WalkCounter = 0;
    std::vector<TriangleIndex> m_Cavity;
    std::vector<TriangleIndex> m_Stack;
    std::vector<VertexIndex> m_CavityVertices;
};

// 重み付き点群から regular triangulation を作ります。頂点番号は入力の添字と同じです（重複点も別の頂点番号で、hidden になります）。
// points と weights の長さが異なる場合は InvalidArgument、非有限値は NonFiniteInput（m_Element は添字）、
// 点数が上限以上なら CapacityExceeded です。空の入力は空の三角形分割です。
template<std::floating_point T>
[[nodiscard]] GeometryResult<RegularTriangulation2D<T>> BuildRegularTriangulation2D(std::span<const Raven::math::Vector<T, 2>> points, std::span<const T> weights, const RegularBuildOptions& options = {});
}

#include "Raven/Geometry/Weighted/RegularTriangulation2D.inl"
