# Raven DEC Roadmap — Phase 4

2026-12-17 / DE00 設計（文書のみ）。2026-12-17 / DE01（離散外微分 d0・d1）実施（§9）。2026-12-17 / DE02〜DE04 実施（§10〜§12、Phase 4 完了）。2026-12-18 / Advanced Candidates の計画 DA00（文書のみ、§6・§13、[DA00 Baseline](Raven_DEC_DA00_Baseline.md)）。2026-12-18 / DA01（circumcentric ⋆0）実施（§14）。2026-12-18 / DA02（barycentric ⋆1）実施（§15）。2026-12-18 / DA03（Whitney/Galerkin 質量行列）実施（§16）。2026-12-18 / DA04（codifferential と 1-form の Hodge Laplacian）実施（§17）。2026-12-18 / DA05（1-form の Hodge 分解、Application）実施（§18）。2026-12-18 / DA06（TetMesh からの 3 次元複体と d0・d1・d2）実施（§19）。2026-12-18 / DA07（3 次元の対角 Hodge star と体積の Dirichlet Poisson）実施（§20、Advanced Candidates の計画 DA00〜DA07 完了）。
根拠: [Master](Raven_Computational_Science_Roadmap.md) Phase 4（L18、L98〜102）、[CS0 Baseline](Raven_Computational_Science_CS0_Baseline.md) L115・L167、[Graph Theory Roadmap](Raven_Graph_Theory_Roadmap.md) L82。
確定設計は [DE00 Baseline](Raven_DEC_DE00_Baseline.md) を正とし、本書と相違する場合は Baseline を優先する。

## 0. 開始条件

| Master の依存（L18） | 確認した事実 |
|---|---|
| CS0 | Master L3「CSV07 完了」 |
| 既存 Geometry topology／DDG | `HalfEdgeMesh`（Geometry/Topology/HalfEdgeMesh.h）、`DifferentialTriangleMesh`（Math/DifferentialGeometry/TriangleMesh.h）、`ComputeHomology`（Geometry/Advanced/AdvancedGeometry.h:38） |
| 必要な接続契約に Phase 1 | GT00〜GT05 実施済み（Graph Theory Roadmap §13）。ただし同 L82 は「DEC の向き付き incidence/boundary は Geometry/DEC の責務で、Graph の隣接だけから面や体積を復元しない」とする。DE00 では Graph への依存を追加しない（Baseline §1） |
| 新規求解に Phase 2 | AN00〜AN03、AC00〜AC07 実施済み（Advanced Numerical Roadmap §11〜§13）。DE03 の線形系は SPD で、既存の `SolveMatrixFreePCG` を使う（Baseline §6）。Phase 2 の新しい解法は使わない |

Master L29 は Phase 3 と Phase 4 を「先に必要となる利用点を持つ側から進める」とする。Phase 3 は完了済み（Large Scale Optimization Roadmap §12、§17）。2026-12-17 にユーザーが DE00（文書のみ）の着手を承認した。

## 1. Existing Assets

基準 SHA `8f6a5fa3b79140a5181f7b5de2d8dbc166e0eb13` の公開ヘッダー・実装・呼出箇所を確認した。全実装の再監査ではない。

| 既存資産 | 確認した内容 | Phase 4 での扱い |
|---|---|---|
| Geometry/Topology/HalfEdgeMesh.h/.cpp | 向き付け可能な 2 次元多様体（境界あり可）の接続。座標を持たない。内部半辺の番号は入力 `PolygonList::m_Indices` 上の位置で、境界半辺はその後に続く（L42〜43）。辺数は半辺数 / 2（.cpp:310〜313）で、半辺→辺の番号付け API はない。多角形面を受け付ける | DEC の接続の入力。変更しない。辺の番号と向きは DE01 で DEC 側に定義する（Baseline §3） |
| Geometry/Core/GeometryIndex.h | `VertexIndex`／`HalfEdgeIndex`／`EdgeIndex`／`FaceIndex`（32 ビット、無効値 UINT32_MAX） | DEC の添字型に使う |
| Geometry/Core/GeometryResult.h | `GeometryResult<T>` と `GeometryStatus`（EmptyInput、NonFiniteInput、IndexOutOfRange、DegenerateElement、…、InvalidArgument）。失敗時は値を返さず入力を変えない | DEC の失敗契約に使う。列挙は変更しない |
| Math/DifferentialGeometry/TriangleMesh.h/.inl、TriangleMeshAnalysis.inl | `DifferentialTriangleMesh<T>::Build`（頂点座標と `std::size_t` の三角形）。剛性 K は各面の角 p の cot / 2 を対辺 (q, r) に加える cotangent 剛性（TriangleMesh.inl:113〜117）、集中質量は面積 / 3（L109）。`HeatDistances` は `SolveMatrixFreePCG` と Jacobi で解く（TriangleMeshAnalysis.inl:225） | 変更しない。DE02 の d0ᵀ⋆1d0 と ⋆0、DE03 の Poisson の独立参照にテストから使う |
| Geometry/Advanced/AdvancedGeometry.h/.cpp | `ComputeHomology`（F2 上の境界行列、Betti 数、persistence）。単体は頂点集合で、向きを持たない（L30〜39） | 変更しない。DE01 で符号付き作用素の mod 2 と Betti 数を照合する独立参照 |
| Math/Numerical/LinearAlgebra/SparseMatrix.h | CSR（`FromCOO`、`Apply`、`ApplyTranspose`、`GetDiagonal`、`GetStorageBytes`） | d0、d1 と DE03 の系の格納に使う |
| Math/Numerical/LinearAlgebra/MatrixFreeSolver.h | `SolveMatrixFreeCG`／`SolveMatrixFreePCG`、`MatrixFreeJacobi`、`IterativeSolveOptions` | DE03 の SPD 系の求解に使う |
| Geometry/Processing/SurfaceProcessing.h/.cpp | `SmoothMode::Cotangent`（内部の `Relax`、.cpp:315）、`DeformArap`、`HarmonicBinding`（四面体ケージ） | 変更しない。Phase 4 では使わない |

### Math の外からの利用（需要）

Root 全体の .h/.cpp/.inl を名前で検索した（2026-12-17）。

| 対象 | 呼出箇所 |
|---|---|
| `DifferentialTriangleMesh`、`HeatDistances` | Root/Tests/MathExpansionPhase4Tests.cpp のみ |
| `ComputeHomology` | Root/Tests/GeometryAdvancedTests.cpp、GeometryAdvancedBenchmarks.cpp のみ |
| Geometry/Processing、Geometry/Advanced、Geometry/Topology、Math/DifferentialGeometry の include | Animation、Renderer、Physics、Scene、Character、Editor、Assets、Gltf、Audio、UI、Core、Graph からは 0 件。Debug/GeometryIntegration.h が include するのは Meshing2D、Volumetric、Voronoi3D のみ |

製品コードに DEC・DDG の利用点は見つからなかった。このため Application は Phase 3 の CVT と同様、テストでの既存 DDG との比較と解析解による検証とする（§4）。

## 2. 層と依存

- Master L37「Graph や DEC への接続は Geometry 側の薄い利用層に置く」と Graph Theory Roadmap L82「Geometry/DEC の責務」に従い、新規コードは Root/Root/Raven/Geometry/DEC/、namespace Raven::geometry に置く。
- 依存は Geometry（Core、Topology）、Math（SparseMatrix、MatrixFreeSolver、Vector）、標準ライブラリのみ。Math は Geometry に依存しない（既存方針）ので、Math の `DifferentialTriangleMesh` との比較はテストで行う。
- Raven/Graph、Physics、Runtime 系への依存は作らない。
- 既存の `HalfEdgeMesh`、`DifferentialTriangleMesh`、`ComputeHomology`、`SurfaceProcessing` の API と挙動は変更しない。

## 3. 方針（詳細は Baseline）

Master の Foundation（L99）に従い、2 次元の向き付き単体複体（三角形・多角形の曲面）について、向き付き incidence（d0、d1）、cochain と chain の受け渡し、対角 Hodge star を最小構成で追加する。既存 F2 homology（向きなし）と符号付き作用素は型と関数を分ける。Hodge star は既存 DDG と同じ値（⋆1 は cotan、⋆0 は面積 / 3）を最初の構成とし、circumcentric の双対面積、barycentric の双対構成、Whitney/Galerkin の質量行列の比較は Advanced Candidates（§6）とする。

## 4. Application 候補

Master L100 は「境界条件付き幾何 PDE 一件を選び既存 DDG と比較」とする。§1 のとおり製品の利用点はない。

| 候補 | 確認した事実・内容 | 評価 |
|---|---|---|
| 曲面の Dirichlet Poisson（−Δu = f、境界で u = g） | DEC の Laplacian d0ᵀ⋆1d0 は既存 K と同じ行列になる設計（Baseline §5）。製造解・解析解で収束を測れる。系は Dirichlet 消去後に SPD | **DE00 の提案**。平面の正方形と、境界付き半球（Baseline §6）の 2 メッシュ族で検証 |
| heat method の測地距離 | 既存 `HeatDistances` が同じ K と M で実装済み | 既存との重複が大きいので初期対象外 |
| Hodge decomposition、調和 1-form | 1-form の Laplacian と codifferential が必要 | Master L101 の後続候補 |
| 四面体の体積 PDE | Tetrahedral3D はあるが 3 次元の DEC 複体が必要 | Master L101 の後続候補 |

Dirichlet Poisson を採用するかは本書の PR レビューでユーザーが確定する。

## 5. 実装順序

| ID | 成果物 | 完了条件 |
|---|---|---|
| DE00 | 既存資産、依存、規約、契約、Application、検証計画 | 本書と Baseline の承認 |
| DE01 | `DecComplex2D`（HalfEdgeMesh からの辺番号と向き、d0、d1） | d1·d0 = 0、離散 Stokes、向き反転、境界辺、mod 2 と Betti 数の `ComputeHomology` との一致、失敗入力 |
| DE02 | 対角 Hodge star（⋆0、⋆1、⋆2）と DEC Laplacian | d0ᵀ⋆1d0 と ⋆0 が `DifferentialTriangleMesh` の K と集中質量に一致、定数零空間、⋆1 が非正になる辺の検出と件数、退化・非三角形の失敗 |
| DE03 | Application: 曲面の Dirichlet Poisson | 平面・半球の製造解または解析解に対する誤差と収束次数、`DifferentialTriangleMesh` の K で組んだ系との解の一致、Dirichlet のない成分の失敗、PCG の非収束の伝播 |
| DE04 | 回帰・計測・文書 | 関連 Geometry/Math 回帰の非変更、MSVC x64 Debug/Release、include 解析、組立と求解の時間・CSR 保持容量、未検証範囲 |

各マイルストーンは個別の開始承認を要する（AGENTS.md 1.1）。DE00 は PR 546 でマージ済み。DE01〜DE04 は実施済み（記録は §9〜§12、PR 547）。2026-12-17 にユーザーが DE02〜DE04 の一括実施を承認した（「DE04までまとめて実行して問題ありません。」）。§7 の完了条件を満たし、Phase 4 を完了とした（§12）。

## 6. Advanced Candidates

Master L101 のとおり、circumcentric の双対体積（符号付きとメッシュ条件）、barycentric の双対構成、Whitney/Galerkin の質量行列の比較、codifferential、Hodge Laplacian（1-form）、Hodge decomposition、体積 PDE（四面体複体）は需要と DE01〜DE04 の結果を根拠に別途承認する。多角形面の Hodge star、QuadEdgeMesh からの構築、float 版も初期対象外。

2026-12-18 にユーザーが計画 DA00（文書のみ）を承認した。詳細（確認した事実、製品の呼び出し元、配置・依存・検証・リスク）は [DA00 Baseline](Raven_DEC_DA00_Baseline.md)。master `4323c60` の名前検索で、どの候補にも製品コードの呼び出し元はなく、Application は DE03 と同じくテストで行う（Baseline §2）。既存の ⋆1（cotan）は circumcentric の ⋆1 と同じ値で、⋆0（面積 / 3）は barycentric（Baseline §1）。

