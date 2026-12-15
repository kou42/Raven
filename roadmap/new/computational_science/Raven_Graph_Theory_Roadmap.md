# Raven Graph Theory Roadmap — Phase 1

2026-12-15 / GT00 設計承認済み。2026-12-14 / GT01 実装（g++/clang で検証、MSVC 未実行）
根拠: [Master](Raven_Computational_Science_Roadmap.md)、[CS0 Baseline](Raven_Computational_Science_CS0_Baseline.md)、[Include Analysis](Raven_Computational_Science_CS0_Include_Analysis.md)。

## 1. Existing Assets

master の以下の公開ヘッダーを確認した。全実装の再監査ではない。

| 既存型 | 接続方針 |
|---|---|
| Scene/SceneGraph.h | RelationshipComponent が正規データ。EntityHandle は Scene 内限定、GetChildren は snapshot、兄弟順非保証。初期 adapter は保留。必要時に一括 snapshot と生存 handle 対応表を作る。頂点ごとの GetChildren 呼出による全体再走査を避ける |
| Gltf/NodeHierarchy.h | GetNodes、Node::Children、ParentIndex。dense index、検証済み forest。最初の Application 候補。親→子の有向辺、全 nodes を対象とし Scene root からの部分集合とは区別 |
| Geometry/Topology/HalfEdgeMesh.h | 構築後不変、孤立頂点あり、境界にも twin。頂点→頂点の無向 graph。GetVertexHalfEdge と RotateAroundOrigin で出辺を巡回。無向 EdgeId は min(h,twin(h))、dense edge index とは別。面双対は別 view |
| Geometry/Topology/QuadEdgeMesh.h | 主辺 r=0,2、双対 r=1,3。削除・再利用、世代付き QuadEdgeHandle。初期対象外。必要時に全頂点集合を外部から供給し snapshot 化、未設定端点を拒否。record 番号を永続 ID としない |
| Math/DifferentialGeometry/TriangleMesh.h | 隣接と辺長は private。既存 EdgeDistances を維持。汎用 Dijkstra 導入のためだけに内部配列を公開しない |
| Core/Jobs/JobSystem.h | FIFO worker pool と future。Graph は同期解析のみ。Task Graph の実行・取消・所有は JobSystem Roadmap の責務 |
| Physics / Animation / RHI | CS0 の調査結果を参照。island、状態遷移、render pass の adapter は具体的需要が確定してから本文を再確認。状態機械の循環は正常であり DAG と同一視しない |

## 2. Foundation — 識別規約

Graph core は Raven::graph、配置候補 Raven/Graph/Core、Traversal、Connectivity、Dependency。Foundation.Items.props への登録を検討。Core/標準ライブラリのみ依存し、Scene、Geometry、Physics、Jobs、RHI を include しない。adapter は利用側に配置。所有型の統一はしない。

- VertexId は view 内の論理識別子、VertexIndex は [0,V) の密な作業領域添字。ID の型は adapter が定義し、整数への暗黙変換や handle の切り詰めをしない。
- EdgeId は論理辺の識別子。端点対ではない（並行辺を区別）。EdgeIndex は必要なアルゴリズムだけに提供する。初期 BFS/DFS には不要。
- Arc は始点から見た隣接 incidence。無向辺は同じ EdgeId を持つ2 incidence、自己ループも2 incidence とし次数2。論理辺列挙では1回。有向辺は出辺1回。並行辺は保存する。
- ID の有効範囲は同一 view の同一構造世代。異なる view の ID 比較に意味を持たせない。永続 ID、世代管理は元データの責務。
- dense mapping は全頂点を重複なく列挙し、孤立頂点を含む。GetVertexIndex(GetVertexId(i)) == i。疎 handle の場合は adapter が変換表を持つ。無効 ID は optional 等で拒否し、max 値を全型に強制しない。
- directed/undirected は view の固定属性。無向連結成分と有向弱連結成分・SCC を区別する。初期 ConnectedComponents は無向のみ。TopologicalSort は有向のみ。

## 3. Graph View 契約案

以下は C++23 の概念的 API。実装済みコードではない。命名と型は GT00 で確定する。

```cpp
// DenseVertexView: read-only, stable during synchronous call
// VertexId is adapter-defined, equality comparable.
// VertexIndex = std::size_t (view-local).
GetVertexCount() const -> std::size_t;
GetVertexId(std::size_t index) const -> VertexId;
TryGetVertexIndex(VertexId id) const -> std::optional<std::size_t>;

// AdjacencyView additionally supplies:
// GetOutNeighbors(index): input_range of dense target indices.
// GetDirection(): Directed or Undirected.
// Optional IncidenceView: GetOutArcs(index), each with target and EdgeId.
// Optional EdgeListView: logical edges once.
// Optional WeightedView: explicit weight accessor; no implicit unit conversion.
```

