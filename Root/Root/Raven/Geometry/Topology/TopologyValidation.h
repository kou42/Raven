#pragma once
#include "Raven/Geometry/Core/GeometryIndex.h"
#include "Raven/Geometry/Core/GeometryResult.h"
#include "Raven/Geometry/Core/PolygonList.h"
#include <array>
#include <cstdint>
#include <vector>

// Computational Geometry ロードマップ CG03: 面の列（PolygonList）の位相を分類します。
// Half-Edge と違い非多様体の入力も受け付け、どこが非多様体か・向きが不一致かを報告します。
// メッシュを Half-Edge・四面体化・物理へ渡す前の入力検査に使います。
//
// 定義:
// - 辺は頂点の無順序対です。辺を使う面の数が 1 なら境界辺、2 なら内部辺、3 以上なら非多様体辺です。
// - 頂点は、周りの面（その頂点を含む面）が「頂点を含む辺の共有」で 1 つにつながらないとき（蝶ネクタイ型など）、
//   または非多様体辺の端点であるとき、非多様体頂点です。
// - 連結成分は「頂点を共有する面」をつないだ成分です（頂点だけで接する面も同じ成分）。どの面にも使われない頂点は数えません。
// - Euler 標数 χ = V - E + F（V は面に使われる頂点の数）。成分ごとにも計算します。
//   閉じた向き付け可能な多様体の成分では種数 g = (2 - χ) / 2 です（球 χ = 2、トーラス χ = 0）。
// - 向きが一貫している: すべての内部辺を 2 面が逆向きに使っている。
//   向き付け可能: 面の向きを適宜反転すれば一貫させられる（辺多様体の成分についてのみ判定。メビウスの帯は不可）。
// - 境界ループ数は境界辺がつくるグラフの連結成分の数です（非多様体頂点で接する 2 つのループは 1 つと数えます）。
namespace Raven::geometry
{
enum class SurfaceClass : std::uint8_t
{
    // 面がありません。
    Empty,
    // 全成分が境界なしの多様体で、向きが一貫しています。
    ClosedManifold,
    // 多様体で向きは一貫していますが、境界があります（円板、穴あき面など）。
    ManifoldWithBoundary,
    // 多様体ですが、向きが一貫していません（向き付け可能かは m_IsOrientable を参照）。
    InconsistentlyOriented,
    // 非多様体辺または非多様体頂点があります。
    NonManifold,
};

struct TopologyComponent
{
    std::uint32_t m_VertexCount = 0;
    std::uint32_t m_EdgeCount = 0;
    std::uint32_t m_FaceCount = 0;
    std::int64_t m_EulerCharacteristic = 0;
    std::uint32_t m_BoundaryEdgeCount = 0;
    std::uint32_t m_BoundaryLoopCount = 0;
    bool m_IsManifold = true;
    bool m_IsConsistentlyOriented = true;
    // 辺多様体でない成分では false です（判定しません）。
    bool m_IsOrientable = true;
};

// 頂点の無順序対で表した辺です（m_Low < m_High）。
struct VertexPair
{
    std::uint32_t m_Low = 0;
    std::uint32_t m_High = 0;

    friend auto operator<=>(const VertexPair&, const VertexPair&) = default;
};

struct TopologyReport
{
    SurfaceClass m_Class = SurfaceClass::Empty;
    std::uint32_t m_VertexCount = 0;
    std::uint32_t m_IsolatedVertexCount = 0;
    std::uint32_t m_EdgeCount = 0;
    std::uint32_t m_FaceCount = 0;
    std::int64_t m_EulerCharacteristic = 0;
    std::uint32_t m_BoundaryEdgeCount = 0;
    std::uint32_t m_BoundaryLoopCount = 0;
    bool m_IsClosed = true;
    bool m_IsManifold = true;
    bool m_IsConsistentlyOriented = true;
    bool m_IsOrientable = true;

    // 成分は「番号が最小の面」の順に並びます。m_FaceComponent[f] は面 f の成分番号です。
    std::vector<TopologyComponent> m_Components;
    std::vector<std::uint32_t> m_FaceComponent;

    // 問題の箇所です（いずれも昇順）。
    std::vector<VertexPair> m_NonManifoldEdges;
    std::vector<VertexIndex> m_NonManifoldVertices;
    // 2 面が同じ向きに使っている内部辺です。
    std::vector<VertexPair> m_InconsistentEdges;
};

// 面の列を分類します。入力の構造的な誤り（範囲外の添字、頂点数 3 未満の面、面内の頂点の重複、開始位置の不整合）は
// ValidatePolygonList と同じエラーで失敗します（破損した接続の検出）。位相上の問題（非多様体など）は失敗ではなく報告に記録します。
// 計算量は O(I log I)（I は添字の総数）です。
[[nodiscard]] GeometryResult<TopologyReport> AnalyzeTopology(std::uint32_t vertexCount, const PolygonList& polygons);
}