| ID | 候補（Master L101） | 成果物 | 依存 | 状態 |
|---|---|---|---|---|
| DA00 | — | 計画（本節と DA00 Baseline） | なし | 実施（§13） |
| DA01 | circumcentric | 符号付き circumcentric ⋆0 とメッシュ条件の診断 | DE02 | 実施（§14） |
| DA02 | barycentric | barycentric ⋆1 と DE03 での比較 | DE02、DE03 | 実施（§15） |
| DA03 | Whitney/Galerkin | P1 一致質量 M0 と Whitney 1-form 質量 M1 | DE01 | 実施（§16） |
| DA04 | codifferential、Hodge Laplacian | δ1、δ2 と 1-form の Hodge Laplacian | DE02 | 実施（§17） |
| DA05 | Hodge decomposition | 1-form の exact・coexact・harmonic 分解（テストでの Application） | DA04 | 実施（§18） |
| DA06 | 体積 PDE（前半） | `TetMesh` からの 3 次元複体と d0・d1・d2 | DE01 の規約 | 実施（§19） |
| DA07 | 体積 PDE（後半） | 3 次元の対角 Hodge star と体積の Dirichlet Poisson | DA06、DA01・DA02 の結果 | 実施（§20） |

各マイルストーンは個別の開始承認を要する（AGENTS.md 1.1）。推奨順序は番号順（Baseline §5）。

## 7. Verification / Completion Criteria

Master の CS-S06 と Phase 4 の Verification（L102）に従う。独立参照は既存の `DifferentialTriangleMesh`（K、集中質量）、`ComputeHomology`（F2 境界と Betti 数）、解析解・製造解。閾値は各マイルストーンの開始時に固定し、失敗を隠すために緩めない。compiler、構成、コマンド、メッシュ寸法を記録する。DE00〜DE04 の承認済み範囲と Application 1 件が検証されれば Phase 4 完了とする。Advanced Candidates の全実装は不要。

## 8. DE00 Record

2026-12-17 ユーザーが DE00（文書のみ）の着手を承認。DE01 以降は別途開始承認を要する。文書のみで、ビルド・テストは対象外。API のコンパイル適合性、数値結果、性能は未検証。

## 9. DE01 Record（向き付き複体と離散外微分 d0・d1）

2026-12-17 ユーザーが DE01 の着手を承認（「承認します」）。基準 SHA `7e3928bf6712bb9b2d61c5f142759accc6984588`。

### 追加・変更したもの

| ファイル | 内容 |
|---|---|
| Root/Root/Raven/Geometry/DEC/DecComplex.h/.cpp | `DecComplex2D::Build(const HalfEdgeMesh&)`、`DecEdge`（始点・終点・代表半辺・境界辺か）、`DecOrientedEdge`（辺と ±1）、`GetD0()`／`GetD1()`（`math::SparseMatrix<double>`）。番号と向きは Baseline §3 のとおり |
| Root/Tests/DecExteriorDerivativeTests.cpp | 8 メッシュ（三角形 1 枚、正方形、四角形 + 三角形の多角形メッシュ、正八面体、3×3 格子、中央セルを抜いた 3×3 格子（環状）、4×4 トーラス、孤立頂点と 2 成分）で検査 |
| scripts/test-windows-dec.ps1 | MSVC x64 Debug/Release のビルドと実行 |
| Root/Root/Raven.Foundation.Items.props、Raven.Foundation.vcxproj.filters、structure.txt | DecComplex.h/.cpp の登録（filter `Raven\Geometry\DEC` を新設） |

Baseline §4 との差: `Build` の失敗は面 0 個の EmptyInput と、CSR 組立（`FromCOO`）失敗時の CapacityExceeded。後者は HalfEdgeMesh 側で要素数が 32 ビットに制限されるため現状の入力では起きず、テストしていない。cochain・chain の新しい型は作っていない（Baseline §1 のとおり `std::span<double>`）。Raven/Graph には依存しない。

### 検証結果

| 構成 | 結果 |
|---|---|
| Linux g++ 13.3.0 `-std=c++23 -O1 -Wall -Wextra` | 全項目合格、DEC のファイルに警告なし |
| Linux clang 18.1.3 `-O2 -DNDEBUG -Wall -Wextra` | 全項目合格、DEC のファイルに警告なし |
| Linux g++ 13.3.0 `-fsanitize=address,undefined` | 全項目合格、検出なし |
| MSVC x64 Debug/Release（`scripts/test-windows-dec.ps1`、cl 19.51.36260、ユーザーの PC で Remote Control、HEAD 487363c） | Debug・Release とも全項目合格、`/W4` で build.log 全体の警告 0 件。実行時に `'vswhere.exe' is not recognized` が 1 行出たがビルド・テストは完了（原因は未調査） |

検査項目（すべてのメッシュで実施。ComputeHomology との照合は三角形のみのメッシュ）:

- 辺番号: 代表半辺が twin より小さく面を持つこと、辺番号が代表の昇順、始点・終点・境界辺の判定、半辺→辺の対応と符号。
- d1·d0 = 0: CSR の積を計算し全成分が厳密に 0。
- 接続の形: d0 の各行が (始点 −1, 終点 +1)、d1 の列が境界辺で +1 の 1 個、内部辺で符号が逆の 2 個。
- 離散 Stokes: 固定 seed（20261217）の整数値 cochain・chain 8 組で ⟨d u, c⟩ = ⟨u, ∂c⟩ が厳密に成立（d0、d1）。∂1∂2σ = 0。
- 向き反転: 全面を反転したメッシュで、反対称な整数値の 1-cochain の面ごとの周回和が符号反転（少なくとも 1 面で非零であることも確認）、d1·d0 = 0 も成立。
- F2 homology: 実数上の階数から求めた Betti 数が `ComputeHomology` と一致し、d0・d1 の mod 2 の非零集合が `ComputeHomology` の境界列と一致。
- 既知の Betti 数: 三角形・正方形・多角形・3×3 格子 (1, 0, 0)、正八面体 (1, 0, 1)、環状 (1, 1, 0)、トーラス (1, 2, 1)、孤立頂点と 2 成分 (3, 0, 0)。
- 失敗と寿命: 面 0 個で EmptyInput（m_Element は NoElement）。HalfEdgeMesh を破棄した後も `DecComplex2D` を使える。

テストの検出力の確認として、twin の符号を +1 にした変異版（テストのみの一時ファイル、コミットしていない）では 8 メッシュすべてで失敗を検出した（32 件）。

### 確認した事実と未検証・残課題

- d0・d1 の値は ±1 のみで、`FromCOO` の重複加算による打ち消しはない（HalfEdgeMesh が多様体を保証するため）。
- 未検証: Foundation プロジェクト全体の MSBuild（CI の Windows Build で確認される）、大規模メッシュでの組立時間と保持容量（DE04 の範囲）、HalfEdgeMesh が拒否する非多様体・向き付け不能な入力（DEC 側には到達しない）。
- DE02〜DE04 はユーザーの一括承認により同じ PR で実施した（§10〜§12）。

## 10. DE02 Record（対角 Hodge star と DEC Laplacian）

基準は DE01 と同じブランチ（PR 547）。

### 追加・変更したもの

| ファイル | 内容 |
|---|---|
| Root/Root/Raven/Geometry/DEC/DecHodgeStar.h/.cpp | `DecHodgeStar2D`（`m_Star0`、`m_Star1`、`m_Star2`、`m_NonPositiveStar1Count`、`m_FirstNonPositiveStar1`）、`BuildDiagonalHodgeStar(complex, positions)`、`BuildDecLaplacian0(complex, star)`（d0ᵀ⋆1d0 を辺ごとの 2×2 ブロックで直接組立） |
| Root/Tests/DecHodgeStarTests.cpp | DDG との比較、解析値、⋆1 の符号、失敗入力 |
| Root/Tests/DecTestSupport.h | DE02〜DE04 のテスト共通部品（正方形・半球・正八面体の生成、DEC と DDG の構築） |

面の 3 辺は d1 の行から取り、各辺の対頂点の cot を DifferentialTriangleMesh と同じ正規化（最長辺 scale、`hypot`）で計算する。退化判定も同じ式（正規化した外積の長さ ≤ 8ε）。Baseline §5 との差: `BuildDecLaplacian0` は ⋆1 の長さ不一致で InvalidArgument に加え、非有限の ⋆1 で NonFiniteInput を返す。

### 検証結果（許容値は開始時に固定: 行列の最大成分に対する相対誤差 1e−12）

- d0ᵀ⋆1d0 と ⋆0 が `DifferentialTriangleMesh<double>` の `GetStiffness()`・`GetMassDiagonal()` と一致（正方形 8×8、内部頂点を 3 次元にずらした正方形、正八面体、半球 n = 4・16）。L は厳密に対称、L·1 = 0（許容値内）、⋆0 の総和 = ⋆2 から求めた総面積。
- 解析値: 直角二等辺三角形 1 枚で ⋆0 = 1/6、⋆2 = 2、脚の ⋆1 = 0.5、斜辺の ⋆1 = 0（誤差 1e−15 以内）。正八面体で全辺 ⋆1 = 1/√3。
- ⋆1 の符号: 直角二等辺の 4×4 格子で ⋆1 ≤ 0 の辺は 16 本（対角線、⋆1 = 0）。共有辺の両側の対角が約 157.4° の組で共有辺の ⋆1 = −2.4（解析値）と件数 1。
- 失敗: 座標数の不一致（InvalidArgument）、NaN 座標（NonFiniteInput、頂点番号）、一直線上の面（DegenerateElement、面番号）、四角形面（InvalidArgument、面番号）、⋆1 の長さ不一致・非有限（Laplacian）。孤立頂点の ⋆0 = 0。

## 11. DE03 Record（Application: 曲面の Dirichlet Poisson）

### 追加・変更したもの

| ファイル | 内容 |
|---|---|
| Root/Root/Raven/Geometry/DEC/DecPoisson.h/.cpp | `SolveDecDirichletPoisson(complex, star, source, dirichletVertices, dirichletValues, options)` → `DecPoissonResult`（`m_Solution`、`m_Solve`、`m_UnknownCount`）。Dirichlet 列を右辺へ移して消去し、既存 `SolveMatrixFreePCG` + `MatrixFreeJacobi` で解く。連結成分の判定は辺の Union-Find（Raven/Graph に依存しない） |
| Root/Tests/DecPoissonTests.cpp | 収束、DDG 系との整合、1 次関数の再現、失敗入力 |

Baseline §6 との差: 全頂点が Dirichlet の場合は PCG を呼ばず `m_Solve` を Converged・反復 0・残差 0 とする。消去後の対角に正でない値がある場合は InvalidArgument（成分の検査を通った入力では起きない想定で、テストしていない）。

### 検証結果（閾値は開始時に固定: PCG 相対残差 1e−12・上限 10000、L2 誤差比 ≥ 3.0、DDG 残差 ≤ 1e−10）

L2 誤差は ⋆0 重み付き、DDG 残差は DEC の解を `DifferentialTriangleMesh` の K u = M f（Dirichlet でない行）に代入した相対残差。値は Linux g++ 13.3.0 `-O2`。