初期アルゴリズムは dense index と隣接列だけを必要とする。ID mapping は外部との対応用であり、内部反復で毎回 hash lookup しない。Concept は構文だけを検査し、意味的整合性は adapter の検証とテストで保証する。range の寿命は列挙中有効、同時に複数 range を保持できるかを明記。初期実装は各頂点の隣接を一度に消費する反復型探索とし、再帰深さに依存しない。隣接順を保存する DFS が必要なら明示 stack/frame または逆順 push の契約を選ぶ。

### 所有・寿命・変更

View は元データを所有しない。同期処理終了まで元データと借用範囲が有効で、構造変更・破棄・並行書込は禁止。世代検出がない型では呼出側の前提条件であり、検出できると主張しない。Snapshot は別の所有型で、view は snapshot を借用する。結果は dense index または ID の値を所有するが、元構造変更後の意味は保証しない。rvalue 元データからの借用を拒否する。Scene の main-thread 制約を維持する。

### 入力・結果・決定性

構築/検証境界で範囲外端点、重複頂点 ID、無向 incidence の非対称、overflow を検査する。信頼済み view の高速経路は前提を明記し、外部入力は検証済み snapshot に変換する。空 graph は正常、孤立頂点は独立成分、無効 start は失敗。BFS/DFS は到達頂点のみ、全体探索は別 API。TopologicalSort は Kahn 法候補、並行辺の入次数を個別に加減し自己ループは cycle。循環時の部分順序は成功結果としない。残余頂点集合は cycle witness ではない。witness が必要なら別途実際の閉路を復元する。

決定性は同一頂点順・隣接順・設定に対して保証。入力順を変えても同じ順序が必要なら adapter の正規化または tie-break を明示し、その費用を計測する。成分番号は最小 dense index の探索順を候補とする。workspace は呼出側再利用を検討、同時共有禁止。失敗時の結果有効性を明記し、共通 Result 型を他分野に強制しない。

## 4. Application

第一候補は glTF NodeHierarchy の読み取り adapter と親先行順の独立照合。既存 ValidateAcyclic や BuildGlobalTransforms は変更しない。既存 forest の制約を Graph の一般 DAG 制約と混同しない。全 nodes、複数 root、孤立 node、親が後方 index の場合を比較する。次点は HalfEdgeMesh の頂点連結成分を既存 AnalyzeTopology と比較（面連結成分と頂点連結成分の違いを考慮）。最初の製品利用先は GT00 で承認する。

## 5. 実装順序

| ID | 成果物 | 完了条件 |
|---|---|---|
| GT00 | API/依存/利用先の確定、固定 SHA と既存テスト入口 | ID、方向、寿命、失敗、計算量、対象 adapter 承認 |
| GT01 | DenseVertexView/AdjacencyView と検証用小規模 adjacency snapshot | mapping round-trip、空、孤立、疎 ID、範囲外、並行辺、自己ループ |
| GT02 | BFS/DFS、無向 ConnectedComponents | 到達集合、親/距離、成分、深い鎖、O(V+E)（到達探索は初期化費用を含む） |
| GT03 | TopologicalSort/Cycle detection | 全辺の順序制約、DAG、cycle、自己ループ、並行辺、複数 root |
| GT04 | 承認済み domain adapter | 既存結果との独立照合、元データ非変更、依存逆転なし |
| GT05 | 回帰・計測・文書 | Debug/Release 再ビルド、関連回帰、include 解析、時間/割当/メモリ、未検証範囲記録 |

GT00 は設計完了（PR #527 でマージ済み）。GT01 は実装済み（PR #528、記録は §9。MSVC x64 は未実行）。GT02 は実装済み（記録は §10。MSVC x64 は未実行）。GT03 は実装済み（記録は §11。MSVC x64 は未実行）。GT04 は実装済み（記録は §12）。GT05 は実装済み（記録は §13。GT01〜GT04 のテストを含め MSVC x64 Debug/Release で実行済み）。初期所有 graph はテスト/参照用の最小 snapshot とし、汎用 mutable graph や CSR の製品化は需要が出てから判断する。

## 6. Advanced Candidates

Union Find（Geometry 内部実装との照合）、SCC/弱連結、Dijkstra/A*/MST、coloring、partitioning、flow/matching、spectral graph。重みの符号・有限性・加算 overflow、辺 ID と incidence の区別を必要な段階で追加。Graph spectral は Math/Numerical に依存可能な別層とする。DEC の向き付き incidence/boundary は Geometry/DEC の責務で、Graph の隣接だけから面や体積を復元しない。

## 7. Verification / Completion Criteria

