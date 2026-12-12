# Raven Computational Geometry CG0 — Baseline

調査基準: master `7797cc8`（ロードマップ追加コミット）  
対象: [Computational Geometry Roadmap](Raven_Computational_Geometry_Roadmap.md) CG00  
状態: 静的調査（grep とヘッダーの読み取り）と、Linux（g++ 13.3）での既存 Math テスト実行。MSVC は未実行。

本書はリポジトリのコードを読んで確認した事実を記録する。「方針」と書いた項目は Stage 0 の計画として承認を受けて実装したもの、「候補」と書いた項目は後続 Phase の着手時に改めて承認を得る提案である。

## CG00-A. 既存 API 再利用表

パスは `Root/Root/Raven/` からの相対パス。

### 述語・基本幾何（Math、Raven.Foundation）

| 機能 | 既存 API | Computational Geometry での扱い |
|---|---|---|
| 厳密 Orient2D / Orient3D / InCircle / InSphere | `Math/Precision/RobustPredicate.h`（`*Sign`、`*Exact`、`PredicateSign`、`Classify*`） | CG04 以降の全述語はこれを使う。再実装しない |
| 近似述語（float） | `Math/MathPredicate.h` | 構成アルゴリズムの判定には使わない（厳密符号の保証なし） |
| 単体の面積・体積・外心・外接球 | `Math/Geometry/SimplexGeometry.h`（`Raven::math::geometry`） | CG12（双対）、CG38 で利用 |
| 重心座標 | `Math/Geometry/BarycentricCoordinates.h` | CG46 の binding、点位置探索で利用 |
| 最近接点 | `Math/Geometry/ClosestPoint.h`、`Math/MathClosestPoint.h` | CG54（SDF）で利用 |
| 四面体品質 | `Math/Geometry/TetrahedronQuality.h` | CG36・CG37・CG42 で利用 |
| 2D 交差（近似） | `Math/MathIntersection.h`（`SegmentIntersection` は近似 Orient2D） | CG19 では厳密述語で置き換える（既存関数は変更しない） |
| 曲面の離散微分 | `Math/DifferentialGeometry/TriangleMesh.h`（`DifferentialTriangleMesh`、非多様体は nullopt） | 接続構造は内部専用。CG47–52 で Half-Edge との接続を検討（候補） |
| Poisson Disk 2D | `Math/Sampling/PoissonDisk.h`（`PoissonDiskSample2D`、矩形領域） | CG24 は任意領域・境界判定の追加として、既存を拡張するか別関数にするかを着手時に決める（候補） |
| L-BFGS・疎行列・AD・極分解 | `Math/Numerical/*`、`Math/AutomaticDifferentiation/*` | CG27・CG51 で利用 |

### 探索構造・メッシュ（Physics / Renderer / UI）

| 機能 | 既存 API | 所属プロジェクト | 備考 |
|---|---|---|---|
| 三角形 BVH | `Physics/Collision/StaticMeshTriangleBVH.h`（`Build(const MeshGeometry&, maxTrianglesPerLeaf)`、`QueryStatistics`） | Runtime / Root | 入力が Renderer の `MeshGeometry`。CG29 で棚卸しする |
| 粒子 Spatial Hash | `Physics/Particle/ParticleSpatialHashGrid.h`（SPH の `Fluid/FluidSpatialHashGrid` が委譲） | Runtime / Root | CG31 の共通化候補 |
| SoftBody Spatial Hash | `Physics/SoftBody/SoftBodySpatialHashGrid.h`、`SoftBodyTriangleSpatialHashGrid.h` | Runtime / Root | 粒子用と三角形用が別実装 |
| GPU 一様格子 | `Renderer/Compute/GPUUniformGrid.h` | Graphics | GPU 専用。CPU Geometry からは参照しない |
| Octree | `Physics/Spatial/LongRangeOctree.h`（点群の Build のみ） | Runtime / Root | CG30 の比較対象 |
| SDF | `Physics/Field/DenseSDF.h`、`SparseSDF.h`、`Physics/Collision/StaticSDFCollider.h` | Runtime / Root | CG54 着手時に役割分担を整理する |
| 四面体トポロジー | `Physics/SoftBody/SoftBodyJelly.h`（`SoftBodyTetrahedron`：4 粒子番号、格子生成） | Runtime / Root | CG32・CG42 の受け渡し先 |
| 多角形の三角形分割 | `UI/Rendering/UITessellator.cpp` の無名名前空間内 `TriangulatePolygon`（Ear Clipping） | Runtime | 非公開関数。CG20 とは別物として扱う |
| メッシュ頂点・添字 | `Renderer/Mesh/MeshGeometry.h` | Graphics | Geometry からは参照しない（逆依存禁止） |

