#pragma once
#include <cstddef>
#include <cstdint>

// Graph Theory ロードマップ GT01: Graph 層で共通に使う基本型です（GT00 Baseline §2）。
//
// 規約:
// - VertexIndex は view 内で [0, V) に詰められた密な作業領域添字です。探索の親・距離・訪問済みなどの配列はこの添字で引きます。
//   外部の識別子（Entity handle、glTF node 番号など）は VertexId として adapter が別に定義し、整数への暗黙変換や切り詰めはしません。
// - EdgeIndex は辺ごとの密な添字が必要なアルゴリズムだけが使います（初期の BFS / DFS には不要です）。
// - Arc は始点から見た隣接 1 件です。有向辺は 1 arc、無向辺は両端点から 1 arc ずつの 2 arc、自己ループも（無向では）2 arc です。
//   並行辺は保存し、まとめません。
namespace Raven::graph
{
using VertexIndex = std::size_t;
using EdgeIndex = std::size_t;

// 向きは view の固定属性です。無向の連結成分と有向の弱連結成分・強連結成分は別の概念として扱います。
enum class GraphDirection : std::uint8_t
{
    Directed,
    Undirected,
};
}