独立参照（小規模全探索）、BFS 距離、DFS 到達集合、連結成分 partition、DAG の全辺制約、実閉路 witness を採用した場合の閉路検証。入力順 permutation では集合・成分同値性を比較し順序の完全一致は要求しない。深い鎖、星、密 graph、非連結、孤立、並行辺、自己ループ、疎 ID、無効入力を含む。固定 seed のランダム graph も利用する。計測は V/E、変換構築時間、探索時間、workspace、割当を分離する。既存 Scene/Geometry/glTF 回帰を対象に応じて実行する。

GT00〜05 の承認済み範囲と一つの Application が検証されれば Phase 1 完了。Advanced Candidates 全実装は不要。Master の Numerical Quality Policy と Verification Framework に従う。GT00 の確定設計は [GT00 Baseline](Raven_Graph_Theory_GT00_Baseline.md) を正とする。実装・ビルド・テストは未実施。

## 8. GT00 Decision Record

2026-12-15 ユーザー承認。詳細契約は [GT00 Baseline](Raven_Graph_Theory_GT00_Baseline.md) を参照。上記の提案と相違する場合は Baseline を優先する。DenseVertexView は頂点数のみ、VertexIdentityView は任意の独立機能、AdjacencyView は input_range。最初の適用先は glTF NodeHierarchy。GT01 は別途開始承認を要する。

## 9. GT01 Implementation Record

2026-12-14 ユーザー承認により着手。基準 SHA `428e75a72e8eac433ae2dd1da8e01a8b1efa3cc3`（GT00 マージ後の master）。

- 追加: `Raven/Graph/Core/GraphTypes.h`、`GraphConcept.h`、`GraphResult.h/.inl/.cpp`、`AdjacencySnapshot.h/.cpp`、`Root/Tests/GraphFoundationTests.cpp`、`scripts/test-windows-graph.ps1`。Baseline §6 の計画に対し、テンプレート規約（.h/.inl）と通常関数（.cpp）のため `GraphResult.inl/.cpp` を追加した。
- 登録: `Raven.Foundation.Items.props`、`Raven.Foundation.vcxproj.filters`、`structure.txt`。Graph の include は標準ライブラリと Graph 自身のみ（Core を含む他モジュールへの依存なし）。
- 結果型: `GraphResult<T>` は値か `GraphError`（`GraphStatus` と要素位置）の一方を持つ。Geometry の `GeometryResult` と同じ方針の独自型で、他分野の Result 型は置き換えない。
- `AdjacencySnapshot`: `CreateFromAdjacency`（offset + 終点配列）と `CreateFromEdges`（辺リスト、隣接順 = 入力順）。offset の形、範囲外端点、無向多重度の対称性、自己ループ arc の偶数性、頂点数・arc 数の上限超過を構築時に検証する。rvalue に対する `GetOutNeighbors` は delete。
- 疎 ID はテスト内 adapter（`SparseIdGraphView`）で確認し、ID 重複を `DuplicateVertexId` で拒否する。製品の疎 ID adapter は追加していない。

検証（Linux コンテナ、g++ 13.3.0 / clang 18.1.3、`-std=c++23 -Wall -Wextra -Wpedantic -Werror`）:

```
g++ -std=c++23 -Wall -Wextra -Wpedantic -Werror -IRoot/Root Root/Tests/GraphFoundationTests.cpp Root/Root/Raven/Graph/Core/GraphResult.cpp Root/Root/Raven/Graph/Core/AdjacencySnapshot.cpp
```

| 構成 | 結果 |
|---|---|
| g++ / clang++（最適化なし） | 全項目通過 |
| g++ / clang++ `-O2 -DNDEBUG` | 全項目通過 |
| g++ `-fsanitize=address,undefined` | 全項目通過、診断なし |
| 各公開ヘッダーの単独コンパイル（g++ `-fsyntax-only`） | 成功 |
| 対称性検証を無効化した変異ビルド | 47 項目が失敗（テストが検証欠落を検出することを確認） |

未検証: MSVC x64 Debug/Release（`scripts/test-windows-graph.ps1` は作成のみで未実行）、Foundation プロジェクト全体の MSBuild、無向 arc 数（辺数 × 2）の上限超過（入力 span を未定義動作なしに作れないため未実行。頂点数 + 1 の上限超過は実行済み）。性能計測は GT05 の範囲。GT02 以降は別途開始承認を要する。

## 10. GT02 Implementation Record

2026-12-15 ユーザー承認により着手。基準 SHA `2607edfb46e4b121c59885834c41aed2a4a478c5`（GT01 マージ後の master）。

