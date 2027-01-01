# Raven Computational Geometry Roadmap

作成日: 2026-12-12  
対象: kou42/Raven / C++23  
状態: Stage 0–9（CG00–41）実装済み、CG53 は閉曲面判定を先行実装、Stage 10 は CG42–46 の限定実装と CG54 の先行分を検証済み、Stage 11–13（CG47–63）実装済み。適用範囲・未検証事項は各実装記録と Stage 13 の全体まとめを参照
配置候補: `roadmap/geometry/Raven_Computational_Geometry_Roadmap.md`

## 1. 目的

数学体系拡張の成果を利用し、点群・曲面・体積メッシュの生成、編集、探索、検証を共通基盤化する。Flesh / FEM、Fracture、Cloth、SPH / MPM、衝突判定、SVG、描画に接続する。既存数学ロードマップの番号は変更しない。

対象は Computational Geometry、Computational Topology、Geometry Processing、Mesh Generation、Spatial Data Structures の5体系。アルゴリズムを複数実装する場合も共通入出力と検証器を使用し、比較結果に基づき既定方式を選ぶ。

## 2. 既存基盤と前提

master の `Raven_Math_Geometry_Tensor_Roadmap.md` を再取得した。G1 の記録には `Math/Precision/RobustPredicate.h/.cpp` の静的フィルタ → 展開算術 → 二進有理数による厳密符号判定、非有限入力の optional による失敗が記載されている。G2 には `Math/Geometry/{SimplexGeometry,BarycentricCoordinates,ClosestPoint,TetrahedronQuality}.h/.inl` の追加が記録されている。これらを再利用し、述語・外心・重心座標・品質評価を再実装しない。Tensor、Polar Decomposition、疎行列、AD、L-BFGS は既存 API の確認後に利用する。

前回の検索基準 `65dbcd8` では SPH と SoftBody の Spatial Hash が確認された。Delaunay、Voronoi の生成器、ConvexHull は未確認であり、不在と断定しない。既存ロードマップでは MSVC 未実行の記録、選択拡張 X01/X02 の未完了表示がある。今回のビルド・テストは未実施。

## 3. 設計規約

- Math は純粋な演算、Geometry は接続・形状・アルゴリズム、Physics は材料・拘束・応答、Renderer は表示。逆依存は禁止。
- C++23、既存 Vector/Matrix、float/double。テンプレートは .h/.inl、通常関数は .h/.cpp を基本とし、AGENTS.md と既存規約を優先する。
- 安定した Index/Handle、無効値、世代管理の要否、所有権、削除・再利用・失敗時の原子性を明示する。ポインタの安定性を暗黙に仮定しない。
- 右手系・向き・境界・重複点・共線・共面・共円・共球・非有限入力を明文化。厳密な符号と近似的な構成座標を区別する。交点の丸めが後続の位相を壊す場合は厳密構成または認証付き構成を採用する。
- 退化時は決定的な tie-break（必要に応じ Simulation of Simplicity）を設計する。固定 epsilon で厳密述語を置換しない。
- 乱数 seed、入力順序、許容誤差、最大反復・メモリ上限、エラー理由を記録。部分成功と完全成功を区別する。
- 外部ライブラリは比較・参考候補。依存追加やコード転用はライセンス・保守性を確認し承認を得る。
- 各 Phase は着手前に API、対象ファイル、テスト、リスク、完了条件を提示し承認を得る。完了時は structure.txt、プロジェクト設定、filters、テスト登録、ロードマップを更新する。

## 4. 全体計画

| Stage | Phase | 内容 | 優先度 |
|---|---|---|---|
| 0 | CG00–03 | 基盤・Topology | 必須 |
| 1 | CG04–06 | Convex Hull / Clipping | 必須 |
| 2 | CG07–11 | 2D Delaunay | 必須・比較方式あり |
| 3 | CG12–15 | 2D Voronoi | 必須・比較方式あり |
| 4 | CG16–18 | Weighted Geometry | 拡張 |
| 5 | CG19–23 | Constrained Meshing | 高 |
| 6 | CG24–27 | Sampling / CVT | 高 |
| 7 | CG28–31 | Spatial Structures | 高 |
| 8 | CG32–37 | 3D Delaunay | 高・Flesh |
| 9 | CG38–41 | 3D Voronoi | 高・Fracture |
| 10 | CG42–46 | Volumetric Meshing | 高・Flesh |
| 11 | CG47–52 | Geometry Processing | 拡張 |
| 12 | CG53–59 | Implicit Geometry | 高・一部先行 |
| 13 | CG60–63 | Advanced Geometry / Integration | 拡張 |

全14 Stage・64 Phase。番号は識別子であり、依存関係を満たす独立 Phase は並行可能。比較方式・研究拡張は初期必須ではない。

## 5. Phase 詳細

### Stage 0 — Foundation

#### CG00 — 既存API棚卸し

- [x] 実装: Math/Geometry、Renderer、Physics、SVG、Spatial Hash、BVH、テストを調査し再利用表を作成。
- [ ] テスト・完了条件: 既存テストの基準結果と重複候補、依存図を記録。
- [ ] API文書、失敗契約、回帰テスト、計測結果を登録。

#### CG01 — Geometry Core

- [x] 実装: Point/Index/Handle、結果型、境界・退化・属性規約、入力正規化。
- [ ] テスト・完了条件: 無効入力・重複点・順序変更・削除後の参照を検証。
- [ ] API文書、失敗契約、回帰テスト、計測結果を登録。

#### CG02 — Surface Topology

- [x] 実装: Half-Edge/DCEL、Quad-Edge（MakeEdge/Splice/Connect/Delete/Swap）、変換API。
- [ ] テスト・完了条件: twin/next/face/vertex、Quad-Edgeの双対恒等式、境界ループを検証。
- [ ] API文書、失敗契約、回帰テスト、計測結果を登録。

#### CG03 — Topology Validation

- [x] 実装: 連結成分、Euler標数、manifold、向き、境界、自己交差候補。
- [ ] テスト・完了条件: 閉球面・円板・穴・非多様体・破損接続を分類。
- [ ] API文書、失敗契約、回帰テスト、計測結果を登録。

#### Stage 0 実装記録

- 成果物: CG00 は [CG0 Baseline](Raven_Computational_Geometry_CG0_Baseline.md)（再利用表、重複候補、依存図、既存 Math テスト基準、計測）。CG01–03 は `Raven/Geometry/Core/{GeometryIndex,GeometryResult,PolygonList,InputNormalization}`、`Raven/Geometry/Topology/{HalfEdgeMesh,QuadEdgeMesh,TopologyConversion,TopologyValidation,SelfIntersectionCandidates}`（namespace `Raven::geometry`、Raven.Foundation）。
- テスト: `Root/Tests/GeometryTopologyTests.cpp`、計測: `Root/Tests/GeometryTopologyBenchmarks.cpp`（`scripts/test-windows-math.ps1` に登録）。Linux の g++ 13 / clang++ 18 / g++ ASan+UBSan で成功。MSVC は未実行のため「テスト・完了条件」「API文書…」の項目は未チェックのまま。
- Point 型は新設せず `Raven::math::Vector<T, N>` を使う。Handle の世代管理は削除・再利用がある Quad-Edge だけに適用した。属性の保持は Stage 0 では行わず、番号（Index）で呼び出し側が対応付ける。
- 自己交差は AABB による候補列挙のみ（厳密判定は CG19 / CG56）。

### Stage 1 — Convex Hull

#### CG04 — 2D Convex Hull

- [x] 実装: Andrew Monotone Chainを既定、Graham Scan/Chanは比較候補。
- [ ] テスト・完了条件: 全点が内部または境界、凸性、共線・重複・順序変更を検証。
- [ ] API文書、失敗契約、回帰テスト、計測結果を登録。

#### CG05 — 3D Convex Hull

- [x] 実装: QuickHull、可視面・horizon・conflict list、低次元入力の分類。
- [ ] テスト・完了条件: 全点の内包、閉多様体、外向き面、Euler標数、共面入力を検証。
- [ ] API文書、失敗契約、回帰テスト、計測結果を登録。

#### CG06 — Convex Clipping

- [x] 実装: 半平面・半空間、Sutherland–Hodgman、凸多面体の切断とcap生成。
- [ ] テスト・完了条件: 切断後の閉性・向き・体積保存、接線・頂点通過を検証。
- [ ] API文書、失敗契約、回帰テスト、計測結果を登録。

#### Stage 1 実装記録

- 成果物: `Raven/Geometry/ConvexHull/{ConvexHull2D,ConvexHull3D,ConvexClipping}.h/.inl`、`Raven/Geometry/Core/ExactPredicates.h/.inl`（`Vector<T, N>` から既存の厳密述語への変換のみ）。
- CG04 は Andrew Monotone Chain のみ。Graham Scan / Chan は比較候補のまま未実装で、テストの参照は総当たり。
- CG05 は QuickHull（面の併合なし、同一平面上の三角形はそのまま）。可視は Orient3D > 0 の厳密判定、最遠点の選択だけ近似。低次元は `HullDimension` で分類し、共面入力は平面内の 2D 凸包を返す。
- CG06 の半平面・平面は点で定義し、表裏は厳密判定、交点座標だけ近似（固定 epsilon なし）。3D 切断は cap を 1 つの輪として組み立て、出力面の出所（元の面番号または cap）と頂点の出所を返す。凸性は検査しない。
- テスト: `Root/Tests/GeometryConvexHullTests.cpp`、計測: `Root/Tests/GeometryConvexHullBenchmarks.cpp`。Linux の g++ 13 / clang++ 18 / g++ ASan+UBSan で成功、MSVC は未実行のため「テスト・完了条件」は未チェック。

### Stage 2 — 2D Delaunay

#### CG07 — Triangle Connectivity

- [x] 実装: 三角形隣接、境界、点位置探索、cavity API、Quad-Edgeとの変換。
- [ ] テスト・完了条件: 相互隣接・境界・局所編集の整合性。
- [ ] API文書、失敗契約、回帰テスト、計測結果を登録。

#### CG08 — Bowyer–Watson 2D

- [x] 実装: 厳密InCircle、cavity境界、挿入、外部点処理、super triangleの安全性。
- [ ] テスト・完了条件: 全点保持、交差なし、空円条件、共円・極端座標で検証。
- [ ] API文書、失敗契約、回帰テスト、計測結果を登録。

#### CG09 — Lawson Flip

- [x] 実装: 凸四辺形の合法性、局所反転、挿入後legalization、削除は別契約。
- [ ] テスト・完了条件: 制約辺を壊さず局所Delaunay条件を回復、停止性を確認。
- [ ] API文書、失敗契約、回帰テスト、計測結果を登録。

#### CG10 — Divide and Conquer

- [x] 実装: Guibas–Stolfi、Quad-Edge、下側共通接線、merge。
- [ ] テスト・完了条件: CG08と同じ不変条件、退化時は辺集合の一致を強制しない。
- [ ] API文書、失敗契約、回帰テスト、計測結果を登録。

#### CG11 — Dynamic Delaunay / Benchmark

- [x] 実装: 点追加・削除・移動、局所再構築、walking探索、ランダム化・空間順序比較。
- [ ] テスト・完了条件: 全再構築との比較、時間・メモリ・述語fallback率を記録。
- [ ] API文書、失敗契約、回帰テスト、計測結果を登録。

#### Stage 2 実装記録

