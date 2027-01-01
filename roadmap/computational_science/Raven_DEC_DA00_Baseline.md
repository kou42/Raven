# DA00 — DEC Advanced Candidates Plan

2026-12-18 / DA00 計画（文書のみ）。製品実装・コンパイル未実施。
基準 SHA: `4323c60`（PR 547 マージ後の master）。
関連: [DEC Roadmap](Raven_DEC_Roadmap.md) §6、[DE00 Baseline](Raven_DEC_DE00_Baseline.md)、[Master](Raven_Computational_Science_Roadmap.md) L101。

Master L101 の Advanced Candidates（circumcentric、barycentric、Whitney/Galerkin、codifferential、Hodge Laplacian、Hodge decomposition、体積 PDE）を DA01〜DA07 に分ける。各マイルストーンは AGENTS.md 1.1 に従い 1 件ずつ開始承認を受け、1 マイルストーン 1 PR とする。ファイル名・関数名は案で、各マイルストーンの開始時に確定する。「推測」と明記した箇所以外は、ソース・既存文書・出典（§7）で確認した事実である。

## 1. 確認した事実（既存資産と Hodge star の性質）

| 項目 | 確認した事実 | 根拠 |
|---|---|---|
| 既存 ⋆0 | 面積 / 3 の和（barycentric の双対面積） | DecHodgeStar.h のコメント、Roadmap §10 |
| 既存 ⋆1 | (cot α + cot β) / 2。三角形ごとに「外心から辺の中点までの符号付き距離 / 辺長」は cot(対角) / 2 に等しいので、既存 ⋆1 は circumcentric の ⋆1 と同じ値 | DA00 作業中の数値計算（乱数三角形 1000 個 × 3 辺、最大相対差 2.1e−14。スクリプトはコミットしていない） |
| DEC ⋆1 と有限要素の集中質量 | 非退化 Delaunay メッシュでは DEC の ⋆1 は有限要素の mass lumping と一致し、⋆0 は標準の集中質量と異なる。DEC と FEEC のノルムは 2-form で一致 | Zhu, Christiansen, Hu, Hirani (2025) Remark 2.3 |
| circumcentric と barycentric | circumcentric は長さ・面積・体積が負になり得る。barycentric は双対体積が常に正だが、primal と dual が直交せず精度が低い | Crane, CMU 15-458 Lecture 9「Geometry of Dual Complex」 |
| circumcentric ⋆ が正になる条件 | pairwise Delaunay（境界に穏やかな仮定）で符号付き双対体積は正。completely well-centered なら全双対体積が正。単に絶対値を取ると正しい解にならない | Hirani, Kalyanaraman, VanderZee「Delaunay Hodge Star」 |
| 既存メッシュでの ⋆1 ≤ 0 | 直角二等辺の 4×4 格子で対角線 16 本が ⋆1 = 0。対角約 157.4° の組で ⋆1 = −2.4 | Roadmap §10 |
| DE03 の ⋆0 の使い方 | ⋆0 は右辺 ⋆0·f にだけ使い、行列は d0ᵀ⋆1d0 | DecPoisson.h |
| DE01 のトーラス | 頂点数と面だけで座標を持たない | Root/Tests/DecExteriorDerivativeTests.cpp:84 |
| 3 次元の既存資産 | `TetMesh`（m_Points、m_Cells、m_Neighbors、m_Boundary、m_Volume）。辺・三角形の番号は持たない | Geometry/Tetrahedral/Tetrahedral3D.h:15 |
| homology の次元 | `ComputeHomology` は頂点数 4 までの単体を受け付け、Betti 数は 4 次元分 | AdvancedGeometry.cpp:184、AdvancedGeometry.h:35 |
| 外心 | `TriangleCircumcircle`（2D・3D）、`TetrahedronCircumsphere` | Math/Geometry/SimplexGeometry.h:89〜97 |
| Phase 2 の解法 | MINRES、Lanczos、IC(0)/ILU(0) が Math にある | Math/Numerical/LinearAlgebra/MinresSolver.h、LanczosEigenSolver.h、IncompleteFactorization.h |
| 四面体の P1 剛性 | `HarmonicBinding` は正の四面体メッシュの一次有限要素剛性で随伴問題を解く。Geometry のヘッダーに剛性（stiff）を返す API はない（Geometry/DEC 以外で grep 0 件） | Computational Geometry Roadmap L637、SurfaceProcessing.h:56 |

## 2. 製品コードからの呼び出し元と Application

