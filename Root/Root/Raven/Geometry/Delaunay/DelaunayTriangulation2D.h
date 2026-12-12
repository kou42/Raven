#pragma once
#include "Raven/Geometry/Core/GeometryIndex.h"
#include "Raven/Geometry/Core/GeometryResult.h"
#include "Raven/Geometry/Delaunay/TriangleConnectivity2D.h"
#include "Raven/Math/MathVector.h"
#include <concepts>
#include <cstdint>
#include <span>
#include <unordered_set>
#include <vector>

// Computational Geometry ロードマップ CG08（Bowyer–Watson）、CG09（Lawson flip）、CG11（動的 Delaunay・挿入順序）の
// 2 次元 Delaunay 三角形分割です。
// A. Bowyer, "Computing Dirichlet tessellations", The Computer Journal 24(2), 1981。
// D. F. Watson, "Computing the n-dimensional Delaunay tessellation with application to Voronoi polytopes", The Computer Journal 24(2), 1981。
// C. L. Lawson, "Software for C1 surface interpolation", Mathematical Software III, 1977。
// N. Amenta, S. Choi, G. Rote, "Incremental constructions con BRIO", SoCG 2003（挿入順序 SpatialBrio）。
//
// 規約:
// - 述語は厳密な Orient2D / InCircle（Math/Precision/RobustPredicate.h）だけを使い、固定の許容値は使いません。
//   座標の構成（新しい点の計算）はしないため、出力の位相は入力座標だけで決まります。
// - 凸包の外側は TriangleConnectivity2D のゴースト三角形で表します。数値的な super triangle は使わないため、
//   入力範囲や super triangle の大きさに起因する誤りはありません。
// - 衝突（キャビティに含める）の判定は「外接円の内側に厳密に入る」（InCircle > 0）です。共円の点は衝突しないため、
//   共円配置では Delaunay 三角形分割の 1 つ（どれになるかは挿入順に依存）を返します。
//   ゴースト三角形 (a, b, ∞) は、点が直線 ab の外側（凸包の外）に厳密にあるか、直線上で開線分 ab の内側にあるとき衝突します。
// - 頂点番号（VertexIndex）は挿入した順に割り当て、削除しても再利用しません。属性配列の添字としてそのまま使えます。
// - 全点が一致・同一直線上の間は三角形を作らず（GetDimension が Point / Collinear）、同一直線上にない点が加わった時点で
//   三角形分割を作ります。削除で同一直線上に戻った場合も同様に三角形のない状態へ戻ります。
// - 変更関数（InsertPoint / RemoveVertex / MoveVertex / SetEdgeConstrained）は失敗時に何も変更しません。
// - 入力座標は有限値でなければなりません（非有限値は NonFiniteInput）。
namespace Raven::geometry
{
enum class DelaunayDimension : std::uint8_t
{
    // 頂点がありません。
    Empty,
    // 頂点が 1 つです。
    Point,
    // 全頂点が同一直線上にあります（三角形なし）。
    Collinear,
    // 三角形分割があります。
    Triangulated,
};

enum class DelaunayInsertionMethod : std::uint8_t
{
    // 衝突する三角形の集合（キャビティ）を取り除き、新しい点と境界を結びます（CG08）。
    BowyerWatson,
    // 点を含む三角形を分割してから、非 Delaunay 辺を局所反転で直します（CG09）。制約辺（no-flip）を反転しません。
    LawsonFlip,
};

enum class DelaunayInsertionOrder : std::uint8_t
{
    // 入力の順に挿入します。
    Input,
    // Fisher–Yates で一様ランダムに並べ替えます（Math/Random の Pcg32 と Shuffle。seed が同じなら結果も同じ）。
    Random,
    // ランダムな順を、大きさが倍々になるラウンドに分け、各ラウンド内を Morton 順（Z 曲線）に並べます（BRIO）。
    // 点位置探索の歩行距離を短くしつつ、ランダム化による期待計算量を保つためです。
    SpatialBrio,
};

struct DelaunayBuildOptions
{
    DelaunayInsertionMethod m_Method = DelaunayInsertionMethod::BowyerWatson;
    DelaunayInsertionOrder m_Order = DelaunayInsertionOrder::SpatialBrio;
    std::uint64_t m_Seed = 0;
};

// 計測用の統計です。述語の評価段（RobustPredicate.h の PredicateStage）ごとの回数から fallback 率を求められます。
struct DelaunayStatistics
{
    std::uint64_t m_Insertions = 0;
    std::uint64_t m_Removals = 0;
    // 移動は削除と挿入の組で行うため、m_Removals と m_Insertions にも 1 回ずつ数えます。
    std::uint64_t m_Moves = 0;
    std::uint64_t m_Orient2DTests = 0;
    // Orient2D で静的フィルタでは符号が確定せず、展開算術・大整数へ進んだ回数です。
    std::uint64_t m_Orient2DFallbacks = 0;
    std::uint64_t m_InCircleTests = 0;
    std::uint64_t m_InCircleFallbacks = 0;
    // 点位置探索で通過した三角形の数（開始三角形を含まない）です。
    std::uint64_t m_WalkSteps = 0;
    // 歩行が上限に達し、全三角形の走査に切り替えた回数です。Delaunay 三角形分割では歩行は必ず停止するため、
    // 制約辺がない場合は 0 のはずです。
    std::uint64_t m_LinearScanFallbacks = 0;
    // Bowyer–Watson のキャビティに含めた三角形数の合計と最大です。
    std::uint64_t m_CavityTriangles = 0;
    std::uint64_t m_MaxCavityTriangles = 0;
    std::uint64_t m_Flips = 0;
    // 頂点削除の穴の三角形分割（耳の切り取り）に失敗し、全体を再構築した回数です。通常は 0 です。
    std::uint64_t m_RebuildFallbacks = 0;
};

template<std::floating_point T>
class DelaunayTriangulation2D
{
public:
    using Point = Raven::math::Vector<T, 2>;