### 存在しないもの

`ConvexHull` / `QuickHull` / `Delaunay` / `Voronoi` / `Tetrahedralization` / Half-Edge / DCEL / Quad-Edge の型・関数は、`Root/Root/Raven` 全体の grep で見つからなかった。`ConvexHull` の文字列は `Math/Geometry/ClosestPoint.inl` と Capsule 関連のコメント・名前だけに現れる（凸包の構築ではない）。

## CG00-B. 重複候補

| 重複 | 状況 | 扱い |
|---|---|---|
| Spatial Hash が 3 系統（Particle、SoftBody 粒子、SoftBody 三角形） | Physics 内に独立実装 | CG31 で共通化の可否を調べる。Stage 0 では変更しない |
| 多角形三角形分割（UI の Ear Clipping） | UI 内の非公開関数 | CG20 完了後に置き換えるかを別途判断（候補） |
| メッシュ接続（`DifferentialTriangleMesh` の内部隣接） | Math 内の非公開データ | Stage 0 では変更しない |
| 凸多角形の平面クリッピング（`Physics/Collision/BoxCollision.cpp` の無名名前空間内 `ClipPolygonAgainstPlane`、float、`ClipEpsilon = 1e-5f`） | Physics 内の非公開関数（Stage 1 着手時に確認） | Geometry から Physics は参照できないため流用せず、CG06 は厳密述語で別実装。置き換えは別途判断（候補） |

## CG00-C. 依存図と配置（方針）

```text
Raven.Foundation
  Raven/Core
  Raven/Math  ──────────────┐
  Raven/Geometry (新設)  ←──┘  Math にだけ依存（Stage 0 は MathVector のみ）
Raven.Graphics / Raven.Runtime / Root
  Raven/Renderer, Raven/Physics, Raven/UI  → Geometry を利用してよい（逆は禁止）
```

- 名前空間は `Raven::geometry`。Math の `Raven::math::geometry`（単体の幾何量）とは別で、こちらは接続・アルゴリズムを扱う。
- `Raven.Foundation.Items.props` に登録する。Physics・Renderer・UI のヘッダーは include しない。
- Stage 0 のディレクトリは `Geometry/Core`（Index、結果型、PolygonList、入力正規化）と `Geometry/Topology`（Half-Edge、Quad-Edge、変換、位相検証、自己交差候補）。

## CG00-D. 既存テストの基準結果

Linux（g++ 13.3.0、`-std=c++23 -O1 -IRoot/Root`、各テストは `scripts/test-windows-math.ps1` と同じ追加ソースでリンク）で `Root/Tests/Math*.cpp` の実行ファイル 27 本（`MathTensorIntegrationSecondUnit.cpp` は他のテストの一部としてリンク）をビルド・実行し、27 本すべて成功した。MSVC（`scripts/test-windows-math.ps1`）はこの環境では実行できず、未確認。

## CG00-E. Stage 0 で確定した契約（方針）

- 要素番号は 32 ビットの型付き `Index<Tag>`（`VertexIndex`、`HalfEdgeIndex`、`EdgeIndex`、`FaceIndex`）。無効値は `UINT32_MAX`。
- 失敗し得る関数は `GeometryResult<T>`（値か `GeometryError{m_Status, m_Element}` の一方）を返し、失敗時は何も変更しない。`std::expected` は clang 18 + libstdc++ 13 で `<expected>` が使えないことを確認したため使わず、同等の型を独自に定義した。
- 一部の入力を取り除いて続行した場合は `Completeness::Partial`。
- 重複点は全成分の `==` 一致だけで判定し、固定 epsilon による統合はしない。結果は入力順だけで決まる。
- 面は CSR 形式の `PolygonList`、反時計回りが表。
- Half-Edge は境界半辺を持つ多様体専用。非多様体の分類は `AnalyzeTopology` が添字列に対して行う。
- Quad-Edge は削除レコードを再利用し、世代付き Handle で古い参照を検出する。

## CG00-F. 計測（Stage 0、参考値）