| メッシュ | n | 未知数 | PCG 反復 | L2 誤差 | 最大誤差 | L2 誤差比 | DDG 残差 |
|---|---|---|---|---|---|---|---|
| 正方形 u = sin(πx)sin(πy) | 8 | 49 | 1 | 6.4754e−3 | 1.2951e−2 | — | 2.8e−15 |
| | 16 | 225 | 1 | 1.6095e−3 | 3.2190e−3 | 4.023 | 2.7e−14 |
| | 32 | 961 | 1 | 4.0179e−4 | 8.0358e−4 | 4.006 | 2.6e−13 |
| | 64 | 3969 | 2 | 1.0041e−4 | 2.0082e−4 | 4.001 | 7.8e−13 |
| 単位半球 u = z | 4 | 25 | 6 | 9.6819e−3 | 1.6521e−2 | — | 1.8e−15 |
| | 8 | 113 | 20 | 2.3423e−3 | 5.3835e−3 | 4.133 | 9.3e−15 |
| | 16 | 481 | 43 | 5.8928e−4 | 1.6625e−3 | 3.975 | 4.3e−13 |
| | 32 | 1985 | 89 | 1.4773e−4 | 4.9205e−4 | 3.989 | 9.6e−13 |

- 正方形の PCG が 1〜2 反復なのは、直角二等辺の格子では対角線の ⋆1 が 0 で作用素が 5 点差分と同じになり、sin(πx)sin(πy) の格子値がその固有ベクトルで、集中質量と Jacobi の対角が内部で一定のため（右辺が固有ベクトル）。計測（DE04）では f = 1 を使う。
- 1 次関数の再現: 内部頂点を平面内でずらした正方形 8×8 で f = 0、g = 1 + 2x + 3y の解の最大誤差 1.5e−12（閾値 1e−9）。右辺へ移す符号を反転した変異版（コミットなし）では最大誤差 8.2 で失敗を検出した。
- 失敗: source・g・⋆ の長さ不一致、非有限の source、範囲外の Dirichlet 頂点（IndexOutOfRange、添字）、重複（DuplicateElement、2 回目の添字）、Dirichlet なし（InvalidArgument、頂点 0）、Dirichlet のない第 2 成分（最小頂点 4）、Dirichlet のない孤立頂点（頂点 8）。全成分に Dirichlet があれば解ける。全頂点 Dirichlet は g を返す。反復上限 2 では `m_Solve.m_Status` が IterationLimit で、Dirichlet 頂点は g のまま、解は有限。

## 12. DE04 Record（回帰・計測・include 解析）

### 追加したもの

| ファイル | 内容 |
|---|---|
| Root/Tests/DecBenchmarks.cpp | 組立（HalfEdgeMesh、DecComplex2D、Hodge star、Laplacian）・`DifferentialTriangleMesh::Build`・Poisson 求解の時間（5 回中央値）と CSR 容量。Debug は `--quick` |
| scripts/audit-dec-includes.py | Math→Geometry の include がないこと、Geometry/DEC の include 範囲（Math、Geometry の Core・Topology・DEC、標準ライブラリ）、登録と structure.txt、Geometry/DEC の外からの利用点、ヘッダー単独コンパイル |
| scripts/test-windows-dec.ps1 | DE02・DE03 のテスト、関連回帰（GeometryTopologyTests、MathExpansionPhase4Tests）、計測を追加 |

### 検証結果

| 構成 | 結果 |
|---|---|
| Linux g++ 13.3.0 `-O1 -Wall -Wextra` | DEC 4 本（DE01〜DE03 のテストと計測 `--quick`）全合格、DEC のファイルに警告なし。GeometryTopologyTests、MathExpansionPhase4Tests 合格 |
| Linux clang 18.1.3 `-O2 -DNDEBUG -Wall -Wextra` | DEC 4 本全合格、警告なし |
| Linux g++ `-fsanitize=address,undefined` | DEC 4 本全合格、検出なし |
| include 解析（`python3 scripts/audit-dec-includes.py --cxx g++`／`--cxx clang++`） | 違反なし。Math 281 ファイルに Geometry の include なし。ヘッダー単独コンパイル 3/3（`-Wpedantic -Werror`）。Geometry/DEC の外からの利用点なし |
| MSVC x64 Debug/Release（`scripts/test-windows-dec.ps1`） | Debug・Release とも DecExteriorDerivativeTests、DecHodgeStarTests、DecPoissonTests、GeometryTopologyTests、MathExpansionPhase4Tests、DecBenchmarks 全合格、`/W4` で build.log 全体の警告 0 件（HEAD ac63ce3、i9-10900K、cl 19.51.36260、ユーザーの PC で Remote Control）。DecPoissonTests の誤差比・DDG 残差（最大 9.791e−13）・1 次関数の再現誤差（1.538e−12）は Debug と Release で同じ表示 |

### 計測値（Linux、Xeon 2.10GHz 4 コア、g++ 13.3.0 `-O2 -DNDEBUG`。ms、5 回中央値の参考値。Poisson は正方形 f = 1、半球 f = 2z、g = 0、PCG 相対残差 1e−10）

| メッシュ | n | V | E | F | HalfEdge | DecComplex | Hodge star | Laplacian | DDG Build | Poisson | PCG 反復 | d0 bytes | d1 bytes | L bytes | DDG K bytes |
|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|
| 正方形 | 64 | 4225 | 12416 | 8192 | 1.842 | 1.941 | 0.786 | 1.859 | 10.015 | 23.012 | 131 | 623624 | 589832 | 558096 | 558096 |
| | 128 | 16641 | 49408 | 32768 | 6.594 | 7.899 | 3.412 | 8.104 | 44.867 | 195.641 | 264 | 2492424 | 2359304 | 2230288 | 2230288 |
| | 256 | 66049 | 197120 | 131072 | 31.977 | 49.541 | 13.378 | 41.131 | 226.170 | 1429.210 | 532 | 9965576 | 9437192 | 8917008 | 8917008 |
| 半球 | 32 | 2113 | 6208 | 4096 | 1.128 | 0.676 | 0.413 | 0.574 | 4.230 | 7.789 | 81 | 311816 | 294920 | 279056 | 279056 |
| | 64 | 8321 | 24704 | 16384 | 5.415 | 2.871 | 1.681 | 3.230 | 18.648 | 59.352 | 168 | 1246216 | 1179656 | 1115152 | 1115152 |
| | 128 | 33025 | 98560 | 65536 | 24.466 | 18.630 | 6.986 | 18.034 | 116.353 | 494.864 | 346 | 4982792 | 4718600 | 4458512 | 4458512 |

### 計測値（MSVC x64 Release、i9-10900K。ms、5 回中央値の参考値。条件は上と同じ）

| メッシュ | n | HalfEdge | DecComplex | Hodge star | Laplacian | DDG Build | Poisson | PCG 反復 | d0 bytes | d1 bytes | L bytes | DDG K bytes |
|---|---|---|---|---|---|---|---|---|---|---|---|---|
| 正方形 | 64 | 1.558 | 2.216 | 0.585 | 1.818 | 11.911 | 12.152 | 131 | 536296 | 502504 | 470768 | 470768 |
| | 128 | 6.051 | 9.141 | 2.473 | 6.667 | 49.337 | 88.744 | 264 | 2607352 | 2474232 | 1607856 | 1607856 |
| | 256 | 25.237 | 37.355 | 9.806 | 35.960 | 231.161 | 739.619 | 532 | 9042712 | 8514328 | 7994144 | 7994144 |
| 半球 | 32 | 0.840 | 1.043 | 0.346 | 1.083 | 6.201 | 4.308 | 81 | 340984 | 324088 | 308224 | 308224 |
| | 64 | 3.221 | 3.891 | 1.345 | 3.547 | 23.532 | 31.213 | 168 | 1180792 | 1114232 | 1049728 | 1049728 |
| | 128 | 12.731 | 16.678 | 5.418 | 16.134 | 111.114 | 248.735 | 346 | 4106600 | 3842408 | 5241376 | 5241376 |

V・E・F と PCG 反復数は Linux と同じ。バイト数は Linux と異なる。`SparseMatrix::GetStorageBytes` は std::vector の capacity から計算する（SparseMatrix.inl:145）ため、標準ライブラリの capacity の増え方の違いを含む値で、格納している非零数そのものではない。

### 計測から読める事実と未検証・残課題

- L（d0ᵀ⋆1d0）の CSR 容量は Linux・MSVC とも全寸法で DDG の K と同じバイト数。
- この計測では HalfEdgeMesh + DecComplex2D + Hodge star + Laplacian の組立時間の和が `DifferentialTriangleMesh::Build` より短い（例: 正方形 n = 256 で Linux 136.0 ms 対 226.2 ms、MSVC Release 108.4 ms 対 231.2 ms）。DDG は曲率・距離用のデータも作るため、同じ処理量の比較ではない。
- PCG 反復はメッシュ幅を半分にするとほぼ 2 倍（Jacobi 前処理の CG で、条件数がメッシュ幅の −2 乗に比例する場合の反復数の増え方と同じ）。Phase 2 の前処理（IC(0) など）や Multigrid は使っていない。
- MSVC の実行時に `'vswhere.exe' is not recognized` が表示されたが、ビルド・テストは完了した（原因は未調査）。
- 未検証: Foundation プロジェクト全体の MSBuild（CI の Windows Build で確認）、GeometryAdvancedTests（ComputeHomology の既存回帰。Debug/GeometryIntegration と Physics の .cpp を要するため DEC のスクリプトには含めず、Geometry/Advanced は変更していない）、メモリのピーク（CSR の容量のみ記録）、割当回数、float。
- Advanced Candidates（§6）は未着手で、着手には別途承認を要する。（2026-12-18 追記: 計画 DA00 を §13 に記録）

### Phase 4 完了

§7 の完了条件（DE00〜DE04 の承認済み範囲と Application 1 件）に対し、DE00〜DE04 と Application（曲面の Dirichlet Poisson）の実装・検証を §9〜§12 のとおり記録した。

## 13. DA00 Record（Advanced Candidates の計画）

2026-12-18 ユーザーが DA00（文書のみ）を承認（判断カードで「DA00 を承認」を選択）。基準 SHA `4323c60`。[DA00 Baseline](Raven_DEC_DA00_Baseline.md) を追加し、§6 の表と Master の Phase 4 行を更新した。文書のみのためビルド・テストは対象外。DA01 以降は未着手で、それぞれ別途開始承認を要する。

## 14. DA01 Record（circumcentric ⋆0 とメッシュ条件の診断）

2026-12-18 ユーザーが DA01 の着手を承認（「承認します」）。基準 SHA `fa5d1e5`（PR 548 マージ後の master）。実装コミット `95ae285`。

### 追加・変更したもの

| ファイル | 内容 |
|---|---|
| Root/Root/Raven/Geometry/DEC/DecHodgeStar.h/.cpp | `DecCircumcentricHodgeStar2D`（`m_Star`、`m_NonPositiveStar0Count`、`m_FirstNonPositiveStar0`、`m_ObtuseFaceCount`、`m_FirstObtuseFace`）と `BuildCircumcentricHodgeStar(complex, positions)`。既存 `BuildDiagonalHodgeStar` と内部の共通実装を使い、⋆1・⋆2・失敗判定は同じ計算。⋆0 だけを三角形ごとの符号付き Voronoi 面積 (\|vp\|²·cot∠q + \|vq\|²·cot∠p) / 8 の和にする。⋆0 の符号は変えない |
| Root/Tests/DecCircumcentricTests.cpp | 解析値、既存とのビット一致、総和、診断、失敗入力、DE03 の Poisson での比較 |
| scripts/test-windows-dec.ps1 | DecCircumcentricTests を追加 |

製品ファイルの追加はないため、Raven.Foundation.Items.props・vcxproj.filters・structure.txt は変更していない。既存 `BuildDiagonalHodgeStar` の出力は、既存テスト（DecHodgeStarTests、DecPoissonTests）の表示値が DE03 の記録（§11）と同じであることで確認した。DecHodgeStar.h のコメントに、既存 ⋆1 が circumcentric の ⋆1 と同じ値であることを追記した。

### 検証結果（閾値は開始時に固定: 解析値の絶対誤差 1e−14、総和と既存比較は ⋆0 最大値に対する相対 1e−12、Poisson は DE03 と同じ）