どの候補にも製品コードの呼び出し元はない。このため Application は DE03 と同じく、解析解・既存実装との比較によるテストで行う。

master `4323c60` で Root 全体の .h/.cpp/.inl を名前で検索した結果（2026-12-18）:

| 対象 | 呼び出し元 |
|---|---|
| `Geometry/DEC/`、`DecComplex2D`、`BuildDiagonalHodgeStar`、`SolveDecDirichletPoisson` | Geometry/DEC 自身と Root/Tests の 5 ファイル（DecBenchmarks、DecExteriorDerivativeTests、DecHodgeStarTests、DecPoissonTests、DecTestSupport.h）のみ |
| `Tetrahedral3D.h`（`TetMesh`） | Geometry 内（Advanced、Processing、Volumetric、Voronoi3D、RegularTriangulation3D）と GeometryTetrahedralTests／Benchmarks のみ |
| Physics | `Raven/Geometry` の include は 0 件。SoftBody の体積拘束は Physics 内の XPBD で、TetMesh を使わない |
| Debug/GeometryIntegration.h | Volumetric.h（TetMesh を含む）を include するが、このヘッダーを include するのは自身の .cpp のみ |
| hodge、helmholtz（大文字小文字無視） | Root/Root/Raven で Geometry/DEC 以外に 0 件 |

計画上の接続先として Master L130 に「DEC→Surface/Field」が Phase 9 の候補として書かれているが、「全接続を要求しない」とされる。Phase 5（Continuum）は Master L19 で「DEC は選んだ離散化が要求する場合」に依存するとされ、Phase 5 のロードマップ文書はまだない。

## 3. マイルストーン

| ID | 候補（Master L101） | 成果物 | 依存 |
|---|---|---|---|
| DA00 | — | 本書と DEC Roadmap §6・§13 の更新（文書のみ） | なし |
| DA01 | circumcentric | 符号付き circumcentric ⋆0（Voronoi 双対面積）とメッシュ条件の診断 | DE02 |
| DA02 | barycentric | barycentric ⋆1（双対辺 = 面重心と辺中点）と DE03 での比較 | DE02、DE03 |
| DA03 | Whitney/Galerkin | P1 の一致質量 M0 と Whitney 1-form の質量 M1（疎、非対角） | DE01 |
| DA04 | codifferential、Hodge Laplacian | δ1、δ2 と 1-form の Hodge Laplacian Δ1 | DE02 |
| DA05 | Hodge decomposition | 1-form の exact・coexact・harmonic 分解（テストでの Application） | DA04 |
| DA06 | 体積 PDE（前半） | `TetMesh` からの 3 次元複体と d0・d1・d2 | DE01 の規約 |
| DA07 | 体積 PDE（後半） | 3 次元の対角 Hodge star と体積の Dirichlet Poisson | DA06（⋆ の種類は DA01・DA02 の結果） |

初期対象外のままにするもの（Roadmap §6）: 多角形面の Hodge star、QuadEdgeMesh からの構築、float 版。

## 4. 各マイルストーンの内容

共通: 配置は Root/Root/Raven/Geometry/DEC/、namespace Raven::geometry、double のみの .h/.cpp（DE00 Baseline §1）。既存の `DecComplex2D`、`BuildDiagonalHodgeStar`、`BuildDecLaplacian0`、`SolveDecDirichletPoisson` の API と出力は変えず、関数を追加する。各 PR で Linux g++／clang／ASan、`scripts/test-windows-dec.ps1` による MSVC x64 Debug/Release（ユーザーの PC で Remote Control、コマンドごとに許可が必要）、`scripts/audit-dec-includes.py` を実行する。閾値は開始時に固定し、緩めない。

### DA00 文書のみ

- 内容: 本書を追加し、DEC Roadmap §6 の表・§13 の記録と Master の Phase 4 行を更新する。ビルド・テストなし。

### DA01 circumcentric ⋆0 とメッシュ条件の診断

- 配置: DecHodgeStar.h/.cpp に `BuildCircumcentricHodgeStar`（案）を追加。⋆1・⋆2 は既存と同じ値、⋆0 は三角形ごとの符号付き Voronoi 面積の和。
- 追加する診断: ⋆0 ≤ 0 の頂点数と最小番号（既存の ⋆1 と同じ形）、外心が三角形の外にある面の数。
- 検証項目: ⋆0 の総和 = 総面積、正三角形のみのメッシュで既存 ⋆0 と一致、直角二等辺三角形 1 枚の解析値、⋆1・⋆2 が既存とビット一致、鈍角メッシュで負の ⋆0 の件数、DE03 の正方形・半球で ⋆0 を差し替えた Poisson の誤差比（比較の記録）。
- リスク: ⋆0 が負になる頂点がある場合、⋆0 を質量として逆数に使う後続（DA04 の δ1）は失敗にする必要がある。Hirani らは「絶対値を取るのは正しくない」としている。