- 追加: `Raven/Graph/Traversal/BreadthFirstSearch.h/.inl`、`DepthFirstSearch.h/.inl`、`Raven/Graph/Connectivity/ConnectedComponents.h/.inl`、`Root/Tests/GraphTraversalTests.cpp`、`GraphConnectivityTests.cpp`。Baseline §6 のファイル計画どおりで、追加ファイルはない。
- 登録: `Raven.Foundation.Items.props`、`Raven.Foundation.vcxproj.filters`（Filter `Raven\Graph\Traversal`、`Raven\Graph\Connectivity` を追加）、`structure.txt`、`scripts/test-windows-graph.ps1`。
- 結果型（Baseline §4 で「該当実装段階で確定」としていた部分）: BFS は到達順・親・距離、DFS は到達順・親・到達順位、ConnectedComponents は頂点ごとの成分番号・成分数・成分別頂点列（offset 付き）。始点は「距離（到達順位）0・親なし」、未到達は「距離（到達順位）・親とも無効値」とし、`IsReached()` で区別する。
- 失敗: 無効な start は `InvalidVertex`（要素 = start）、ConnectedComponents に有向 view は `InvalidDirection`。信頼済み view が範囲外の隣接を返した場合は、添字アクセス前に `InvalidVertex`（要素 = その隣接を返した頂点）。結果を再利用する overload は失敗時に結果を空にする。
- DFS: 明示 stack。各頂点の stack 登録は 1 回だけで、未登録の隣接を集めて逆順に積む（隣接順に到達）。stack は V 以下、隣接 range は同時に 1 つだけ保持する。親は最初に登録した頂点で、木は再帰 DFS と一致しない（Baseline §4 で許容）。終了時刻は提供しない。
- workspace: BFS と ConnectedComponents は結果の頂点列を FIFO キューとして使うため追加の作業領域を持たない。DFS は `DepthFirstSearchWorkspace`（stack、一時列、登録フラグ、stack 最大長）を呼出側で再利用できる。同時共有は禁止。

検証（Linux コンテナ、g++ 13.3.0 / clang 18.1.3、`-std=c++23 -Wall -Wextra -Wpedantic -Werror`）:

```
g++ -std=c++23 -Wall -Wextra -Wpedantic -Werror -IRoot/Root Root/Tests/GraphTraversalTests.cpp Root/Root/Raven/Graph/Core/GraphResult.cpp Root/Root/Raven/Graph/Core/AdjacencySnapshot.cpp
g++ -std=c++23 -Wall -Wextra -Wpedantic -Werror -IRoot/Root Root/Tests/GraphConnectivityTests.cpp Root/Root/Raven/Graph/Core/GraphResult.cpp Root/Root/Raven/Graph/Core/AdjacencySnapshot.cpp
```

| 構成 | 結果 |
|---|---|
| g++ / clang++（最適化なし） | GraphTraversalTests・GraphConnectivityTests・GraphFoundationTests 全項目通過 |
| g++ / clang++ `-O2 -DNDEBUG` | 全項目通過 |
| g++ `-fsanitize=address,undefined` | 全項目通過、診断なし |
| 新規公開ヘッダーの単独コンパイル（g++ / clang++ `-fsyntax-only`） | 成功 |
| 変異ビルド | DFS 逆順 push 削除: 3 項目失敗。DFS の重複登録（取り出し時に訪問判定する方式）: 4 項目失敗（stack 上限・親）。DFS 登録判定削除: 閉路で stack が際限なく伸び `std::bad_alloc`。BFS 範囲外判定削除: 3 項目失敗。BFS 距離 +1 削除: 15 項目失敗。CC 方向判定削除: 4 項目失敗。CC 成分番号誤り: 5 項目失敗 |

テスト内容: 手計算の到達順・親・距離、独立参照（Floyd–Warshall の距離、union-find の partition）との照合、親 → 子 arc の存在、深い鎖（100 万頂点、有向/無向）、星（1 万葉）、各辺 3 重の密 graph、非連結、孤立、並行辺、自己ループ、空 graph、無効 start、範囲外隣接を返す view、span 以外の input range view、固定 seed 乱数 graph（全開始頂点）、頂点番号の付け替えと辺順入れ替えでの到達集合・距離・成分同値性、結果・作業領域の再利用、失敗時の結果クリア。

未検証: MSVC x64 Debug/Release（`scripts/test-windows-graph.ps1` に追加したが未実行）、Foundation プロジェクト全体の MSBuild。性能計測（探索時間・割当）は GT05 の範囲で、今回は各到達頂点の隣接を 1 回だけ列挙する構造と stack 最大長の検査のみ。GT03 以降は別途開始承認を要する。

## 11. GT03 Implementation Record

2026-12-15 ユーザー承認により着手。基準 SHA `74c4b8dc649db0afe289bc5e6a41bcac16610bba`（GT02 マージ後の master）。

