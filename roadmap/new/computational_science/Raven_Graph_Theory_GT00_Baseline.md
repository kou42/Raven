# GT00 — Graph Foundation Design Baseline

2026-12-15 / 設計承認済み（GT00のみ）。製品実装・コンパイル未実施。
基準 SHA: `8bdcd052a07c029cb5e044bc30feecb397391b63`。
関連: [Graph Theory Roadmap](Raven_Graph_Theory_Roadmap.md)、[Master](Raven_Computational_Science_Roadmap.md)。

## 1. 決定事項

C++23、Raven::graph、Raven/Graph、Raven.Foundation。静的多態性（concepts）、非所有・読み取り専用 view、非再帰探索、RAII。Graph は標準ライブラリ/Core のみを利用し、domain adapter は利用側に置く。既存所有型を置換しない。Spectral は将来の別層。テンプレートは .h/.inl、通常型は .h/.cpp。

## 2. API 契約

以下は設計上の宣言であり、コンパイル済みコードではない。

```cpp
using VertexIndex = std::size_t;
using EdgeIndex = std::size_t;
enum class GraphDirection { Directed, Undirected };
enum class GraphStatus {
    Success, InvalidVertex, InvalidDirection, InvalidConnectivity,
    DuplicateVertexId, CapacityExceeded, CycleDetected
};

template<typename TGraph>
concept DenseVertexView = requires(const TGraph& graph) {
    { graph.GetVertexCount() } -> std::same_as<std::size_t>;
};

template<typename TGraph>
concept VertexIdentityView = DenseVertexView<TGraph> &&
    requires(const TGraph& graph, VertexIndex index,
             typename TGraph::VertexId id) {
        requires std::equality_comparable<typename TGraph::VertexId>;
        { graph.GetVertexId(index) } -> std::same_as<typename TGraph::VertexId>;
        { graph.TryGetVertexIndex(id) } -> std::same_as<std::optional<VertexIndex>>;
    };

template<typename TGraph>
concept AdjacencyView = DenseVertexView<TGraph> &&
    requires(const TGraph& graph, VertexIndex index) {
        { graph.GetDirection() } -> std::same_as<GraphDirection>;
        { graph.GetOutNeighbors(index) } -> std::ranges::input_range;
        requires std::same_as<std::ranges::range_value_t<
            decltype(graph.GetOutNeighbors(index))>, VertexIndex>;
    };
```

VertexIdentityView は任意であり探索の必須条件ではない。VertexId は adapter 固有型、Index は [0,V) の密な添字。ID round-trip と孤立頂点を保証する。EdgeId は論理辺、EdgeIndex は必要時のみ密な添字。無向辺は2 arc、自己ループも2 arc、並行辺は保存。有向辺は1 arc。IncidenceView/EdgeListView/WeightedView は将来拡張。ID は同一 view・構造世代内のみ有効。

View は同期呼出中の借用。元データの破棄、変更、並行書込、rvalue からの借用は禁止。range は消費中有効とし、複数同時保持を要求しない。世代検出は保証しない。結果の index は構造変更後の意味を保証しない。

## 3. Snapshot と失敗契約

AdjacencySnapshot は検証済みの最小所有型（参照・テスト用）。有向/無向、空、孤立、並行辺、自己ループを扱う。疎 ID はテスト adapter で確認。mutable graph、製品 CSR、重みは対象外。外部入力の範囲、無向隣接の多重度対称性（自己ループ偶数）、容量 overflow、ID mapping を構築境界で検証。信頼済み view は全体再検証を省くが、消費した範囲外端点は添字アクセス前に拒否する。無効な start は InvalidVertex、方向不一致は InvalidDirection。空の成分/トポロジカル順序は成功。失敗結果は成功データとして使用不可。標準コンテナの割当例外は伝播する。

## 4. アルゴリズム

| API | 契約 |
|---|---|
| BreadthFirstSearch | FIFO、隣接順、到達順・親・最短辺数。始点の親と未到達を明示的に区別 |
| DepthFirstSearch | 非再帰、決定的な到達順・親。重複 stack 登録を避ける。再帰 DFS と同一の木・終了時刻は要求しない |
| ConnectedComponents | 無向のみ。最小未訪問 index から成分番号を付与 |
| TopologicalSort | 有向のみ。Kahn 法、初期 zero-indegree は index 昇順、以後 FIFO/隣接順。並行辺を個別計数。循環は CycleDetected、部分順序は成功扱いしない |