### DA02 barycentric ⋆1

- 配置: DecHodgeStar.h/.cpp に `BuildBarycentricHodgeStar`（案）。⋆1 = 双対辺（面重心→辺中点の折れ線）の長さ / 辺長、⋆0 は既存と同じ面積 / 3。
- 検証項目: 全辺で ⋆1 > 0（鈍角・直角メッシュでも）、正三角形で circumcentric と一致、d0ᵀ⋆1d0 の対称性と定数零空間、DE03 の 2 メッシュ族での誤差と誤差比を既存（cotan）と並べて記録。
- リスク: d0ᵀ⋆1d0 は P1 剛性と異なる行列になるので、DDG との一致は成り立たない。CMU の講義スライドは barycentric を「primal と dual が直交せず精度が低い」としており、収束次数が下がるかは計測で確認する（推測では判定しない）。

### DA03 Whitney/Galerkin 質量行列

- 配置: 新規 DecWhitneyMass.h/.cpp（案）。M0（P1 の一致質量、V×V）、M1（Whitney 1-form、E×E）を `SparseMatrix<double>` で返す。
- 検証項目: 三角形 1 枚での閉形式の積分値、M0 の行和 = 既存 ⋆0（面積 / 3）、d0ᵀM1d0 と既存 K の一致（完了条件案。成り立つことは開始時に文献で確認）、M0・M1 の対称正定値性（小規模で dense 固有値）、⋆1 との差の記録（Zhu らの Remark 2.3 の照合）。
- リスク: M1 は対角でないため、逆行列が必要な作用は線形解法になる（DA04 で使うかは DA04 の開始時に決定）。

### DA04 codifferential と 1-form Hodge Laplacian

- 配置: 新規 DecHodgeLaplacian.h/.cpp（案）。δ1 = ⋆0⁻¹d0ᵀ⋆1、δ2 = ⋆1⁻¹d1ᵀ⋆2、⋆1Δ1 = ⋆1d0⋆0⁻¹d0ᵀ⋆1 + d1ᵀ⋆2d1 を CSR で組む（対称形を返すかは開始時に決定）。
- 検証項目: 随伴 ⟨d u, v⟩⋆ = ⟨u, δ v⟩⋆ の成立、Δ1d0 = d0Δ0、⋆1Δ1 の対称性、閉曲面で核の次元 = DE01 の b1（正八面体 0、トーラス 2。小規模は dense、必要なら既存 Lanczos）。
- リスク: ⋆1 の逆数が要るため、⋆1 ≤ 0 の辺があると作れない。DE03 の正方形（直角二等辺）は ⋆1 = 0 の辺を含むので使えず、⋆1 > 0 の検証メッシュが必要。DE01 のトーラスは座標を持たないため、座標付きトーラスを新たに作る。⋆1 ≤ 0 を失敗にするか、DA03 の M1 で ⋆1⁻¹ を避けるかは開始時の選択肢。

### DA05 Hodge decomposition（Application）

- 配置: 新規 DecHodgeDecomposition.h/.cpp（案）。1-cochain ω を exact（d0α）、coexact（δ2β）、harmonic（h）に分ける。α は d0ᵀ⋆1d0 α = d0ᵀ⋆1ω、β は d1⋆1⁻¹d1ᵀ（⋆2β） = d1ω を解く。
- 検証項目: 3 成分の和 = ω、⋆1 内積での相互直交、d1h = 0・δ1h = 0、harmonic の次元（球 0、トーラス 2）、exact な入力で他の 2 成分が 0、平坦トーラスで一定の 1-form が harmonic。
- リスク: 閉曲面では両方の系が特異（零空間あり）で、DE03 の関数は Dirichlet 頂点のない成分を失敗にする（DecPoisson.h）。既存 PCG を特異な整合系に使ったときの挙動は未確認で、平均 0 の拘束、1 頂点の固定、既存 MINRES のどれを使うかは開始時に計測して決める。

### DA06 3 次元の向き付き複体