    explicit DelaunayTriangulation2D(DelaunayInsertionMethod method = DelaunayInsertionMethod::BowyerWatson);

    // 点を挿入し、新しい頂点番号を返します。既存の頂点と座標が完全に一致する場合は DuplicateElement
    // （m_Element は既存の頂点番号）、非有限値は NonFiniteInput、頂点数が上限に達した場合は CapacityExceeded です。
    // 制約辺が 1 本でもある場合は、指定の方式にかかわらず Lawson flip で挿入します（Bowyer–Watson は制約辺を保てないため）。
    [[nodiscard]] GeometryResult<VertexIndex> InsertPoint(const Point& point);

    // 頂点を削除します（CG11）。頂点の周りの三角形を取り除き、穴を耳の切り取りで三角形分割してから Lawson flip で
    // Delaunay 条件を回復します。凸包上の頂点では、穴の外側の新しい凸包の辺も作り直します。
    // 生存していない頂点は InvalidHandle、制約辺の端点は InvalidArgument です（制約辺の削除は別契約のため）。
    [[nodiscard]] GeometryResult<void> RemoveVertex(VertexIndex vertex);

    // 頂点を移動します（削除してから同じ頂点番号で挿入し直します）。移動先が他の頂点と一致する場合は DuplicateElement、
    // それ以外の失敗条件は RemoveVertex / InsertPoint と同じです。
    [[nodiscard]] GeometryResult<void> MoveVertex(VertexIndex vertex, const Point& point);