`Root/Tests/GeometryTopologyBenchmarks.cpp`、Linux g++ 13.3 `-O2 -DNDEBUG`、Intel Xeon 2.10 GHz（4 コア、仮想環境）、5 回の中央値。入力は周期格子トーラス。固定環境での比較ではないため参考値。

| 面数 | NormalizePoints | HalfEdgeMesh::Build | ConvertToQuadEdge | ConvertToHalfEdge | AnalyzeTopology | FindSelfIntersectionCandidates |
|---|---|---|---|---|---|---|
| 10,000 | 0.27 ms | 2.0 ms | 0.48 ms | 3.9 ms | 2.9 ms | 9.3 ms |
| 100,000 | 2.1 ms | 19.4 ms | 4.7 ms | 60.1 ms | 30.9 ms | 260.1 ms |

自己交差候補は x 軸の掃引だけなので、x 区間が重なる組が多い入力では面数の 2 乗に近づく（トーラスでは 10 倍の面数で約 28 倍）。CG29（BVH）完了後に加速構造へ置き換えるかを判断する（候補）。メモリは確保量を計測しておらず、sizeof と配列長からの目安のみ。

### Stage 1（参考値）

`Root/Tests/GeometryConvexHullBenchmarks.cpp`、同じ環境・条件（g++ 13.3 `-O2 -DNDEBUG`、5 回の中央値、固定 seed）。

| 点数 | 2D 一様（正方形） | 2D 円周上 | 3D 一様（立方体） | 3D 球面上 |
|---|---|---|---|---|
| 1,000 | 0.13 ms | 0.08 ms | 0.46 ms | 1.9 ms |
| 10,000 | 1.5 ms | 1.3 ms | 3.9 ms | 22.8 ms |
| 100,000 | 19.3 ms | 16.4 ms | 68.4 ms | 417.2 ms |

凸多面体の平面切断: 面数 1,996 で 0.44 ms、19,996 で 5.0 ms。

### Stage 2（参考値）

`Root/Tests/GeometryDelaunayBenchmarks.cpp`、同じ環境・条件（g++ 13.3 `-O2 -DNDEBUG`、5 回の中央値、固定 seed）。BW は Bowyer–Watson、D&C は分割統治。

| 点数（一様・正方形） | BW / 入力順 | BW / ランダム | BW / BRIO | Lawson / BRIO | D&C |
|---|---|---|---|---|---|
| 1,000 | 2.4 ms | 3.0 ms | 1.3 ms | 1.8 ms | 1.8 ms |
| 10,000 | 48.2 ms | 47.5 ms | 23.3 ms | 22.3 ms | 31.4 ms |
| 100,000 | 2946 ms | 2732 ms | 166.9 ms | 145.5 ms | 248.1 ms |

| 点数（整数格子） | BW / BRIO | Lawson / BRIO | D&C |
|---|---|---|---|
| 1,024 | 2.6 ms | 2.6 ms | 1.4 ms |
| 10,000 | 35.0 ms | 31.9 ms | 22.2 ms |
| 100,489 | 273.2 ms | 321.9 ms | 248.8 ms |

- 点位置探索の歩行距離（1 挿入あたりの通過三角形数）: 入力順・ランダムでは 1k: 25、10k: 80、100k: 255 と点数とともに増え、BRIO では 4.4–4.5 でほぼ一定。100k での差（約 17 倍）は主にこの歩行距離による。
- キャビティの大きさ（BW、1 挿入あたり）: 一様 3.8–4.0、格子 3.0–3.1。Lawson の flip 数: 一様 2.9–3.0、格子 1.4–1.5。
- 述語の fallback 率（静的フィルタで符号が確定せず厳密計算へ進んだ割合）: 一様入力の逐次挿入では InCircle・Orient2D とも 0（測定精度内）、D&C の InCircle は 0.8–3.5%。整数格子では BW の InCircle 22%、Orient2D 9–12%、D&C の InCircle 9–18%。
- 動的更新（BW / BRIO で構築後、一様 100k 点）: 削除 10,000 回 47.4 ms、ランダムな位置への移動 10,000 回 830.2 ms。移動は移動先の探索を直前の三角形から歩くため、遠くへの移動では歩行が長くなる。全再構築への fallback は 0 回。
- メモリ: 三角形スロット数は 2n − 2 前後（ゴーストを含む）、D&C の Quad-Edge レコード数は 3n 前後。ピークメモリは計測していない。
- Shewchuk の Triangle では分割統治が最速と報告されているが（Triangle 論文の Delaunay アルゴリズムの章）、この実装では一様入力で BRIO の逐次挿入の方が速い。この差の原因は調べていない。