- 成果物: `Raven/Geometry/Delaunay/TriangleConnectivity2D.h/.cpp`、`DelaunayTriangulation2D.h/.inl`、`DelaunayDivideConquer2D.h/.inl`。
- CG07 は三角形と隣接三角形の配列。凸包の外は無限遠頂点を持つゴースト三角形で覆い、構造を閉じた球面にする。キャビティ置換・flip・頂点の星の巡回・三角形列からの構築・Quad-Edge への変換（逆方向は未実装）を持つ。
- CG08 は数値的な super triangle を使わず、ゴースト三角形で凸包外の点を扱う。衝突判定は厳密 InCircle > 0、点位置探索は可視性歩行（上限超過時のみ全走査）。全点が一致・共線の間は三角形を作らない。
- CG09 は挿入後の Lawson flip と反転禁止の印（既存の辺にのみ付けられる）。印がある間の挿入は常に Lawson。制約辺の回復（CDT）は Stage 5 の CG21 で実装。
- CG10 は Guibas–Stolfi の縦分割のみ（Dwyer の交互分割は未実装）。共円配置では CG08 と辺集合が一致するとは限らない。
- CG11 の削除は「星を取り除く → 耳の切り取りで穴を三角形分割 → Lawson flip で回復」。凸包上の頂点は、リンクの鎖を Graham 走査して新しい凸包の辺とポケットを作る。計画時の「Devillers の耳」は優先度の計算に構成値（冪）が必要なため採用せず、厳密述語だけで済むこの方式にした。耳が見つからない場合は全再構築に fallback（統計で回数を記録、テスト・計測では 0 回）。移動は削除＋同じ頂点番号での再挿入。挿入順序は入力順・ランダム・BRIO（Morton 順）。
- テスト: `Root/Tests/GeometryDelaunayTests.cpp`、計測: `Root/Tests/GeometryDelaunayBenchmarks.cpp`。Linux の g++ 13 / clang++ 18 / g++ ASan+UBSan で成功、MSVC は未実行のため「テスト・完了条件」は未チェック。

### Stage 3 — 2D Voronoi

#### CG12 — Delaunay Dual

- [x] 実装: 外心、双対辺、凸包境界の無限ray、共円時の重複頂点統合。
- [ ] テスト・完了条件: 双対隣接、等距離性、無限辺方向を検証。
- [ ] API文書、失敗契約、回帰テスト、計測結果を登録。

#### CG13 — Bounded Voronoi

- [x] 実装: 半平面クリッピング、凸領域、全site比較の参照実装。
- [ ] テスト・完了条件: セル面積和、非重複、最近傍条件、空セルを検証。
- [ ] API文書、失敗契約、回帰テスト、計測結果を登録。

#### CG14 — Fortune Sweep Line

- [x] 実装: Beach Line、Site/Circle Event、無効イベント破棄、退化処理（比較拡張）。
- [ ] テスト・完了条件: CG13とのセル比較、同一y・共円・イベント競合を検証。
- [ ] API文書、失敗契約、回帰テスト、計測結果を登録。

#### CG15 — Voronoi Queries

- [x] 実装: 最近傍、セル隣接、重心、面積、自然近傍補間の基礎。
- [ ] テスト・完了条件: 総面積・重心、境界tie、補間の定数再現を検証。
- [ ] API文書、失敗契約、回帰テスト、計測結果を登録。

#### Stage 3 実装記録

- 成果物: `Raven/Geometry/Voronoi/VoronoiDiagram2D.h/.inl`、`BoundedVoronoi2D.h/.inl/.cpp`、`FortuneVoronoi2D.h/.inl/.cpp`、`VoronoiQueries2D.h/.inl/.cpp`。計画外の追加として、外心・多角形の面積と重心・垂直二等分線による凸多角形クリップを `VoronoiPolygon2D.h/.cpp` にまとめた（CG13・CG15 が共用）。テンプレートでない処理は .cpp に置いた。
- CG12 は `DelaunayTriangulation2D` の双対。Voronoi 頂点は実三角形の外心（double）。隣接する実三角形が厳密 InCircle = 0 のとき union-find で 1 つの頂点に統合し、統合された三角形の間には辺を作らない。凸包の辺 p→q は外向き方向 (q.y − p.y, −(q.x − p.x)) の半直線。全点共線のときは隣接 site 間の垂直二等分線（直線）。セルは頂点の星の順（反時計回り）で、非有界セルは入ってくる半直線から始まり出ていく半直線で終わる。
- CG13 は凸領域を各隣接 site との垂直二等分線で順にクリップする（Sutherland–Hodgman）。領域の検証は厳密 Orient2D（時計回り・凹・平坦・二重巻きを InvalidArgument）。隣接は Delaunay の星から取る方式と、全 site 対の参照実装（O(n²)）の 2 種類。面積 0 になったセルは空セル。
- CG14 は Fortune の掃引線法（y の大きい方から）。beach line は std::list の線形探索、circle event は優先度付きキューで、無効になったイベントは取り出し時に捨てる。circle event の発生判定は厳密 Orient2D < 0 だが、イベントの順序と breakpoint の位置は平方根を含む double の近似計算で、既存の厳密述語では厳密化できない（計画時の「近似のイベント順序」）。同じ y の site は弧を分割せず隣に挿入する。共円の 4 点以上では同じ位置の Voronoi 頂点が複数でき、統合しない。一致する重複 site は統合して Completeness::Partial。
- CG15 の最近傍は Delaunay の星の上を (距離², 番号) の順で貪欲に歩く（距離は double の近似計算、同距離は小さい番号）。セル隣接は CG12 の辺から取る。面積・重心は CG13 のセルから。自然近傍補間は Sibson 座標で、三角形分割をコピーして問い合わせ点を挿入し、新しいセルと各近傍の旧セルの重なり面積（double の近似計算）を重みにする。1 回の問い合わせでコピーが O(n)。凸包の外・凸包の辺上は InvalidArgument、site と一致する点は重み 1。
- テスト: `Root/Tests/GeometryVoronoiTests.cpp`、計測: `Root/Tests/GeometryVoronoiBenchmarks.cpp`。Linux の g++ 13 / clang++ 18 / g++ ASan+UBSan で成功、MSVC は未実行のため「テスト・完了条件」は未チェック。

### Stage 4 — Weighted Geometry

#### CG16 — Power Predicates

- [x] 実装: power distance、weighted lifting、weighted InCircle/InSphere、hidden site規約。
- [ ] テスト・完了条件: 全重み同値で通常版に一致、独立参照と符号一致。
- [ ] API文書、失敗契約、回帰テスト、計測結果を登録。

#### CG17 — Regular Triangulation 2D

- [x] 実装: 重み付き挿入・flip、下側凸包との対応。
- [ ] テスト・完了条件: 空power circle条件、hidden site、重み変更を検証。
- [ ] API文書、失敗契約、回帰テスト、計測結果を登録。

#### CG18 — Power Diagram 2D

- [x] 実装: 重み付き半平面、双対構築、目標面積調整の準備。
- [ ] テスト・完了条件: 面積和、power最小条件、空セル、重み平行移動不変性。
- [ ] API文書、失敗契約、回帰テスト、計測結果を登録。

#### Stage 4 実装記録

- 成果物: `Math/Precision/RobustPredicate.h/.cpp` に重み付き点の power test（1D・2D・3D）を追加。`Geometry/Core/ExactPredicates.h/.inl` に float/double のラッパー。`Geometry/Weighted/RegularTriangulation2D.h/.inl`、`PowerDiagram2D.h/.inl/.cpp`。独立参照の生成は `scripts/generate-predicate-reference.py` を拡張。
- 規約: power distance は |x − p|² − w、持ち上げは (p, |p|² − w)。power test の +1 は「持ち上げた点が直線・平面より厳密に下」。重みがすべて等しい場合は InCircle / InSphere と同じ符号。
- CG16 の評価は静的フィルタ → 大整数の 2 段（展開算術の段なし）。大整数の段は座標を 2^k、重みを 2^(2k) で割って整数にするため、有限の double 入力すべてで厳密。フィルタの誤差上限の係数（1D 12u、2D 16u、3D 32u、u = 2^-53）はこの実装での見積もりで、Python fractions の独立参照 696 件との一致をテストで確認した。
- CG17 は計画時の Edelsbrunner–Shah の flip 挿入から、Bowyer–Watson と同じキャビティ置換に変更した（作業中にユーザーへ報告済み）。持ち上げた空間で新しい点から見える面（power test > 0）を取り除き、境界と結ぶ。キャビティの内部に残った既存の頂点は hidden。この方式では 3→1 flip が不要なため、`TriangleConnectivity2D` は変更していない。hidden の規約: 挿入する点は PowerTest ≤ 0 なら hidden（面の上を含む）、既存の頂点は厳密に上になった場合だけ hidden。座標が一致する点は重みの大きい方、等しければ先に入れた方を残す。重みの変更は全再構築。重み付きの頂点削除は未実装。
- CG18 は regular triangulation の双対（power center、凸包の辺の半直線、持ち上げが同一平面上の三角形の頂点統合）、凸領域での有界セル（Delaunay 隣接版と全 site 対の参照実装）、目標面積調整の準備としてセル面積の重みに対する偏微分（∂A_i/∂w_j = −l_ij / (2 d_ij)、対角は符号を反転した和）。この偏微分の式はこの実装での導出で、テストで中心差分と照合した。結果の型は Voronoi と同じ `VoronoiDiagram2D` / `BoundedVoronoi2D`。
- テスト: `Root/Tests/GeometryWeightedTests.cpp`、計測: `Root/Tests/GeometryWeightedBenchmarks.cpp`。Linux の g++ 13 / clang++ 18 / g++ ASan+UBSan で成功、MSVC は未実行のため「テスト・完了条件」は未チェック。

### Stage 5 — Constrained Meshing

#### CG19 — Segment Arrangement

- [x] 実装: Bentley–Ottmann、交差イベント、重なり線分、PSLG正規化。
- [x] テスト・完了条件: 全組合せ参照と比較、T字・重複・同時イベントを検証。
- [x] API文書、失敗契約、回帰テスト、計測結果を登録。

#### CG20 — Polygon Triangulation

- [x] 実装: Ear Clippingを基準、Monotone Triangulationを比較。
- [x] テスト・完了条件: 面積和、内部三角形、自己交差入力の拒否。
- [x] API文書、失敗契約、回帰テスト、計測結果を登録。

#### CG21 — Constrained Delaunay

- [x] 実装: 制約辺回復、交差分割、局所flip、PSLG。
- [x] テスト・完了条件: 全制約保持、可視性に基づく空円条件、交差なし。
- [x] API文書、失敗契約、回帰テスト、計測結果を登録。

#### CG22 — Domain Classification

- [x] 実装: 穴、複数輪郭、even-odd/nonzero、flood fill。
- [x] テスト・完了条件: 穴・島・ネスト・境界一致、領域面積保存。
- [x] API文書、失敗契約、回帰テスト、計測結果を登録。

#### CG23 — Delaunay Refinement 2D

- [x] 実装: Ruppert/Chew、Steiner点、encroachment、最小角・サイズ制御。
- [x] テスト・完了条件: 品質分布改善、制約保持、鋭角・上限到達時の明示的失敗。
- [x] API文書、失敗契約、回帰テスト、計測結果を登録。

#### Stage 5 実装記録

公開 API は `Root/Root/Raven/Geometry/Meshing/Meshing2D.h`、実装は同名の .cpp（Raven.Foundation）。`Raven::geometry` の関数は入力を変更せず、失敗時には GeometryResult のエラーのみを返す。結果が座標・辺・三角形を所有し、添字はその配列に対してのみ有効。XY 平面で +Z から見て反時計回りを正とする。入力単位は任意で長さ指定にも同じ単位を使う。float は `PlanarGraph2D::FromFloat` で double に昇格する。

- **CG19** `ArrangeSegments2D(graph)` は線分端点を点配列の添字で受け取る。Bentley–Ottmann のイベントを x、同値なら y の順で処理し、鉛直辺・孤立点・T 字・同時交差も分割する。元の点からの対応は m_InputToVertex。重複点・重複部分辺は統合し、Partial と両件数を返す。結果辺は小さい添字から大きい添字へ向け、元の向きに応じて重みを加減する。相殺後も辺を保持する。状態配列の走査と移動は線形。向きは厳密符号、構成交点は double で、交点追加時は再走査で残存交差や未分割点を検査する。極端に近い交点の順序や厳密有理数座標の復元は保証しない。
- **CG20** `TriangulatePolygon2D(points, method)` は始点の反復を含まない単一輪郭を受け、元の添字を使った CCW 三角形列を返す。自己交差・重複を拒否する。一般の単純多角形には既定の EarClipping を使う。辞書順単調な場合に限り Monotone で上下鎖をマージしスタックで分割できる。非単調入力への自動分割は行わない。
- **CG21** `BuildConstrainedDelaunay2D(graph, rule)` は CG19 と既存 Delaunay を実行し、交差する対角線を凸な四辺形から順に反転して制約を回復する。制約を固定して Lawson flip を行い、重み 0 の厳密 power test で局所空円条件を判定する。共円なら対角線を維持する。結果の三角形は m_Arrangement.m_Graph.m_Points を参照する。
- **CG22** 既定の ConvexHull は全域を返す。EvenOdd と NonZero は外部を 0 として面間の flood fill で領域を抽出する。左側へ渡ると m_Winding（既定 1）を加算する。内部の開いた制約は 0 にする。NonZero の穴は外周と逆向きにする。残るのは内部の面とその境界で、全制約はグラフにも残る。内部がなければ面配列は空。
- **CG23** `RefineDelaunay2D(graph, options)` は既定で最小角 20°、最大辺長無制限、追加点予算 1024。Ruppert は直径円内部への侵入を優先し、Chew II 系は面重心から外心への経路が制約を横切る場合に分割し直径円内の自由な追加点を取り除く。凸包の開放辺を重み 0 で補い、制約中点または既存 Voronoi の外心を挿入する。各回 CDT を再構築するため大規模入力ではコストが高い。削除した追加点も予算に含む。鋭角入力一般での収束保証はない。