初期 cycle detection は Kahn の未処理頂点判定で足りる。残余集合は閉路 witness ではない。全 API は同一入力順で決定的。時間 O(V+A)、追加空間 O(V)（A は arc 数、view の列挙費用が線形の場合）。DFS の stack は O(V) を目標とし、GT02 で検証する。workspace は再利用可能な設計を採用し、同時共有は禁止。具体的な結果型の格納表現と workspace API は該当実装段階で確定する。

## 5. 最初の Application

GT04 は glTF NodeHierarchyGraphView。GetNodes/Children/ParentIndex を借用し、全 nodes を頂点とする親→子の有向 graph。VertexId = VertexIndex = size_t、GetOutNeighbors は span<const VertexIndex>、rvalue constructor は delete。既存 NodeHierarchy.cpp は範囲外 child、自己ループ、重複 child、複数 parent、cycle を拒否し、BuildGlobalTransforms は親を再帰評価して parentGlobal * local を計算する。Graph の順序で独立評価した全行列と既存結果を比較する。既存 ValidateAcyclic/BuildGlobalTransforms は変更しない。複数 root、孤立、後方 index の親、空、scene 外 node を含む。HalfEdge、QuadEdge、Scene、Physics、Jobs 等は初期適用対象外。

## 6. ファイル計画（後続段階のみ）

- GT01: Graph/Core/GraphTypes.h, GraphConcept.h, GraphResult.h, AdjacencySnapshot.h/.cpp
- GT02: Graph/Traversal/BreadthFirstSearch.h/.inl, DepthFirstSearch.h/.inl, Graph/Connectivity/ConnectedComponents.h/.inl
- GT03: Graph/Dependency/TopologicalSort.h/.inl
- GT04: Gltf/NodeHierarchyGraphView.h/.cpp
- Root/Tests/GraphFoundationTests.cpp, GraphTraversalTests.cpp, GraphConnectivityTests.cpp, GraphDependencyTests.cpp, GraphGltfIntegrationTests.cpp
- scripts/test-windows-graph.ps1

Graph は Root/Root/Raven.Foundation.Items.props と対応 filters、glTF adapter は既存 glTF 所有プロジェクトの items/filters に登録。structure.txt を同期。GT00 では上記コード・登録ファイルを変更しない。

## 7. 検証計画と既存入口

固定 SHA で AGENTS.md、NodeHierarchy.cpp、GltfNodeHierarchySelfTests.cpp、main.cpp、scripts/test-windows-math.ps1、Raven.Foundation.Items.props を確認。既存 glTF テストは RunGltfNodeHierarchySelfTests（TRS/matrix、座標変換、cycle、matrix/TRS 排他）。main.cpp に専用 CLI 入口は確認できず、assert 内に処理があるため NDEBUG では有効な回帰とみなさない。CSV06 の Debug 独立実行は過去記録であり今回の実行ではない。

GT01: concept 適合/不適合 static_assert、mapping、空、孤立、範囲外、並行辺、自己ループ、疎 ID、借用寿命。
GT02: 独立参照距離/到達集合/成分 partition、深い鎖、星、固定 seed、stack 上限。
GT03: 全辺の順序制約、複数 root、並行辺、自己ループ、cycle、空。
GT04: 独立 global transform 比較、既存 glTF 回帰（assert 有効構成）、元データ非変更。
GT05: MSVC x64 Debug/Release、関連回帰、include 解析、V/A・構築/探索時間・割当・workspace を分離計測。新規テストは NDEBUG でも有効な明示判定を用いる。

## 8. GT00 完了記録

ユーザー承認済みの設計範囲を文書化。GT01 以降は未着手で別途開始承認を要する。今回は文書のみのためビルド・テスト実行は対象外。API のコンパイル適合性、性能、全 include 依存は未検証。設計時の静的確認を製品検証と混同しない。