    // 既存の辺 (a, b) に反転禁止の印を付けます（isConstrained = false で外します）。Lawson flip による挿入・削除後の
    // 回復はこの辺を反転しません。辺が存在しない場合は InvalidArgument、頂点が生存していない場合は InvalidHandle です。
    // 印の付いた辺の両側は Delaunay 条件を満たさないことがあります（Validate はその辺を検査しません）。
    // 印の付いた辺の内部に点を挿入すると、2 本の部分辺に印を引き継ぎます。
    [[nodiscard]] GeometryResult<void> SetEdgeConstrained(VertexIndex a, VertexIndex b, bool isConstrained);
    [[nodiscard]] bool IsEdgeConstrained(VertexIndex a, VertexIndex b) const;

    // 点を含む三角形（閉三角形）を返します。点が凸包の外なら、点が厳密に外側にある凸包の辺のゴースト三角形です。
    // 三角形分割がない（GetDimension が Triangulated でない）場合は EmptyInput、非有限値は NonFiniteInput です。
    [[nodiscard]] GeometryResult<TriangleIndex> LocatePoint(const Point& point);

    [[nodiscard]] DelaunayDimension GetDimension() const;
    // 生存している頂点の数と、割り当て済みの頂点番号の数（削除済みを含む）です。
    [[nodiscard]] std::uint32_t GetVertexCount() const;
    [[nodiscard]] std::uint32_t GetVertexSlotCount() const;
    [[nodiscard]] bool IsVertexAlive(VertexIndex vertex) const;
    // 頂点の座標です（削除済みの頂点では削除時の座標）。範囲外の番号は未定義動作です。
    [[nodiscard]] const Point& GetPoint(VertexIndex vertex) const;

    // ゴーストを除く三角形を、反時計回りの頂点番号で返します。並びは三角形スロットの順です。
    [[nodiscard]] std::vector<TriangleVertices> GetTriangles() const;
    // 凸包上の頂点を反時計回りに返します（辺上の頂点も含みます）。Point では 1 点、Collinear では両端の 2 点です。
    [[nodiscard]] std::vector<std::uint32_t> GetHullVertices() const;
    [[nodiscard]] const TriangleConnectivity2D& GetConnectivity() const;

    [[nodiscard]] const DelaunayStatistics& GetStatistics() const;
    void ResetStatistics();

    // 接続の整合性、実三角形の向き（Orient2D > 0）、凸包の凸性（隣接する凸包の辺が右折しない）、全頂点の参照、
    // 制約辺を除く全内部辺の局所 Delaunay 条件（InCircle <= 0）を検査します。違反は BrokenConnectivity
    // （m_Element は三角形番号、頂点の違反は頂点番号）です。
    [[nodiscard]] GeometryResult<void> Validate() const;

    void Clear();

    // 頂点番号を指定して点を登録します（三角形分割にはまだ入れません）。BuildDelaunayTriangulation2D が、
    // 入力の添字と頂点番号を一致させたまま任意の順に挿入するために使います。
    [[nodiscard]] GeometryResult<VertexIndex> ReserveVertex(const Point& point);
    // ReserveVertex で登録した（または削除済みの）頂点を三角形分割に入れます。
    [[nodiscard]] GeometryResult<void> InsertReservedVertex(VertexIndex vertex);

private:
    [[nodiscard]] int Orient(VertexIndex a, VertexIndex b, VertexIndex c);
    [[nodiscard]] int Orient(VertexIndex a, VertexIndex b, const Point& c);
    [[nodiscard]] int InCircle(VertexIndex a, VertexIndex b, VertexIndex c, const Point& d);
    [[nodiscard]] bool IsInConflict(TriangleIndex t, const Point& point);
    [[nodiscard]] TriangleIndex Locate(const Point& point);
    [[nodiscard]] TriangleIndex LocateByScan(const Point& point);
    [[nodiscard]] VertexIndex FindCoincidentVertex(TriangleIndex t, const Point& point) const;
    [[nodiscard]] GeometryResult<void> InsertIntoTriangulation(VertexIndex vertex);
    [[nodiscard]] GeometryResult<void> InsertBowyerWatson(VertexIndex vertex, TriangleIndex start);
    [[nodiscard]] GeometryResult<void> InsertLawson(VertexIndex vertex, TriangleIndex start);
    void Legalize(std::vector<TriangleIndex>& stack, VertexIndex vertex);
    void LegalizeTriangles(std::vector<TriangleIndex>& stack);
    [[nodiscard]] bool TriangulatePolygonByEars(std::vector<VertexIndex> polygon, std::vector<TriangleVertices>& triangles);
    [[nodiscard]] bool HasEdge(VertexIndex a, VertexIndex b) const;
    [[nodiscard]] GeometryResult<void> InsertDegenerate(VertexIndex vertex);
    [[nodiscard]] GeometryResult<void> RemoveFromTriangulation(VertexIndex vertex);
    void RebuildFromLiveVertices();
    void EnterDegenerateState();
    [[nodiscard]] bool HasConstrainedEdgeAt(VertexIndex vertex) const;
    [[nodiscard]] static std::uint64_t MakeEdgeKey(VertexIndex a, VertexIndex b);
    [[nodiscard]] std::uint32_t NextVisitStamp();