**失敗契約**　空の点集合は EmptyInput、非有限座標は NonFiniteInput、範囲外の端点は IndexOutOfRange、零長辺・潰れた交点・面を作れない配置は DegenerateElement。InvalidArgument は不正な品質設定、固定された両辺が目標角を下回る場合、単調条件を満たさない場合など。巻き数の矛盾は InconsistentOrientation、回復不能な接続は BrokenConnectivity、添字・巻き数・反転・追加点の上限は CapacityExceeded。既存 Delaunay の失敗も伝播する。

**検証と計測**　Windows x64、MSVC Release（/O2 /DNDEBUG）。`Root/Tests/GeometryMeshingTests.cpp` と `GeometryMeshingBenchmarks.cpp` を `scripts/test-windows-math.ps1` に登録。対象 2 本と既存 Geometry テスト 5 本、Foundation ビルドが成功。乱数 seed 19 の 30 ケースで全組合せと比較。新規実装とテストは /WX /fp:strict でもコンパイル・実行した。下表は初回を除く 11 回、単位 µs。入出力検証と再構築を含む各 API 全体の時間。

| 対象 | 入力と出力 | p10 | 中央値 | p90 |
|---|---|---:|---:|---:|
| CG19 | 縦横各 32 本 → 2112 辺 | 4187.5 | 4239.1 | 4332.5 |
| CG20 EarClipping | 256 頂点 → 254 面 | 1386.1 | 1397.7 | 1423.2 |
| CG20 Monotone | 同上 | 207.8 | 213.9 | 220.7 |
| CG21 | 104 点、対角制約 → 202 面 | 1003.1 | 1020.9 | 1073.3 |
| CG22 | 同上、NonZero 込み | 1080.9 | 1086.2 | 1102.9 |
| CG23 Ruppert | 12×4、最大辺長 3 → 20 点 22 面 | 644.2 | 645.7 | 651.9 |
| CG23 Chew | 同上 → 21 点 28 面 | 1132.5 | 1138.7 | 1144.4 |

各面の最小角の最小値 / 中央値は入力 18.43° / 18.43°、Ruppert 36.87° / 53.13°、Chew 23.35° / 50.39°。この入力では既定の Ruppert が少ない点数で目標を達成した。大規模入力の計測、Linux・サニタイザでの Stage 5 検証は未実施。

### Stage 6 — Sampling / CVT

#### CG24 — Poisson Disk 2D

- [x] 実装: Bridson、背景grid、seed、領域判定。
- [x] テスト・完了条件: 最小距離、境界内、再現性、分布統計。
- [x] API文書、失敗契約、回帰テスト、計測結果を登録。

#### CG25 — Poisson Disk 3D

- [x] 実装: 3D Bridson、体積領域、可変半径は拡張。
- [x] テスト・完了条件: 最小距離、内包、密度・時間・メモリ比較。
- [x] API文書、失敗契約、回帰テスト、計測結果を登録。

#### CG26 — Lloyd Relaxation

- [x] 実装: bounded Voronoi重心、固定境界、空セル処理。
- [x] テスト・完了条件: 一様密度のCVTエネルギー非増加、停止条件。
- [x] API文書、失敗契約、回帰テスト、計測結果を登録。

#### CG27 — CVT Optimization

- [x] 実装: 密度付き積分、L-BFGS、勾配検証、3DはCG40後。
- [x] テスト・完了条件: 有限差分との一致、Lloydとの品質・収束比較。
- [x] API文書、失敗契約、回帰テスト、計測結果を登録。

#### Stage 6 実装記録

公開 API は `Root/Root/Raven/Geometry/Sampling/Sampling.h`、実装は同名の .cpp（Raven.Foundation、Raven::geometry）。入力の配列と関数は呼び出し中だけ参照し、結果は自身の点列・履歴を所有する。座標と積分は double。距離は座標と同じ単位。領域判定と密度には、同じ位置に同じ値を返す関数を渡す。

- **CG24 / CG25**　`SamplePoissonDisk2D` と `SamplePoissonDisk3D` は、各軸で 0 以上 extent 未満の範囲を対象にする。既定は最小距離 0.1、PCG32 seed 0、候補試行 30 回、背景グリッド上限 2²⁴ セル。2D は Math の PoissonDiskSample2D を使用。3D は一辺 r/√3 のグリッドで各軸前後 2 セルを探索し、半径 r 以上 2r 未満の球殻で体積一様に候補を生成する。同じビルド・設定・seed では同じ点列になる。環境をまたぐビット一致は保証しない。
- 任意の contains は箱全体の生成後に適用する。離れた領域も同じ点列から切り取れ、最小距離が保たれる。小さな領域では空でも正常。領域内の最大充填や連結成分ごとの点の存在は保証しない。メモリは箱全体に必要で、m_GridCells は判定前のセル数。可変半径は拡張候補。
- **CG26**　`EvaluateCvt2D` は反時計回りの凸多角形に対し、既存の Delaunay と有界 Voronoi を使う。質量、重心、勾配は元の site 順。領域外の点も評価でき、空セルは質量と勾配を 0、重心を現在位置とする。`OptimizeCvt2D` は境界を含む領域内の点から始める。m_Fixed が非零の点はセル計算に参加し、移動しない。既定の Lloyd は一様密度なら既存セルの重心へ、密度指定時は質量重心へ移動する。
- **CG27**　セルを扇形に三角形分割し、一様密度では 3 点、密度関数指定時は 6 点の対称求積則で積分する。勾配は 2 × 質量 × (site − 質量重心)。一般の非多項式密度では求積誤差を含む。`CvtMethod::LBFGS` は Math の固定次元版と同じ二重ループ再帰を可変点数に適用し、正の曲率を持つ履歴を最大 8 組保持する。両方式で Armijo 条件を使い、領域外・点の重複・エネルギーが減少しない候補はステップを半減して再評価する。3D CVT は CG40 後。

**停止・失敗契約**　可動点の勾配の L2 ノルムが許容値以下なら Converged（既定 1e-8）、反復上限なら IterationLimit（既定 100）、最大 32 回の探索で更新できなければ LineSearchFailed。後二者も最後の受理点と初期値を含むエネルギー履歴を返すので m_Stop を確認する。入力や構築の失敗は GeometryResult のエラーとして返す。距離やその二乗の数値範囲、寸法、試行数、固定マスク長、許容値、最適化開始位置、求積点での密度（正かつ有限）の違反は InvalidArgument。グリッド上限超過は CapacityExceeded、空の点列は EmptyInput、重複点は DuplicateElement、積分値の破綻は DegenerateElement。Delaunay・Voronoi のエラーも伝播する。

**検証**　`Root/Tests/GeometrySamplingTests.cpp` と `GeometrySamplingBenchmarks.cpp` を `scripts/test-windows-math.ps1` に登録。MSVC Release x64 の Foundation と Geometry 7 系統が成功。Stage 6 は依存ソースを含む /WX /fp:strict でも成功。全点対の距離、領域内包、seed 再現、四分割の点数・球内の密度、上限、解析積分、固定点、空セル、停止条件、エネルギー単調性を検証した。ρ = 1 + x の 5 点全 10 成分で中央差分（刻み 1e-6）との絶対差は 1e-8 未満。

**計測**　Windows x64、MSVC /O2 /DNDEBUG、seed 24、試行 30 回、初回を除く 11 回。時間は µs。単位正方形・単位立方体の点数はそれぞれ面密度・体積密度に等しい。メモリ欄はセル数 × sizeof(size_t) によるグリッド本体のみで、点列やプロセスのピークは含まない。

| 対象 | r | 点数 | グリッド (bytes) | p10 | 中央値 | p90 |
|---|---:|---:|---:|---:|---:|---:|
| CG24 | 0.10 | 70 | 1800 | 172.3 | 173.5 | 178.2 |
| CG24 | 0.05 | 256 | 6728 | 673.5 | 677.8 | 681.8 |
| CG25 | 0.10 | 646 | 46656 | 3354.4 | 3360.1 | 3395.8 |
| CG25 | 0.05 | 4874 | 343000 | 28955.1 | 28978.1 | 29151.6 |

単位正方形、r = 0.2 の同じ 21 点、ρ = 1 + x、初期エネルギー 0.0150434901、許容値 1e-6、上限 300 回。両方式が収束した。今回の入力では L-BFGS の時間が短く、Lloyd の最終エネルギーがわずかに低かった。局所解は初期配置と更新経路に依存する。

| 方式 | 反復数 | 最終エネルギー | p10 | 中央値 | p90 |
|---|---:|---:|---:|---:|---:|
| CG26 Lloyd | 243 | 0.0118319590 | 12804.0 | 12990.2 | 13228.1 |
| CG27 L-BFGS | 75 | 0.0118432609 | 4728.5 | 4741.4 | 4755.0 |

### Stage 7 — Spatial Structures

#### CG28 — KD-Tree

- [x] 実装: median split、kNN、radius query、静的点群。
- [x] テスト・完了条件: 全探索と一致、同距離tie、偏った分布。
- [x] API文書、失敗契約、回帰テスト、計測結果を登録。

#### CG29 — BVH

- [x] 実装: 既存実装棚卸し、SAH/LBVH、AABB query、ray、refit。
- [x] テスト・完了条件: 全探索と一致、更新後の包含、build/query計測。
- [x] API文書、失敗契約、回帰テスト、計測結果を登録。

#### CG30 — Octree / Morton

- [x] 実装: 疎Octree、Morton code、範囲・近傍探索。
- [x] テスト・完了条件: 境界・最大深度・座標範囲、全探索比較。
- [x] API文書、失敗契約、回帰テスト、計測結果を登録。

#### CG31 — Spatial Hash Integration

- [x] 実装: 既存SPH/SoftBodyとの共通化可否、Uniform Grid、用途別adapter。
- [x] テスト・完了条件: 候補取りこぼしゼロ、重複管理、既存性能回帰。
- [x] API文書、失敗契約、回帰テスト、計測結果を登録。

#### Stage 7 実装記録

公開 API は `Root/Root/Raven/Geometry/Spatial/Spatial3D.h`、実装は同名の .cpp（Raven.Foundation、Raven::geometry）。3D の静的索引で、入力の点または箱をコピーして所有する。結果の添字は構築時の入力順で、同じ位置の別要素を区別する。空入力は空の索引になる。全軸が閉区間で接触も含む。距離は座標と同じ単位。範囲・Ray・Grid は入力番号昇順、点の近傍はユークリッド距離、同距離なら入力番号の昇順で返す。