- 配置: 新規 DecComplex3D.h/.cpp（案）。`TetMesh` から辺・三角形の番号と向きを定め、d0（E×V）、d1（F×E）、d2（T×F）を作る。
- 検証項目: d1d0 = 0・d2d1 = 0、離散 Stokes、向き反転、境界面、`ComputeHomology`（4 頂点の単体まで）との Betti 数と mod 2 の一致。
- リスク: `TetMesh` は辺・三角形の番号を持たないので DEC 側で作る。セルの向きの規約（正の体積か）は開始時にソースで確認する。

### DA07 3 次元 Hodge star と体積 Poisson

- 配置: 新規 DecHodgeStar3D.h/.cpp、DecPoisson3D.h/.cpp（案）。⋆ の構成（circumcentric か barycentric）は DA01・DA02 の結果で決める。
- 検証項目: 立方体の製造解での誤差と誤差比、1 次関数の再現、⋆ が非正の要素の件数、PCG の非収束の伝播。
- リスク: circumcentric の ⋆ は Delaunay・well-centered でないと負になり得る（Hirani ら）。四面体の P1 剛性は Geometry の公開 API にないため、独立参照は解析解と、テスト内で組む P1 剛性になる。

## 5. 依存関係と推奨順序

推奨は DA00 → DA01 → DA02 → DA03 → DA04 → DA05 → DA06 → DA07 の順。この順序は提案で、下の依存を満たす範囲で入れ替えられる。

- 2 次元の系列: DA01・DA02・DA03 は互いに独立。DA04 は DE02 のみに依存（DA03 の M1 を使う選択をした場合は DA03 にも依存）。DA05 は DA04 に依存。
- 3 次元の系列: DA06 は 2 次元の系列と独立。DA07 は DA06 に依存し、⋆ の種類の決定に DA01・DA02 の結果を使う。
- 推奨理由: DA01・DA02 は既存の ⋆0・⋆1 の片方だけを差し替えるので、既存の DE03 の計測をそのまま比較に使える。DA04・DA05 は ⋆1 ≤ 0 の扱いが課題になるため、その前に DA01〜DA03 でメッシュ条件と代替の質量行列を用意する。
- 製品の呼び出し元はどの候補にもないため、需要による優先順位は付けられない。DEC Roadmap §7 は「Advanced Candidates の全実装は不要」としており、途中で止める選択もできる。

## 6. 未確認事項（各マイルストーンの開始時に確認）

- 既存 `SolveMatrixFreePCG` を特異な整合系（閉曲面の 0-form Poisson）に使ったときの挙動。
- d0ᵀM1d0 が P1 剛性 K と一致すること（DA03 の完了条件案。文献での確認は未実施）。
- `TetMesh::m_Cells` の頂点順と体積の符号の規約。
- circumcentric ⋆0 の総和が総面積に一致すること（平面以外の曲面での扱いを含む）。
- Crane の DDG ノート（cs.cmu.edu）は DA00 作業環境のネットワーク設定で PDF を取得できず、本書の定義には参照していない。

## 7. 出典

- Raven リポジトリ master `4323c60`: Raven_DEC_Roadmap.md（§1、§6、§7、§10〜§12）、Raven_DEC_DE00_Baseline.md、Raven_Computational_Science_Roadmap.md（L18、L19、L98〜102、L130）、Raven_Computational_Geometry_Roadmap.md（L637）、AGENTS.md 1.1、本書で行番号を挙げたソース。
- [Delaunay Hodge Star](https://arxiv.org/abs/1204.0747)（Hirani, Kalyanaraman, VanderZee、arXiv:1204.0747）: 符号付き双対体積が正になる条件。
- [Convergence and Stability of Discrete Exterior Calculus for the Hodge Laplace Problem in Two Dimensions](https://arxiv.org/abs/2505.08966)（Zhu, Christiansen, Hu, Hirani、2025）: DEC ⋆1 と mass lumping の一致（Remark 2.3）、メッシュ条件、1 次の誤差評価。
- [CMU 15-458 Lecture 9: Discrete Exterior Calculus](https://brickisland.net/DDGSpring2019/wp-content/uploads/2019/02/DDG_458_SP19_Lecture09_DiscreteExteriorCalculus.pdf)（Crane、2019）: circumcentric と barycentric の双対の長所・短所。
- cot(対角) / 2 と circumcentric 双対辺長の一致: DA00 作業中の数値計算（乱数三角形 1000 個、最大相対差 2.1e−14）。

## 8. DA00 Record

2026-12-18 ユーザーが DA00（文書のみ）を承認（判断カードで「DA00 を承認」を選択）。文書のみのためビルド・テストは対象外。API のコンパイル適合性、数値結果、性能は未検証。DA01 以降は未着手で、それぞれ別途開始承認を要する。