- 追加: `Raven/Graph/Dependency/TopologicalSort.h/.inl`、`Root/Tests/GraphDependencyTests.cpp`。Baseline §6 のファイル計画どおりで、追加ファイルはない。
- 登録: `Raven.Foundation.Items.props`、`Raven.Foundation.vcxproj.filters`（Filter `Raven\Graph\Dependency` を追加）、`structure.txt`、`scripts/test-windows-graph.ps1`。
- 方式: Kahn 法。入次数を arc ごとに数え（並行辺は本数分、自己ループは自分の入次数に 1）、入次数 0 の頂点を添字の昇順に入れ、以後 FIFO・隣接順。結果の順序列をそのまま FIFO キューとして使う。時間 O(V + A)、追加領域は入次数の配列 O(V)、再帰なし。各頂点の `GetOutNeighbors` は高々 2 回呼ぶ（入次数の計数と順序付け）。
- 結果型（Baseline §4 で「該当実装段階で確定」としていた部分）: `TopologicalSortResult` は順序列 `m_Order` と頂点ごとの位置 `m_Position`。`TopologicalSortWorkspace`（入次数）を呼出側で再利用できる。同時共有は禁止。
- 失敗: 無向 view は `InvalidDirection`。閉路（自己ループを含む）は `CycleDetected`（要素 = NoElement）で、部分順序・残余頂点は返さない（残余は閉路 witness ではないため。閉路の復元は範囲外）。範囲外の隣接は添字アクセス前に `InvalidVertex`（要素 = その隣接を返した頂点）。2 回の列挙で隣接が食い違い入次数が 0 未満になる場合は `InvalidConnectivity`（符号なし整数の巻き戻り防止で、view の変更検出は保証しない）。結果を再利用する overload は失敗時に結果を空にする。

検証（Linux コンテナ、g++ 13.3.0 / clang 18.1.3、`-std=c++23 -Wall -Wextra -Wpedantic -Werror`）:

```
g++ -std=c++23 -Wall -Wextra -Wpedantic -Werror -IRoot/Root Root/Tests/GraphDependencyTests.cpp Root/Root/Raven/Graph/Core/GraphResult.cpp Root/Root/Raven/Graph/Core/AdjacencySnapshot.cpp
```

| 構成 | 結果 |
|---|---|
| g++ / clang++（最適化なし） | GraphDependencyTests・GraphFoundationTests・GraphTraversalTests・GraphConnectivityTests 全項目通過 |
| g++ / clang++ `-O2 -DNDEBUG` | 全項目通過 |
| g++ `-fsanitize=address,undefined` | GraphDependencyTests 全項目通過、診断なし |
| 新規公開ヘッダーの単独コンパイル（g++ / clang++ `-fsyntax-only`） | 成功 |
| 変異ビルド | 初期 root を降順: 3 項目失敗。入次数を 0/1 に潰す（並行辺を個別計数しない）: 10 項目失敗。FIFO を崩す（0 になった頂点を直後に挿入）: 2 項目失敗。方向判定削除: 3 項目失敗。巻き戻り判定削除: 1 項目失敗。失敗時の結果クリア削除: 4 項目失敗。閉路判定削除: 異常終了（SIGSEGV）。1 回目の範囲外判定削除: 異常終了（heap 破壊） |

テスト内容: 手計算の Kahn 順序（複数 root、孤立頂点、初期 root の昇順、FIFO・隣接順）、並行辺（個別計数で順序が変わる例、3 重辺、並行辺を含む 2-cycle）、自己ループ（単独・DAG 内）、root から到達できる閉路・到達できない閉路・入次数 0 の頂点がない閉路、空 graph、孤立頂点のみ、無向 view の拒否、範囲外隣接、列挙が食い違う view、span 以外の input range view、100 万頂点の鎖と長い閉路、星、各辺 2 重の密 DAG、V ≤ 4 の全有向 graph（66,066 個、自己ループ含む）を全順列の参照と照合、固定 seed の乱数 DAG（順序制約・決定性）と乱数一般 graph（推移閉包の参照と DAG 判定を照合）、頂点番号の付け替えと辺順入れ替えでの DAG 判定の対応、結果・作業領域の再利用と失敗時の結果クリア。全テストで順序制約は入力辺リストから独立に検査する。

未検証: MSVC x64 Debug/Release（`scripts/test-windows-graph.ps1` に追加したが未実行）、Foundation プロジェクト全体の MSBuild（Graph テストはどの vcxproj にも含まれず CI では作られない）。性能計測（時間・割当）は GT05 の範囲。GT04 は別途開始承認を要する。

## 12. GT04 Implementation Record

2026-12-15 ユーザー承認により着手。基準 SHA `09038683d2ecc213eccd4eb67e9da01c73a3e8c6`（GT03 マージ後の master）。