- **CG28**　`PointTree3D::Build` の既定は KDTree。最長軸の中央値で二分し、葉は最大 8 点。`Nearest(center,k)` は最大ヒープで上位 k 件を保持する。k = 0 なら空、点数を超えれば全点。`Radius` は半径以下、`Range` は箱内の点を返す。枝の距離下限と現在の最遠距離が等しいときは同距離の順位が変わるため探索を続ける。
- **CG29**　`BoxBvh3D::Build` は AABB を 1 葉 1 要素で格納する。既定の LBVH は重心の Morton 順を最上位の異なるビットで二分し、同符号なら中央で分ける。SAH は各軸の重心順で表面積と要素数の積の和を最小化し、深度 64 以降は偏りを避けるため中央で二分する。`Query` は AABB 同士、`Ray` は origin + t × direction（0 ≤ t ≤ maxT、方向は非正規化）と AABB の交差。三角形との交差は利用側が判定する。`Refit` は同じ個数・順序の箱を事前検証し、逆順に境界を更新する。失敗時は元の木を保つ。`Validate` は子の配置と境界の結合結果を確認する。大きな移動を繰り返す場合、再構築との比較が必要。
- **CG30**　`PointTreeMethod::SparseOctree` は点群の外接箱で軸ごとに正規化し、既存の MathBit の MortonEncode3D を使う。深度は 1～21（既定 21）。最大端は最終セル、幅 0 の軸はセル 0 に対応する。空の子と分岐しない上位桁を省略し、同じ符号しかない葉では 8 点を超えても全点を保持する。検索は元の座標で行う。
- **CG31**　`UniformGrid3D::BuildPoints` は粒子向けの Vec3 を double に昇格し、`BuildBoxes` は三角形などの外接箱を登録する。セルは原点基準の floor、負座標も許容する。複数セルから得た同一番号は統合する。`Query` は箱の重なり、`Radius` は点と箱の最短距離で絞る。4096 セルを超える要素やセル番号範囲外の要素は別リストに保持し、同条件の検索は全探索に切り替える。

**失敗契約**　GeometryResult の InvalidArgument は非有限値、座標・方向の絶対値が 1e140 を超える入力、逆転した箱、零方向、負の半径・maxT、不正な Octree 深度、非正のセル幅、Refit の個数不一致。座標上限は SAH の面積と件数の積に余裕を持たせるため。要素数が UINT32_MAX / 2 を超える場合は CapacityExceeded とし、子番号の桁あふれを防ぐ。

**既存機能との境界**　Physics の DynamicAABBTree は動的な衝突候補用、StaticMeshTriangleBVH はローカル空間で三角形を最長軸で分け、静的メッシュのキャッシュを持つ。LongRangeOctree 等は長距離相互作用用。Fluid と SoftBody の粒子グリッドは既に ParticleSpatialHashGrid を共有し、バケットの再利用と近傍の事前計算がある。SoftBodyTriangleSpatialHashGrid はトポロジーと作業領域をキャッシュする。これらの更新経路は維持し、比較用のテストと計測だけが Physics を参照する。Geometry から Physics・Renderer への依存は追加していない。

**検証**　MSVC Release x64 の Foundation と Geometry 8 系統が成功。`Root/Tests/GeometrySpatialTests.cpp` と `GeometrySpatialBenchmarks.cpp` を `scripts/test-windows-math.ps1` に登録した。Stage 7 のテストは /WX /fp:strict でも成功。全探索と比較し、偏った分布、重複、同距離、最大深度、閉境界、平行 Ray、Refit 前後の包含と失敗時の保持、巨大な箱を確認した。516 粒子の全点を中心に調べ、Physics の候補に取りこぼし・重複はなかった。

**計測**　Windows x64、MSVC /O2 /DNDEBUG、mt19937 seed 31、各軸 −10～10 の一様分布。初回を除く 11 回の中央値（µs）、検索は先頭 256 点を中心とした合計。点は k = 8 と半径 0.5、箱は半幅 0.1、検索箱は半幅 0.5、Ray は +X 方向で maxT = 20。Grid のセル幅は 0.5。メモリは 10 万件の保持配列の容量（Grid は要素と登録番号、ハッシュ管理領域を除く）で、構築中のピークは未測定。

| 索引 | 構築 1千 / 1万 / 10万 | 10万 kNN / 半径 | 10万 AABB / Ray | 10万 Refit | 保持 bytes |
|---|---:|---:|---:|---:|---:|
| KD-Tree | 180.3 / 2687.7 / 33441.4 | 1017.8 / 855.8 | — | — | 6732640 |
| 疎 Octree | 180.2 / 1841.4 / 21522.6 | 1243.1 / 1106.3 | — | — | 6732640 |
| SAH | 1627.5 / 25640.8 / 400157.6 | — | 810.8 / 867.5 | 2642.2 | 12799936 |
| LBVH | 164.7 / 1688.5 / 20198.5 | — | 842.8 / 799.1 | 2120.5 | 12799936 |
| Uniform Grid | 159.6 / 1850.9 / 20426.8 | — / 696.5 | — | — | 7231980 |

10 万件の構築 p10～p90 は SAH 392283.4～401927.6 µs、LBVH 19835.9～21066.7 µs。今回の分布では検索時間の差に比べ構築時間の差が大きく、LBVH を既定とした。点群で検索を繰り返す場合は KD-Tree が有利だった。

**Physics の比較**　同じ計測コードで基準コミット 59e49715 の Physics ソースを別途ビルド。下表は基準 / 今回の中央値（µs）。Physics 本体に差分はなく、両ビルドで候補数が一致した。1 万粒子では事前準備に 3989.2 / 3975.1 µs を費やす。10 万粒子では占有セル 50684 × 27 が既存の上限 1048576 を超えるため通常検索に戻る。Physics の検索はバッファ再利用やコールバックで、Geometry の戻り値生成・ソートとはコストが異なる。シミュレーション全体のフレーム時間は未検証。

| ケース | 1 万件 | 10 万件 |
|---|---:|---:|
| StaticMeshTriangleBVH 構築 | 2580.3 / 2563.8 | 34149.3 / 33595.9 |
| StaticMeshTriangleBVH AABB | 130.2 / 129.8 | 405.8 / 400.5 |
| ParticleSpatialHashGrid 再構築 | 199.4 / 196.9 | 3168.0 / 3019.4 |
| ParticleSpatialHashGrid 距離判定込み検索 | 29.7 / 30.5 | 461.1 / 453.4 |

### Stage 8 — 3D Delaunay

#### CG32 — Tetrahedral Connectivity

- [x] 実装: 4頂点・4面隣接、向き、境界抽出、局所cavity。
- [x] テスト・完了条件: 正体積、共有面の逆向き、面の出現回数、境界閉性。
- [x] API文書、失敗契約、回帰テスト、計測結果を登録。

#### CG33 — Bowyer–Watson 3D

- [x] 実装: Orient3D/InSphere、cavity、点位置探索、外部点・共球処理。
- [x] テスト・完了条件: 空球条件、凸包体積一致、重複・共面・共球ケース。
- [x] API文書、失敗契約、回帰テスト、計測結果を登録。

#### CG34 — Tetrahedral Flips

- [x] 実装: 2–3/3–2、必要に応じ4–4、合法性・局所品質。
- [x] テスト・完了条件: 正体積、境界・総体積保存、反転禁止、flip不能を明示。
- [x] API文書、失敗契約、回帰テスト、計測結果を登録。

#### CG35 — PLC Boundary Recovery

- [x] 実装: 面・辺の回復、Steiner点、制約付き四面体化、領域分類（CG53依存）。
- [x] テスト・完了条件: 凹形状・穴、全境界保持、内部外部混入なし。
- [x] API文書、失敗契約、回帰テスト、計測結果を登録。

#### CG36 — Tetrahedral Refinement

- [x] 実装: radius-edge、二面角、サイズ場、境界保護、Steiner点上限。
- [x] テスト・完了条件: 品質分布・体積・境界誤差を計測、未達を明示。
- [x] API文書、失敗契約、回帰テスト、計測結果を登録。

#### CG37 — Sliver Improvement

- [x] 実装: 局所flip、頂点移動、重み付きsliver exudationはCG41後。
- [x] テスト・完了条件: 最小二面角・scaled Jacobian改善、反転・境界逸脱なし。
- [x] API文書、失敗契約、回帰テスト、計測結果を登録。

#### Stage 8 実装記録

公開 API は `Root/Root/Raven/Geometry/Tetrahedral/Tetrahedral3D.h`、実装は同名の .cpp（Raven.Foundation、Raven::geometry）。座標は double、右手系で det[b−a,c−a,d−a] > 0 を正とする。TetMesh は点・セル・隣接・外向き境界面を所有する。添字はそのメッシュ内でのみ有効。更新は新しい配列を返し、入力を変更しない。更新 API には構築後に配列を変更していないメッシュを渡す。

- **CG32**　`BuildTetMesh` は正向きの 4 頂点セルから面の頂点集合で隣接を再構築する。スロット i は頂点 i の対面、外側の隣接は UINT32_MAX。同一面の 3 回以上の出現と、対頂点が同じ側にある共有面を拒否する。外皮は AnalyzeTopology で閉性、多様体性、向きの一貫性を調べる。離れたセル同士の幾何的な重なり検査は含まない。
- **CG33**　`BuildDelaunay3D` は NormalizePoints で重複を統合し、初出順の対応表、除去数、Partial を返す。非共面の初期四面体を選び、既存の厳密な Orient3D と InSphere を使う。可視凸包面と競合セル境界の対称差を新しい点と結び、外部点を扱う。共球は既存セル優先。入力順を変えると同じ共球集合の分割が変わり得る。挿入の競合判定は全セル走査。`LocateTet` は境界を含む最初のセル番号、外部なら UINT32_MAX を返す。
- **CG34**　`FlipTets` は局所セル番号を指定し 2→3、3→2、4→4 を行う。局所境界の一致、体積の相対差 1e-10 以内、正向きと全体の接続を検証する。4→4 では合法な候補から最小二面角が大きい方を選ぶ。単独の Flip は Delaunay 性を保証しない。
- **CG35**　`RecoverPlc` の対象は自己交差がなく辺で整合する閉三角形面。重複座標は拒否する。欠落した辺の中点を両面で共有し、辺が揃っても欠落した面には面内点を追加して Delaunay を再構築する。構成点の共線・面内条件を確認し、全制約が回復した時点でセル重心を分類する。内部セルの外皮と分割後の全制約面が一致した場合のみ返す。既定の追加上限は 128 点。任意の PLC についての回復保証、自己交差修復、開いた内部仕切り面の処理はない。
- **CG53 の先行範囲**　`ClassifyClosedSurface` は Stage 7 の BoxBvh3D で候補を抽出し、共面かつ射影三角形上なら Boundary、それ以外は Ray Parity で Inside / Outside を返す。入れ子は偶奇で判定する。共有辺や頂点を通る場合は最大 32 方向までやり直す。開曲面は拒否する。Generalized Winding Number と開曲面の曖昧性評価は未実装。
- **CG36**　`RefineTets` は外接球半径 / 最短辺長、最小二面角（rad）、セル重心で評価する最大辺長（座標と同単位）を比較する。目標から最も外れたセルの最長辺を共有する全セルを二分する。境界辺の中点は共線性を確認し、置換前後の体積を照合する。既定は半径辺比 2、角度 0、サイズ制限なし、追加点 128。二分後の空球条件や品質の単調改善は保証しない。
- **CG37**　`ImproveSlivers` は局所 Flip と内部頂点の一環近傍平均への移動を比較する。外皮の頂点は固定し、体積・正向きを維持したうえで最小二面角と最小 scaled Jacobian の両方を下げず、少なくとも一方が改善する候補を採用する。既定上限は 32 更新。候補ごとに接続を再構築するため大きなメッシュでは高コスト。重み付き exudation は CG41 後。

**失敗契約**　GeometryResult のエラーは非有限値、添字範囲外、退化・非正体積、閉性・向きの破綻などを表す。共面点群は DegenerateElement、適用不能な Flip は InvalidArgument、PLC の追加点上限は CapacityExceeded。厳密述語と double の体積・構成座標は区別し、境界回復を確認できない結果は公開しない。CG36/37 は最後に検証済みのメッシュを返すため、成功値でも m_Stop を確認する。TargetReached のみ目標達成。PointLimit、IterationLimit、Stalled は未達。

**検証**　`Root/Tests/GeometryTetrahedralTests.cpp` と `GeometryTetrahedralBenchmarks.cpp` を `scripts/test-windows-math.ps1` に登録。MSVC Release x64 の Foundation と Geometry 9 系統が成功。Stage 8 のテストは依存ソースを含む /WX /fp:strict でも成功。乱数 26 点 × 8 組、立方体の共球、面上・辺上・内部の追加点について全点の重み 0 の power test と既存凸包の体積で照合した。3 種類の Flip、非凸な置換の拒否、凹形状（体積 20/3）、中空立方体（体積 56）、空洞の点位置、境界点、開曲面、品質未達の停止を検証した。

