# CM00 — Continuum Design Baseline

2026-12-19 / CM00 設計（文書のみ）。製品実装・コンパイル未実施。
基準 SHA: `65c661399b43a2c62a0e1e4b49e1ea0a99bbd4b6`。
関連: [Continuum Roadmap](Raven_Continuum_Roadmap.md)、[Master](Raven_Computational_Science_Roadmap.md)、[DE00 Baseline](Raven_DEC_DE00_Baseline.md)。

## 1. 決定事項

- C++23、namespace `Raven::ph::continuum`、Root/Root/Raven/Physics/Continuum/。非テンプレートの `.h + .cpp`（AGENTS.md 3 章）で、スカラーは `double` のみとする。理由: (1) 入力に使う `TetMesh` と `VolumeRestData` は `math::DVec3` と `double`（Tetrahedral3D.h:17、Volumetric.h:73〜79）。(2) float を要する呼出元が見つからない（Roadmap §1）。(3) float の Physics/SoftBody とは接続しない（Master L106）。
- 対象は等方線形弾性・微小ひずみ・4 節点四面体（P1）の静的問題に限る（Master L105）。
- 層を分ける（Master L105）: 構成則（CM01）、要素の形状関数・積分（CM02）、全体組立・境界条件・求解（CM03）。上位は下位だけを使う。
- Geometry には依存しない。入力は呼出側所有の `std::span<const math::DVec3>`（節点の静止位置）と `std::span<const std::array<std::uint32_t, 4>>`（セル）。`TetMesh`／`VolumeRestData` からの変換はテストで行う。
- 全体行列は既存の `math::SparseMatrix<double>`（CSR）で保持し、変位・荷重は呼出側所有の `std::span<double>`／`std::span<const double>` で受け渡す。
- 既存の Math/Tensor、Math/Geometry、Geometry、Physics/SoftBody、Physics/Numerical/Linear は変更しない。

## 2. 時間積分と有限変形の境界（Master L19）