- 追加: `Raven/Gltf/NodeHierarchyGraphView.h/.cpp`、`Root/Tests/GraphGltfIntegrationTests.cpp`。Baseline §6 のファイル計画どおりで、追加ファイルはない。
- 登録: `Raven.Runtime.Items.props`、`Raven.Runtime.vcxproj.filters`（既存 `NodeHierarchy` と同じ Runtime プロジェクト・Filter `Raven\Gltf`）、`structure.txt`、`scripts/test-windows-graph.ps1`。
- view の形: 頂点は `NodeHierarchy::GetNodes()` の全 Node（孤立 Node、scene 外 Node を含む）、arc は親 → 子の有向辺、隣接順は `Node::Children` の順。`VertexId = VertexIndex = std::size_t`（glTF node 番号そのもの）。`GetOutNeighbors` は `Node::Children` を複製せず `span<const VertexIndex>` で返す。親は `TryGetParent`（root は `std::nullopt`）。範囲外 ID（`InvalidGltfIndex` を含む）は `TryGetVertexIndex` で `std::nullopt`。
- 借用: `const NodeHierarchy&` を非所有ポインタで保持し、`const NodeHierarchy&&` の構築子は delete（非 const rvalue もこちらに解決されるため拒否される）。view は元データを書き換えない。
- 検証の分担: 範囲外 child、自己ループ、重複 child、複数 parent、cycle は既存の `NodeHierarchy::BuildFromJson` が拒否済みで、view は再検証しない。既存の `ValidateAcyclic` / `BuildGlobalTransforms` は変更していない。
- 依存の向き: Gltf（Runtime）→ Graph（Foundation）の一方向。Graph 側は Gltf を include しない。

検証（Linux コンテナ、g++ 13.3.0 / clang 18.1.3、`-std=c++23 -Wall -Wextra -Wpedantic -Werror`）:

```
g++ -std=c++23 -Wall -Wextra -Wpedantic -Werror -IRoot/Root Root/Tests/GraphGltfIntegrationTests.cpp Root/Root/Raven/Graph/Core/GraphResult.cpp Root/Root/Raven/Graph/Core/AdjacencySnapshot.cpp Root/Root/Raven/Gltf/NodeHierarchy.cpp Root/Root/Raven/Gltf/NodeHierarchyGraphView.cpp Root/Root/Raven/Gltf/GlbReader.cpp Root/Root/Raven/Gltf/Tests/GltfNodeHierarchySelfTests.cpp Root/Root/Raven/Core/JsonParser.cpp Root/Root/Raven/Core/JsonLexicalReader.cpp
```

| 構成 | 結果 |
|---|---|
| g++ / clang++（最適化なし、assert 有効） | GraphGltfIntegrationTests 全項目通過、既存 `RunGltfNodeHierarchySelfTests` も実行され通過 |
| g++ / clang++ `-O2 -DNDEBUG` | 全項目通過（既存 self test は assert 判定のため skip と出力。`GltfNodeHierarchySelfTests.cpp` は NDEBUG で未使用変数の警告が出るため、この構成ではリンクしない） |
| g++ `-fsanitize=address,undefined` | 全項目通過、診断なし（clang の sanitizer はコンテナに runtime がなくリンク不可のため未実行） |
| 新規公開ヘッダーの単独コンパイル（g++ / clang++ `-fsyntax-only`） | 成功 |
| 既存 Graph テスト 4 本（g++ `-O2`） | 全項目通過 |
| 変異ビルド（view 側） | 子を空にする: 12 項目失敗。子の末尾を 1 つ落とす: 12 項目失敗。親を常に nullopt: 8 項目失敗。ID の範囲判定削除: 5 項目失敗 |

テスト内容: concept 適合と借用規約の static_assert（rvalue・暗黙変換からの構築不可）、空の階層、複数 root・孤立 Node・後方 index の子・scene 外の木・TRS と matrix の混在を含む森（子の順序、親、ID round-trip、手計算の Kahn 順序、scene root からの BFS で scene 外 Node が未到達かつ BFS 親 = glTF 親、手計算の global 平行移動）、2000 段の後方 index の鎖、固定 seed の乱数森 200 個（親子の番号の大小が混在、TRS / matrix をランダム）。global 行列は TopologicalSort の順序で親から 1 回ずつ（再帰なし）独立に計算し、既存 `BuildGlobalTransforms` の全行列とビット単位で一致することを確認する（同じ積 parentGlobal * local を同じ被演算子で計算するため）。view 使用前後で Node 配列（名前、親、子とその格納先、mesh / skin、LocalMatrix）が変わらないことを確認する。