**計測**　Windows x64、MSVC Release /O2 /DNDEBUG。mt19937 seed 33、各軸 −1～1 の一様乱数。初回を除く 11 回、単位 µs。128 点は 662 セル、境界 76 面。

| 対象 | p10 | 中央値 | p90 |
|---|---:|---:|---:|
| CG32 接続再構築 662 セル | 519.6 | 523.7 | 526.7 |
| CG33 128 点 | 6814.7 | 6867.5 | 7051.2 |
| CG33 1000 点 | 199914.3 | 200523.9 | 204223.0 |
| 原点の位置検索 662 セル | 21.9 | 22.1 | 22.2 |
| CG34 2→3 | 17.6 | 18.0 | 19.8 |
| CG35 凹形状 9 点 14 面 | 599.0 | 608.8 | 664.0 |
| CG53 同形状 1 点、BVH 構築込み | 15.7 | 16.0 | 17.2 |
| CG36 最大辺長 1.01 | 35.6 | 36.6 | 39.7 |
| CG37 内点 1 個 | 78.8 | 79.5 | 81.9 |

原点と 3 単位軸端からなる四面体で計測。下表はセルごとの値の最小 / 上側中央値。全ケースで総体積 1/6、境界頂点から元の最寄り支持平面までの最大距離は 0。CG36 のサイズ目標達成時には角度が低下した。CG37 は別の入力で、初期内点は (0.25, 0.25, 0.001)。

| 処理 | セル数 | 最小二面角（度） | 最小 scaled Jacobian |
|---|---:|---:|---:|
| CG36 前 | 1 | 54.7356 / 54.7356 | 0.707107 / 0.707107 |
| CG36 後 | 6 | 35.2644 / 45.0000 | 0.408248 / 0.577350 |
| CG37 前 | 4 | 0.1621 / 25.2689 | 0.001265 / 0.235912 |
| CG37 後 | 4 | 19.4712 / 35.2644 | 0.213201 / 0.301511 |

### Stage 9 — 3D Voronoi

#### CG38 — 3D Dual Construction

- [x] 実装: 四面体外心、双対辺・面・セル、無限構造。
- [x] テスト・完了条件: 双対接続、等距離、共球退化を検証。
- [x] API文書、失敗契約、回帰テスト、計測結果を登録。

#### CG39 — Polyhedron Clipping

- [x] 実装: CG06を再利用、セル面ID・隣接site、堅牢なcap。
- [x] テスト・完了条件: 閉多面体、面の対応、体積・重心の既知解。
- [x] API文書、失敗契約、回帰テスト、計測結果を登録。

#### CG40 — Bounded 3D Voronoi

- [x] 実装: 凸領域内のセル、近傍探索による加速、凹領域は後続Boolean/分割。
- [x] テスト・完了条件: セル体積和、非重複、powerなしの最近傍条件。
- [x] API文書、失敗契約、回帰テスト、計測結果を登録。

#### CG41 — 3D Regular / Power Diagram

- [x] 実装: weighted InSphere、regular tetrahedralization、重み付き半空間。
- [x] テスト・完了条件: hidden site、空power sphere、体積和、等重み一致。
- [x] API文書、失敗契約、回帰テスト、計測結果を登録。

#### Stage 9 実装記録

Raven.Foundation の `Raven::geometry` に追加した。公開 API は `Root/Root/Raven/Geometry/Voronoi/Voronoi3D.h` と `Weighted/RegularTriangulation3D.h`。座標は double、面は外向きで外側から見て反時計回り。入力配列は呼び出し中だけ参照し、出力は座標・接続・面の出所を所有する。添字はそれぞれの出力内で有効。失敗時は GeometryResult のエラーだけを返す。

- **CG38**　`ComputeVoronoi3D` は Stage 8 の BuildDelaunay3D の未変更の出力を受け取る。四面体外心が双対頂点、三角形が双対辺、元の辺が双対面、点がセルに対応する。共球の隣接四面体は重み 0 の ExactPowerTest3D で判定し同じ頂点にまとめる。凸包の面は m_End = UINT32_MAX の単位半直線。同じ外心と支持平面を持つ半直線を統合し、面積のない対角線の双対を除く。面の辺番号は閉路または両端が半直線の鎖の順。セル番号は重複統合後の点番号で、入力との対応は DelaunayVolume の m_InputToVertex に従う。
- **CG39**　`MakeRegionCell3D` は未使用頂点のない単一の閉凸多面体を検証する。`ClipCell3D` は CG06 の ClipConvexPolyhedron を使い、平面 (a,b,c) の Orient3D ≤ 0 側を残す。元の面は m_RegionFace、切り口は指定された m_Neighbor を継承し、使わない欄は UINT32_MAX。基準頂点からの符号付き四面体体積で重心を積分する。体積 0 の接触だけなら空セルとし重心は使わない。
- **CG40**　`ComputeBoundedVoronoi3D` は入力順にセルを構築する。全点の立体的な四面体化を必要としないので 1 点・共線・共面でも使える。既定は Stage 7 の KD-Tree で近い順に最大 16 件から始め、必要な場合だけ候補数を倍増する。現在の凸セルの頂点から site までの最大距離を R とすると、距離 2R を超える相手はセルを縮めない。AllPairs は同じ距離順で打ち切りを無効にする。m_ClipCount は切断を試みた回数で、形が変わらなかった場合も含む。
- **CG41**　`BuildRegular3D` は既存 Bowyer–Watson の点挿入を共用し、重み付き空球条件を ExactPowerTest3D で判定する。最終分割に現れない点は m_IsHidden。頂点番号は入力順を保つ。`ComputePowerDiagram3D` は power = |x − p|² − w が最小になる半空間を残す。重みは長さの二乗単位。探索距離上限は R + √(R² + 最大重み − 自身の重み)。同一座標は最大重み、同重みなら先頭が優先される。領域外で空になったセルと、分割に現れない点は区別する。

**失敗契約と数値上の制限**　非有限な site・重みは NonFiniteInput、不正な領域や重み数は InvalidArgument。四面体化には非共面の点が必要。外心や二等分面の構成に失敗した場合は DegenerateElement などのエラーを返す。厳密符号を使う判定と、double に丸める外心・切断位置は別扱い。両セルで同じ二等分面の 3 点を使い、向きだけを逆にする。基底は 2 の累乗で拡大し、重みでずらす座標は除算残差の小さい軸を優先する。最終的な閉性、隣接先の対応、領域体積に対する体積和の相対誤差 1e-9 以内を検査し、不整合は BrokenConnectivity とする。隣接セルは別々に切り取るため共有面の頂点のビット単位の一致は保証しない。凹領域、Fracture の実行時統合、3D CVT、重み付き sliver exudation は対象外。

**検証**　`Root/Tests/GeometryVoronoi3DTests.cpp` と `GeometryVoronoi3DBenchmarks.cpp` を `scripts/test-windows-math.ps1` に登録。単位立方体の共球 8 点で双対頂点 1、半直線 6、面 12、各セル体積 1/8 を確認。3×3×3 格子と遠方の高重み点、重複位置、初期・後発の hidden site、切断面 ID、等重みの四面体とセルの一致も検証した。seed 41 の 40 点 × 5 組について全組合せ版と比較。全セル頂点で全 site に対する power 半空間条件を検査し、凸性からセル内部の非重複を確認した。 MSVC Release x64 で Foundation のビルドが成功。既存 Geometry 9 系統の基準テスト後、変更対象の Stage 8 と Stage 9 を Release および /WX /fp:strict で再検証し、両方とも成功した。

**計測**　Windows x64、MSVC Release /O2 /DNDEBUG、mt19937 seed 40。単位立方体の一様乱数点、重みは [0, 0.05]。初回を除く 11 回、単位 µs。CG38 は四面体化を除く。CG39 は立方体を半分に切る 1 回。CG40 と CG41 の有界セルは領域検証と索引構築を含む。

| 対象 | 点数 | 切断試行 | p10 | 中央値 | p90 |
|---|---:|---:|---:|---:|---:|
| CG38 双対（128 セル） | 32 | — | 393.9 | 401.6 | 410.2 |
| CG38 双対（700 セル） | 128 | — | 2286.0 | 2332.2 | 2390.4 |
| CG39 切断 | — | 1 | 8.1 | 8.2 | 9.2 |
| CG40 全組合せ | 32 | 992 | 3497.7 | 3543.9 | 3701.9 |
| CG40 KD-Tree | 32 | 705 | 3204.9 | 3232.4 | 3256.7 |
| CG40 全組合せ | 128 | 16256 | 40967.9 | 41162.4 | 44580.9 |
| CG40 KD-Tree | 128 | 3775 | 18185.7 | 18304.4 | 18760.0 |
| CG41 四面体化 | 32 | — | 660.9 | 664.1 | 706.9 |
| CG41 四面体化 | 128 | — | 7118.0 | 7135.4 | 7150.3 |
| CG41 全組合せ | 32 | 964 | 3434.8 | 3453.2 | 3478.8 |
| CG41 KD-Tree | 32 | 715 | 3219.9 | 3333.7 | 5405.3 |
| CG41 全組合せ | 128 | 14592 | 37311.1 | 37467.3 | 37709.3 |
| CG41 KD-Tree | 128 | 4227 | 19622.8 | 19822.2 | 20072.3 |

今回の 128 点では通常・重み付きとも探索の絞り込みが有効だった。重みの幅や領域に対する点の配置によっては打ち切りが効かず、全点に近い探索になる。

### Stage 10 — Volumetric Meshing

#### CG42 — Primitive Tetra Mesh

- [x] 実装: Box/Sphere/Cylinder、規則格子・境界適合、品質評価。
- [x] テスト・完了条件: 正体積、閉境界、解析体積との誤差、解像度収束。
- [x] API文書、失敗契約、回帰テスト、計測結果を登録。

#### CG43 — Iso-Surface Stuffing

- [x] 実装: BCC格子、符号場、境界スナップ、局所テンプレート（CG54依存）。
- [x] テスト・完了条件: 境界誤差、正体積、品質分布、薄い形状の限界。
- [x] API文書、失敗契約、回帰テスト、計測結果を登録。

#### CG44 — Advancing Front / Octree Meshing

- [x] 実装: 比較拡張、境界からの生成・階層サイズ場。
- [x] テスト・完了条件: 空洞・重複・不整合なし、停止失敗を明示。
- [x] API文書、失敗契約、回帰テスト、計測結果を登録。

#### CG45 — TetWild / fTetWild研究

- [x] 実装: 許容包絡・局所操作・エネルギー最適化、実装または外部連携を別途承認。
- [x] テスト・完了条件: dirty meshの成功率、境界誤差、品質、ライセンス確認。
- [x] API文書、失敗契約、回帰テスト、計測結果を登録。

#### CG46 — Volume Mesh Asset Pipeline

- [x] 実装: 入力検証、単位、材料領域、境界抽出、barycentric binding、シリアライズ。
- [x] テスト・完了条件: Flesh/FEMへの受け渡し、再読込、質量・体積整合。
- [x] API文書、失敗契約、回帰テスト、計測結果を登録。

#### Stage 10 実装記録

公開 API は `Raven/Geometry/Volumetric/Volumetric.h`。CPU の倍精度計算で、生成結果を既存の `BuildTetMesh` に通す。非正体積、重複セル、開境界や接続の矛盾を検出した場合は GeometryResult の失敗を返す。全セル間の幾何的な交差検査は行わない。