- Phase 5 の Foundation は静的な釣合い K u = f のみを解く。時間、速度、質量行列、時間積分器は持たない。
- 動的問題では、本書の材料・要素・組立をそのまま内力 f_int = K u と剛性に使い、質量と時間積分を上の層に追加する設計とする。集中質量は既存の `VolumeRestData::m_NodeMass`（各四面体の ρV/4 の和。VolumeAsset.cpp:52〜63）を候補とする。実装は Advanced Candidates（Roadmap §6）。
- 線形弾性は回転不変ではなく、剛体回転でも 0 でないひずみ・応力が生じるため小さな変形にのみ使うべきとされる（[Sifakis & Barbič 2012](https://viterbi-web.usc.edu/~jbarbic/femdefo/sifakis-courseNotes-TheoryAndDiscretization.pdf) §3.2）。有限回転・有限変形（Neo-Hookean 等）は Advanced Candidates。剛体運動の検証は微小回転で行う（Master L108）。

## 3. 単位・自由度・規約

- 単位は呼出側で一貫させる（API は単位を仮定しない）。Application（CM04）は SI（m、Pa、N、kg、m/s²）を使う。
- 自由度は節点順で、節点 i の x、y、z が 3i、3i + 1、3i + 2。
- ひずみ・応力の 6 成分表記は既存の Math/Tensor に合わせる（順序 xx, yy, zz, yz, xz, xy。ひずみは工学せん断ひずみ = テンソル成分の 2 倍。TensorNotation.h:37 の `ToVoigtStrain`）。
- 要素の向き: 静止形状の符号付き体積が正のセルだけを受理する。`BuildTetMesh` も正の向きのみを受理する（Tetrahedral3D.h:68）。

## 4. CM01 — 材料（構成則）

- 入力はヤング率 E と Poisson 比 ν。Lamé 定数は λ = Eν / ((1 + ν)(1 − 2ν))、μ = E / (2(1 + ν))（[Lamé parameters（Wikipedia）](https://en.wikipedia.org/wiki/Lam%C3%A9_parameters) の変換表）。
- 応力 σ = 2με + λ tr(ε) I、エネルギー密度 Ψ = μ ε:ε + (λ / 2) tr²(ε)（Sifakis & Barbič 2012 §3.2 式 3.2）。
- 接線 Cijkl = λδijδkl + μ(δikδjl + δilδjk)（Tensor Roadmap L185 の式）。`Tensor4<double>` と、`ToVoigtStiffness` による 6×6（D 行列）で返す。
- 受理条件: E、ν が有限、E > 0、−1 < ν < 0.5。ν = 0.5 では上の λ の式の分母が 0 になる。範囲外は `InvalidMaterial` で失敗とする。μ > 0 は E > 0 と ν > −1 から従う。C の正定値性の判定はテストで固有値を確かめ、条件の文献照合は CM01 の記録に残す（本書時点では未照合）。

API 案（名称は CM01 で確定）:

```cpp
namespace Raven::ph::continuum
{
struct LinearElasticMaterial
{
    double m_Lambda = 0.0;
    double m_Mu = 0.0;
};
// 失敗: 非有限、E <= 0、nu <= -1、nu >= 0.5 は InvalidMaterial。
[[nodiscard]] ContinuumResult<LinearElasticMaterial> MakeLinearElasticMaterial(double youngsModulus, double poissonRatio);
[[nodiscard]] math::Matrix<double, 3> ComputeStress(const LinearElasticMaterial& material, const math::Matrix<double, 3>& strain);
[[nodiscard]] double ComputeEnergyDensity(const LinearElasticMaterial& material, const math::Matrix<double, 3>& strain);
[[nodiscard]] math::DenseMatrix<double, 6> ComputeVoigtStiffness(const LinearElasticMaterial& material);
}
```

失敗の型は Physics/Continuum 内で定義する（`ContinuumStatus` と、値・状態・要素番号を持つ結果型。ContinuumTypes.h）。列挙の案: Success、EmptyInput、NonFiniteInput、IndexOutOfRange、InvalidMaterial、DegenerateElement、InvertedElement、Unconstrained、SolveFailed。失敗時は値を返さず、入力を変えない。

## 5. CM02 — 線形四面体要素

- Dm = [X1 − X0, X2 − X0, X3 − X0]（`TetrahedronEdgeMatrix`、列が辺ベクトル。SimplexGeometry.inl:80〜88）。静止体積 V = det(Dm) / 6（Sifakis & Barbič 2012 §4.2、W = |det Dm| / 6）。
- 形状関数の勾配: ∇N1、∇N2、∇N3 は Dm⁻¹ の行、∇N0 = −(∇N1 + ∇N2 + ∇N3)。P1 では勾配が要素内で一定なので 1 点積分で厳密。
- B（6×12）は §3 の 6 成分表記で工学せん断ひずみを与える。要素剛性 Ke = V Bᵀ D B（12×12）。内力 f_e = Ke u_e。
- 独立参照: (1) 線形弾性エネルギー V·Ψ(ε(u_e)) を 12 自由度で AD 微分した勾配・Hessian（MathTensorIntegrationTests.cpp:410 と同じ手法）。(2) Sifakis & Barbič 2012 §4.2 式 4.7 の H = −W P(F) Dm⁻ᵀ、f0 = −(f1 + f2 + f3)。線形弾性では P(F) = μ(F + Fᵀ − 2I) + λ tr(F − I) I（同 §3.2）。
- 失敗: 非有限座標（NonFiniteInput）、符号付き体積 ≤ 0（InvertedElement）、|det Dm| が辺長の 3 乗の最大値 × 相対許容値以下（DegenerateElement。許容値は `SimplexGeometry.h:25` の `DefaultRelativeTolerance` を使うかを CM02 で確定）。

## 6. CM03 — 全体組立・Dirichlet・求解

- 組立: 全セルの Ke を COO に集め、`SparseMatrix<double>::FromCOO` で 3n×3n の CSR にする。荷重は節点力（3n）を呼出側が与える。体積力 b（単位体積あたり）の一致荷重は各要素で V b / 4 を 4 節点に配る（P1 の ∫N_i dV = V / 4。VolumeAsset.cpp:54 のコメントと同じ関係）。
- Dirichlet: (節点, 軸, 値) の組を受け取る。拘束自由度を消去し、自由自由度だけの系 K_ff u_f = f_f − K_fc u_c を CSR で組む。反力 r_c = (K u)_c − f_c を返す。
- 求解: 既存の `SolveMatrixFreePCG` と `MatrixFreeJacobi`。許容値・反復上限は `IterativeSolveOptions` を呼出側から受け取り、PCG の状態（Converged 以外）は結果に含めて返す。Math 側を選ぶ理由: CSR（`SparseMatrix`）が Math にあり、Phase 4 の DE03・DA07 が同じ経路で SPD 系を解いた実績がある。Physics/Numerical/Linear の `LinearSolver` は使わない。CSV05 の ADR（既存 SPD 経路の維持。Master L29）は既存の呼出を変えないことを求めるもので、新規の経路には当たらない。
- 拘束不足: 拘束自由度を 1 つも持たない連結成分があれば、求解前に `Unconstrained`（要素番号はその成分の最小節点番号）で失敗とする。拘束はあるが剛体モードが残る場合（例: 1 節点だけを固定）は事前判定しない。PCG の状態（Breakdown、IterationLimit）として返し、この限界を契約に明記する。
- 範囲外の節点番号、重複した拘束、非有限の荷重・拘束値は失敗とする。

## 7. CM04 — Application

テストで生成するメッシュは、単位立方体の n × n × n 格子の各セルを 6 四面体に分けるもの。DEC のテスト（DecTestSupport.h）に同種の格子生成があり、再利用するか Continuum 用に持つかは CM04 で確定する。材料は E = 1、ν = 0.3 を基準とする（SI の問題 (c) を除く）。

- (a) 一軸引張: 角柱 [0, L] × [0, 1] × [0, 1]。x = 0 面で u_x = 0、x = L 面で u_x = δ、横方向の剛体モードは 3 節点の最小拘束で除く。厳密解は一次式 u_x = δx / L、u_y = −νδy / L、u_z = −νδz / L（等方線形弾性の一軸応力状態）で、P1 で表現できる。
- (b) 製造解: u = sin(πx) sin(πy) sin(πz)·(1, 1, 1)。全境界で u = 0。体積力は f = −div σ(u) = −(μΔu + (λ + μ)∇(∇·u)) を解析的に与え、§6 の一致荷重ではなく各要素の重心での値 × V / 4 で配る（積分則は CM04 で確定）。n = 4、8、16 で誤差を測る。
- (c) 自重: `VolumeAsset`（密度 1000 kg/m³、1 m × 0.2 m × 0.2 m）から `BuildVolumeRestData` で静止形状と節点質量を作り、荷重 = 節点質量 × (0, 0, −9.81)。x = 0 面を全固定。E = 1e6 Pa、ν = 0.3。

## 8. 閾値（各マイルストーンの判定。実施中に緩めない）

| ID | 判定 | 閾値 |
|---|---|---|
| CM01 | C と Tensor Roadmap L185 の式 | 各成分の差 ≤ 1e−12 × max\|C\| |
| CM01 | σ と `EnergyGradient` による Ψ の勾配 | 差 ≤ 1e−12 × max\|σ\| |
| CM01 | 接線と中心差分（刻み 1e−6） | 差 ≤ 1e−7 × max\|C\| |
| CM01 | minor・major 対称 | 厳密に一致 |
| CM02 | Ke の対称性 | \|Ke − Keᵀ\| ≤ 1e−14 × max\|Ke\| |
| CM02 | 剛体並進 3、微小回転 3 での内力 | ≤ 1e−12 × max\|Ke\| × max\|u\| |
| CM02 | `JacobiEigenvalue` による固有値 | \|λ\| ≤ 1e−10 × λmax がちょうど 6 個、残りは正 |
| CM02 | AD 参照、Sifakis–Barbič の式との一致 | 差 ≤ 1e−12 × 最大値 |
| CM03 | patch test（境界に一次変位、PCG 相対残差 1e−12、上限 10000） | 内部節点の誤差 ≤ 1e−9 × max\|u\|、全要素の応力の差 ≤ 1e−9 × max\|σ\| |
| CM03 | 反力と外力の和 | ≤ 1e−9 × Σ\|f\| |
| CM04 (a) | 厳密解との差 | ≤ 1e−9 × max\|u\| |
| CM04 (b) | 節点集中質量（V / 4）で重み付けした L2 誤差の比（n = 4→8、8→16） | 各 ≥ 3.0（DE03 と同じ基準。DEC Roadmap L183） |
| CM04 (c) | 反力の z 成分の和と総重量 | 相対差 ≤ 1e−9 |

CM04 では ν = 0.45、0.49 の (b) の誤差と先端変位の n 依存を記録のみとする。

## 9. リスク

- 線形四面体の locking: 標準 FEM は非圧縮に近い材料で locking し、Poisson 比が 0.5 に近づくほど強くなることが報告されている（[Frâncu, Asgeirsson, Erleben, Rönnow, "Locking-Proof Tetrahedra", ACM TOG 40(2), 2021](https://research.chalmers.se/publication/524762)）。本計画は対策を入れず、ν を変えた誤差を記録する。片持ち梁と梁理論の比較を初期対象外とした理由の一つ。
- P1 の収束次数の理論値は本書時点で文献を照合していない。(b) の閾値 3.0 は DE03 の前例に合わせたもので、理論値を根拠にしていない。
- 拘束不足の一部は事前判定せず PCG の状態で返す（§6）。
- Jacobi PCG の反復数はメッシュの細分で増える可能性があり、CM05 で計測する。
- MSVC はユーザー PC で Remote Control により実行する。これまでコマンドごとに承認が必要な場合があった。

## 10. ファイル計画（後続段階のみ）

- CM01: Physics/Continuum/ContinuumTypes.h、LinearElasticMaterial.h/.cpp、Root/Tests/ContinuumMaterialTests.cpp、scripts/test-windows-continuum.ps1
- CM02: Physics/Continuum/LinearTetElement.h/.cpp、Root/Tests/ContinuumElementTests.cpp
- CM03: Physics/Continuum/LinearElasticAssembly.h/.cpp、LinearElasticStatic.h/.cpp、Root/Tests/ContinuumAssemblyTests.cpp
- CM04: Root/Tests/ContinuumElasticityTests.cpp、Root/Tests/ContinuumTestSupport.h（製品コードの変更なしの予定）
- CM05: Root/Tests/ContinuumBenchmarks.cpp、scripts/audit-continuum-includes.py
- .cpp は Root/Root/Raven.Runtime.Items.props の `RavenRuntimeSource` に、.h/.cpp は Raven.Runtime.vcxproj.filters の Raven\Physics\Continuum に登録し、structure.txt を同期する。CM00 ではこれらを変更しない。ファイル名は各段階の開始時に再確認する。

## 11. 検証計画

- 各マイルストーンで Linux g++／clang++／ASan と、CM01 で作る scripts/test-windows-continuum.ps1 による MSVC x64 Debug/Release を実行する。
- CM05: Math Tensor（MathTensorIntegrationTests、MathFourthOrderTensorTests）、Geometry Volumetric（GeometryVolumetricTests）の既存回帰が変わらないこと、include 解析（Physics/Continuum が Geometry、Physics の他モジュール、Runtime 系を include しないこと）、組立・求解の時間、PCG 反復数、CSR の `GetStorageBytes`。

## 12. 参照文献

- E. Sifakis, J. Barbič, "FEM Simulation of 3D Deformable Solids: A practitioner's guide to theory, discretization and model reduction", ACM SIGGRAPH 2012 Courses。Part 1: https://viterbi-web.usc.edu/~jbarbic/femdefo/sifakis-courseNotes-TheoryAndDiscretization.pdf （§3.2 線形弾性、§4.2 線形四面体）
- Lamé parameters, Wikipedia: https://en.wikipedia.org/wiki/Lam%C3%A9_parameters （(E, ν) からの変換表）
- M. Frâncu, A. Asgeirsson, K. Erleben, M. Rönnow, "Locking-Proof Tetrahedra", ACM Transactions on Graphics 40(2), 2021, DOI 10.1145/3444949: https://research.chalmers.se/publication/524762

## 13. CM00 完了記録

2026-12-19 ユーザーが着手を承認。配置（Physics/Continuum）と Application 3 件の採用は本書の PR レビューで確定する。CM01 以降は未着手で別途開始承認を要する。文書のみのためビルド・テストは対象外。API のコンパイル適合性、数値結果、性能は未検証。