未検証: MSVC x64 Debug/Release（`scripts/test-windows-graph.ps1` に追加したが未実行）、Runtime プロジェクト全体の MSBuild。`NodeHierarchy` は不正な階層を構築時に拒否するため、view 経由の CycleDetected は正規入力では発生せず、その経路は GT03 のテスト範囲とする。性能計測（時間・割当）は GT05 の範囲。GT05 は別途開始承認を要する。

## 13. GT05 Implementation Record

2026-12-15 ユーザー承認により着手（MSVC は利用者の Windows PC で実行する計画を承認）。基準 SHA `f04c74e`（GT04 マージ後の master）。製品コード（`Raven/Graph`、`Raven/Gltf`）と vcxproj / props / filters / structure.txt は変更していない。

- 追加: `Root/Tests/GraphBenchmarks.cpp`（計測）、`scripts/audit-graph-includes.py`（include と登録の監査）。
- 変更: `scripts/test-windows-graph.ps1`（GraphBenchmarks のビルド・実行と `benchmarks.log` の出力を追加。テスト exe を `.\名前.exe` で起動するよう変更）。
- 計測の分け方: V / A、snapshot 構築（辺リスト → `AdjacencySnapshot`、glTF は JSON 解析・`NodeHierarchy` 構築・view 構築）、各アルゴリズムの cold（値を返す overload）と warm（結果・workspace を再利用する overload の 2 回目以降）、計測区間内の `operator new` 回数と要求バイト数（この実行ファイルだけで new/delete を置き換えて計数）、warm 後に保持する容量（capacity × 要素サイズ）。時間は 5 回の中央値（`steady_clock`）。
- 計測対象: 有向/無向の鎖（V = 100 万）、無向の星（V = 10 万）、固定 seed の疎乱数 DAG と無向 graph（V = 20 万、辺 100 万）、完全 DAG と完全無向 graph（V = 1000）、glTF 森（4 分木を固定 seed で番号付け替え、V = 10 万）。
- 計測内の判定（`Check`、NDEBUG でも有効）: BFS / DFS の到達数（独立の union-find・辺リスト走査と照合）、成分数、トポロジカル順序の全辺制約（入力辺リストから検査）、arc 数、DFS の stack 最大長 ≤ V、warm 呼出の割当が 0 回、view 構築の割当が 0 回。

### 検証結果

| 構成 | 結果 |
|---|---|
| MSVC 19.51.36260 x64 Debug（`test-windows-graph.ps1 -Configuration Debug`、`/W4 /permissive-`） | Graph テスト 5 本と既存 `RunGltfNodeHierarchySelfTests`（assert 有効で実行）、GraphBenchmarks が全項目通過。warning / error 0 行 |
| MSVC 19.51.36260 x64 Release（`/O2 /DNDEBUG`） | Graph テスト 5 本と GraphBenchmarks が全項目通過（既存 self test は assert 判定のため skip と出力）。warning / error 0 行 |
| Linux g++ 13.3.0 / clang 18.1.3（最適化なし・`-O2 -DNDEBUG`、`-Wall -Wextra -Wpedantic -Werror`） | Graph テスト 5 本と GraphBenchmarks が全項目通過。最適化なしでは既存 `RunGltfNodeHierarchySelfTests` も実行され通過 |
| g++ `-fsanitize=address,undefined` | 同上、診断なし |
| `python3 scripts/audit-graph-includes.py --cxx g++`（clang++ も同じ） | 違反なし。Graph 15 ファイル（ヘッダー 8）は標準ライブラリと Graph 自身だけを include。Graph を include する Graph 外のファイルは `Gltf/NodeHierarchyGraphView.h` のみ（Gltf → Graph の一方向）。props / filters / structure.txt の登録と .h → .inl の include を確認。Graph ヘッダー 8 本と adapter ヘッダーの単独コンパイル 9/9 成功 |
| 変異確認 | 監査: Graph から Math を include、Scene から Graph を include、structure.txt から 1 行削除、.h から .inl の include 削除をそれぞれ検出。計測: BFS が結果配列を毎回作り直す変異で全 8 ケースの「warm 割当 0 回」が失敗 |

MSVC の実行環境: Intel Core i9-10900K、Visual Studio 18 Community（MSVC 14.51.36231）。リポジトリを一時フォルダに新規 clone し、コミット `6c25375` で実行した。1 回目は実行環境に `NoDefaultCurrentDirectoryInExePath=1` が設定されていたため、cmd がカレントフォルダの exe を起動できず失敗した（コンパイルは成功）。その変数を実行プロセス内でだけ外して同じスクリプトで再実行したのが上記の結果である。その後スクリプトを `.\名前.exe` 起動に変更し（コミット `793b40f`）、`NoDefaultCurrentDirectoryInExePath=1` を設定したままの環境で Debug・Release とも再実行して、終了コード 0、warning / error 0 行、全テストと GraphBenchmarks の通過を確認した。両構成ともコンソールに `'vswhere.exe' is not recognized as an internal or external command` が 1 回出力されるが、ビルドとテストは最後まで通る（出力元は特定していない。スクリプト自身は vswhere をフルパスで呼んでいる）。