    std::vector<Point> m_Points;
    std::vector<std::uint8_t> m_IsVertexAlive;
    std::uint32_t m_LiveVertexCount = 0;
    TriangleConnectivity2D m_Connectivity;
    DelaunayDimension m_Dimension = DelaunayDimension::Empty;
    // 三角形分割がない間（Point / Collinear）の生存頂点です。座標の辞書式順（x, 次に y）に並べます。
    std::vector<VertexIndex> m_DegenerateVertices;
    // 直前に作った三角形です。点位置探索の開始点にします（空間的に近い順の挿入で歩行を短くします）。
    TriangleIndex m_LastTriangle;
    // 反転禁止の辺です（頂点番号の小さい方を上位 32 ビットにしたキー）。
    std::unordered_set<std::uint64_t> m_ConstrainedEdges;
    DelaunayInsertionMethod m_Method = DelaunayInsertionMethod::BowyerWatson;
    DelaunayStatistics m_Statistics;
    // 探索の訪問印（世代番号で初期化を省きます）と、挿入ごとの作業領域です（毎回の確保を避けるため保持します）。
    std::vector<std::uint32_t> m_VisitStamps;
    std::uint32_t m_VisitStamp = 0;
    std::uint32_t m_WalkCounter = 0;
    std::vector<TriangleIndex> m_Cavity;
    std::vector<TriangleIndex> m_Stack;
};

template<std::floating_point T>
struct DelaunayBuildResult
{
    DelaunayTriangulation2D<T> m_Triangulation;
    // 入力の各点の頂点番号です（重複点は最初に現れた点の頂点番号）。頂点番号は重複を除いた点の初出順です。
    std::vector<VertexIndex> m_InputToVertex;
    // 各頂点の、最初に現れた入力上の位置です。
    std::vector<std::uint32_t> m_VertexToInput;
    std::uint32_t m_DuplicateCount = 0;
    Completeness m_Completeness = Completeness::Complete;
};

// 点群から Delaunay 三角形分割を作ります。完全に一致する重複点は統合し（Completeness::Partial）、非有限値は NonFiniteInput
// （m_Element は点の添字）、点数が上限以上なら CapacityExceeded です。空の入力は空の三角形分割です。
template<std::floating_point T>
[[nodiscard]] GeometryResult<DelaunayBuildResult<T>> BuildDelaunayTriangulation2D(std::span<const Raven::math::Vector<T, 2>> points, const DelaunayBuildOptions& options = {});

// 挿入順序（点の添字の並べ替え）を計算します。BuildDelaunayTriangulation2D が使う順序と同じです。
template<std::floating_point T>
[[nodiscard]] std::vector<std::uint32_t> ComputeDelaunayInsertionOrder(std::span<const Raven::math::Vector<T, 2>> points, DelaunayInsertionOrder order, std::uint64_t seed);
}

#include "Raven/Geometry/Delaunay/DelaunayTriangulation2D.inl"