| 構成 | 結果 |
|---|---|
| Linux g++ 13.3.0 `-O1 -Wall -Wextra` | DEC 5 本（DE01〜DE03、DA01 のテストと計測 `--quick`）、GeometryTopologyTests、MathExpansionPhase4Tests 全合格、警告 0 件 |
| Linux clang 18.1.3 `-O2 -DNDEBUG -Wall -Wextra` | 同上、全合格、警告 0 件 |
| Linux g++ `-fsanitize=address,undefined` | 同上、全合格、検出なし |
| include 解析（`scripts/audit-dec-includes.py --cxx g++`／`clang++`） | 違反なし、ヘッダー単独コンパイル 3/3、Geometry/DEC の外からの利用点なし |
| MSVC x64 Debug/Release（`scripts/test-windows-dec.ps1`、cl 19.51.36260、i9-10900K、ユーザーの PC で Remote Control、HEAD 95ae285） | Debug・Release とも全合格、警告 0 件。tests.log は Debug と Release で同一。実行時に `'vswhere.exe' is not recognized` が 1 行出たがビルド・テストは完了（DE01〜DE04 と同じ） |

検査項目:

- 解析値: 直角二等辺三角形 1 枚で ⋆0 = (1/4, 1/8, 1/8)、鈍角の面 0。底辺 2・高さ 0.25 の二等辺三角形で ⋆0 = (−0.40625, −0.40625, 1.0625)、⋆0 ≤ 0 の頂点 2（最小番号 0）、鈍角の面 1。DE02 の鈍角の 2 枚（高さ 0.2）で ⋆0 = (−1.1, −1.1, 1.3, 1.3)、鈍角の面 2。
- 直角二等辺の 4×4 格子: ⋆0 は内部 h²、辺上 h²/2、角 h²/4（正方格子の Voronoi セルの面積）。鈍角の面 0。
- 既存との一致: 7 メッシュ（正方形 8、内部をずらした正方形 8、正三角形のパッチ 6、正八面体、半球 4・16、鈍角の 2 枚）で ⋆1・⋆2・⋆1 の診断が `BuildDiagonalHodgeStar` とビット一致。正三角形のパッチと正八面体で ⋆0 が barycentric と一致。
- 総和: 7 メッシュで Σ⋆0 − 総面積は Linux・MSVC とも最大 3.553e−14（正三角形のパッチ）。
- 失敗: 座標数の不一致、NaN 座標、退化面、四角形面が既存と同じ状態・要素番号で失敗。孤立頂点の ⋆0 = 0 は ⋆0 ≤ 0 として数える。
- テストの検出力: ⋆0 の式で cot∠q と cot∠p を入れ替えた変異版（コミットしていない）は 11 件の失敗を検出した。

### Poisson での比較（DE03 の 2 メッシュ族。⋆0 は右辺 ⋆0·f にだけ使うので行列は同じ。誤差は両方とも barycentric ⋆0 重み付きの L2。Linux・MSVC Debug/Release で同じ表示値）

| メッシュ | n | barycentric L2 | 比 | circumcentric L2 | 比 | PCG 反復 | ⋆0 ≤ 0 | 鈍角の面 |
|---|---|---|---|---|---|---|---|---|
| 正方形 | 8 | 6.4754e−3 | — | 6.4754e−3 | — | 1 | 0 | 0 |
| | 16 | 1.6095e−3 | 4.023 | 1.6095e−3 | 4.023 | 1 | 0 | 0 |
| | 32 | 4.0179e−4 | 4.006 | 4.0179e−4 | 4.006 | 1 | 0 | 0 |
| | 64 | 1.0041e−4 | 4.001 | 1.0041e−4 | 4.001 | 2 | 0 | 0 |
| 単位半球 | 4 | 9.6819e−3 | — | 1.1154e−2 | — | 6 | 0 | 0 |
| | 8 | 2.3423e−3 | 4.133 | 3.0230e−3 | 3.690 | 20 | 0 | 0 |
| | 16 | 5.8928e−4 | 3.975 | 7.8041e−4 | 3.874 | 43 | 0 | 0 |
| | 32 | 1.4773e−4 | 3.989 | 1.9670e−4 | 3.968 | 89 | 0 | 0 |

### 計測から読める事実と未検証・残課題

- 正方形では 2 つの ⋆0 が内部頂点で同じ h² になり、境界は Dirichlet なので、解は同じになる（表の値も同じ）。
- 半球では、この 4 寸法とも circumcentric ⋆0 の方が L2 誤差が大きい（n = 32 で 1.33 倍）。誤差比はどちらも閾値 3.0 以上。この差が他のメッシュ族でも同じかは未検証。
- DE03 の 2 メッシュ族には鈍角の面がなく、負の ⋆0 は Poisson では試していない。内部をずらした正方形 8 には鈍角の面が 59 個あるが ⋆0 ≤ 0 の頂点はなかった。
- 未検証: Foundation プロジェクト全体の MSBuild（CI の Windows Build で確認）、⋆0 を逆数に使う用途（DA04 で扱う）、float。
- DA02 以降は未着手で、それぞれ別途開始承認を要する。

## 15. DA02 Record（barycentric ⋆1）

2026-12-18 ユーザーが DA02 の着手を承認（「承認します」）。基準 SHA `745e680`（PR 549 マージ後の master）。実装コミット `0ee52f5`。

### 追加・変更したもの

| ファイル | 内容 |
|---|---|
| Root/Root/Raven/Geometry/DEC/DecHodgeStar.h/.cpp | `BuildBarycentricHodgeStar(complex, positions)` → `DecHodgeStar2D`。DE02・DA01 と内部の共通実装を使い、⋆0・⋆2・失敗判定は同じ計算。⋆1 だけを、辺を含む各三角形の重心から辺の中点までの長さの和 / 辺長にする（対頂点を原点にして \|toOrigin + toTarget\| / 6 を辺長で割る） |
| Root/Tests/DecBarycentricTests.cpp | 解析値、既存とのビット一致、⋆1 の正値性、Laplacian の対称性と定数零空間、失敗入力、DE03 の Poisson での比較 |
| Root/Tests/DecTestSupport.h、DecCircumcentricTests.cpp | DA01 のテストにあった正三角形のパッチ・内部をずらした正方形・鈍角の 2 枚の生成を共通部品へ移動（内容は変更なし） |
| scripts/test-windows-dec.ps1 | DecBarycentricTests を追加 |

製品ファイルの追加はないため、Raven.Foundation.Items.props・vcxproj.filters・structure.txt は変更していない。既存テスト（DecHodgeStarTests、DecPoissonTests、DecCircumcentricTests）の表示値は §11・§14 の記録と同じ。

### 検証結果（閾値は開始時に固定: 解析値の絶対誤差 1e−14、既存比較と L·1 は最大値に対する相対 1e−12。Poisson は収束することだけを判定し、誤差と誤差比は記録のみ。DA00 Baseline §4 DA02 のとおり）

| 構成 | 結果 |
|---|---|
| Linux g++ 13.3.0 `-O1 -Wall -Wextra` | DEC 6 本（DE01〜DE03、DA01、DA02 のテストと計測 `--quick`）、GeometryTopologyTests、MathExpansionPhase4Tests 全合格、警告 0 件 |
| Linux clang 18.1.3 `-O2 -DNDEBUG -Wall -Wextra` | 同上、全合格、警告 0 件 |
| Linux g++ `-fsanitize=address,undefined` | 同上、全合格、検出なし |
| include 解析（`scripts/audit-dec-includes.py --cxx g++`／`clang++`） | 違反なし、ヘッダー単独コンパイル 3/3、Geometry/DEC の外からの利用点なし |
| MSVC x64 Debug/Release（`scripts/test-windows-dec.ps1`、cl 19.51.36260、ユーザーの PC で Remote Control、HEAD 0ee52f5） | Debug・Release とも全合格、警告 0 件。tests.log は Debug と Release でバイト単位で同一 |

検査項目:

- 解析値: 直角二等辺三角形 1 枚で脚の ⋆1 = √5/6、斜辺の ⋆1 = 1/6（cotan では 0.5 と 0）。鈍角の 2 枚で共有辺の ⋆1 = 1/15（cotan では −2.4）。直角二等辺の 4×4 格子で対角線 1/3（cotan では 0）、内部の縦横の辺 √5/3、境界の辺 √5/6。
- 既存との一致: 7 メッシュ（正方形 8、内部をずらした正方形 8、正三角形のパッチ 6、正八面体、半球 4・16、鈍角の 2 枚）で ⋆0・⋆2 が `BuildDiagonalHodgeStar` とビット一致。正三角形のパッチと正八面体で ⋆1 が cotan と一致（差は最大 3.331e−16）。
- 7 メッシュすべてで ⋆1 > 0（最小 0.066667、鈍角の 2 枚）、`m_NonPositiveStar1Count` = 0。cotan で ⋆1 ≤ 0 の辺は正方形 8 で 64、ずらした正方形 8 で 35、鈍角の 2 枚で 1。
- d0ᵀ⋆1d0 は厳密に対称、\|L·1\| / max\|L\| は最大 2.456e−16。値は半球 4 だけ Linux（1.585e−16）と MSVC（1.268e−16）で異なり、他は同じ表示値。
- 失敗: 座標数の不一致、NaN 座標、退化面、四角形面が既存と同じ状態・要素番号で失敗。
- テストの検出力: 重心と中点の距離の係数 1/6 を 1/3 にした変異版（コミットしていない）は 5 件の失敗を検出した。

### Poisson での比較（DE03 の 2 メッシュ族。⋆0 は同じで ⋆1 だけを差し替え。誤差は両方とも ⋆0 重み付きの L2。Linux・MSVC Debug/Release で同じ表示値）

| メッシュ | n | cotan L2 | 比 | PCG 反復 | barycentric L2 | 比 | PCG 反復 | barycentric 最大誤差 |
|---|---|---|---|---|---|---|---|---|
| 正方形 | 8 | 6.4754e−3 | — | 1 | 3.3152e−2 | — | 16 | 6.9658e−2 |
| | 16 | 1.6095e−3 | 4.023 | 1 | 3.8576e−2 | 0.859 | 36 | 7.8130e−2 |
| | 32 | 4.0179e−4 | 4.006 | 1 | 4.0013e−2 | 0.964 | 73 | 8.0218e−2 |
| | 64 | 1.0041e−4 | 4.001 | 2 | 4.0376e−2 | 0.991 | 146 | 8.0738e−2 |
| 単位半球 | 4 | 9.6819e−3 | — | 6 | 2.2709e−2 | — | 6 | 2.0749e−2 |
| | 8 | 2.3423e−3 | 4.133 | 20 | 1.9564e−2 | 1.161 | 20 | 2.1745e−2 |
| | 16 | 5.8928e−4 | 3.975 | 43 | 1.9118e−2 | 1.023 | 42 | 2.2532e−2 |
| | 32 | 1.4773e−4 | 3.989 | 89 | 1.9042e−2 | 1.004 | 85 | 2.2655e−2 |

### 計測から読める事実と未検証・残課題

- この 2 メッシュ族では、barycentric ⋆1 の Poisson の L2 誤差はメッシュを細かくしても減らない（誤差比 0.86〜1.16、正方形 n = 64 で 4.04e−2、半球 n = 32 で 1.90e−2）。cotan の誤差比は約 4。
- 正方形では barycentric の PCG 反復がメッシュ幅の半分ごとにほぼ 2 倍（16、36、73、146）。cotan は sin·sin が固有ベクトルになるため 1〜2 反復（§11）。
- barycentric ⋆1 は全辺で正なので、⋆1 の逆数を使う用途（DA04 の δ2）に使える値ではあるが、上の Poisson では収束しなかった。DA04 で使うかは DA04 の開始時に判断する。
- 未検証: 他のメッシュ族（Delaunay でない一般のメッシュ、不規則な細分）での誤差、Foundation プロジェクト全体の MSBuild（CI の Windows Build で確認）、float。
- DA03 以降は未着手で、それぞれ別途開始承認を要する。