### 計測値（MSVC x64 Release、i9-10900K。時間は参考値）

| ケース | V | A | 構築 ms | BFS warm ms | DFS warm ms | CC / Topo warm ms | cold 割当回数（BFS / DFS / CC・Topo） | warm 割当 |
|---|---|---|---|---|---|---|---|---|
| 鎖（有向） | 1,000,000 | 999,999 | 8.99 | 8.63 | 10.75 | Topo 10.97 | 3 / 6 / 3 | 0 |
| 鎖（無向） | 1,000,000 | 1,999,998 | 10.99 | 8.29 | 10.50 | CC 7.77 | 3 / 6 / 4 | 0 |
| 星（無向） | 100,000 | 199,998 | 0.74 | 0.45 | 0.66 | CC 0.45 | 3 / 64 / 4 | 0 |
| 疎乱数 DAG | 200,000 | 1,000,000 | 13.36 | 0.22 | 0.29 | Topo 9.96 | 3 / 22 / 3 | 0 |
| 疎乱数（無向） | 200,000 | 2,000,000 | 27.72 | 15.21 | 13.67 | CC 11.61 | 3 / 43 / 9 | 0 |
| 完全 DAG | 1,000 | 499,500 | 2.48 | 0.23 | 0.31 | Topo 0.65 | 3 / 40 / 3 | 0 |
| 完全無向 | 1,000 | 999,000 | 3.71 | 0.47 | 0.55 | CC 0.50 | 3 / 40 / 4 | 0 |
| glTF 森（view） | 100,000 | 99,999 | view 0.000（割当 0） | 0.025 | 0.027 | Topo 2.74 | 3 / 12 / 3 | 0 |

- 疎乱数 DAG と glTF 森の BFS / DFS は頂点 0 から到達する部分だけを探索する（到達数は独立参照と一致）。Topo / CC は全頂点を処理する。
- 保持容量（warm 後）: BFS は 3 配列で 24V バイト、Topo は結果 16V + workspace（入次数）8V バイト、CC は 16V バイト程度。DFS の workspace は stack・一時列・登録フラグで、鎖では約 1 MB（V = 100 万、stack 最大長 1）、星では約 2.3 MB（stack 最大長 V − 1 = 99,999）。
- cold の割当回数は BFS / Topo が 3 回（結果・workspace の各配列 1 回）で V に依存しない。DFS は stack と一時列の伸長で回数が入力に依存する（星で 64 回）。warm（再利用）は全ケースで 0 回。
- 参考（Graph 外）: 同じ実行で glTF の JSON 解析は 1020 ms・約 972 万回の割当、`NodeHierarchy` 構築は 58 ms・225,004 回だった。Linux g++ `-O2` では JSON 解析 100 ms・600,028 回。JSON 解析は Graph の範囲外で、原因は調べていない。
- Linux（Xeon 2.30GHz、4 コア、g++ 13.3.0 `-O2 -DNDEBUG`）の値は `GraphBenchmarks` の出力で同じ形式で得られる。cold の割当回数は BFS / Topo で MSVC と同じ 3 回、warm は 0 回。DFS と CC（成分 offset 配列）の cold 回数は配列の伸長回数が標準ライブラリで異なるため一致しない（例: 星の DFS で g++ 40 回、MSVC 64 回。疎乱数無向の CC で g++ 7 回、MSVC 9 回）。

### 未検証・残課題

- Foundation / Runtime プロジェクト全体の MSBuild は今回実行していない（CI の windows-build は Graph のソースを含むプロジェクトをビルドするが、Graph テストはどの vcxproj にも含まれず CI では作られない）。
- MSVC 実行時の `'vswhere.exe' is not recognized` 出力の出所は未調査。
- `scripts/audit-graph-includes.py` は作業ツリーを読む。固定 SHA の監査（CS0 の `audit-cs0-includes.py` 方式）にはしていない。
- 時間は 1 台・5 回中央値の参考値で、反復間のばらつきや他の PC での値は計測していない。メモリは要求バイト数と保持容量で、プロセスのピーク常駐量は計測していない。
- glTF の JSON 解析の割当回数が MSVC と g++ で約 16 倍異なる点は記録のみで未調査（Graph 範囲外）。

Phase 1 の完了条件（§7「GT00〜05 の承認済み範囲と一つの Application が検証されれば Phase 1 完了」）に対し、GT00〜GT05 と Application（glTF NodeHierarchyGraphView）の実装・検証を上記のとおり記録した。Advanced Candidates（§6）は未着手で、着手には別途承認を要する。