### Stage 3（参考値）

`Root/Tests/GeometryVoronoiBenchmarks.cpp`、同じ環境・条件（g++ 13.3 `-O2 -DNDEBUG`、5 回の中央値、固定 seed、一様・正方形の点）。双対と有界セルの時間に Delaunay の構築（BW / BRIO）は含まない。点と有界セルの領域はどちらも [-1, 1]² の正方形。

| 点数 | 双対（CG12） | 有界セル（CG13） | 有界セル総当たり | Fortune（CG14） | 最近傍 10,000 回（CG15） | Sibson 10 回（CG15） |
|---|---|---|---|---|---|---|
| 1,000 | 1.39 ms | 1.21 ms | 55.7 ms | 1.71 ms | 33.8 ms | 0.12 ms |
| 10,000 | 9.71 ms | 7.42 ms | 6767 ms | 18.4 ms | 188.9 ms | 1.25 ms |
| 100,000 | 188.7 ms | 173.1 ms | 未計測 | 459.9 ms | 626.6 ms | 未計測 |

- Voronoi 頂点数は一様入力では三角形数と一致した（1k: 1,979、10k: 19,974、100k: 199,965）。
- Fortune の統計: circle event 数は Voronoi 頂点数と同じ。取り消されたイベントは 1k: 1,536、10k: 15,894、100k: 159,797。beach line の最大弧数は 1k: 83、10k: 228、100k: 635。site event 1 回あたりの breakpoint 評価数は 1k: 33.0、10k: 90.2、100k: 274.8 で、beach line の線形探索のため点数とともに増える。
- 最近傍の問い合わせ点は一様乱数で、開始 site は直前の答え。総当たりの有界セルは O(n²) のため 100k では実行していない。
- メモリとピークメモリは計測していない。

### Stage 4（参考値）

`Root/Tests/GeometryWeightedBenchmarks.cpp`、同じ環境・条件（g++ 13.3 `-O2 -DNDEBUG`、5 回の中央値、固定 seed）。

述語 1 回あたり（[-1, 1] の一様乱数、重みは [-0.1, 0.1]、100 万回）: InCircle 19.8 ns、PowerTest2D 25.4 ns、InSphere 35.1 ns、PowerTest3D 71.0 ns。

一様・正方形の点、重みは [0, s²)（s = 2/√n）の一様乱数。regular の挿入順序は BRIO。

| 点数 | regular（CG17） | regular・重み 0 | Delaunay（BW / BRIO） | power 双対（CG18） | power 有界セル（CG18） | 面積の偏微分 | 重み変更（全再構築） | 有界セル総当たり |
|---|---|---|---|---|---|---|---|---|
| 1,000 | 2.05 ms | 2.06 ms | 2.16 ms | 0.99 ms | 1.02 ms | 0.52 ms | 2.03 ms | 54.5 ms |
| 10,000 | 11.98 ms | 12.26 ms | 11.63 ms | 7.51 ms | 7.54 ms | 4.55 ms | 14.58 ms | 未計測 |
| 100,000 | 193.5 ms | 252.7 ms | 184.6 ms | 186.8 ms | 169.2 ms | 57.0 ms | 未計測 | 未計測 |

- hidden の数: 1k: 130、10k: 1,357、100k: 13,798（重み 0 では 0）。キャビティの大きさは 1 挿入あたり 4.15–4.19（重み 0 では 3.94–4.02）、点位置探索の歩行は 1 挿入あたり 4.3–4.6 三角形。
- power test・Orient2D の fallback 率（静的フィルタで符号が確定しなかった割合）は、一様入力では表示桁で 0.00%。整数格子（32²・100²・317²）と重み {−0.5, −0.25, 0, 0.25, 0.5} では power test 2.8–3.0%、Orient2D 8.2–10.9%。格子 317² の構築は 226.5 ms。
- 100k で「重み 0」が重み付きより遅い（252.7 ms と 193.5 ms）。原因は調べていない。
- 重み変更は全再構築のため、時間は構築とほぼ同じ（計測値は三角形分割のコピーを含む）。総当たりの有界セルは O(n²) のため 1k だけ計測した。
- メモリとピークメモリは計測していない。
