# Raven DEC Roadmap — Phase 4

2026-12-17 / DE00 設計（文書のみ）。2026-12-17 / DE01（離散外微分 d0・d1）実施（§9）。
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

各マイルストーンは個別の開始承認を要する（AGENTS.md 1.1）。DE00 は PR 546 でマージ済み。DE01 は実施済み（記録は §9）。

## 6. Advanced Candidates

Master L101 のとおり、circumcentric の双対体積（符号付きとメッシュ条件）、barycentric の双対構成、Whitney/Galerkin の質量行列の比較、codifferential、Hodge Laplacian（1-form）、Hodge decomposition、体積 PDE（四面体複体）は需要と DE01〜DE04 の結果を根拠に別途承認する。多角形面の Hodge star、QuadEdgeMesh からの構築、float 版も初期対象外。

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
- DE02（Hodge star）は別途開始承認を要する。