- CG42　`MeshPrimitive` は原点中心の半寸法を受け、各立方体を共通の対角線規則で 6 分割する。球は XYZ、Z 軸円柱は XY の半寸法を揃え、同心殻へ写す。各軸 1～32 分割。境界頂点が曲面上にあり、三角形内部は線形近似。品質には既存の `EvaluateTetrahedronQuality` を使う。
- CG54 先行分　`PrimitiveDistance` と `SurfaceDistance` は内側負、境界ゼロ。後者は閉曲面の偶奇判定と全三角形の最近接点を使用する。開いた入力は拒否する。`SampleField` は正の等方間隔で格子点と体心を標本化する。非有限値は拒否。箱内外の解析距離、球の格子補間と境界誤差の収束を検査。Physics の GPU 用 SDF には依存しない。
- CG43　`StuffSurface` は 2～32 分割。共有辺の切断順と交点を共有し、絶対距離が格子幅の指定割合以内ならゼロとして扱う。既定 0.05、範囲 [0, 0.5)。外周格子点と外周セル体心に正の余白が必要。負の標本が残らなければ EmptyInput。幅 0.02 の層は間隔 1 で検出できない例がある。複数形状の一部だけが消える場合や薄い隙間が閉じる場合もある。最小二面角の保証はない。
- CG44　`AdvanceFront` は外向き閉曲面から単一の核へ進める比較実装。核の内外、各面からの可視性、立体角の総和を検査する。任意の凹形状や空洞は対象外。サイズ関数を指定すると深さ 6 以下の八分木の葉をセル重心で照会し、共有辺を一括細分する。正の有限な目標長が必要。結果の m_Stop が TargetReached の場合だけ達成。PointLimit や Stalled のときは途中の有効メッシュを返す。辺長 2 の箱では 22 セル、体積 8、0.221 ms。追加点上限 0 の停止も検査。
- CG45　[原論文](https://doi.org/10.1145/3197517.3201353) の許容包絡と [高速版](https://doi.org/10.1145/3386569.3392385) の逐次挿入・最適化を調査。[TetWild](https://github.com/Yixin-Hu/TetWild) は MPL-2.0 に加え GPL の CGAL コードを含み、[fTetWild](https://github.com/wildmeshing/fTetWild) は MPL-2.0 を掲示。外部コードの導入・再配布は行わない。将来の連携には依存先を含む再確認が必要。
  Raven の研究用 `MeshEnvelope` は許容距離内の代表点への溶接と重複・頂点縮退面の除去を行い、変更時は Partial と件数を返す。対応する残存面上では重心座標を保つと移動距離は最大頂点変位以下。除去面や任意の自己交差を含む全体への保証はない。境界を固定して核を座標降下で動かし、各セルの最小 scaled Jacobian の逆数の平均が減少する場合だけ更新する。箱の重複面、縮退面、0.001 のずれは成功し、欠損面は拒否。合成 4 例中 3 例で成功、許容幅 0.002、最大変位 0.001、エネルギー 1.9903 → 1.7327。一般の dirty mesh に対する成功率は未評価。
- CG46　`VolumeAsset` は元単位の位置・バインド点、1 単位のメートル換算値、セル別材料番号、密度 kg/m³ を所有。`BuildVolumeRestData` が SI 単位の静止形状・境界・節点集中質量・セル番号と重心座標を独立所有する形に変換する。範囲外の材料・バインド、無効な倍率や質量を拒否。`EncodeVolume` / `DecodeVolume` の RVT1 は little endian、各配列最大 100 万件。件数と全長を照合し派生情報を再構築する。辺長 2 cm、等体積の 2 材料（1000、2000 kg/m³）、1 点のバインドは 380 bytes。再読込後の体積 8×10⁻⁶ m³、質量 0.012 kg、バインド位置の再構成を確認。Flesh/FEM は受け渡しデータまでで、実ソルバーの時間発展は未検証。

`scripts/test-windows-math.ps1` に GeometryVolumetricTests と GeometryVolumetricBenchmarks を登録。MSVC Release x64 の Foundation、既存 Geometry 10 系統、追加テスト（通常と /WX /fp:strict）に成功。下表は単位半径、箱・円柱の高さ 2。時間は品質集計を除く単回の参考値。J は各セルの最小 scaled Jacobian。境界誤差は頂点における絶対 SDF の最大値。

| 生成法 | 分割 | セル | 体積 | 境界誤差 | J 最小 / 10% / 中央 | ms |
|---|---:|---:|---:|---:|---|---:|
| 箱 | 8 | 3072 | 8 | 0 | 0.57735 / 0.57735 / 0.57735 | 2.618 |
| 球 | 4 | 384 | 3.8907083 | <1e-12 | 0.06016 / 0.14104 / 0.42288 | 0.360 |
| 球 | 8 | 3072 | 4.1103745 | <1e-12 | 0.01272 / 0.15087 / 0.39997 | 2.558 |
| 円柱 | 4 | 384 | 6.1075309 | <1e-12 | 0.09587 / 0.26857 / 0.50000 | 0.369 |
| 円柱 | 8 | 3072 | 6.2381830 | <1e-12 | 0.03706 / 0.28923 / 0.49646 | 2.580 |
| BCC 球 | 8 | 2448 | 4.0471498 | 0.0117748 | 0.01686 / 0.07364 / 0.41389 | 3.210 |
| BCC 球 | 16 | 12792 | 4.1576765 | 0.0053567 | 0.00543 / 0.11553 / 0.87368 | 16.242 |

体積誤差が減少しても最悪要素の J は低下した。FEM 利用時は個別の品質判定が必要。

### Stage 11 — Geometry Processing

#### CG47 — Mesh Local Operations

- [x] 実装: edge split/collapse/flip、属性転送、link condition。
- [x] テスト・完了条件: manifold・境界・向き・属性維持、失敗時ロールバック。
- [x] API文書、失敗契約、回帰テスト、計測結果を登録。

#### CG48 — Smoothing

- [x] 実装: Laplacian/Taubin、cotangent、固定境界、反転防止。
- [x] テスト・完了条件: ノイズ低減、体積変化・反転数・境界誤差を測定。
- [x] API文書、失敗契約、回帰テスト、計測結果を登録。

#### CG49 — QEM Simplification

- [x] 実装: Garland–Heckbert、priority queue、境界・属性制約。
- [x] テスト・完了条件: 目標面数、Hausdorff近似誤差、位相・属性検証。
- [x] API文書、失敗契約、回帰テスト、計測結果を登録。

#### CG50 — Remeshing

- [x] 実装: isotropic split/collapse/flip/relax/project、anisotropicは拡張。
- [x] テスト・完了条件: 辺長・角度分布、表面誤差、境界・特徴維持。
- [x] API文書、失敗契約、回帰テスト、計測結果を登録。

#### CG51 — ARAP Deformation

- [x] 実装: local rotation / global sparse solve、拘束、既存Polar/PCG利用。
- [x] テスト・完了条件: 剛体変換再現、エネルギー、拘束誤差、反転診断。
- [x] API文書、失敗契約、回帰テスト、計測結果を登録。

#### CG52 — Generalized Coordinates

- [x] 実装: Mean Value/Harmonic Coordinates、cage binding。
- [x] テスト・完了条件: partition of unity、線形再現、境界・特異入力。
- [x] API文書、失敗契約、回帰テスト、計測結果を登録。

#### Stage 11 実装記録

公開 API は `Raven/Geometry/Processing/SurfaceProcessing.h`。三角形の頂点番号は 0 始まり、位置は倍精度、長さは入力座標の単位。各操作は入力を変更せず、結果の配列は独立して所有する。向きが一貫した多様体を対象にし、範囲外の添字、孤立頂点、重複面、面積ゼロ、非有限値、不整合な属性を拒否する。失敗時は GeometryResult のエラーを返す。自己交差の全組合せ検査は行わない。

- **CG47**　`EditSurface` は辺の中点分割・中点縮約・内部辺反転に対応。縮約時は指定した第 2 頂点を取り除き、後続の添字を詰める。共通隣接頂点と対頂点を照合し、編集後に重複面、面法線、成分数、境界ループ数、Euler 標数を検査する。境界・指定特徴線の端点は縮約しない。特徴線の分割時は子辺を登録。頂点スカラーは線形補間し、離散ラベルの異なる両端は結合しない。面ごとの UV シームなどは対象外。
- **CG48**　`SmoothSurface` は一様 Laplacian、Taubin（0.5、−0.53）、余接重みを選択可能。境界・特徴頂点を固定し、異なるラベル間では平均しない。余接重み総和が非正なら移動しない。法線反転時は変位を半減し、12 回試しても失敗した更新は破棄する。体積保存は保証しない。
- **CG49**　`SimplifySurface` は元の面の平面二次形式を頂点に累積する Garland–Heckbert QEM。辺上で誤差を最小化し、同じ比率でスカラーを補間。縮約後は添字に合わせて優先キューを再構築する。目標を下回る縮約を避け、制約で停止した際は m_Reached を確認する。
- **CG50**　`RemeshSurface` は目標長の 4/3 を超える辺を分割し、0.8 未満の辺の縮約と次数改善の反転を試す。更新回数の上限は位相操作のみに適用する。最後に緩和と元の三角形への最近点投影を行う。全辺が範囲内なら m_Reached が真。鋭い稜線は m_Features に明示する。投影は全三角形探索で近接した別シートに移る可能性がある。異方性は未実装。
- **CG51**　`DeformArap` は一様辺重み。各成分に少なくとも 1 点の位置拘束が必要。重複拘束は拒否。局所回転は ClosestRotation、大域位置は固定行・列を消去した SparseMatrix と Jacobi 前処理付き SolveMatrixFreePCG で解く。外側は指定回数、内側は相対許容値 1e-10。PCG の未収束は BrokenConnectivity と外側反復番号を返す。m_Energy は各反復のエネルギー。m_NormalReversals は元の法線との内積が非正の面数で、大きな剛体回転でも増え得る。
- **CG52**　`MeanValueBinding` は閉三角形ケージの球面積分、境界上は最近接面の重心座標を使う。`HarmonicBinding` は正の四面体メッシュの一次有限要素剛性行列から随伴問題を 1 回解く。内部節点の出力係数はゼロ。外部点や特異入力は拒否する。`ApplyBinding` には元と同じ頂点順の変形後位置を渡す。

**検証**　`scripts/test-windows-math.ps1` に GeometryProcessingTests と GeometryProcessingBenchmarks を登録。MSVC Release x64 の Foundation ビルド、既存 Geometry 11 系統、新規テスト（通常と /WX /fp:strict）が成功。局所操作の失敗時の入力保持、ラベル制約、非多様体拒否、対角線の特徴指定、境界座標、剛体変換、ケージ外・縮退入力を含む。以下は小規模合成例での単回計測。

| 項目 | 結果 |
|---|---|
| CG47 | 単位正八面体の同一辺を元入力から 100 回分割して 2.1059 ms |
| CG48 | 高さ 0.25 の正方形中央点は 1 回で Laplacian 0.125、Taubin 0.19125、余接 0.125。境界誤差 0。正八面体の体積比は順に 0.125、0.447697、0.125、法線反転はいずれも 0 |
| CG49 | 正八面体 8 → 6 面、近似 Hausdorff 距離 0.6324555。2 面を指定した場合は 4 面で停止 |
| CG50 | 特徴指定した正方形は目標長 1.6 の範囲に到達。特徴指定なしの正八面体は目標長 0.95、上限 32、24 更新で未達。辺長の最小・中央値・最大 0.51971 / 0.76017 / 1.16321、角度 39.8710 / 56.7385 / 89.7050 度、近似距離 0.6997928 |
| CG51 | 正八面体の 5 頂点に並進を指定。20 反復でエネルギー 0.04801983 → 3.38e-14、拘束誤差 0、法線反転 0 |
| CG52 | 正八面体内 (0.1, 0.2, 0.3) で平均値座標の総和誤差 2.22e-16、線形再現誤差 7.97e-17。中心節点を含む 8 四面体の調和座標ではともに 0 |

近似距離は両方向で各頂点・面重心から相手側三角形集合までの距離の最大値。連続面の厳密な上界ではない。大規模メッシュの速度・誤差は未検証。

### Stage 12 — Implicit Geometry

#### CG53 — Inside / Outside

Stage 8 で閉曲面の Ray Parity・境界判定・BVH を先行実装。Stage 12 で巻き数と開曲面の分類を追加。

- [x] 実装: ray parity、Generalized Winding Number、BVH加速、開曲面の曖昧性。
- [x] テスト・完了条件: 閉形状の既知解、向き・穴・表面点・開曲面分類。
- [x] API文書、失敗契約、回帰テスト、計測結果を登録。

#### CG54 — Signed Distance Field

Stage 10 の実装記録に CPU 版の適用条件・検証結果を記載。

- [x] 実装: 解析SDF、mesh closest point、符号、grid sampling。
- [x] テスト・完了条件: 解析距離比較、符号、格子解像度収束。
- [x] API文書、失敗契約、回帰テスト、計測結果を登録。

#### CG55 — Distance Propagation

- [x] 実装: Fast Marching/Fast Sweeping、Eikonal離散化。
- [x] テスト・完了条件: 解析距離、勾配ノルム、境界条件・収束。
- [x] API文書、失敗契約、回帰テスト、計測結果を登録。

#### CG56 — Mesh Boolean

- [x] 実装: 交差線構築、面分割、分類・再結合、coplanar処理。
- [x] テスト・完了条件: union/intersection/differenceの体積、閉性、接触退化。
- [x] API文書、失敗契約、回帰テスト、計測結果を登録。

#### CG57 — Marching Cubes

- [x] 実装: 曖昧ケース解消、共有辺頂点、法線。
- [x] テスト・完了条件: 球・トーラス、亀裂なし、向き・収束。
- [x] API文書、失敗契約、回帰テスト、計測結果を登録。

#### CG58 — Dual Contouring

- [x] 実装: Hermite data、QEF、特徴保存、Octree拡張。
- [x] テスト・完了条件: 鋭角形状、QEF残差、manifold条件・亀裂検証。
- [x] API文書、失敗契約、回帰テスト、計測結果を登録。

#### CG59 — Poisson Surface Reconstruction

- [x] 実装: 向き付き点群、疎PDE、境界条件、等値面抽出（研究拡張）。
- [x] テスト・完了条件: ノイズ・欠損入力、表面誤差、解像度・計算量。
- [x] API文書、失敗契約、回帰テスト、計測結果を登録。

#### Stage 12 実装記録

公開 API は `Raven/Geometry/Implicit/ImplicitGeometry.h`。倍精度の CPU 処理。入力は変更せず、結果が位置、三角形、法線などの配列を所有する。長さと許容幅は入力座標の単位。失敗時は GeometryResult のエラーを返す。生成面の検査には AnalyzeTopology を使い、向きの不一致・開境界・非多様体・退化面を拒否する。全三角形間の自己交差検査は行わない。

- **CG53**　`QueryRegion` は閉曲面に既存の BVH と ray parity を使い、別途全三角形の符号付き立体角から巻き数を計算する。全体の向きを反転しても偶奇分類は同じで巻き数の符号が反転する。開曲面は表面点以外を Ambiguous とし、表面点の巻き数欄は規約上 0。BVH は呼び出しごとに構築する。
- **CG54**　Stage 10 の SurfaceDistance と PrimitiveDistance、SampleField を再利用。FieldGrid の X 最速の格子点を読み、体心値は等値面抽出に使用しない。内部は負、外周は正。格子点がゼロのときは格子幅の 1e-7 倍を正側に加えて交点の重複を避ける。
- **CG55**　`PropagateDistance` は 1～64 分割の等方格子。DistanceGrid の非負有限値は固定、正の無限大は未知。固定点なし、負値、NaN、寸法不整合は拒否する。境界は領域内の片側差分だけを使う。Fast Marching は最小値から確定、Fast Sweeping は 8 方向の走査を繰り返す。両者は同じ一次精度の Eikonal 更新式を使う。走査が分割数 + 1 周を超える場合は CapacityExceeded。
- **CG56**　`MeshBoolean` は閉じた三角形メッシュを相手の支持平面で分割し、共面部は辺の延長線で分離する。各断片の両側を許容幅の 4 倍だけ離して巻き数で分類し、占有が変化する面を外向きに再結合。空集合は空メッシュで成功。辺接触で非多様体となる和は拒否する。位置と面だけを出力し属性転送は行わない。許容幅は既定 1e-9。薄い壁や微小な隙間に対して十分小さい値を指定する。浮動小数点の近似処理で、全支持平面による過分割を伴う。入力 1 面あたり 8192 断片を超える場合は CapacityExceeded。
- **CG57**　`MarchingCubes` は格子辺の交点を共有する。交互符号の面では双線形補間の鞍点により接続を決め、閉ループを個別に三角形分割する。法線は格子差分を補間する。複数ループをセル内部で連結する全ケースの位相保証はない。
- **CG58**　`DualContouring` は交点と指定勾配（省略時は格子差分）から Hermite データを作り、交点重心基準の正則化 QEF を解いてセル内に制限する。m_MaxQefResidual は接平面への最大絶対距離。1 セルに複数のループがある場合は失敗。八分木は 2 の累乗分割で符号が一様な領域を省略し、表面の葉は同一深度に揃える。入力格子は密なままで異なる深度間の面接合は扱わない。
- **CG59**　研究用 `ReconstructPoisson` は外向き法線を持つ点群を三線形に配分し、負の発散を右辺とする 7 点差分の疎行列を Jacobi 前処理付き PCG で解く。外周ゼロ固定、相対許容値 1e-8。標本位置での平均値を等値面として抽出する。4～32 分割。座標は格子単位で各軸 [1, 分割数−1) の範囲に置く。ゼロ法線、空入力、不適切な等値面、未収束は拒否する。格子節点数に比例する疎行列を使用し、計算時間は反復数にも依存する。

**検証**　`scripts/test-windows-math.ps1` に GeometryImplicitTests と GeometryImplicitBenchmarks を登録。MSVC Release x64 の Foundation、既存 Geometry 12 系統、新規テスト（通常と /WX /fp:strict）が成功。以下の時間は単回の参考値。

- 一辺 2 の箱で中心・外部・境界・面の反転・欠損を検査。中心 100 回の判定は 2.07 ms。中心を 1 ずらした箱同士の和・積・差の体積は 12 / 4 / 4。45 度回転した箱との積は 16(√2−1)。面接触、辺接触、同一形状の差も検査。
- 距離伝播は平面からの距離と差分勾配ノルム 1 を誤差 1e-10 未満で確認。下表の距離誤差は単位立方体の原点から対頂点までの距離と √3 の差。球の誤差は単位球に対する出力頂点の最大半径誤差。連続面の Hausdorff 距離ではない。

| 分割 | 距離誤差（両方式） | Marching / Sweeping ms | Marching Cubes 球誤差 | Dual 球誤差 | 最大 QEF 残差 |
|---|---:|---:|---:|---:|---:|
| 8 | 0.168392 | 0.222 / 0.519 | 0.048563 | 0.035922 | 0.004228 |
| 16 | 0.104899 | 1.509 / 3.214 | 0.012147 | 0.010054 | 0.009474 |
| 24 | 0.078473 | 4.987 / 10.059 | 0.005541 | 0.004586 | 0.004886 |

- 球の外向き法線、トーラスの Euler 標数 0、交互符号の共有面の両接続、均一格子と八分木の面数・体積一致を確認。立方体の解析法線で最大 QEF 残差 1e-6 未満、体積誤差 1e-5 未満。
- Poisson の単位球 800 点では 16 → 24 分割で最大半径誤差 0.01686 → 0.01134、時間 7.95 → 32.67 ms。上部を欠損させ半径に振幅 0.02 のノイズを加えた 752 点では誤差 0.07674 → 0.08970、時間 8.49 → 35.31 ms。欠損時は高解像度化だけで精度が向上するとは限らない。実測点群や大規模モデルは未検証。

### Stage 13 — Advanced Geometry / Integration

#### CG60 — Alpha Complex / Shape

- [x] 実装: Delaunay filtration、alpha半径規約、境界抽出。
- [x] テスト・完了条件: alpha増加でcomplex包含、既知形状・退化検証。
- [x] API文書、失敗契約、回帰テスト、計測結果を登録。

#### CG61 — Computational Topology

- [x] 実装: simplicial complex、boundary matrix、Betti数、persistent homology（研究拡張）。
- [x] テスト・完了条件: 境界の境界ゼロ、球・トーラス・連結成分の既知解。
- [x] API文書、失敗契約、回帰テスト、計測結果を登録。

#### CG62 — Semi-discrete Optimal Transport

- [x] 実装: Power Diagram、目標質量、重み最適化、gauge固定。
- [x] テスト・完了条件: 質量残差、総質量保存、勾配・収束・空セル検証。
- [x] API文書、失敗契約、回帰テスト、計測結果を登録。

#### CG63 — Integration / Benchmark

- [x] 実装: Cloth/Flesh/Fracture/SPH/SVG接続、共通Debug表示、回帰・性能比較。
- [x] テスト・完了条件: 用途別受入条件、既存機能回帰、再現可能なログ。
- [x] API文書、失敗契約、回帰テスト、計測結果を登録。

#### Stage 13 実装記録

**CG60–62**　公開 API は `Raven/Geometry/Advanced/AdvancedGeometry.h`。倍精度の CPU 処理で入力は変更しない。

- `BuildAlphaShape` は 3D Delaunay 四面体から頂点・辺・三角形・四面体を列挙する。alpha は入力と同じ長さの半径。最小外接球が空ならその半径を候補とし、上位単体の出現時刻との最小を採る。空球の確認は辺・面ごとに全点を走査する近似計算。共球付近は丸めの影響を受ける。重複は Partial、統合数と入力対応を返す。四面体化できない低次元入力は失敗。`AlphaBoundary` は指定半径以下の四面体で一度だけ使う面を外向きにし、孤立三角形は番号順で残す。孤立辺・頂点は m_Filtration を参照する。
- `ComputeHomology` は頂点番号・非負の出現時刻を持つ 0～3 次元単体を受け、指定半径以下を時刻、次元、頂点列の順に整列する。重複、面の欠落、頂点の反復は拒否する。F₂ 上で疎な境界行列を列簡約し、通常の Betti 数と半開区間 [birth, death) を返す。長さゼロの区間は省略し、対象範囲内で消滅しない区間は無限大とする。研究用で、大きな複体では簡約列の密化に注意。
- `SolveTransport2D` は凸領域・単位面密度でサイトごとの正の目標面積を指定する。面積総和との不一致は失敗。既存の Power Diagram 面積微分、Jacobi 前処理付き PCG、減衰 Newton 法を使用。先頭の重みを 0 に固定し、全セル正で最大絶対残差の減る候補を採用する。初期空セルは EmptyCell、求解・更新失敗は Stalled、上限到達は IterationLimit。いずれも最後の図と残差を返すので、成功判定には m_Stop == Converged を使う。非一様密度と 3D 輸送は対象外。

**CG63**　`Raven/Debug/GeometryIntegration.h` は Runtime 側から Geometry を呼ぶ。入力を参照するのは変換中のみ。共通の DebugGeometry が頂点、三角形、線を所有する。GeometryDebugSvg は斜投影で三角形、頂点、制約辺・近傍線を色分けする。無効な添字を拒否し、GPU と描画コンテキストは不要。既存の実行ループは変更せず、各 API をテストとベンチマークから呼び出す。

| 用途 | 接続・受入条件 |
|---|---|
| Cloth | InspectCloth は SoftBodyCloth の粒子番号から位置を複製。1×1 区画で BL–TR 対角線の 2 面を確認し、不正な粒子番号を拒否 |
| Flesh | PrepareFlesh は VolumeAsset を SI 静止データと外殻に変換。辺長 2 m、密度 2 kg/m³ の箱で 16 kg、内部バインド 1 点 |
| Fracture | PrepareFracture は凸領域を有限 Voronoi セルに分割。空セルと体積和の不一致を拒否。単位立方体を 2 等分して各体積 0.5。材質、接着、破壊判定は含まない |
| SPH | InspectFluid は FluidParticle の位置と半径から無向近傍を一度ずつ出力。格子上の近傍ペア数を全探索・理論値と比較 |
| SVG | InspectSvg は PathElement の明示的な閉輪郭を制約付き三角形に変換。EvenOdd で面積 16 の外周から面積 4 の穴を除外し、開いた線を除いて面積 12、制約辺 8 本 |

**検証と計測**　`scripts/test-windows-math.ps1` に GeometryAdvancedTests、GeometryAdvancedBenchmarks を登録。Foundation と Runtime の MSVC Debug / Release x64 ビルドに成功。既存 Geometry 13 系統は Release で成功。追加テストは MSVC Debug / Release x64、Release /WX /fp:strict、clang-cl AddressSanitizer で成功。正四面体の頂点、辺、球面、充填後の包含関係、重複・共面・共球、境界の境界がゼロであることを確認。球面の Betti 数は (1,0,1,0)、周期格子トーラスは (1,2,1,0)。輸送は単位正方形、目標 (0.1,0.3,0.6) で 4 更新、最大残差 5.80e-11。総面積、中心差分による面積微分、空セル、反復上限も検証した。

固定入力・MSVC Release x64 で 7 回実行。単位 ms、各欄は第 1 四分位 / 中央値 / 第 3 四分位。実行時の benchmarks.log と GeometryAdvancedFracture.svg を出力先で確認できる。

| 処理 | 結果 | 時間 |
|---|---|---|
| Alpha | 単位立方体 8 点、51 単体 | 0.14370 / 0.14390 / 0.14435 |
| Homology | 同じ複体、14 区間 | 0.05790 / 0.05840 / 0.05885 |
| Transport | 3 サイト | 0.03040 / 0.03060 / 0.03075 |
| Fracture と SVG | 4 セル、48 三角形、32 頂点 | 0.39210 / 0.39350 / 0.39525 |
| SPH 512 粒子 | 1344 組 | 木 0.62645 / 0.62900 / 0.63480、全探索 0.24130 / 0.24200 / 0.24260 |
| SPH 1728 粒子 | 4752 組 | 木 2.69320 / 2.69780 / 2.70830、全探索 2.75000 / 2.75790 / 2.92435 |

木の時間は構築とペア配列生成を含み、全探索は件数のみ集計する。小規模では全探索の方が速かった。実行環境や出力量に依存するため一律の切替閾値は設けていない。

**全体の残課題**　Stage 0～13 の実装記録を作成済み。CG00～18 のテスト・文書に関する未チェック 38 項目は過去の記録との照合が必要で、今回の回帰成功だけでは完了扱いにしない。CG44～45 の入力制約、CG50 の辺長未達、CG56 の許容幅、CG58 の異解像度接合、CG59 の欠損耐性は各節を参照。Stage 13 は CPU での用途別変換と診断まで。GPU 実機、実際の時間発展・破壊、エディタ上の表示、100k 規模の性能・ピークメモリ、g++ は未検証。

## 6. 数学的契約・アルゴリズム選定

### 6.1 Delaunay / Voronoi

Delaunay は空円・空球条件を厳密述語で判定する。共円・共球では分割が一意でないため、決定的な規約と不変条件を検証する。2D の基準は Bowyer–Watson、局所操作は Lawson、静的バッチ比較は Guibas–Stolfi。単純な全三角形探索は O(n²) になり得る。効率的な点位置探索とランダム化を伴う2D増分法は期待 O(n log n)、分割統治法は O(n log n)。3D は出力サイズ自体が最悪 O(n²) となるため同じ計算量を約束しない。

Voronoi セルは `V_i = {x | ||x-p_i||² <= ||x-p_j||², all j}`。半空間は `2(p_j-p_i)·x <= ||p_j||²-||p_i||²`。Power Diagram では右辺に `w_i-w_j` を加える。座標の大きさに応じた安定な評価と構成誤差の管理が必要。無限セルと有限クリップ済みセルを型・APIで区別する。Fortune は2D比較方式であり3Dの前提ではない。

### 6.2 Mesh quality

四面体の符号付き体積 `V = det[b-a,c-a,d-a]/6`、radius-edge ratio `R/l_min`、最小二面角、既存 scaled Jacobian、radius ratio `3r/R` を併用する。空球条件だけでは sliver を排除できない。境界誤差と品質のトレードオフを記録し、すべての入力で品質目標が達成可能とは仮定しない。3D制約付き分割では Steiner 点を許容する設計とし、鋭角・薄い領域・非多様体の入力契約を明示する。

### 6.3 CVT / Optimal Transport

CVT エネルギー `E = sum_i integral_{V_i} rho(x)||x-p_i||² dx`。固定領域・正の密度で重心更新を行う。数値積分誤差を含むためエネルギー比較に許容値を設ける。Optimal Transport は重み付きセル質量を目標値に合わせる問題とし、重みの共通加算不変性を除去する。総質量一致と正の目標質量を確認する。

## 7. 依存関係と優先ルート

```text
Math predicates / simplex geometry
  -> CG00–03 -> CG04–06 -> CG07–09 -> CG12–13
                            |            -> CG24–27 (3D CVTはCG40後)
                            -> CG19–23 -> Cloth / SVG
  -> CG28–31 (必要な探索器を先行)
  -> CG32 -> CG42 -> Flesh primitive demo
          -> CG33–34 -> CG35–37 -> CG46 -> arbitrary Flesh / FEM
                         ^             ^
                         CG53          CG43 (CG54依存)
          -> CG38–40 -> Fracture geometry
  -> CG16–18 -> CG41 -> weighted sliver improvement / CG62
  -> CG47–52 / CG53–59 -> geometry processing / implicit assets
  -> CG60–63 -> advanced integration
```

推奨: CG00から開始し、2D基準分割と双対の完成後、Fleshを優先するなら CG32・CG42 に進む。CG10、CG14、CG17–18、CG27、CG44–45、CG59、CG61–62 は比較・研究拡張として後回しにできる。CG53/54 は番号にかかわらず体積メッシュ生成の前に必要範囲を実装する。CG28–31 も必要な時点で先行可能。

| Milestone | 受入条件 |
|---|---|
| M0 | CG00–03: 接続・検証基盤 |
| M1 | CG04–09,12–13: 2D Delaunay/Voronoi基準実装 |
| M2 | CG19–25: 境界付き2Dメッシュ・点群 |
| M3 | CG32,42: プリミティブ体積メッシュとFlesh接続 |
| M4 | CG33–37,53,46: 境界適合四面体化（品質未達は明示） |
| M5 | CG38–40: 有界3D Voronoiと破片形状 |
| M6 | CG47–58の必要範囲: 形状処理・SDF・再構築 |
| M7 | CG63: 用途別統合・性能回帰 |

## 8. 共通テスト・計測

- 独立参照: 小規模全探索、厳密有理数、解析形状。CGAL等は利用可能かつライセンス確認済みの場合に外部比較として使用。
- 入力群: 空・1点・低次元・重複、格子、ランダム、クラスタ、ほぼ退化、広い指数範囲、非有限値、凹形状、穴、薄い形状、非多様体。
- 性質ベース: 平行移動・回転・正の相似変換（浮動小数点丸めで入力自体が変化する場合を除く）、順序変更、双対性、Euler標数、体積・面積の保存。
- 構成座標の誤差、述語の符号誤り、位相破損を別々に集計。失敗時の診断と再現seedを保存。
- 計測: 点数1k/10k/100kを候補とし3Dは出力規模・メモリ上限に合わせ調整。build/query/update時間、peak memory、predicate fallback率、cavityサイズ、品質分布、境界誤差を記録。固定環境・複数回測定で中央値と分位点を比較。
- Debug/Release、MSVC、利用可能なg++/clang++、strict floating point、sanitizerを実行。未実行環境は明記し成功扱いしない。
- Debug表示: 頂点、辺、外接円/球、cavity、双対セル、制約辺、品質ヒートマップ、反転・退化、境界誤差。描画はGeometryの依存にしない。

## 9. 配置候補

```text
Root/Root/Raven/
  Math/Precision/RobustPredicate.*  # 既存
  Math/Geometry/                    # 既存純粋演算
  Geometry/
    Core/ Topology/ ConvexHull/ Delaunay/ Voronoi/
    Triangulation/ Tetrahedralization/ Sampling/ Spatial/
    Optimization/ Remeshing/ Boolean/ SDF/ Reconstruction/
  Physics/                         # adapter・材料・solver
  Renderer/                        # debug・surface binding表示
Root/Tests/
  GeometryTopologyTests.cpp
  GeometryDelaunayTests.cpp
  GeometryVoronoiTests.cpp
  GeometryTetrahedralTests.cpp
  GeometryProcessingTests.cpp
  GeometryBenchmarks.cpp
```

候補名であり、CG00で既存ディレクトリ・namespace・ビルド構成に合わせる。Half-EdgeとQuad-Edgeを全用途に強制しない。3D体積は四面体隣接を正本とする。

## 10. 物理への引き渡し

| 用途 | Geometryの成果物 | Physics側の責務 |
|---|---|---|
| Flesh / FEM | 四面体、境界、品質、binding | 質量、材料、変形勾配、solver |
| Fracture | クリップ済み多面体、隣接面、体積・重心 | 質量・慣性、bond、破壊仕事、保存診断 |
| Cloth / SVG | 制約付き三角形、穴、境界 | 布拘束・材料、描画属性 |
| SPH / MPM | 点群、近傍探索 | 粒子質量、密度、カーネル、時間積分 |
| Collision | 凸包、BVH、SDF | 接触生成、摩擦、応答 |

Fractureではセル分割のみで物理的破壊が成立するとは扱わない。凹形状の破片はBooleanまたは凸分解を別途検証する。Fleshでは四面体品質と材料安定性を別々に評価する。

## 11. 参考資料（調査候補）

- Shewchuk, Robust Predicates / Triangle: https://www.cs.cmu.edu/~quake/robust.html / https://www.cs.cmu.edu/~quake/triangle.html
- Guibas & Stolfi, Primitives for the Manipulation of General Subdivisions and the Computation of Voronoi Diagrams (1985).
- Bowyer (1981), Watson (1981), Fortune (1987), Ruppert (1995), Bridson (2007), Labelle & Shewchuk (2007, Isosurface Stuffing).
- CGAL: https://www.cgal.org/ ; TetGen: https://www.wias-berlin.de/software/tetgen/ ; Geogram: https://github.com/BrunoLevy/geogram
- Geometry Central: https://geometry-central.net/ ; libigl: https://libigl.github.io/ ; Voro++: https://math.lbl.gov/voro++/
- fTetWild: https://github.com/wildmeshing/fTetWild ; Qhull: http://www.qhull.org/

今回、上記外部資料の本文・最新ライセンスは再調査していない。採用前に原論文、ライセンス、実装上の前提を確認する。

## 12. 作業記録

作成時の成果物はロードマップのみ。既存数学拡張ロードマップをGitHubから再取得したが、全ソース・最新HEADの完全な棚卸し、ビルド、性能比較は未実施。Phase区分、優先度、API・配置、アルゴリズム選定は提案であり、CG00で確定する。GitHubへのコミット・プッシュは未実施。

2026-12-12: Stage 0（CG00–03）を実装。内容は 5 章の「Stage 0 実装記録」と CG0 Baseline を参照。MSVC でのビルド・テストは未実施。

2026-12-12: Stage 1（CG04–06）を実装。内容は 5 章の「Stage 1 実装記録」を参照。MSVC でのビルド・テストは未実施。

2026-12-12: Stage 2（CG07–11）を実装。内容は 5 章の「Stage 2 実装記録」と CG0 Baseline の計測表を参照。MSVC でのビルド・テストは未実施。

2026-12-12: Stage 3（CG12–15）を実装。内容は 5 章の「Stage 3 実装記録」と CG0 Baseline の計測表を参照。MSVC でのビルド・テストは未実施。

2026-12-12: Stage 4（CG16–18）を実装。内容は 5 章の「Stage 4 実装記録」と CG0 Baseline の計測表を参照。MSVC でのビルド・テストは未実施。

2026-12-12: Stage 5（CG19–23）を実装。MSVC での検証と計測は 5 章の「Stage 5 実装記録」を参照。

2026-12-12: Stage 6（CG24–27）を実装。MSVC での検証と計測は 5 章の「Stage 6 実装記録」を参照。

2026-12-12: Stage 7（CG28–31）を実装。MSVC の検証、既存 Physics との比較、計測結果は 5 章の「Stage 7 実装記録」を参照。

2026-12-12: Stage 8（CG32–37）と CG53 の閉曲面判定を実装。適用条件と計測は 5 章の「Stage 8 実装記録」を参照。

2026-12-13: Stage 9（CG38–41）を実装。適用条件と計測結果は 5 章の「Stage 9 実装記録」を参照。

2026-12-13: Stage 10（CG42–46）と CG54 の先行分を実装。比較・研究の制約と計測結果は「Stage 10 実装記録」を参照。

2026-12-13: Stage 11（CG47–52）を実装。適用範囲・計測結果は「Stage 11 実装記録」を参照。

2026-12-13: Stage 12（CG53–59）を実装。適用範囲・計測結果は「Stage 12 実装記録」を参照。

2026-12-13: Stage 13（CG60–63）を実装。用途別の受入条件、性能比較と全体の残課題を「Stage 13 実装記録」に記載。