## 16. DA03 Record（Whitney/Galerkin 質量行列）

2026-12-18 ユーザーが DA03 の着手を承認（「承認します」）。基準 SHA `c44688b`（PR 550 マージ後の master）。実装コミット `9ed9d49`。

### 開始時に確認した根拠

DA00 Baseline §6 で未確認としていた「d0ᵀM1d0 が P1 剛性 K と一致すること」は、[PyDEC](https://arxiv.org/abs/1103.3076)（Bell, Hirani）§9 の「Whitney 形式の交換性 d_p W = W d_p」と、その帰結として p+1 形式の質量行列から d_pᵀ M_{p+1} d_p で内積行列が得られるという記述で確認した。Whitney 1-form の定義（辺 [v0, v1] に μ0 dμ1 − μ1 dμ0）は同 Definition 8.6 の辺の例と同じ。

### 追加・変更したもの

| ファイル | 内容 |
|---|---|
| Root/Root/Raven/Geometry/DEC/DecWhitneyMass.h/.cpp | `DecWhitneyMass2D`（`m_Mass0`、`m_Mass1`）と `BuildWhitneyMass(complex, positions)`。M0 は三角形ごとに 面積/6（対角）・面積/12（非対角）。M1 は辺 e（origin → target）の基底 λ_o∇λ_t − λ_t∇λ_o の内積を、∇λ_p·∇λ_q（cot と辺長から）と ∫λ_pλ_q の 4 項に展開して計算する。(e, f) と (f, e) には同じ値を入れ、厳密に対称にする。失敗条件は `BuildDiagonalHodgeStar` と同じ |
| Root/Tests/DecWhitneyMassTests.cpp | 求積による独立参照（辺の中点 3 点の求積は 2 次式に厳密。勾配は n̂ × 辺 / (2·面積) で直接計算）、行和、d0ᵀM1d0 = K、対称性、密な Cholesky による正定値性、一定の 1-form、失敗入力 |
| Root/Root/Raven.Foundation.Items.props、Raven.Foundation.vcxproj.filters、structure.txt | DecWhitneyMass.h/.cpp を登録（filter `Raven\Geometry\DEC`） |
| scripts/audit-dec-includes.py、scripts/test-windows-dec.ps1 | 新規ファイルの監査対象への追加、DecWhitneyMassTests の追加 |

### 検証結果（閾値は開始時に固定: 行列・二次形式の比較は最大値に対する相対 1e−12。正定値性は密な Cholesky のピボットがすべて正）

| 構成 | 結果 |
|---|---|
| Linux g++ 13.3.0 `-O1 -Wall -Wextra` | DEC 7 本（DE01〜DE03、DA01〜DA03 のテストと計測 `--quick`）、GeometryTopologyTests、MathExpansionPhase4Tests 全合格、警告 0 件 |
| Linux clang 18.1.3 `-O2 -DNDEBUG -Wall -Wextra` | 同上、全合格、警告 0 件 |
| Linux g++ `-fsanitize=address,undefined` | 同上、全合格、検出なし |
| include 解析（`scripts/audit-dec-includes.py --cxx g++`／`clang++`） | 違反なし、ヘッダー単独コンパイル 4/4、Geometry/DEC の外からの利用点なし |
| MSVC x64 Debug/Release（`scripts/test-windows-dec.ps1`、cl 19.51.36260、ユーザーの PC で Remote Control、HEAD 9ed9d49） | Debug・Release とも全合格、警告 0 件。tests.log は Debug と Release で同一 |
| MSBuild `Root\Root\Raven.Foundation.vcxproj` Release x64（MSVC 14.44.35207、同じ PC） | 終了コード 0、エラー 0 件、DecWhitneyMass.obj を生成。警告は MSB8029（中間・出力ディレクトリが %TEMP% 配下の clone 先にあることへの警告）のみで、コード由来の警告はなし |

### 結果（Linux g++ の表示値。MSVC で異なった値は下に記載）

| メッシュ | V | E | M0 非零 | M1 非零 | 参照との差 M0 | 参照との差 M1 | d0ᵀM1d0 と K の差 | Cholesky 最小ピボット M0 | 同 M1 | max\|diag M1 − ⋆1\| / max ⋆1 |
|---|---|---|---|---|---|---|---|---|---|---|
| 正方形 8 | 81 | 208 | 497 | 464 | 0 | 1.665e−16 | 1.110e−16 | 1.1849e−3 | 0.25 | 0.3333 |
| ずらした正方形 8 | 81 | 208 | 497 | 968 | 1.700e−16 | 2.334e−16 | 3.861e−16 | 1.1698e−3 | 0.25 | 0.4242 |
| 正三角形のパッチ 6 | 49 | 120 | 289 | 552 | 0 | 3.461e−16 | 2.564e−16 | 6.2236e−2 | 0.2237 | 0.1667 |
| 鈍角の 2 枚 | 4 | 5 | 14 | 17 | 0 | 3.028e−16 | 1.776e−16 | 2.6667e−2 | 0.2825 | 1.1467 |
| 乱数の 3 次元曲面 3 | 16 | 33 | 82 | 141 | 2.094e−16 | 1.707e−16 | 8.756e−17 | 6.0866e−3 | 0.1734 | 0.4206 |
| 正八面体 | 6 | 12 | 30 | 60 | 1.923e−16 | 1.442e−17 | 1.923e−16 | 0.4619 | 0.4588 | 0.1667 |
| 半球 4 | 41 | 104 | 249 | 488 | 2.498e−16 | 3.395e−16 | 3.417e−16 | 1.5825e−2 | 0.2416 | 0.3289 |
| 半球 16 | 545 | 1568 | 3681 | 7712 | 1.762e−16 | 5.000e−16 | 3.334e−16 | — | — | 0.3331 |

- 半球 16 は寸法が大きいため Cholesky を実行していない（テストの表示は 0）。
- MSVC で異なった表示値: 乱数の 3 次元曲面の d0ᵀM1d0 と K の差 1.751e−16、半球 4 の M0 の参照との差 3.747e−16。他は同じ。判定はすべて合格。
- 一定の 1-form（u = (0.3, −0.7, 0)、ω_e = u·(終点 − 始点)）で ωᵀM1ω = \|u\|²·総面積が、平面の 4 メッシュで相対 1e−12 以内に成立。
- 直角二等辺三角形 1 枚で M0 = (面積/12)[[2,1,1],[1,2,1],[1,1,2]]。孤立頂点の M0 の行は空。失敗入力は既存と同じ状態・要素番号。
- テストの検出力: M1 の展開の第 2 項の符号を反転した変異版（コミットしていない）は 21 件の失敗を検出した。

### 計測から読める事実と未検証・残課題

- d0ᵀM1d0 は、8 メッシュで既存 K と丸め誤差の範囲（相対 5e−16 以下）で一致した。
- 直角二等辺の正方形 8 では M1 の非零が 464 で、ずらした正方形 8（968）の半分以下。直角三角形では、斜辺と脚の組の成分が厳密に 0 になり、CSR から除かれる（`FromCOO` の規約）。
- M1 の対角は ⋆1 と一致しない（差は ⋆1 の最大値の 0.17〜1.15 倍）。Zhu らの Remark 2.3（DEC ⋆1 と有限要素の mass lumping の一致）は、ここで計算した一致質量の対角とは別の量で、ここでは照合していない。
- 未検証: M0・M1 を使った求解（逆作用。DA04・DA05 で使うかは各開始時に判断）、float、大規模メッシュの組立時間と保持容量。
- DA04 以降は未着手で、それぞれ別途開始承認を要する。

## 17. DA04 Record（codifferential と 1-form の Hodge Laplacian）

2026-12-18 ユーザーが DA04 の着手を承認（「承認します」）。基準 SHA `e730310`（PR 551 マージ後の master）。実装コミット `889b265`。

### 開始時の決定

- ⋆1 ≤ 0 の扱い: DA00 Baseline §4 DA04 のリスクに挙げた選択肢（失敗にする／DA03 の M1 で ⋆1⁻¹ を避ける）について、ユーザーが「失敗にする（対角 ⋆ のみ）」を選択した（2026-12-18、判断カード）。M1 による Galerkin 版は作っていない。
- 返す形: Δ1 と、その弱形式 W = ⋆1Δ1（対称）の両方を返す（DA00 Baseline の「対称形を返すかは開始時に決定」への決定）。
- ⋆0 ≤ 0 の扱い: DA00 Baseline §4 DA01 のリスク（Hirani らは絶対値を取るのは正しくないとしている）に従い、辺を持つ頂点の ⋆0 ≤ 0 は δ1・Δ1 の失敗にする。辺を持たない孤立頂点は δ1 の行が空になるため失敗にしない。
- 検証メッシュ: DE03 の正方形（直角二等辺）は cotan ⋆1 が 0 以下の辺を含むため、成功系には使わず、失敗系の入力に使う。DE01 のトーラスは座標を持たないため、座標付きトーラスをテスト内で作った（下記）。

### 追加・変更したもの

| ファイル | 内容 |
|---|---|
| Root/Root/Raven/Geometry/DEC/DecHodgeLaplacian.h/.cpp | `BuildCodifferential1`（δ1 = ⋆0⁻¹d0ᵀ⋆1、V×E）、`BuildCodifferential2`（δ2 = ⋆1⁻¹d1ᵀ⋆2、E×F）、`BuildHodgeLaplacian1` → `DecHodgeLaplacian1{m_Laplacian（Δ1 = d0δ1 + δ2d1）, m_WeakLaplacian（W = ⋆1d0⋆0⁻¹d0ᵀ⋆1 + d1ᵀ⋆2d1）}`。W は行列積を作らず、頂点ごと（接する辺の組）と面ごと（辺の組）の寄与を同じ式・同じ順序で足すため厳密に対称。Δ1 は W の行 e を ⋆1_e で割って作る。失敗は InvalidArgument（長さの不一致は NoElement、⋆0 ≤ 0 は頂点番号）、NonFiniteInput、DegenerateElement（⋆1 ≤ 0 の最小の辺番号）、CapacityExceeded。検査順は 長さ → 非有限 → ⋆1 → ⋆0 |
| Root/Tests/DecHodgeLaplacianTests.cpp | 下記の検証と失敗系。座標付きトーラス `MakeTorus(n, m, R, r)`（n は偶数。管方向の格子を段ごとに半分ずらした三角形分割で、cotan ⋆1 が全辺で正になる） |
| Root/Root/Raven.Foundation.Items.props、Raven.Foundation.vcxproj.filters、structure.txt | DecHodgeLaplacian.h/.cpp を登録（filter `Raven\Geometry\DEC`） |
| scripts/audit-dec-includes.py、scripts/test-windows-dec.ps1 | 新規ファイルの監査対象への追加、DecHodgeLaplacianTests の追加 |

### 検証結果（閾値は開始時に固定: 随伴・交換関係・定義との一致は相対 1e−12。乱数は固定 seed 20261218。核の次元は W の完全ピボット消去で、ピボット ≤ 1e−10·max\|W\| を 0 とみなした数値ランク）

| 構成 | 結果 |
|---|---|
| Linux g++ 13.3.0 `-O1 -Wall -Wextra` | DEC 8 本（DE01〜DE03、DA01〜DA04 のテストと計測 `--quick`）、GeometryTopologyTests、MathExpansionPhase4Tests 全合格、警告 0 件 |
| Linux clang 18.1.3 `-O1 -Wall -Wextra` | 同上、全合格、警告 0 件 |
| Linux g++ `-fsanitize=address,undefined` | 同上、全合格、検出なし |
| include 解析（`scripts/audit-dec-includes.py --cxx g++`／`clang++`） | 違反なし、ヘッダー単独コンパイル 5/5、Geometry/DEC の外からの利用点なし |
| MSVC x64 Debug/Release（`scripts/test-windows-dec.ps1`、cl 19.51.36260、ユーザーの PC で Remote Control、HEAD 889b265） | Debug・Release とも DEC 8 本、GeometryTopologyTests、MathExpansionPhase4Tests 全合格、警告 0 件。tests.log は Debug と Release で同一 |

### 結果（Linux g++ の表示値。各値は 4 組の乱数ベクトルでの最大の相対差）

| メッシュ | V | E | F | 最小 ⋆1 | 随伴 d0/δ1 | 随伴 d1/δ2 | Δ1d0 − d0Δ0 | Δ1 − (d0δ1 + δ2d1) | W の核の次元 | b1 |
|---|---|---|---|---|---|---|---|---|---|---|
| 正八面体 | 6 | 12 | 8 | 0.5774 | 1.136e−16 | 1.037e−16 | 3.653e−16 | 1.975e−16 | 0 | 0 |
| トーラス 16×8（R=3、r=1） | 128 | 384 | 256 | 0.2122 | 5.420e−17 | 3.153e−17 | 6.493e−16 | 3.932e−16 | 2 | 2 |
| トーラス 24×12（R=3、r=1） | 288 | 864 | 576 | 0.2330 | 4.961e−17 | 4.886e−17 | 5.866e−16 | 2.189e−16 | 2 | 2 |
| 正三角形のパッチ 6 | 49 | 120 | 72 | 0.2887 | 4.154e−17 | 3.899e−16 | 5.558e−16 | 2.988e−16 | 0 | （境界あり、照合なし） |
| 半球 4 | 41 | 104 | 64 | 0.2870 | 4.403e−17 | 1.913e−16 | 7.139e−16 | 2.108e−16 | 0 | （同上） |
| 半球 8 | 145 | 400 | 256 | 0.1371 | 1.132e−16 | 1.729e−16 | 2.238e−15 | 2.647e−16 | 0 | （同上） |

- MSVC で異なった表示値（乱数ベクトルに依存する列のみ。最小 ⋆1、核の次元は同じ）: 随伴 d0/δ1 は順に 1.136e−16、1.445e−16、7.232e−17、9.514e−17、4.990e−17、2.958e−17、随伴 d1/δ2 は 1.037e−16、5.911e−17、1.319e−16、2.166e−16、1.160e−16、4.939e−17、Δ1d0 − d0Δ0 は 3.653e−16、7.214e−16、5.892e−16、5.261e−16、3.832e−16、1.711e−15、Δ1 − (d0δ1 + δ2d1) は 1.941e−16、3.189e−16、2.958e−16、3.984e−16、4.216e−16、2.279e−16。判定はすべて合格。
- 全メッシュで W は厳密に対称（(e, f) と (f, e) がビット一致）、Δ1 は W の行を ⋆1 で割った値とビット一致、乱数ベクトル 4 本で ωᵀWω ≥ 0。
- 閉曲面（正八面体、トーラス 2 種）で W の核の次元は DE01 の b1（0、2）と一致した。境界のあるメッシュでは核の次元を記録のみ（境界条件なしの W で 0）。
- 失敗系: 正方形 4（cotan ⋆1 ≤ 0 の辺あり）で δ2・Δ1 は DegenerateElement（要素番号は `m_FirstNonPositiveStar1`）、δ1 は成功。正八面体の ⋆0[3] を −0.1 または 0 にすると δ1・Δ1 は InvalidArgument（要素 3）、δ2 は成功。⋆2 の長さ不足で InvalidArgument（NoElement）、⋆2 の NaN で NonFiniteInput。孤立頂点（⋆0 = 0）は δ1 の行が空で Δ1 も成功。
- テストの検出力: 実装に 7 種の変異（δ1 の符号反転、⋆0 での除算の削除、δ2 の ⋆1 除算を乗算に、W の頂点項の ⋆0 除算を乗算に、W の面項の ⋆2 削除、Δ1 の ⋆1 除算の削除、⋆0 の検査を `< 0` に）を入れた版（コミットしていない）は、それぞれ 12、12、12、12、6、18、2 件の失敗を検出した。最初のテストでは W の面項の ⋆2 削除と ⋆0 = 0 の変異を検出できなかったため、Δ1 = d0δ1 + δ2d1 の照合と ⋆0 = 0 の失敗系を追加した。

### 計測から読める事実と未検証・残課題

- 対角 ⋆ による δ1・δ2・Δ1 は、上の 6 メッシュで随伴性と Δ1d0 = d0Δ0 を相対 3e−15 以下で満たした。
- cotan ⋆1 は直角・鈍角の三角形で 0 以下になり得るため（DE02 §10、DA01 §14）、DE03 の正方形メッシュでは δ2・Δ1 は作れない。barycentric ⋆1（DA02）は全辺で正だが、DA04 では cotan ⋆1（`BuildDiagonalHodgeStar`）のみで検証した。
- 未検証: Δ1 を使った求解（DA05 で扱う）、境界のあるメッシュでの境界条件、circumcentric ⋆0（DA01）との組合せ、float、大規模メッシュの組立時間と保持容量。
- DA05 以降は未着手で、それぞれ別途開始承認を要する。

## 18. DA05 Record（1-form の Hodge 分解、Application）

2026-12-18 ユーザーが DA05 の着手を承認（「承認します」）。基準 SHA `67e56b1`（PR 552 マージ後の master）。実装コミット `fa4fa18`。

### 開始時の計測と決定

DA00 Baseline §4 DA05 のリスク（閉曲面では両方の系が特異で、平均 0 の拘束・1 頂点の固定・既存 MINRES のどれを使うかは開始時に計測して決める）について、コミットしていない計測プログラムで比べた。ω は一様乱数、⋆ は `BuildDiagonalHodgeStar`、許容値 1e−12、反復上限 20000。表は反復回数で、どれも Converged、終了時の相対真残差は 1e−12 未満だった。

| メッシュ | 系 | Jacobi PCG（特異な系のまま） | MINRES | Jacobi MINRES | Jacobi PCG（未知数 1 つを 0 に固定） |
|---|---|---|---|---|---|
| 正八面体 | d0ᵀ⋆1d0 | 2 | 2 | 2 | 4 |
| 正八面体 | d1⋆1⁻¹d1ᵀ | 3 | 3 | 3 | 5 |
| トーラス 24×12 | d0ᵀ⋆1d0 | 61 | 63 | 61 | 87 |
| トーラス 24×12 | d1⋆1⁻¹d1ᵀ | 126 | 138 | 125 | 174 |
| トーラス 48×24 | d0ᵀ⋆1d0 | 124 | 130 | 122 | 173 |
| トーラス 48×24 | d1⋆1⁻¹d1ᵀ | 246 | 264 | 241 | 342 |
| 半球 8 | d0ᵀ⋆1d0 | 46 | 56 | 46 | 62 |
| 半球 8 | d1⋆1⁻¹d1ᵀ（境界ありで正則） | 83 | 86 | 83 | — |
| 半球 32 | d0ᵀ⋆1d0 | 183 | 212 | 181 | 251 |
| 半球 32 | d1⋆1⁻¹d1ᵀ（同上） | 325 | 483 | 322 | — |

- 決定: 既存の Jacobi PCG（`math::SolveMatrixFreePCG`、DE03 と同じ）を特異な系のまま使い、右辺を成分ごとに和 0 へ射影して整合させる（平均 0 の右辺）。解は成分ごとに定数を加えて和 0 に正規化する。1 未知数の固定は反復が 1.4 倍程度多く、Jacobi MINRES は PCG と同程度だった。
- 右辺の射影を外した変異版（コミットしていない）では、トーラス 16×8・48×24 と半球 8 で「exact・coexact な入力の残りの成分」が 5.8e−10〜2.1e−9 になって閾値 1e−9 を超えるか近づき、平坦トーラスで PCG が収束しなかった（3 件の失敗）。射影は必要である。
- ⋆1 ≤ 0 は DA04 と同じく失敗（d1⋆1⁻¹d1ᵀ が ⋆1 の逆数を使うため）。⋆0 は使わない。

### 追加・変更したもの

| ファイル | 内容 |
|---|---|
| Root/Root/Raven/Geometry/DEC/DecHodgeDecomposition.h/.cpp | `ComputeDecHodgeDecomposition(complex, star, ω, options)` → `DecHodgeDecompositionResult{m_Exact（d0α）, m_Coexact（δ2β）, m_Harmonic（h）, m_ExactPotential（α）, m_CoexactPotential（β）, m_ExactSolve, m_CoexactSolve}`。α は d0ᵀ⋆1d0α = d0ᵀ⋆1ω（辺を持つ頂点だけが未知数）、β は γ = ⋆2β について d1⋆1⁻¹d1ᵀγ = d1ω、h = ω − d0α − δ2β。頂点の成分は辺で、面の成分は内部辺でつなぎ、境界辺を持たない面の成分だけを特異として扱う。失敗は InvalidArgument（長さの不一致は NoElement、⋆2 ≤ 0 は最小の面番号）、NonFiniteInput、DegenerateElement（⋆1 ≤ 0 の最小の辺番号）、CapacityExceeded。検査順は 長さ → 非有限 → ⋆1 → ⋆2。PCG の未収束は失敗ではなく結果で返す |
| Root/Tests/DecHodgeDecompositionTests.cpp | 下記の検証と失敗系。平坦トーラス（正三角形の周期格子。⋆ は正三角形の値を直接入れる） |
| Root/Tests/DecTestSupport.h、DecHodgeLaplacianTests.cpp | `MakeTorus` を DA04 のテストから共有部品へ移動（内容は変更なし） |
| Root/Root/Raven.Foundation.Items.props、Raven.Foundation.vcxproj.filters、structure.txt | DecHodgeDecomposition.h/.cpp を登録（filter `Raven\Geometry\DEC`） |
| scripts/audit-dec-includes.py、scripts/test-windows-dec.ps1 | 新規ファイルの監査対象への追加、DecHodgeDecompositionTests の追加 |

### 検証結果（閾値は開始時に固定: 和の復元は相対 1e−12、求解に依存する量は相対 1e−9、harmonic の次元は乱数 8 本の h の ⋆1 Gram 行列を ⟨ω, ω⟩⋆1 の最大で割った行列の数値的な階数（ピボット ≤ 1e−12 を 0）。PCG は既定の許容値 ε·1024）

| 構成 | 結果 |
|---|---|
| Linux g++ 13.3.0 `-O1 -Wall -Wextra` | DEC 9 本（DE01〜DE03、DA01〜DA05 のテストと計測 `--quick`）、GeometryTopologyTests、MathExpansionPhase4Tests 全合格、警告 0 件 |
| Linux clang 18.1.3 `-O1 -Wall -Wextra` | 同上、全合格、警告 0 件 |
| Linux g++ `-fsanitize=address,undefined` | 同上、全合格、検出なし |
| include 解析（`scripts/audit-dec-includes.py --cxx g++`／`clang++`） | 違反なし、ヘッダー単独コンパイル 6/6、Geometry/DEC の外からの利用点なし |
| MSVC x64 Debug/Release（`scripts/test-windows-dec.ps1`、cl 19.51.36260、ユーザーの PC で Remote Control、HEAD fa4fa18） | Debug・Release とも DEC 9 本、GeometryTopologyTests、MathExpansionPhase4Tests 全合格、警告 0 件。tests.log は Debug と Release で同一 |

### 結果（Linux g++ の表示値。乱数の ω 8 本での最大）

| メッシュ | E | 反復（exact／coexact） | 和の復元 | 直交 | d1h・d0ᵀ⋆1h | harmonic の次元（期待値） | exact な入力 | coexact な入力 |
|---|---|---|---|---|---|---|---|---|
| 正八面体 | 12 | 2／3 | 1.301e−16 | 1.126e−16 | 4.259e−16 | 0（0） | 1.858e−16 | 1.402e−16 |
| トーラス 16×8（R=3、r=1） | 384 | 45／91 | 2.227e−16 | 1.677e−16 | 2.800e−13 | 2（2） | 1.431e−13 | 2.221e−13 |
| トーラス 48×24（R=3、r=1） | 3456 | 133／262 | 2.221e−16 | 5.532e−17 | 3.480e−13 | 2（2） | 3.573e−13 | 5.482e−13 |
| 平坦トーラス 8 | 192 | 7／15 | 1.119e−16 | 5.820e−17 | 6.028e−16 | 2（2） | 2.393e−16 | 3.139e−16 |
| 正三角形のパッチ 6 | 120 | 28／45 | 1.161e−16 | 9.535e−17 | 2.555e−13 | 0（0） | 2.829e−14 | 1.463e−13 |
| 半球 8 | 400 | 47／86 | 1.118e−16 | 6.787e−17 | 2.356e−13 | 0（0） | 1.158e−13 | 2.071e−13 |
| 半球 32 | 6208 | 190／341 | 1.110e−16 | 1.768e−17 | 8.300e−13 | 0（0） | 5.793e−13 | 1.084e−12 |

- MSVC では、反復回数、harmonic の次元、平坦トーラスの値は上と同じ。和の復元・直交・d1h・exact／coexact な入力の列は丸め誤差の水準で異なり、各列の最大は順に 2.231e−16、1.160e−16、8.298e−13、5.792e−13、1.084e−12。判定はすべて合格。
- 直交は max(\|⟨a, b⟩⋆1\|) / ⟨ω, ω⟩⋆1（a, b は 3 成分の組）。d1h・d0ᵀ⋆1h は ω の同じ量の最大成分に対する比。exact な入力（ω = d0u）は coexact・harmonic の ⋆1 ノルム、coexact な入力（ω = δ2σ）は exact・harmonic の ⋆1 ノルムを ‖ω‖⋆1 で割った値。
- 期待値: 閉曲面は DE01 の b1（正八面体 0、トーラス 2）。境界のある円板（正三角形のパッチ、半球）は DA04 §17 で ⋆1Δ1 の核の次元が 0 だったこと（ker ⋆1Δ1 = ker d1 ∩ ker d0ᵀ⋆1 が harmonic の空間）による 0。
- 平坦トーラス 8 で一定の 1-form（u = (0.3, −0.7)）は harmonic で、‖h − ω‖⋆1 / ‖ω‖⋆1 = 4.338e−17。
- ⋆0 を −1 にした場合と空にした場合で、分解はビット単位で同じ。孤立頂点は失敗せず α = 0。失敗系: 正方形 4（⋆1 ≤ 0）で DegenerateElement（要素は `m_FirstNonPositiveStar1`）、⋆2 ≤ 0 で InvalidArgument（最小の面番号）、ω の長さ不足で InvalidArgument（NoElement）、ω の NaN で NonFiniteInput、⋆1 と ⋆2 の両方が不正なら ⋆1 が先。
- テストの検出力: 実装に 8 種の変異（d0ᵀ⋆1ω の符号、右辺の射影の削除、d1⋆1⁻¹d1ᵀ の ⋆1 除算を乗算に、δ2 の ⋆1 除算の削除、境界辺の判定、⋆2 の検査を `< 0` に、α の正規化の削除、β の正規化の符号）を入れた版（コミットしていない）は、それぞれ 36、3、28、28、12、1、5、2 件の失敗を検出した。

### 計測から読める事実と未検証・残課題

- 閉曲面の 4 メッシュ（平坦トーラスを含む）で harmonic の次元は b1 と一致し、和・直交・閉性は上の閾値内だった。
- 反復回数は、トーラス 16×8 → 48×24（辺数 9 倍）で exact 45 → 133、coexact 91 → 262。
- 境界のあるメッシュでは、境界条件を選ばない離散の式（h ∈ ker d1 ∩ ker d0ᵀ⋆1）で分解しており、連続の Hodge–Morrey–Friedrichs 分解の境界条件（法線・接線）との対応は確認していない。
- 未検証: circumcentric ⋆0（DA01）・barycentric ⋆1（DA02）での分解（⋆0 は使わない。barycentric ⋆1 は全辺で正なので入力としては使える）、複数の連結成分を持つメッシュ（孤立頂点以外）、float、大規模メッシュの所要時間。
- DA06 以降は未着手で、それぞれ別途開始承認を要する。

## 19. DA06 Record（TetMesh からの 3 次元複体と d0・d1・d2）

2026-12-18 ユーザーが DA06 の着手を承認（「承認します」）。基準 SHA `3f2d421`（PR 553 マージ後の master）。実装コミット `d4957ed`。

### 開始時に確認した事実

- DA00 Baseline §4 DA06 で開始時に確認するとしていたセルの向き: `BuildTetMesh` は `ExactOrient3D(p0, p1, p2, p3)` が正で、かつ (p1−p0)·((p2−p0)×(p3−p0))/6 が正のセルだけを受理し、それ以外は DegenerateElement（Root/Root/Raven/Geometry/Tetrahedral/Tetrahedral3D.cpp の `BuildTetMesh`）。
- 同ファイルの `Face(t, i)` は、正の向きのセルで外向きになる面の頂点順を {1,2,3}、{0,3,2}、{0,1,3}、{0,2,1} と定め、`TetMesh::m_Boundary` はこの順の面を持つ。∂[v0, v1, v2, v3] = Σ(−1)^i [v0 … v̂i … v3] の各項は、i = 0〜3 でそれぞれ [v1v2v3]、[v0v3v2]、[v0v1v3]、[v0v2v1] と同じ向きになり、この外向きの順と一致する（テストで `m_Boundary` と照合した）。
- `TetMesh` は辺・三角形の番号を持たない（Tetrahedral3D.h の `TetMesh`）ため、DEC 側で番号を作った。

### 追加・変更したもの

| ファイル | 内容 |
|---|---|
| Root/Root/Raven/Geometry/DEC/DecComplex3D.h/.cpp | `DecComplex3D::Build(const TetMesh&)`。頂点・セルの番号は TetMesh と同じ。辺は昇順の 2 頂点（向き a → b）、三角形は昇順の 3 頂点（向き a → b → c）で、それぞれ辞書順に番号を振る（セルの並びに依存しない）。d0（E×V、終点 +1・始点 −1）、d1（F×E、∂[a,b,c] = [b,c] − [a,c] + [a,b]）、d2（T×F、上の交代和に昇順への置換の符号を掛ける）。`DecFace3D::m_IsBoundary` はちょうど 1 セルに含まれる三角形。失敗は EmptyInput、CapacityExceeded、IndexOutOfRange（セル番号）、DegenerateElement（同じ頂点を含むセル）。向きと多様体性は検査しない |
| Root/Tests/DecComplex3DTests.cpp | 下記の検証と失敗系。立方体格子の Freudenthal 分割（各立方体を主対角線を共有する 6 個の四面体に分ける。立方体を抜いて中実トーラス・空洞のある立方体を作る）と `BuildDelaunay3D` の乱数点群 |
| scripts/audit-dec-includes.py | 許可する include に `Raven/Geometry/Tetrahedral/Tetrahedral3D.h` だけを追加（ディレクトリ全体ではない）。新規ファイルを監査対象に追加 |
| Root/Root/Raven.Foundation.Items.props、Raven.Foundation.vcxproj.filters、structure.txt、scripts/test-windows-dec.ps1 | DecComplex3D.h/.cpp を登録。DecComplex3DTests は `$decSources $homologySources` をリンク |

### 検証結果（閾値は開始時に固定: d1d0・d2d1 は厳密に 0、離散 Stokes は相対 1e−12、階数は ±1 行列の部分ピボット消去で許容値 1e−9）

| 構成 | 結果 |
|---|---|
| Linux g++ 13.3.0 `-O1 -Wall -Wextra` | DEC 10 本（DE01〜DE03、DA01〜DA06 のテストと計測 `--quick`）、GeometryTopologyTests、MathExpansionPhase4Tests 全合格、警告 0 件 |
| Linux clang 18.1.3 `-O1 -Wall -Wextra` | 同上、全合格、警告 0 件 |
| Linux g++ `-fsanitize=address,undefined` | 同上、全合格、検出なし |
| include 解析（`scripts/audit-dec-includes.py --cxx g++`／`clang++`） | 違反なし、ヘッダー単独コンパイル 7/7、Geometry/DEC の外からの利用点なし |
| MSVC x64 Debug/Release（`scripts/test-windows-dec.ps1`、cl 19.51.36260、ユーザーの PC で Remote Control、HEAD d4957ed） | Debug・Release とも全合格、警告 0 件。tests.log は Debug と Release で同一 |

### 結果（Linux g++・MSVC で同じ表示値）

| メッシュ | V | E | F | T | b0 | b1 | b2 | b3 | 境界面 |
|---|---|---|---|---|---|---|---|---|---|
| 四面体 1 個 | 4 | 6 | 4 | 1 | 1 | 0 | 0 | 0 | 4 |
| 立方体 1×1×1 | 8 | 19 | 18 | 6 | 1 | 0 | 0 | 0 | 12 |
| 立方体 3×3×3 | 64 | 279 | 378 | 162 | 1 | 0 | 0 | 0 | 108 |
| 中実トーラス 3×3×1（中央の立方体を除く） | 32 | 112 | 128 | 48 | 1 | 1 | 0 | 0 | 64 |
| 空洞のある立方体 3×3×3（中心の立方体を除く） | 64 | 278 | 372 | 156 | 1 | 0 | 1 | 0 | 120 |
| Delaunay（乱数 40 点） | 40 | 210 | 319 | 148 | 1 | 0 | 0 | 0 | 46 |

- Betti 数は実数上の階数（rank d0・d1・d2）から計算し、全メッシュで `ComputeHomology`（F2）の Betti 数と一致した。d0・d1・d2 の mod 2 の非ゼロ集合は `ComputeHomology` の境界列と一致した。Euler 標数 V − E + F − T は交代和 b0 − b1 + b2 − b3 と一致した。
- 全メッシュで d1d0 = 0・d2d1 = 0（成分が厳密に 0）。d2ᵀ·1 は境界面だけに ±1 を持ち、その符号は `TetMesh::m_Boundary` の外向きの頂点順と一致した。乱数の 2-form で Σ(d2ω) = Σ_境界（外向きの符号）ω が相対 1e−12 以内、線形関数の d0 は辺ベクトルとの内積に一致した。
- セル 0 の v0 と v1 を入れ替えると d2 の行 0 だけが符号反転し、d0・d1 は変わらない。セルの並びを逆にしても辺・三角形の番号、d0・d1、境界フラグは同じで、d2 の行が並び替わるだけ。どのセルにも使われない頂点は d0 の列が空で b0 を 1 増やす。失敗系: セルなしで EmptyInput、頂点番号 = 頂点数で IndexOutOfRange（セル番号）、同じ頂点を含むセルで DegenerateElement（最初のセル番号）。
- テストの検出力: 実装に 8 種の変異（d0 の始点の符号、d1 の (a,c) の符号、d2 の交代符号の削除、d2 の置換の符号の削除、境界の判定、辺の昇順化の削除、同じ頂点の検査の削除、頂点番号の検査を `>` に）を入れた版（コミットしていない）は、それぞれ 31、30、24、21、5、22、1、1 件の失敗を検出した。最初のテストは頂点番号の検査の境界（番号 = 頂点数）を検出できなかったため、失敗系の入力を番号 = 頂点数に変えた。

### 計測から読める事実と未検証・残課題

- `DecComplex3D` は座標を持たず、Hodge star と体積の Poisson は DA07 の範囲。
- 多様体でない入力（3 個以上のセルが共有する三角形）や向きが負のセルは検査せず受理する（d の成分と d∘d = 0 は頂点の組合せだけで決まる）。BuildTetMesh を通さない入力での扱いは利用側の責任とした。
- 未検証: 大規模メッシュでの構築時間と保持容量（辺・三角形の列挙はソートで O(T log T) の想定。計測していない）、float。
- DA07 は未着手で、別途開始承認を要する。

## 20. DA07 Record（3 次元の対角 Hodge star と体積の Dirichlet Poisson）

2026-12-18 ユーザーが DA07 の着手を承認（「承認します」）。基準 SHA `81b12f4`（PR 554 マージ後の master）。実装コミット `b51cae5`。

### 開始時の決定

- ⋆ の構成（DA00 Baseline §4 DA07「circumcentric か barycentric かは DA01・DA02 の結果で決める」）: 2 次元で、既存の構成（⋆0 barycentric、⋆1 cotan = circumcentric）は Poisson の L2 誤差比が約 4（§11）、⋆1 を barycentric にすると誤差が減らず（§15）、⋆0 を circumcentric にすると半球で誤差が 1.33 倍（§14）だった。そこで 3 次元でも ⋆0 は barycentric（体積 / 4）、⋆1 は P1 剛性と一致する cot 重みにした。⋆2 は circumcentric の双対辺長 / 面積、⋆3 は 1 / 体積。
- ⋆1 のセルごとの値: 辺 (i, j) と対辺 (k, l) について、(l−k)×(i−k) と (l−k)×(j−k) の内積 / (36·体積)。この内積は |kl|²·|…||…|·cos θ（θ は対辺での二面角）で、外積の長さ |kl|·6·体積で割ると |kl|·cot θ になる（ベクトル三重積の恒等式による導出。値はテストで独立の P1 剛性と照合した）。
- Poisson は新しいファイルを作らず、`SolveDecDirichletPoisson` の 3 次元版を DecPoisson.h/.cpp に追加し、2 次元版と実装をテンプレートで共有した（DA00 Baseline の「DecPoisson3D.h/.cpp（案）」からの変更。約 150 行の重複を避けるため）。2 次元の式と計算順序は変えておらず、DecPoissonTests の出力は変更前と同一だった。
- `DecComplex3D` にセルの頂点の保持と `GetCell`・`FindEdge`・`FindFace` を追加した（DA06 の API への追加のみ）。

### 追加・変更したもの

| ファイル | 内容 |
|---|---|
| Root/Root/Raven/Geometry/DEC/DecHodgeStar3D.h/.cpp | `DecHodgeStar3D{m_Star0..m_Star3, m_NonPositiveStar1Count, m_FirstNonPositiveStar1, m_NonPositiveStar2Count, m_FirstNonPositiveStar2}` と `BuildDiagonalHodgeStar3D(complex, positions)`。⋆1・⋆2 ≤ 0 は失敗にせず件数を記録。失敗は InvalidArgument（座標の個数）、NonFiniteInput（頂点番号）、DegenerateElement（6·体積 ≤ 8ε·最長辺³、向きが負のセルを含む。セル番号） |
| Root/Root/Raven/Geometry/DEC/DecPoisson.h/.cpp | 3 次元版 `SolveDecDirichletPoisson(DecComplex3D, DecHodgeStar3D, …)`。式・入力・失敗・結果は 2 次元版と同じ |
| Root/Root/Raven/Geometry/DEC/DecComplex3D.h/.cpp | `GetCell`、`FindEdge`、`FindFace`（昇順の番号付けを二分探索） |
| Root/Tests/DecHodgeStar3DTests.cpp、DecPoisson3DTests.cpp | 下記の検証 |
| Root/Tests/DecTestSupport.h、DecComplex3DTests.cpp | 格子（Freudenthal 分割）の生成を共有部品へ移動、独立の P1 剛性 `AssembleP1Stiffness3D`（勾配の双対基底から組む）を追加。DecComplex3DTests に参照関数のテストを追加 |
| Root/Root/Raven.Foundation.Items.props、Raven.Foundation.vcxproj.filters、structure.txt、scripts/audit-dec-includes.py、scripts/test-windows-dec.ps1 | DecHodgeStar3D.h/.cpp の登録、2 つのテストの追加（`$decSources $homologySources` をリンク） |

### 検証結果（閾値は開始時に固定: ⋆ の行列・総和の比較は相対 1e−12。Poisson は DE03 と同じく PCG 相対残差 1e−12・反復上限 10000、L2 誤差比 3.0 以上、独立の P1 系への代入残差 1e−10 以下、1 次関数の再現は最大誤差 1e−9 以下）

| 構成 | 結果 |
|---|---|
| Linux g++ 13.3.0 `-O1 -Wall -Wextra` | DEC 12 本（DE01〜DE03、DA01〜DA07 のテストと計測 `--quick`）、GeometryTopologyTests、MathExpansionPhase4Tests 全合格、警告 0 件 |
| Linux clang 18.1.3 `-O1 -Wall -Wextra` | 同上、全合格、警告 0 件 |
| Linux g++ `-fsanitize=address,undefined` | 同上、全合格、検出なし |
| include 解析（`scripts/audit-dec-includes.py --cxx g++`／`clang++`） | 違反なし、ヘッダー単独コンパイル 8/8、Geometry/DEC の外からの利用点なし |
| MSVC x64 Debug/Release（`scripts/test-windows-dec.ps1`、cl 19.51.36260、ユーザーの PC で Remote Control、HEAD b51cae5） | Debug・Release とも全合格、警告 0 件。tests.log は Debug と Release で同一 |

### 結果: Hodge star（Linux g++ の表示値。値は最大値に対する相対差）

| メッシュ | V | E | F | T | d0ᵀ⋆1d0 と P1 剛性の差 | ⋆0 の総和と総体積の差 | Σ⋆2·面積²/3 と総体積の差 | ⋆1 ≤ 0 | ⋆2 ≤ 0 |
|---|---|---|---|---|---|---|---|---|---|
| 立方体 1（6 セル） | 8 | 19 | 18 | 6 | 1.110e−16 | 1.110e−16 | 1.110e−16 | 7 | 6 |
| 立方体 4 | 125 | 604 | 864 | 384 | 2.961e−16 | 5.773e−15 | 4.441e−15 | 304 | 384 |
| ずらした立方体 4（内部の頂点を格子幅の ±0.1） | 125 | 604 | 864 | 384 | 4.214e−16 | 2.220e−16 | 2.331e−15 | 169 | 234 |
| Delaunay（乱数 60 点） | 60 | 357 | 576 | 278 | 1.956e−16 | 5.255e−16 | 1.752e−16 | 122 | 37 |

- MSVC では Delaunay の行の ⋆0 の総和の差が 3.503e−16、角錐の恒等式の差が 7.006e−16 で、他は同じ表示値（乱数の点群は `std::uniform_real_distribution` で生成しており、値が標準ライブラリで異なるため点群自体が異なる）。
- 正四面体（辺長 1）で ⋆0 = 体積/4、⋆1 = 1/(12√2)、⋆2 = (1/(2√6))/(√3/4)、⋆3 = 6√2 に相対 1e−12 以内で一致。⋆3 = 1/体積は全メッシュで成立。
- 一様な Freudenthal 分割では、各立方体の 6 セルの外心がすべて主対角線の中点に一致するため、立方体内部の三角形の ⋆2 は 0 になり、⋆2 ≤ 0 として数えられる（立方体 4 で 384 個）。⋆1 も面・体の対角線の辺で 0 以下になる（304 個）。どちらも失敗にはしていない。

### 結果: 体積 Poisson（Linux g++・MSVC で同じ表示値）

| 問題 | n | 未知数 | PCG 反復 | L2 誤差 | 最大誤差 | L2 誤差比 | P1 系の残差 |
|---|---|---|---|---|---|---|---|
| 単位立方体、u = sin πx sin πy sin πz | 4 | 27 | 1 | 1.8749e−02 | 5.3029e−02 | — | 1.250e−15 |
| 同上 | 8 | 343 | 1 | 4.5788e−03 | 1.2951e−02 | 4.095 | 4.502e−15 |
| 同上 | 16 | 3375 | 1 | 1.1381e−03 | 3.2190e−03 | 4.023 | 3.272e−14 |
| ずらした立方体（±0.1 h）、同じ u | 4 | 27 | 18 | 2.1984e−02 | 5.6161e−02 | — | 2.898e−13 |
| 同上 | 8 | 343 | 43 | 4.7875e−03 | 1.4552e−02 | 4.592 | 7.082e−13 |
| 同上 | 16 | 3375 | 82 | 1.1611e−03 | 4.2279e−03 | 4.123 | 9.333e−13 |
| ずらした立方体（±0.1 h）、u = x(1−x)y(1−y)z(1−z) | 4 | 27 | 19 | 7.7338e−05 | 2.4205e−04 | — | 7.545e−14 |
| 同上 | 8 | 343 | 43 | 2.2341e−05 | 9.1880e−05 | 3.462 | 4.798e−13 |
| 同上 | 16 | 3375 | 83 | 6.3551e−06 | 2.7896e−05 | 3.515 | 8.613e−13 |

- 一様な格子で PCG が 1 反復なのは、d0ᵀ⋆1d0 が 7 点差分と同じ行列になり、格子上の sin の積がその固有ベクトルだからで、求解を実際には通していない。このため、開始時の計画（一様な格子の sin のみ）に、ずらした格子の 2 つの問題を加えた。
- 一様な格子の多項式解 u = x(1−x)y(1−y)z(1−z) は、最初の実行で頂点での最大誤差が 3.5e−18〜7.8e−16（丸め誤差の範囲）になり、誤差比 0.289・0.038 で判定「比 ≥ 3.0」に失敗した。誤差比が意味を持たないため、この問題は「最大誤差 ≤ 1e−9（1 次関数の再現と同じ閾値）」の判定に変更した（テストを実行した後の判定の変更。判定を緩めたのではなく、比の判定を外して厳密な再現の判定に置き換えた）。
- 1 次関数 u = 1 + 2x − y + 0.5z（f = 0）は、ずらした立方体 6（±0.15 h、⋆1 ≤ 0 の辺 541 本）で最大誤差 1.040e−12（MSVC 1.039e−12）。
- 反復上限 1 回では失敗ではなく `m_Solve.m_Status = IterationLimit` の結果が返る。Dirichlet 頂点なしは InvalidArgument（要素 0）、⋆1 の長さの不一致は InvalidArgument（NoElement）。
- テストの検出力: DecHodgeStar3D.cpp に 9 種の変異（⋆0 の /4 を /3、⋆1 の 36 を 18、⋆1 の絶対値化、⋆2 の内側の判定の反転、外心の分母の係数、⋆3 を体積に、体積の検査の削除、⋆2・⋆1 の件数の判定を `< 0`）を入れた版（コミットしていない）は、星のテストでそれぞれ 5、5、2、5、1、5、1、3、3 件、Poisson のテストで 4、7、5、0、0、0、0、0、0 件の失敗を検出した。`FindEdge`・`FindFace` の不一致判定を外した変異は DecComplex3DTests で各 6 件。

### 計測から読める事実と未検証・残課題

- d0ᵀ⋆1d0 は、4 メッシュで独立に組んだ P1 剛性と相対 5e−16 以下で一致した。L2 誤差比は 3.46〜4.59 だった。
- ⋆2 は Poisson では使わない。Freudenthal 分割のように外心がセルの面上にある（well-centered でない）メッシュでは 0 になる三角形が多い。⋆2 を逆数に使う 3 次元の codifferential などは DA07 の範囲外。
- 未検証: circumcentric ⋆0・barycentric ⋆1 の 3 次元版、立方体以外の領域、float、大規模メッシュの所要時間（Freudenthal 16³ の 3 問題と 1 次関数の再現を合わせて Linux g++ -O1 で 0.4 秒程度。計測用の反復はしていない）。
- Advanced Candidates の計画 DA00〜DA07（[DA00 Baseline](Raven_DEC_DA00_Baseline.md)）はこれで完了。以降の作業は新たな計画と承認を要する。
