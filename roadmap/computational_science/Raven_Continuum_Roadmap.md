# Raven Continuum Roadmap — Phase 5

2026-12-19 / CM00 設計（文書のみ）。2026-12-19 / CM01（等方線形弾性の材料モデル）実施（§9）。2026-12-19 / CM02（線形四面体要素）実施（§10）。CM03〜CM05 実施（§11〜§13）。2026-12-19 / CA00（Advanced Candidates の計画、文書のみ）実施（§6、§14）。CA01〜CA06 実施（§15〜§19）。
根拠: [Master](Raven_Computational_Science_Roadmap.md) Phase 5（L19、L30、L104〜108）、[CS0 Baseline](Raven_Computational_Science_CS0_Baseline.md) L116・L152〜159、[Math Geometry/Tensor Roadmap](../math/Raven_Math_Geometry_Tensor_Roadmap.md) L17・L185・L211・L230。
確定設計は [CM00 Baseline](Raven_Continuum_CM00_Baseline.md) を正とし、本書と相違する場合は Baseline を優先する。

## 0. 開始条件

| Master の依存（L19） | 確認した事実 |
|---|---|
| CS0 | Master L3「CSV07 完了」 |
| 既存 Tensor／Geometry | Tensor Roadmap の G2（L110）、T1（L145）、T2（L178）、T3（L211）、V01〜V02（L230）は実施済み |
| 組立方針に応じて Phase 2 | AN00〜AN03、AC00〜AC07 実施済み（Master L149）。CM03 の線形系は Dirichlet 消去後に SPD で、既存の `SolveMatrixFreePCG` を使う（Baseline §6）。Phase 2 の新しい解法は使わない |
| 選んだ離散化が要求する場合に DEC | DE00〜DE04、DA00〜DA07 実施済み（Master L153）。P1 四面体 FEM は DEC を要求しないので依存を追加しない |

Phase 1〜4 は完了している（Master L147〜153）。Master L30 は Phase 5 と Phase 6 を「ドメインの検証系が揃った順に進める」とする。2026-12-19 にユーザーが Phase 5 の計画作成を依頼し、CM00（文書のみ）の着手を承認した。

## 1. Existing Assets

基準 SHA `65c661399b43a2c62a0e1e4b49e1ea0a99bbd4b6` の公開ヘッダー・実装・呼出箇所を確認した。全実装の再監査ではない。パスは Root/Root/Raven/ 以下。

| 既存資産 | 確認した内容 | Phase 5 での扱い |
|---|---|---|
| Math/Tensor（T1〜T3） | `Tensor4`、6 成分表記（順序 xx, yy, zz, yz, xz, xy、Voigt ひずみはせん断 2 倍）、`ToVoigtStiffness`（TensorNotation.h:51）、`AssembleTangentMatrix`（TangentOperator.h:28）、`EnergyGradient`／`EnergyHessianMatrix`（TensorAutoDiff.h:35、39） | 材料の応力・接線と、要素の AD 参照に使う。変更しない |
| Math/Geometry（G2） | `TetrahedronEdgeMatrix`（列が x1−x0、x2−x0、x3−x0。SimplexGeometry.h:61、.inl:80〜88）、`SignedTetrahedronVolume`（.h:65） | 要素の Dm と体積に使う。変更しない |
| Math/Numerical/LinearAlgebra | `SparseMatrix::FromCOO`（SparseMatrix.h:27）、`SolveMatrixFreePCG`（MatrixFreeSolver.h:58）、`MatrixFreeJacobi`（同 L38）、`JacobiEigenvalue`（DenseEigen.h:36） | 全体剛性の格納と求解、要素剛性の固有値検査に使う |
| 単一四面体の試験 | テスト専用 `NeoHookean` で 12 自由度の節点力・剛性を AD と連鎖律で比較（Root/Tests/MathTensorIntegrationTests.cpp:222、410。Tensor Roadmap L230） | 要素試験の手法を再利用する。製品の材料モデルではない（CS0 Baseline L157） |
| Geometry/Tetrahedral | `TetMesh`（double の点、4 頂点セル、外向き境界面）、`BuildTetMesh` は正の向きのみ受理（Tetrahedral3D.h:15〜23、68〜69） | テストのメッシュ生成に使う |
| Geometry/Volumetric | `VolumeRestData`（m、m³、kg の静止形状、節点集中質量、セル材料番号。Volumetric.h:59〜80）。節点質量は各四面体の ρV/4 の和（VolumeAsset.cpp:52〜63）。Computational Geometry Roadmap L574 は「Flesh/FEM は受け渡しデータまでで、実ソルバーの時間発展は未検証」とする | CM04 の自重問題の入力（テストで変換） |
| Physics/Numerical/Linear | `LinearMethod { Jacobi, ConjugateGradient, JacobiPreconditionedCG }`（LinearSolveTypes.h:8） | 使わない（Baseline §6 で Math の PCG を選ぶ理由を記録） |
| Physics/SoftBody（XPBD） | 四面体の体積拘束と距離拘束。値は float（XPBDVolumeConstraint.h:37〜46、SoftBodyJelly.h:46） | 変更しない。Master L106 のとおり FEM と同一モデルとして比較しない |

### 製品コードでの需要

Root 全体の .h/.cpp/.inl を名前で検索した（2026-12-19）。

| 対象 | 結果 |
|---|---|
| `FiniteElement`、`NeoHook`、`Constitutive`、`Lame`、`Young` | 製品コードに該当なし（Large Scale Optimization Roadmap L44 と同じ結論） |
| Math/Tensor の include | Root/Tests の 6 ファイルのみ |
| Physics から `Raven/Geometry`、`Raven/Math/Numerical` の include | 0 件。Physics が include する Math は MathVector.h などの基本型 |
| `BuildVolumeRestData` | Debug/GeometryIntegration.cpp:145 の `PrepareFlesh` のみ。その呼出は Root/Tests/GeometryAdvancedTests.cpp:202 のみ |

製品コードに機械 FEM の利用点は見つからなかった。このため Application は Phase 3（CVT）、Phase 4（Poisson）と同様、テストでの解析解・製造解との比較とする（§4）。

## 2. 層と依存

- Tensor Roadmap L17「Physics は材料構成則・拘束・Solver を担当する」に従い、新規コードは Root/Root/Raven/Physics/Continuum/、namespace `Raven::ph::continuum` に置く。既存の Physics 数値コードは `Raven::ph::numerical`（Physics/Numerical/Transport、Linear）。
- Math と Geometry は Raven.Foundation（Raven.Foundation.Items.props:58、326）、Physics は Raven.Runtime（Raven.Runtime.Items.props:180）に属し、Runtime は Foundation を参照する（Raven.Runtime.vcxproj:59）。Master L38 の「Math／Foundation から Physics／Runtime への依存を作らない」を守る。
- 依存は Math（Vector、Matrix、Tensor、Geometry、SparseMatrix、MatrixFreeSolver）と標準ライブラリのみ。Geometry には依存しない（現在 Physics → Geometry の include は 0 件）。`TetMesh`／`VolumeRestData` からの変換はテストで行う。
- 既存の Math/Tensor、Math/Geometry、Geometry/Tetrahedral・Volumetric、Physics/SoftBody の API と挙動は変更しない。

## 3. 方針（詳細は Baseline）

Master の Foundation（L105）に従い、構成則（材料）、要素（形状関数・積分）、全体組立と境界条件、求解を別のファイルと関数に分ける。最初の対象は等方線形弾性・微小ひずみ・4 節点四面体（P1）の静的問題。時間積分と有限変形は Advanced Candidates（§6）とし、Phase 5 の Foundation では扱わない。Master L19 の「時間積分の境界」は Baseline §2 に定義する。

## 4. Application 候補

Master L106 は「小規模弾性変形」とする。§1 のとおり製品の利用点はない。

| 候補 | 内容 | 評価 |
|---|---|---|
| 一軸引張の角柱 | 厳密解が一次式（P1 で表現可能） | **CM00 の提案**。数値誤差の範囲での一致を判定 |
| 単位立方体の製造解 | 滑らかな u から f = −div σ(u) を作り、全境界 Dirichlet。メッシュ幅を半分にした誤差比 | **CM00 の提案**。収束の判定 |
| 自重を受ける片持ちブロック | `BuildVolumeRestData` の節点質量 × g を荷重とし、固定面の反力の和が総重量に一致 | **CM00 の提案**。既存の受け渡しデータとの接続。変位は記録のみ |
| 片持ち梁と梁理論の比較 | 線形四面体は曲げで過剛になる（locking）ことが報告されている（Baseline §9） | 初期対象外 |
| XPBD の Jelly との比較 | Master L106 が同一モデルとみなさないとする | 対象外 |

3 件の採用は本書の PR レビューでユーザーが確定する。

## 5. 実装順序

| ID | 成果物 | 完了条件 |
|---|---|---|
| CM00 | 既存資産、依存、規約、契約、Application、検証計画 | 本書と Baseline の承認 |
| CM01 | 等方線形弾性の材料（`LinearElasticMaterial`） | C が Tensor Roadmap L185 の式と一致、minor・major 対称、σ が AD 勾配・中心差分と一致、無効な材料定数の失敗 |
| CM02 | 線形四面体要素（B、Ke、内力） | Ke 対称、剛体並進・微小回転で内力ゼロ、零固有値 6 個、AD 参照と Sifakis–Barbič の節点力式との一致、退化・反転の失敗 |
| CM03 | 全体組立、Dirichlet、静的求解 | patch test、反力と外力の釣合い、拘束なし成分と PCG 非収束の失敗伝播、K の対称性 |
| CM04 | Application: §4 の 3 件 | Baseline §8 の閾値 |
| CM05 | 回帰・計測・文書 | 関連回帰の非変更、MSVC x64 Debug/Release、include 解析、組立と求解の時間・PCG 反復数・CSR 保持容量、未検証範囲 |

各マイルストーンは個別の開始承認を要する（AGENTS.md 1.1）。CM00 は PR 556、CM01 は PR 557 でマージ済み（記録は §9）。CM02 は実施済み（記録は §10）。

## 6. Advanced Candidates

Master L107 のとおり、以下は需要と CM01〜CM05 の結果を根拠に別途承認する。CA00（2026-12-19）で計画を [CA00 Baseline](Raven_Continuum_CA00_Baseline.md) に確定した（記録は §14）。各マイルストーンは個別の開始承認を要する。

| ID | 候補 | 確認した事実・再利用できる資産 | 状態 |
|---|---|---|---|
| CA01 | 計測と切り分け（角柱の PCG 停滞、組立の内訳、ν → 0.5 の L2 比） | §12・§13 の結果。原因は未調査 | 実施（§15） |
| CA02 | 動的時間積分（集中質量、Newmark 平均加速度法） | `VolumeRestData::m_NodeMass` は P1 の集中質量（ρV/4）。Math の ODE 積分器は固定長 `DenseVector` のみ | 実施（§16） |
| CA03 | Neo-Hookean 材料 | テスト専用 `NeoHookean`（MathTensorIntegrationTests.cpp:222）、Sifakis & Barbič 2012 §3.6 | 実施（§17） |
| CA04 | 有限変形の静的 FEM | Phase 3 の `MinimizeNewtonCG`・`MinimizeTrustRegionNewtonCG`（Large Scale Optimization Roadmap §11・§14） | 実施（§18） |
| CA05 | matrix-free の剛性作用 | Math の matrix-free PCG はそのまま使える。CA01 (b) で実施条件に該当（§15） | 実施（§19） |
| CA06 | locking 対策 | 平均節点圧力（Bonet & Burton、線形化）をユーザーが選択 | 実施（§19） |
| — | 粘弾性・塑性、MPM、fracture | Master L30・L107。CS0 Baseline L159 は MPM／fracture を未確認とする | 対象外 |
| — | float 版 | 呼出元がない | 対象外 |

## 7. Verification / Completion Criteria

Master の CS-S06（L66）と Phase 5 の Verification（L108）に従う。独立参照は Tensor の AD、Sifakis–Barbič の節点力式、解析解・製造解。閾値は Baseline §8 で固定し、失敗を隠すために緩めない。compiler、構成、コマンド、メッシュ寸法、材料定数を記録する。メッシュ収束は CM04 で検証する。Master L108 の時間収束は、時間積分を Foundation に含めないため対象外とし、Advanced Candidates の時間積分で扱う。CM00〜CM05 の承認済み範囲と Application が検証されれば Phase 5 完了とする。Advanced Candidates の全実装は不要。

## 8. CM00 Record

2026-12-19 ユーザーが CM00（文書のみ）の着手を承認。配置（Physics/Continuum）と Application 3 件の採用は本書の PR レビューで確定する。CM01 以降は別途開始承認を要する。文書のみで、ビルド・テストは対象外。API のコンパイル適合性、数値結果、性能は未検証。

## 9. CM01 Record（等方線形弾性の材料モデル）

2026-12-19 ユーザーが CM01 の着手を承認（「承認します」）。基準は master `e8ce4f9`（PR 556 マージ後）。

### 追加・変更したもの

| ファイル | 内容 |
|---|---|
| Physics/Continuum/ContinuumTypes.h/.inl/.cpp | `ContinuumStatus`（Baseline §4 の 8 種）、`ContinuumError`、`ContinuumResult<T>`、`MakeContinuumError`、`GetContinuumStatusName`。Geometry の `GeometryResult` と同じ形で、Physics 側に独立して定義 |
| Physics/Continuum/LinearElasticMaterial.h/.cpp | `LinearElasticMaterial`（λ、μ）、`MakeLinearElasticMaterial`、`ComputeStress`、`ComputeEnergyDensity`、`ComputeElasticityTensor`（`Tensor4<double>`）、`ComputeVoigtStiffness`（6×6） |
| Root/Tests/ContinuumMaterialTests.cpp | §8 CM01 の判定と追加の照合（下表） |
| scripts/test-windows-continuum.ps1 | MSVC x64 Debug/Release で ContinuumMaterialTests と既存 MathFourthOrderTensorTests をビルド・実行 |
| Raven.Runtime.Items.props、Raven.Runtime.vcxproj.filters、structure.txt | Physics/Continuum の 5 ファイルを登録 |

Baseline §10 は CM01 のファイルを ContinuumTypes.h と LinearElasticMaterial.h/.cpp としていた。結果型がテンプレートのため AGENTS.md 3 章の `.h + .inl` に従って ContinuumTypes.inl を、状態名の関数のため ContinuumTypes.cpp を追加した。型と関数の範囲は Baseline §4 のとおり。

### 検証結果（閾値は Baseline §8 CM01 で固定）

材料は E = 1 で ν = 0.3、0、−0.5、−0.99、0.49、0.4999 の 6 種と、E = 2e11、ν = 0.3 の計 7 種。ひずみは固定 seed（20261219）の対称行列で、成分は ±1e−3。

| 判定 | 閾値 | 結果 |
|---|---|---|
| C と Tensor Roadmap L185 の式 | 各成分の差 ≤ 1e−12 × max\|C\| | 通過 |
| minor・major 対称 | 厳密に一致 | 通過。既存の `HasMinorSymmetry`／`HasMajorSymmetry` も真 |
| σ と `EnergyGradient` による Ψ の勾配、Ψ の値 | 差 ≤ 1e−12 × max\|σ\|、相対 1e−12 | 通過（参照の作り方を初回実行後に変更。下記） |
| 接線と中心差分（刻み 1e−6） | 差 ≤ 1e−7 × max\|C\| | 通過 |
| 追加: 接線と `EnergyHessian`（AD） | 差 ≤ 1e−12 × max\|C\| | 通過 |
| 追加: Ψ = σ:ε / 2 | 相対 1e−12 | 通過 |
| 追加: D と `ToVoigtStiffness(C)`、D·ε_voigt と `ToVoigtStress(σ)` | 相対 1e−12 | 通過 |
| 追加: Mandel 表記の固有値が 3λ + 2μ（1 個）と 2μ（5 個）に一致し、すべて正 | 相対 1e−12 | 通過（7 材料すべて） |
| 追加: Lamé 換算（E = 1、ν = 0.25 で λ = μ = 0.4、ν = 0 で λ = 0）と逆換算 | 1e−15、相対 1e−9 | 通過 |
| 無効な材料（E ≤ 0、ν ≤ −1、ν ≥ 0.5、NaN、∞、λ の溢れ）が `InvalidMaterial` で値を返さない | — | 通過（10 ケース） |

実行構成: Linux（g++ 13.3.0 と clang++ 18.1.3 の `-std=c++23 -Wall -Wextra -Wpedantic -Werror -O2`、g++ の `-O1 -fsanitize=address,undefined`）で全通過、警告 0。既存 MathFourthOrderTensorTests（g++ -O2）も通過。

### 確認した事実と未検証・残課題

- 初回実行で、σ と AD 勾配の照合と Ψ の値の照合が ν = 0.4999 の材料で失敗した（相対差の最大は勾配 1.9e−12、Ψ 1.1e−12）。テストの参照が F = I + ε から ε = sym(F) − I を作っており、1 との桁落ち（相対 1e−16 / |ε|）が λ / μ ≈ 1667 倍に拡大されたため。実装側の式は変えていない。閾値は緩めず、AD の変数を変位勾配 G = F − I（ε = sym(G)）に変えて参照の桁落ちを除いた。
- 変異試験（手動で 5 種の式の誤りを入れた）: せん断の D、λ の分母、Ψ の係数、C の添字の誤りはすべて検出された。受理条件 ν ≥ 0.5 を ν > 0.5 に変えた変異は、ν = 0.5 で λ が ∞ になり換算後の有限性検査で失敗するため、結果は変わらなかった（二重の防御）。
- MSVC x64 Debug/Release: commit `76fd026` をユーザー PC（Remote Control、`%TEMP%\raven-cm01` に clone）で scripts/test-windows-continuum.ps1 により実行。MSVC 19.51.36260 x64、`/std:c++latest /W4 /permissive- /EHsc /utf-8`。Debug（`/Od /Zi /MTd`）と Release（`/O2 /DNDEBUG`）の両方で ContinuumMaterialTests と MathFourthOrderTensorTests が通過、build.log の警告 0。vcvars64.bat が「'vswhere.exe' is not recognized」を表示するが、ビルドは成功（DEC の実行時と同じ）。
- Raven.Runtime の vcxproj 全体の MSBuild は実行していない（追加した .cpp の単体コンパイルのみ）。

## 10. CM02 Record（線形四面体要素）

2026-12-19 ユーザーが CM02 の着手を承認（「承認します」）。基準は master `736b7dc`（PR 557 マージ後）。

### 追加・変更したもの

| ファイル | 内容 |
|---|---|
| Physics/Continuum/LinearTetElement.h/.cpp | `LinearTetElement`（静止体積、形状関数の勾配 4 本）、`BuildLinearTetElement`、`ComputeStrainDisplacementMatrix`（B、6 × 12）、`ComputeElementStrain`、`ComputeElementStiffness`（Ke = V Bᵀ D B、上三角を計算して写すので厳密に対称）、`ComputeElementInternalForce`（f_a = V σ ∇N_a） |
| Root/Tests/ContinuumElementTests.cpp | §8 CM02 の判定と追加の照合（下表） |
| scripts/test-windows-continuum.ps1 | ContinuumElementTests を追加 |
| Raven.Runtime.Items.props、Raven.Runtime.vcxproj.filters、structure.txt | LinearTetElement.h/.cpp を登録 |

退化の判定（Baseline §5 で CM02 に確定を委ねた点）: 既存の `InverseTetrahedronEdgeMatrix`（BarycentricCoordinates.inl:83〜84）と同じ |det(Dm)| ≤ 16ε·|e1||e2||e3| を使う。辺長の積で正規化するので相似変換で変わらない。退化を向きより先に判定し、ほぼ平らな要素は符号によらず `DegenerateElement`、それ以外で det < 0 は `InvertedElement`。形状関数の勾配は既存の `TetrahedronShapeFunctionGradients`（BarycentricCoordinates.h:55）を使う。

### 検証結果（閾値は Baseline §8 CM02 で固定）

要素は単位直角四面体、正四面体、固定 seed（20261219）で頂点を ±0.2 揺らした 5 個、平たい要素（4 点目の高さ 0.02）、座標を (1e3, −2e3, 5e2) 平行移動した要素、1e−3 倍に縮小した要素の計 10 個。材料は (E, ν) = (1, 0.3)、(1, 0.49)、(2e11, 0.3) の 3 種で、30 組すべてを判定した。

| 判定 | 閾値 | 結果 |
|---|---|---|
| Ke の対称性 | \|Ke − Keᵀ\| ≤ 1e−14 × max\|Ke\| | 通過（構造上 0） |
| 剛体並進 3、微小回転 3（u = ω × x）で Ke u と内力 | ≤ 1e−12 × max\|Ke\| × max\|u\| | 通過 |
| `JacobiEigenvalue` による固有値 | \|λ\| ≤ 1e−10 × λmax がちょうど 6 個、残りは正 | 通過 |
| Ke と AD Hessian（要素エネルギー V Ψ(ε(u)) を 12 自由度で微分） | 差 ≤ 1e−12 × max\|Ke\| | 通過 |
| 内力と AD 勾配、内力と Ke u（変位 ±0.1、4 標本） | 差 ≤ 1e−12 × max\|f\| | 通過 |
| 内力と Sifakis & Barbič 2012 §4.2 式 4.7（H = −W P Dm⁻ᵀ）の弾性力の符号反転 | 差 ≤ 1e−12 × max\|f\| | 通過（参照の作り方を初回実行後に変更。下記） |
| 追加: 一次の変位場 u = Ax + b で ε = sym(A) | 1e−12 × 座標の大きさ × 勾配の大きさ | 通過 |
| 追加: 体積 = det(Dm) / 6、Σ∇N_a = 0 | 相対 1e−14 | 通過 |
| 失敗: NaN・∞ 座標（NonFiniteInput）、同一平面・頂点の重複・高さ 1e−15（DegenerateElement）、頂点の入れ替え（InvertedElement） | — | 通過。1e−100 倍・1e100 倍の相似な要素は受理 |

実行構成: Linux（g++ 13.3.0 と clang++ 18.1.3 の `-std=c++23 -Wall -Wextra -Wpedantic -Werror -O2`、g++ の `-O1 -fsanitize=address,undefined`）で全通過、警告 0。CM01 の ContinuumMaterialTests も再実行して通過。

### 確認した事実と未検証・残課題

- 初回実行で 2 つのテスト側の誤りが見つかった。(1) 正四面体の頂点順が負の向きで、前提確認（`SignedTetrahedronVolume` > 0）と構築が失敗した。頂点 1 と 2 を入れ替えた。(2) Sifakis–Barbič の式との照合が平行移動した要素（座標 1e3）で失敗した（相対差の最大 1.5e−11）。参照が変形後の座標 X + u から Ds を作っており、1e3·ε 程度の桁落ちが F − I に入ったため。閾値は緩めず、Ds = Dm + Du から F − I = Du Dm⁻¹ を直接作る形に変えた（P(F) は F − I だけで決まるので式は同じ）。実装側は変えていない。
- 変異試験（手動で 5 種）: B のせん断成分、Ke の体積係数、内力の添字、ひずみの対称化の誤りはすべて検出された。向きの判定を外した変異は反転要素のケース 1 件だけで検出された。
- MSVC x64 Debug/Release: commit `909c957` をユーザー PC（Remote Control、`%TEMP%\raven-cm02` に clone）で scripts/test-windows-continuum.ps1 により実行。MSVC 19.51.36260 x64、`/std:c++latest /W4 /permissive-`。Debug と Release（`/O2 /DNDEBUG`）の両方で ContinuumMaterialTests、ContinuumElementTests、MathFourthOrderTensorTests が通過、build.log の警告・エラー 0。Raven.Runtime の vcxproj 全体の MSBuild は実行していない。
- 変形後の要素の反転は検査しない（線形の微小ひずみ要素のため。LinearTetElement.h の規約）。
- 座標が倍精度で溢れる要素（1e110 倍など）は det(Dm) が非有限になり `DegenerateElement` になる（既存の `InverseTetrahedronEdgeMatrix` と同じ扱い）。

## 11. CM03 Record（全体組立・Dirichlet・静的求解）

2026-12-19 ユーザーが CM03 の着手を承認（「承認します」）。基準は master `2f00dde`（PR 558 マージ後）。

### 追加・変更したもの

| ファイル | 内容 |
|---|---|
| Physics/Continuum/LinearElasticAssembly.h/.cpp | `TetCell`（4 節点番号）、`AssembleLinearElasticStiffness`（全セルの Ke を COO に集めて `SparseMatrix<double>::FromCOO` で 3n × 3n の CSR）、`AssembleBodyForceLoad`（セルごとの体積力 b から V b / 4 を 4 節点に配る一致荷重）。要素の失敗はセル番号を付けて返す |
| Physics/Continuum/LinearElasticStatic.h/.cpp | `DirichletCondition`（節点、軸、値）、`LinearElasticStaticResult`（変位、反力、未知数の数、PCG の `MatrixFreeResult`）、`SolveLinearElasticStatic`（入力検査 → Union-Find による拘束なし連結成分の事前判定 → K_ff u_f = f_f − K_fc u_c の CSR → `SolveMatrixFreePCG` + `MatrixFreeJacobi` → 反力 r_c = (K u)_c − f_c） |
| Physics/Continuum/ContinuumTypes.h/.cpp | `ContinuumStatus::InvalidArgument` を末尾に追加（配列長の不一致、重複した拘束、正方でない・3 の倍数でない K）。`SolveFailed` のコメントを「求解の準備の失敗（Jacobi 対角が正でない等）」に改めた |
| Root/Tests/ContinuumAssemblyTests.cpp | §8 CM03 の判定と追加の照合（下表） |
| scripts/test-windows-continuum.ps1 | ContinuumAssemblyTests と 2 つの .cpp を追加 |
| Raven.Runtime.Items.props、Raven.Runtime.vcxproj.filters、structure.txt | LinearElasticAssembly.h/.cpp、LinearElasticStatic.h/.cpp を登録 |

Baseline からの差分: (1) `InvalidArgument` を追加した（Baseline §6 の「重複した拘束」を表す既存の値がなかったため）。(2) PCG の非収束（IterationLimit、Breakdown など）は `ContinuumError` にせず、成功値の `m_Solve.m_Status` に入れて返す（Baseline §6「PCG の状態は結果に含めて返す」に合わせた）。そのときの変位は PCG の最終反復値。(3) 材料は全セル共通の 1 つだけ。

### 検証結果（閾値は Baseline §8 CM03 で固定）

| 判定 | 構成 | 閾値 | 結果 |
|---|---|---|---|
| K の対称性 | 2 × 2 × 2 格子（h = 0.5、48 要素、81 自由度）、E = 1、ν = 0.3 | 密行列化して ≤ 1e−14 × max\|K\| | 通過 |
| K × 剛体モード（並進 3、微小回転 3） | 同上 | ≤ 1e−12 × max\|K\| × max\|u\| | 通過 |
| `JacobiEigenvalue` による K の固有値 | 同上 | 0 固有値（≤ 1e−10 × λmax）がちょうど 6 個 | 通過 |
| patch test（境界節点に一次変位 u = Ax + b、A・b の成分は ±1e−3） | 3 × 3 × 3 格子の内部 8 節点を ±0.2h 揺らしたメッシュ、ν = 0.3 / 0.49 / 0、PCG 相対残差 1e−12、上限 10000 | 内部節点 ≤ 1e−9 × max\|u\|、全要素の応力 ≤ 1e−9 × max\|σ\| | 通過。反復 22 / 25 / 19、変位の相対誤差 3.3e−14 / 1.0e−15 / 3.0e−13、応力 3.1e−13 / 2.0e−14 / 1.9e−12 |
| 反力と外力の和（力とモーメント） | 4 × 2 × 3 格子（h = 0.25）、E = 1e6、ν = 0.3、体積力 (300, −200, −9810)、底面全固定 | ≤ 1e−9 × Σ\|f\| | 通過。力 4.0e−15、モーメント 1.1e−15（反復 78） |
| 追加: 一致荷重の総和 = 体積 × b（体積 0.375） | 同上 | 相対 1e−12 | 通過 |
| 失敗契約 | 空入力、範囲外の節点・軸、非有限の荷重・拘束値、重複拘束、長さ不一致、拘束なしの連結成分（2 ブロックのうち片方、孤立節点）、要素の失敗（セル番号付き） | 期待した `ContinuumStatus` と要素番号 | 通過 |
| PCG 状態の伝播 | `m_MaxIterations = 1` → IterationLimit で有限の変位。1 節点だけ全固定して一様体積力 → 事前判定は通り、PCG は Converged 以外 | — | 通過。1 節点固定の例は Breakdown（31 反復、相対残差 4.8e8）。全自由度拘束 → 未知数 0 で Converged |

実行構成: Linux（g++ 13.3.0 と clang++ 18.1.3 の `-std=c++23 -Wall -Wextra -Wpedantic -Werror -O2`、g++ の `-O1 -fsanitize=address,undefined`）で ContinuumAssemblyTests、ContinuumElementTests、ContinuumMaterialTests が全通過、警告 0。初回実行で全通過し、閾値・テストの変更はない。

### 確認した事実と未検証・残課題

- 変異試験（手動で 5 種）: K_fc u_c の符号反転、反力から荷重を引かない、一致荷重の V/4 → V/3、重複拘束の検査の削除、拘束なし成分の検査の削除はすべて検出された。
- 拘束はあるが剛体モードが残る系（1 節点固定など）は事前判定しない（Baseline §6 の限界）。上の例では Breakdown になったが、どの状態になるかは荷重と PCG の経過によるので、テストは「Converged でない」だけを判定する。
- MSVC: commit `65c2b30` をユーザー PC（Remote Control、`%TEMP%\raven-cm03` に clone）で scripts/test-windows-continuum.ps1 により実行。`/std:c++latest /W4 /permissive-`。Debug と Release（`/O2 /DNDEBUG`）の両方で ContinuumMaterialTests、ContinuumElementTests、ContinuumAssemblyTests、MathFourthOrderTensorTests が通過し、build.log の警告・エラーは 0。表示された反復回数・誤差は Debug と Release で同一（patch の誤差は Linux と末尾の桁が異なるが、反復回数は同じ）。`/nologo` のため cl のバージョンは build.log に出ず、使われたツールセット（PC には VS 18 の MSVC 14.44.35207 / 14.51.36231 がある）は確認していない。
- Raven.Runtime の vcxproj 全体の MSBuild は実行していない。

## 12. CM04 Record（Application）

2026-12-19 ユーザーが CM04 の着手を承認（「承認します」）。基準は CM03 の PR 559 の head `4759268`（PR 559 は未マージのため、その上に積んだ）。製品コードの変更はない（Baseline §9 のとおり）。

### 追加・変更したもの

| ファイル | 内容 |
|---|---|
| Root/Tests/ContinuumElasticityTests.cpp | Baseline §7 の (a)〜(c) と追加の照合（下表） |
| Root/Tests/ContinuumTestSupport.h | 判定の計数、Freudenthal 格子（各立方体を 6 四面体）の生成、材料の作成、疎行列の積、要素変位の取り出し。CM03 の ContinuumAssemblyTests.cpp から切り出して共有（Baseline §7 で CM04 に委ねた格子生成の扱い: DecTestSupport.h は再利用せず Continuum 用に持つ。DEC のテストは Geometry/DEC に依存するため） |
| Root/Tests/ContinuumAssemblyTests.cpp | 上の共通部品を使うよう変更（判定と出力値は変更前と同一） |
| scripts/test-windows-continuum.ps1 | ContinuumElasticityTests を追加。(c) のためテストだけ Geometry の 10 個の .cpp と RobustPredicate.cpp をリンク |

(b) の積分則（Baseline §7 で CM04 に委ねた点）: 各要素の重心での体積力 × V / 4 を 4 節点に配る 1 点積分。

### 検証結果（閾値は Baseline §8 CM04 で固定）

| 問題 | 構成 | 判定 | 結果 |
|---|---|---|---|
| (a) 一軸引張 | 角柱 2 × 1 × 1、格子 8 × 4 × 4（h = 0.25、675 自由度）、E = 1、ν = 0.3、δ = 1e−3。x = 0 面 u_x = 0、x = L 面 u_x = δ、原点の u_y = u_z = 0 と (0, 1, 0) の u_z = 0 | 全節点 ≤ 1e−9 × max\|u\| | 通過（1.1e−12、164 反復） |
| (a) 追加 | 同上 | 全要素の応力が σ_xx = Eδ / L のみ、x = L 面の反力の和 = σ_xx × 断面積（同じ 1e−9） | 通過（応力 5.0e−12、反力 −2.5e−14） |
| (b) 製造解 | 単位立方体 n = 4、8、16、全境界 u = 0、E = 1、ν = 0.3 | 集中質量重みの L2 誤差の比 ≥ 3.0 | 通過。誤差 4.935e−2 → 1.071e−2 → 2.590e−3、比 4.61、4.13 |
| (b) 追加 | 体積力の式と、応力の中心差分（刻み 1e−4）による −div σ の比較（4 点） | 相対 ≤ 1e−5 | 通過（1.6e−8） |
| (b) 記録 | ν = 0.45 | 判定なし | 誤差 2.612e−2 → 5.857e−3 → 1.531e−3、比 4.46、3.83 |
| (b) 記録 | ν = 0.49 | 判定なし | 誤差 2.291e−2 → 9.238e−3 → 3.388e−3、比 2.48、2.73 |
| (c) 自重 | `VolumeAsset`（1 m × 0.2 m × 0.2 m、格子 10 × 2 × 2、ρ = 1000 kg/m³）→ `BuildVolumeRestData`、荷重 = 節点質量 × (0, 0, −9.81)、x = 0 面全固定、E = 1e6 Pa、ν = 0.3 | 反力 z の和と総重量の相対差 ≤ 1e−9 | 通過（1.3e−13、155 反復）。追加: 節点質量の和 = ρV = 40 kg（相対 1e−12）も通過 |

先端変位の n 依存（記録のみ。x = 1 の節点の u_z の平均。参考値 Euler–Bernoulli 片持ち梁 qL⁴ / (8EI) = −0.36788 m は判定に使わない）:

| 格子 | 自由度 | PCG | 先端 u_z |
|---|---|---|---|
| 10 × 2 × 2 | 297 | Converged、155 反復 | −0.19500 m |
| 20 × 4 × 4 | 1575 | IterationLimit（10000 反復、相対残差 1.2e−11） | −0.29861 m |
| 40 × 8 × 8 | 9963 | IterationLimit（10000 反復、相対残差 8.9e−11） | −0.35180 m |

細かい 2 つの格子は PCG が許容値 1e−12 に届かず上限で止まった（表の先端変位はその時点の反復値）。原因は調べていない。判定は 10 × 2 × 2 の 1 件だけで、そちらは収束している。反力 z の和と総重量の相対差は、止まった 2 件でも 7.4e−14、2.1e−12 だった。

実行構成: Linux（g++ 13.3.0 と clang++ 18.1.3 の `-std=c++23 -Wall -Wextra -Wpedantic -Werror -O2`、g++ の `-O1 -fsanitize=address,undefined`）で ContinuumElasticityTests と ContinuumAssemblyTests が全通過、警告 0。初回実行で判定はすべて通過し、閾値・判定の変更はない（実行後に自重の行へ相対残差の出力を足し、参考値を u_z の符号に合わせて表示するよう出力だけを変えた）。

### 確認した事実と未検証・残課題

- 変異試験: 製造解の体積力の混合微分項の符号を反転すると、中心差分との照合と L2 比の 2 判定が失敗した。
- MSVC: commit `d479c36` をユーザー PC（Remote Control、`%TEMP%\raven-cm04` に clone）で scripts/test-windows-continuum.ps1 により実行。Debug と Release（`/O2 /DNDEBUG`）の両方で 5 テスト（ContinuumMaterial/Element/Assembly/Elasticity、MathFourthOrderTensor）が通過し、build.log の警告・エラーは 0。ContinuumElasticityTests の出力値（反復回数・誤差・先端変位）は Debug、Release、Linux g++ で同一。cl のバージョンは build.log に出ないため確認していない。
- ν = 0.49 では L2 比が 3.0 を下回った（記録のみ。Baseline §8）。体積ロッキングの既知の現象（Frâncu ほか 2021）に当たるかどうかは、この記録だけでは確認していない。
- PCG の IterationLimit（上の細かい格子）の原因と、許容値・前処理の見直しは CM04 の範囲外。

## 13. CM05 Record（回帰・計測・include 監査）

2026-12-19 ユーザーが CM05 の着手を承認（「承認します」）。基準は master `1b53a69`（PR 560 マージ後）。製品コードの変更はない。

### 追加・変更したもの

| ファイル | 内容 |
|---|---|
| Root/Tests/ContinuumBenchmarks.cpp | 全体剛性の組立、体積力の一致荷重、静的求解（Dirichlet 消去 + Jacobi PCG）の時間（5 回の中央値）、PCG の反復数と相対残差、CSR の非零数と `GetStorageBytes`。`--quick` は Debug 用の小さい寸法 |
| scripts/audit-continuum-includes.py | (1) Raven/Math が Geometry・Physics を include しない、(2) Physics/Continuum の 11 ファイルが標準ライブラリ・Raven/Math・Raven/Physics/Continuum だけを include する、(3) Raven.Runtime の props・filters・structure.txt への登録と、Continuum 配下に一覧外のファイルがないこと、(4) Continuum の利用点の一覧、(5) `--cxx` 指定時に公開ヘッダーの単独コンパイル |
| scripts/test-windows-continuum.ps1 | Baseline §11 の既存回帰 MathTensorIntegrationTests、GeometryVolumetricTests と ContinuumBenchmarks を追加（benchmarks.log に出力） |
| Raven_Computational_Science_Roadmap.md | Phase 5 の行を完了に更新 |

### 検証結果

- include 監査（Linux、`--cxx g++` と `--cxx clang++`）: 違反 0、Math 281 ファイルに Geometry・Physics の include なし、公開ヘッダー 5/5 が単独でコンパイル可能、Continuum の外からの利用点はなし。変異 2 種（Continuum のヘッダーに Geometry の include を追加、一覧外のファイルを追加）はどちらも違反として検出された。ユーザー PC での実行は、自動許可で止まったため行っていない。
- 既存回帰: Phase 5 の開始時点（master `65c6613`）から `Root/Root/Raven` で変わったのは Physics/Continuum の 11 ファイルだけ（`git diff --stat`）。MathTensorIntegrationTests、MathFourthOrderTensorTests、GeometryVolumetricTests は Linux g++／clang++ と MSVC Debug/Release で通過。
- Continuum の全テスト（Material、Element、Assembly、Elasticity）と ContinuumBenchmarks の判定: Linux g++／clang++／ASan（計測は `--quick`）と MSVC Debug（`--quick`）/Release で通過。MSVC の build.log の警告・エラーは 0。MSVC は commit `32aa2fd` をユーザー PC（Remote Control、`%TEMP%\raven-cm05` に clone）で実行。

### 計測（参考値。E = 1、ν = 0.3、PCG 相対残差 1e−12、上限 10000）

立方体は単位立方体 n × n × n の全境界固定、一様体積力 (1, −2, 3)。角柱は 1 × 0.2 × 0.2 の x = 0 面固定、体積力 (0, 0, −9810)、E = 1e6（CM04 (c) と同じ寸法・材料。荷重は一致荷重で、BuildVolumeRestData の節点質量 × g と同じ値）。時間の左は Linux g++ 13.3 `-O2`、右は MSVC Release `/O2`。

| ケース | 自由度 | 未知数 | 非零数 | 組立 ms | 求解 ms | PCG |
|---|---|---|---|---|---|---|
| 立方体 n = 8 | 2187 | 1029 | 68133 | 22.7 / 17.8 | 3.9 / 3.6 | 59 反復 |
| 立方体 n = 16 | 14739 | 10125 | 499149 | 305 / 207 | 99 / 73 | 124 反復 |
| 立方体 n = 24 | 46875 | 36501 | 1634037 | 1543 / 805 | 518 / 428 | 188 反復 |
| 立方体 n = 32 | 107811 | 89373 | 3813789 | 3932 / 1988 | 1622 / 1318 | 251 反復 |
| 角柱 10 × 2 × 2 | 297 | 270 | 7155 | 1.0 / 1.1 | 2.2 / 1.6 | 155 反復 |
| 角柱 20 × 4 × 4 | 1575 | 1500 | 45969 | 11.8 / 10.4 | 778 / 604 | IterationLimit（相対残差 5.5e−12） |
| 角柱 40 × 8 × 8 | 9963 | 9720 | 325125 | 175 / 125 | 5448 / 4349 | IterationLimit（相対残差 6.2e−11） |

- 立方体の反復数は n にほぼ比例して増えた（59、124、188、251）。
- 組立の時間は、立方体のすべての寸法で求解より長かった。組立の内訳（COO の作成と `FromCOO` の整列のどちらが支配的か）は計っていない。
- `GetStorageBytes` は n = 32 で Linux 67,971,360 B、MSVC 約 85.9 MB。値は容量（capacity）を数えるため、標準ライブラリによって異なる（DEC DE04 の記録と同じ事情）。
- 角柱の細かい 2 格子は CM04 と同じく反復上限に達した。CM04 の節点質量による荷重とは相対残差の値が異なる（20 × 4 × 4 で 1.2e−11 に対して 5.5e−12）。荷重の丸めの違いによるかどうかは確認していない。

### 未検証・残課題（Phase 5 全体）

- Raven.Runtime の vcxproj 全体の MSBuild は実行していない（CM01〜CM05 で共通）。
- MSVC のコンパイラのバージョンは build.log に出ないため記録していない。
- 角柱の細かい格子で Jacobi PCG が許容値 1e−12 に届かない原因、組立の時間の内訳は調べていない。
- ν → 0.5 の locking（CM04 で ν = 0.49 の L2 比 2.5〜2.7）への対策、時間積分と時間刻みの収束、非線形材料などは §6 の Advanced Candidates で、別途承認を要する。
- 製品コードからの利用点はない（include 監査 (4)）。

Phase 5 は §7 の完了の定義（CM00〜CM05 の承認済み範囲と Application の検証）を満たした。

## 14. CA00 Record（Advanced Candidates の計画）

2026-12-19 ユーザーが計画書（Claude Doc）を確認のうえ、CA00 の着手を承認（決定カード「CA00 を承認」）。基準は master `52c72ba`（PR 561 マージ後）。[CA00 Baseline](Raven_Continuum_CA00_Baseline.md) を追加し、§6 の表を CA01〜CA06 に詳細化した。文書のみのためビルド・テストは対象外。CA01 以降は未着手で、それぞれ開始承認を要する。

## 15. CA01 Record（計測と切り分け）

2026-12-19 ユーザーが CA01 の着手を承認（「承認します」）。基準は CA00 の PR 562 の head（PR 562 は未マージのため、その上に積んだ）。製品コードの変更はない。

### 追加・変更したもの

| ファイル | 内容 |
|---|---|
| Root/Tests/ContinuumAdvancedBenchmarks.cpp | CA00 Baseline §4 CA01 の (a)〜(c)。判定は組立・求解が値を返すことだけで、値は記録のみ。`--quick` は Debug 用 |
| Root/Tests/ContinuumTestSupport.h、ContinuumElasticityTests.cpp | 製造解の関数（`ManufacturedDisplacement`、`ManufacturedForce`）を共通部品へ移動。ContinuumElasticityTests の出力は移動前と同一（全出力の md5 が一致） |
| scripts/test-windows-continuum.ps1 | ContinuumAdvancedBenchmarks を追加（benchmarks.log に追記） |

### (a) 片持ち角柱の PCG 停滞（CM04 (c) と同じ角柱、一致荷重）

Linux g++ 13.3 `-O2`。真の相対残差は ‖f_f − K_ff u_f‖ / ‖f_f‖（拘束値はすべて 0）。

| 格子（未知数） | 許容値 1e−6 | 1e−8 | 1e−10 | 1e−12 |
|---|---|---|---|---|
| 10 × 2 × 2（270） | 134 反復 | 141 | 148 | 155 |
| 20 × 4 × 4（1500） | 280 | 294 | 307 | IterationLimit（10000 反復、5.5e−12） |
| 40 × 8 × 8（9720） | 575 | 601 | 628 | IterationLimit（10000 反復、6.2e−11） |

- すべての実行で、PCG が報告する相対残差と真の相対残差は表示した 4 桁で一致した。
- 先端の u_z は、各格子で許容値 1e−6〜1e−12 の 4 通りが 10 桁目まで同じだった（10 × 2 × 2 の 1e−6 だけ 10 桁目が 1 違う）。
- 許容値 1e−10 までは反復数が許容値 2 桁ごとに 7〜27 増えるだけで収束し、1e−12 では細かい 2 格子が上限に達した。上限に達した 2 件の相対残差は 1e−12 より大きい値で止まっている。止まる原因（丸め誤差の下限か等）は調べていない。
- Jacobi でスケールした K_ff の端の固有値（`SolveLanczosEigen`、許容値 1e−8、すべて Converged）: 最大 2.58、2.56、2.55、最小 1.53e−4、2.75e−5、6.11e−6、比 1.69e4、9.33e4、4.18e5（格子の順）。

### (b) 組立の内訳（単位立方体、E = 1、ν = 0.3、5 回の中央値、Linux g++ `-O2`）

| n | セル | COO 要素数 | 要素計算のみ ms | 要素計算 + COO ms | `FromCOO` ms | `AssembleLinearElasticStiffness` ms |
|---|---|---|---|---|---|---|
| 8 | 3072 | 442,368 | 1.5 | 3.0 | 17.0 | 20.0 |
| 16 | 24,576 | 3,538,944 | 12.5 | 29.0 | 245 | 294 |
| 24 | 82,944 | 11,943,936 | 37.3 | 96.4 | 1368 | 1533 |
| 32 | 196,608 | 28,311,552 | 95.0 | 232 | 3471 | 3852 |

- `FromCOO` の時間は、全体の組立時間の 83〜90% だった（n = 8〜32）。要素計算だけの時間は 2〜8%。
- 要素計算と COO の作成はテスト側で製品コードと同じ手順を再現して測った。全体の時間と、テストで測った「要素計算 + COO」と `FromCOO` の和との差は 0〜7%（別々に測ったため、同じ処理の時間として足し合わせられるとは確認していない）。

### (c) ν の依存（製造解、CM04 (b) と同じ問題）

| ν | L2 誤差 n = 4 | n = 8 | n = 16 | 比 4→8 | 比 8→16 | PCG 反復 n = 16 |
|---|---|---|---|---|---|---|
| 0.45 | 2.612e−2 | 5.857e−3 | 1.531e−3 | 4.46 | 3.83 | 151 |
| 0.48 | 2.160e−2 | 6.926e−3 | 2.166e−3 | 3.12 | 3.20 | 211 |
| 0.49 | 2.291e−2 | 9.238e−3 | 3.388e−3 | 2.48 | 2.73 | 268 |
| 0.495 | 2.508e−2 | 1.198e−2 | 5.316e−3 | 2.09 | 2.25 | 333 |
| 0.499 | 2.817e−2 | 1.700e−2 | 1.156e−2 | 1.66 | 1.47 | 461 |
| 0.4999 | 2.913e−2 | 1.910e−2 | 1.678e−2 | 1.53 | 1.14 | 540 |

- ν = 0.45〜0.4999 のすべてで PCG は収束した。ν が 0.5 に近いほど L2 比は小さく、n = 16 の誤差は大きかった。この挙動が Frâncu ほか 2021 §2 の言う locking に当たるかは、本計測では判定していない。

### 実行構成と未検証

- Linux（g++ 13.3.0、clang++ 18.1.3 の `-O2 -Werror`、g++ の ASan/UBSan は `--quick`）で判定は全通過、警告 0。既存の Continuum テストも再実行で通過。
- MSVC: commit `88bee9f` をユーザー PC（Remote Control、`%TEMP%\raven-ca01` に clone）で scripts/test-windows-continuum.ps1 により実行。Debug（計測は `--quick`）と Release の両方で全テストと計測の判定が通過し、build.log の警告・エラーは 0。(a) の反復数・残差・先端変位・固有値、(c) の誤差・比・反復数は、Release と Linux g++ で表示した桁がすべて一致した。(b) の MSVC Release では `FromCOO` が組立時間の 81〜87%（n = 32 で 1705 ms / 1965 ms）。

### CA02 以降への事実

- (a) 許容値 1e−10 では、角柱の 3 格子すべてで Jacobi PCG が収束した。1e−12 は細かい格子で届かなかった。
- (b) 組立時間の大半は `FromCOO` だった（Linux 83〜90%、MSVC 81〜87%）。CA00 Baseline §4 CA05 の実施条件（COO・`FromCOO` が組立時間の大半を占める）に当たる。
- (c) L2 比が CM04 の基準 3.0 を下回るのは、ν = 0.49 以上だった（0.48 は 3.12、3.20）。

## 16. CA02 Record（動的時間積分）

2026-12-19 ユーザーが CA02 の着手を承認（「承認します」）。基準は master `4890f5f`（PR 563 マージ後）。

### 追加・変更したもの

| ファイル | 内容 |
|---|---|
| Physics/Continuum/LinearElasticDynamics.h/.cpp | `LinearElasticNewmarkSystem`（Δt、3n の集中質量、拘束、縮約した有効行列 K_ff + 4/Δt² M_ff とその対角、拘束値の力 K_fc u_c）、`LinearElasticDynamicsState`（u、v、a）、`PrepareLinearElasticNewmark`、`InitializeLinearElasticDynamics`（M a0 = f0 − K u0）、`AdvanceLinearElasticNewmark`（Newmark 平均加速度法の 1 ステップ。PCG の初期値は一定加速度の予測子 u_n + Δt v_n + Δt²/4 a_n） |
| Root/Tests/ContinuumDynamicsTests.cpp | CA00 Baseline §4 CA02 の判定と追加の照合（下表） |
| Raven.Runtime.Items.props、Raven.Runtime.vcxproj.filters、structure.txt、scripts/audit-continuum-includes.py、scripts/test-windows-continuum.ps1 | 新規ファイルの登録とテストの追加 |

CA00 Baseline §4 との差分: (1) 有効行列が SPD なので（M が正の対角）、静的求解の Unconstrained の事前判定を行わない（拘束のない物体も積分できる。下表の剛体並進で確認）。このため API にセルの配列を渡さない。(2) 有効行列は SparseMatrix の既定構築ができないため `std::optional` で持つ（未知数 0 のときは空）。

### 検証結果（閾値は CA00 Baseline §4 CA02 で固定）

構成: 単位立方体 n = 4（375 自由度）、x = 0 面を全固定、E = 1、ν = 0.3、ρ = 1、集中質量 ρV/4。初期変位は体積力 (0, 0, −1) の静的解。PCG 相対残差 1e−12、上限 10000。

| 判定 | 閾値 | 結果 |
|---|---|---|
| 時間収束（荷重を外した自由振動、T = 2、Δt = T/40、T/80、T/160、T/320、基準解 T/5120、集中質量重みの L2 誤差） | 比 ≥ 3.0 | 通過。誤差 3.612e−4 → 9.050e−5 → 2.261e−5 → 5.628e−6、比 3.99、4.00、4.02 |
| エネルギー（荷重なし、Δt = 0.05、1000 ステップ） | 全エネルギーの相対変化 ≤ 1e−8 | 通過（最大 1.5e−10） |
| 静的平衡の保持（一定荷重、静的解から 100 ステップ） | ‖u − u0‖ ≤ 1e−9 ‖u0‖ | 通過。拘束値 0 で 9.2e−14、x = 1 面に u_x = 0.01 を与えた場合 1.2e−13 |
| 追加: 拘束なしの物体（2 × 2 × 2、h = 0.5）に一様な初速度、荷重なし 50 ステップ | u = v t、v 一定 ≤ 1e−12 | 通過（5.2e−14） |
| 失敗契約 | Δt が 0・NaN、質量の長さ不一致・0（節点番号付き）、重複・範囲外・非有限の拘束、初期値の長さ不一致・NaN（自由度番号付き）、荷重の長さ不一致・NaN、失敗時に状態を変えないこと、全自由度拘束で未知数 0 | 通過 |

各ステップの PCG 反復数は 0〜6 だった（有効行列の対角は 4/Δt² M が大きい）。静的平衡の保持では、予測子がすでに許容値を満たし反復 0 だった。

実行構成: Linux（g++ 13.3.0 と clang++ 18.1.3 の `-std=c++23 -Wall -Wextra -Wpedantic -Werror -O2`、g++ の `-O1 -fsanitize=address,undefined`）で全通過、警告 0。初回実行で判定はすべて通過した。include 監査は違反 0、公開ヘッダーの単独コンパイル 6/6。

### 確認した事実と未検証・残課題

- 変異試験（手動で 4 種）: 速度更新を v += Δt a_{n+1} にする（γ = 1 相当）、右辺の M a_n を落とす、初期加速度を 0 にするはすべて検出された。拘束値の力 K_fc u_c を落とす変異は、最初のテスト（拘束値がすべて 0）では検出されなかったため、x = 1 面に u_x = 0.01 を与える静的平衡の保持を追加し、検出されることを確認した（閾値は変えていない）。
- MSVC: `scripts\test-windows-continuum.ps1 -Configuration Debug` と `-Configuration Release` を利用者 PC の新規 clone（commit 0b2b938）で実行し、どちらも合格（exit 0、build.log の warning／error 行 0 件）。ContinuumDynamicsTests の値は Debug・Release とも Linux と同じ桁で一致（誤差 3.612e-4／9.050e-5／2.261e-5／5.628e-6、比 3.99／4.00／4.02、エネルギー変化 1.529e-10、静的保持 9.155e-14／1.213e-13、剛体並進 5.151e-14）。冒頭の `vswhere.exe` 未検出メッセージは既存のもので、ビルドに影響なし。cl のバージョンは build.log に出力されないため未記録。
- 時間に依存する拘束値、減衰、陽的積分、可変 Δt は対象外。
- 細かい格子での反復数（CA01 (a) の停滞との関係）は計っていない。

## 17. CA03 Record（Neo-Hookean 材料）

2026-12-20 ユーザーが CA03 の着手を承認（「承認します」）。基準は master `7b9f006`（PR 564 マージ後）。

### 追加・変更したもの

| ファイル | 内容 |
|---|---|
| Physics/Continuum/NeoHookeanMaterial.h/.cpp | `NeoHookeanMaterial`（λ、μ）、`MakeNeoHookeanMaterial`（CM01 の `MakeLinearElasticMaterial` と同じ換算・受理条件）、`ComputeNeoHookeanEnergyDensity`（Ψ）、`ComputeNeoHookeanStress`（第 1 PK 応力 P）、`ComputeNeoHookeanTangent`（∂P/∂F） |
| Root/Tests/ContinuumNeoHookeanTests.cpp | CA00 Baseline CA03 の判定と追加の照合（下表） |
| Raven.Runtime.Items.props、Raven.Runtime.vcxproj.filters、structure.txt、scripts/audit-continuum-includes.py、scripts/test-windows-continuum.ps1 | 新規ファイルの登録とテストの追加 |

式は Sifakis & Barbič 2012 §3.6（CA00 Baseline §1）と、テスト専用 `NeoHookean`（MathTensorIntegrationTests.cpp）の接線の式と同じ。F⁻ᵀ は余因子行列 / J で作る（`DMat3::Inverse` の許容値判定は使わない）。失敗: F が非有限なら NonFiniteInput、J ≤ 0 なら InvertedElement（F の置換はしない）、J > 0 でも余因子・F⁻ᵀ・ln J・結果が有限でなければ DegenerateElement。いずれも m_Element は NoElement。

CA00 Baseline CA03 との差分: 呼出側に要素番号がないため、失敗の m_Element は NoElement にした（CA04 の要素層で付ける）。

### 検証結果（閾値は CA00 Baseline CA03 で固定）

材料 6 種（E = 1 で ν = 0.3、0、−0.5、0.49、0.4999、E = 2e11 で ν = 0.3）。有限変形の F は 14 個（I + [−0.4, 0.4] の一様乱数で J ≥ 0.2 の 12 個、回転 × 伸縮 diag(2, 0.5, 1.5)、圧縮 diag(0.3, 0.4, 0.5) × 回転）。

| 判定 | 閾値 | 結果 |
|---|---|---|
| P と Tensor AD の勾配 | ≤ 1e−12 × max\|P\| | 通過（最大 6.7e−16） |
| 接線と AD Hessian | ≤ 1e−12 × max\|A\| | 通過（最大 5.2e−16） |
| 客観性 P(RF) = R P(F)（回転 3 種） | ≤ 1e−12 × max\|P\| | 通過（最大 3.8e−15。Ψ(RF) = Ψ(F) は 5.8e−15） |
| 微小変形 F = I + ε（max\|ε\| = 1e−6）で CM01 の σ(sym ε) との差 | 相対 ≤ 1e−5 | 通過（ν = 0 で 6.7e−7 〜 ν = 0.4999 で 5.4e−6） |
| J ≤ 0 の失敗 | InvertedElement | 通過（反射 J = −1、回転した反射、F = 0、階数落ち） |
| 追加: F = I で Ψ = 0、P = 0、接線 = CM01 の C | 厳密一致 | 通過 |
| 追加: 中心差分（刻み 1e−6）Ψ → P、P → 接線 | 相対 ≤ 1e−7 | 通過（6.0e−10、1.9e−10） |
| 追加: 接線の major symmetry | 厳密一致 | 通過（下記の修正後） |
| 追加: 非有限・桁あふれの失敗 | NonFiniteInput / DegenerateElement | 通過（NaN、∞、余因子の桁あふれ、F:F の桁あふれは Ψ だけ失敗） |

AD の参照は F を直接の変数にしたエネルギーで作った。CM01 の F = I + ε の桁落ち（§9）は、この照合では生じない（ε = F − I を作らないため）。

初回実行の事実: 接線の major symmetry の厳密一致が 70 件失敗した。原因は実装で係数を先に掛けていたこと（(c·a)·b と (c·b)·a で丸めが異なる）。F⁻ᵀ 同士の積を先に作り係数を後で掛ける形に実装を変え、厳密一致を確認した。判定と閾値は変えていない。

実行構成: Linux（g++ 13.3.0 と clang++ 18.1.3 の `-std=c++23 -Wall -Wextra -Wpedantic -Werror -O2`、g++ の `-O1 -fsanitize=address,undefined`）で全通過、警告 0。既存の Material・Element・Assembly・Dynamics テストも通過。include 監査は違反 0、新しい公開ヘッダーは単独でコンパイルできる。

### 確認した事実と未検証・残課題

- 変異試験（手動で 5 種）: 応力の λ ln J 項の符号反転、接線の係数 μ − λ ln J を μ + λ ln J に、J ≤ 0 の判定を J < 0 に、接線の F⁻¹ の添字の入れ替え、Ψ の −μ ln J の符号反転はすべて検出された。
- MSVC: `scripts\test-windows-continuum.ps1 -Configuration Debug` と `-Configuration Release` を利用者 PC の新規 clone（commit 3bf3715）で実行し、どちらも合格（exit 0、build.log の warning／error 行 0 件）。接線の major symmetry の厳密一致も MSVC で通過。ContinuumNeoHookeanTests の値（Debug・Release で同じ）: AD 勾配 8.978e-16、AD Hessian 4.251e-16、中心差分 8.546e-10／1.752e-10、客観性 3.644e-15／5.650e-15、微小変形の差は Linux と同じ値（6.685e-07〜5.381e-06）。cl のバージョンは build.log に出力されないため未記録。
- J ≤ 0 の要素を扱う手法（反転要素の修正）は対象外。要素・組立・Newton 法は CA04。

## 18. CA04 Record（有限変形の静的 FEM）

2026-12-20 ユーザーが CA04 の着手を承認（「承認します」）。基準は master `8811c0d`（PR 565 マージ後）。

### 方式の決定（CA00 Baseline CA04 で「開始時に決める」とした点）

全ポテンシャルエネルギー Π(u_f) = Σ V Ψ(F) − f_fᵀ u_f の最小化に、Math の `MinimizePreconditionedTrustRegionNewtonCG`（Phase 3 LA02）を使う。前処理は変位 0 での接線剛性（線形剛性と同じ値）の対角の逆数で、反復中は固定。根拠にした事実: (1) CA01 で Jacobi 前処理後の条件数が 1.7e4〜4.2e5 だった（§15）。(2) 偶数番目の変数を 1e−2 倍した拡張 Rosenbrock 関数で、line search 型 Newton-CG は 20000 反復で IterationLimit になり、trust region 型は 61 反復で収束した（Large Scale Optimization Roadmap §14 L473）。Baseline が名前を挙げたのは前処理なしの 2 関数で、採用したのはその前処理付き版である。

Baseline からの追加: trust region が LineSearchFailed で止まった増分では、接線系 K p = −∇Π を Math の PCG（同じ Jacobi 前処理、相対残差 1e−10）で解く Newton 補正を、∇Π の 2 ノルムが減る間だけ最大 10 回行う（受理は Π ではなく勾配のノルムで判定し、反転した要素を含む点は受理しない）。理由は下記「MSVC で確認した事実」。増分の収束は最後の点の ∇Π の 2 ノルム ≤ 許容値（`m_IsConverged`）で判定する。

### 追加・変更したもの

| ファイル | 内容 |
|---|---|
| Physics/Continuum/HyperelasticTetElement.h/.cpp | CM02 の `LinearTetElement`（静止形状の不変量）を再利用し、`ComputeElementDeformationGradient`（F = I + Σ u_a ⊗ ∇N_a）、`ComputeHyperelasticElementForce`（V Ψ と f_a = V P ∇N_a）、`ComputeHyperelasticElementStiffness`（K_e。上三角を計算して写すため厳密に対称）を追加 |
| Physics/Continuum/HyperelasticStatic.h/.cpp | `SolveHyperelasticStatic`（荷重増分の数 `m_LoadSteps`、Newton 補正の上限 `m_MaxNewtonCorrections`、Dirichlet 条件、反力、増分ごとの最小化結果・Π の履歴・反転試行の回数・Newton 補正の回数・最後の ∇Π のノルム・収束の可否）。Hessian は格納せず、反復点が変わったときだけ要素の K_e を作り直して作用の和で使う。反転した要素を含む試行点は Π = +∞ を返し、trust region が棄却する |
| Root/Tests/ContinuumHyperelasticTests.cpp | CA00 Baseline CA04 の判定と追加の照合（下表） |
| Raven.Runtime.Items.props、Raven.Runtime.vcxproj.filters、structure.txt、scripts/audit-continuum-includes.py、scripts/test-windows-continuum.ps1 | 新規ファイルの登録とテストの追加 |

CA00 Baseline CA04 との差分: (1) 対象ファイルは案のとおり。(2) 拘束のない連結成分の判定（Unconstrained）は SolveLinearElasticStatic と同じ規則を HyperelasticStatic.cpp に複製した（CM03 のファイルは変更していない）。(3) 収束しなかった増分で止め、失敗にはせず結果を返す（CM03 の PCG 非収束と同じ扱い）。(4) Newton 補正（上記）。

### 検証結果（閾値は CA00 Baseline CA04 と開始時に固定）

| 判定 | 閾値 | 結果 |
|---|---|---|
| 有限回転（90°、2 rad、180°）+ 並進の剛体運動で内力 | ≤ 1e−12 × V μ max\|∇N\| | 通過（5.9e−14。エネルギーは 2.2e−16 × V μ） |
| 内力と、エネルギーの中心差分（刻み 1e−6） | 相対 ≤ 1e−7 | 通過（7.1e−10） |
| 接線剛性と、内力の中心差分 | 相対 ≤ 1e−7 | 通過（2.1e−10）。厳密な対称性も通過 |
| 小荷重で CM03 の線形解との相対差が荷重に比例して減る（片持ち立方体 n = 4、体積力 g = 1e−2、1e−3、1e−4） | g を 1/10 にしたときの縮小率が 5〜20 | 通過。相対差 7.007e−3、6.965e−4、6.961e−5、縮小率 10.06、10.01 |
| エネルギーが反復で増えない | 単調非増加 | 通過（全ケース） |
| 反転した要素を含む試行点を棄却する（角柱 6 × 2 × 2、g = 2、初期の信頼半径 1e6、1 増分） | 反転試行 > 0、収束、解の全要素で J > 0 | 通過。反転試行 8 回、受理 25 回、最小 J = 0.567、先端 u_z = −3.08 |
| 追加: 変位 0 での接線剛性 = CM02 の剛性 | 相対 ≤ 1e−12 | 通過 |
| 追加: 一様な単軸引張（対称面の拘束、公称表面力 t = 0.3、4 増分、許容値は荷重の 2 ノルムの 1e−12 倍）と解析解 F = diag(λ1, λ2, λ2) | 相対 ≤ 1e−8 | 通過（1.4e−13。λ1 = 1.375795、λ2 = 0.905368。trust region 20 反復 + Newton 補正 1 回） |
| 追加: 同じ伸びを強制変位で与えた場合の解と、x = 1 面の反力の和 = t | 相対 ≤ 1e−8 | 通過（解 1.8e−16、反力 0.300000000000） |
| 追加: 4 増分の 1 回目の Π = 拘束値 1/4 を 1 増分で解いた Π | 相対 ≤ 1e−8 | 通過（一致） |
| 追加: 全体の力の釣合い（反力 + 外力の和） | 相対 ≤ 1e−9 | 通過（最大 4.8e−12） |
| 失敗契約 | 増分 0、荷重の長さ・NaN、拘束の重複・範囲外・非有限、拘束なし、セルの範囲外・反転、全自由度拘束で未知数 0 | 通過 |

実行構成: Linux（g++ 13.3.0 と clang++ 18.1.3 の `-std=c++23 -Wall -Wextra -Wpedantic -Werror -O2`、g++ の `-O1 -fsanitize=address,undefined`）で全通過、警告 0。既存の Continuum テスト（Material、Element、Assembly、Dynamics、NeoHookean）も通過。include 監査は違反 0、新しい公開ヘッダーは単独でコンパイルできる。

### 初回実行で確認した事実（判定の閾値は変えていない）

- 停止の許容値（∇Π の 2 ノルム、テスト側の設定）を初回は単軸引張で絶対値 1e−12、小荷重で荷重の 2 ノルムの 1e−12 倍にした。単軸引張は 2 増分目で ∇Π = 1.7e−9 から、小荷重は g = 1e−3・1e−4 で ∇Π ≈ 1.5e−16（絶対値）から減らせず、trust region が LineSearchFailed で止まった（Newton 補正の追加前）。小荷重の許容値は荷重の 2 ノルムの 1e−10 倍に変えた。
- MSVC で確認した事実（commit 414cc33、Newton 補正の追加前）: 単軸引張の許容値を荷重の 2 ノルムの 1e−8 倍（1.1e−9）にした版が、Linux g++ -O2 では通過したが、MSVC Debug では 2 増分目で止まり 2 件失敗した。Linux でも `-mfma -ffp-contract=fast` と `-O3 -march=x86-64-v3` で同じ停止を再現した（∇Π = 1.7e−9、2.5e−9 で LineSearchFailed）。trust region の受理判定は Π の差（実減少／予測減少）を使う（PreconditionedTrustRegionNewtonCG.inl）。この停止を避けるため Newton 補正を追加し、単軸引張の許容値を荷重の 2 ノルムの 1e−12 倍に戻した。補正後は上の 3 構成すべてで通過した（補正 1〜3 回、解析解との差 3.0e−16〜2.1e−13）。
- 反転試行のケースは初回 g = 0.5 で反転試行が 0 回だった。g = 1 では反転試行 1 回で、許容値 1e−10 倍のとき LineSearchFailed、g = 2 では反転試行 8 回で収束した。テストは g = 2、許容値は荷重の 2 ノルムの 1e−8 倍にした。
- 変異試験（手動で 9 種）: 内力の ∇N の成分の取り違え、剛性の下三角への写しの削除、剛性の ∇N_a と ∇N_b の添字の入れ替え、Π から外力の仕事を落とす、反転試行で false を返す（EvaluationFailure になる）、反力から外力を引かない、拘束値を増分で分けない、Newton 補正を行わない、Newton 補正の右辺の符号反転、はすべて検出された。「拘束値を増分で分けない」は当初のテストでは検出されなかったため、「4 増分の 1 回目の Π」の照合を追加した。

### 未検証・残課題

- MSVC: commit 414cc33（Newton 補正の追加前）の Debug は上記のとおり 2 件失敗。修正版 commit 8dd163b で `scripts\test-windows-continuum.ps1 -Configuration Debug` と `-Configuration Release` を利用者 PC の新規 clone で実行し、どちらも合格（exit 0、build.log の warning／error 行 0 件）。ContinuumHyperelasticTests の値は Debug・Release で同じで、単軸引張は trust region 22 反復 + Newton 補正 3 回、解析解との差 1.8e−16。その他の値は Linux と同じ（中心差分の剛性 2.197e−10 のみ Linux の 2.072e−10 と異なる）。cl のバージョンは build.log に出力されないため未記録。
- 大きな問題での反復数・時間は計っていない（CA05 の matrix-free と合わせて扱う）。
- trust region が止まる ∇Π の大きさ（上記）と Π の丸めの関係は定量的に調べていない。
- 追従荷重（変形に依存する外力）、接触、動的な有限変形は対象外。

## 19. CA05・CA06 Record（matrix-free の剛性作用、平均節点圧力）

2026-12-20 ユーザーが CA05・CA06 をまとめて実施するよう指示（「CA06までまとめて実行してください。」）。CA06 の手法は決定カードで「平均節点圧力（Bonet & Burton）」を選択。基準は master `ae78905`（PR 566 マージ後）。1 つの PR にまとめた。

### 追加・変更したもの

| ファイル | 内容 |
|---|---|
| Physics/Continuum/LinearElasticMatrixFree.h/.cpp | CA05: `LinearElasticStiffnessOperator`（`Build` で要素の静止形状の不変量と剛性の対角を作る。失敗は `AssembleLinearElasticStiffness` と同じで m_Element はセル番号。`Apply` は要素ごとの Ke u = `ComputeElementInternalForce` の和で、長さ違いと入出力の重なりは false を返し出力を変えない。`GetDiagonal`、`GetStorageBytes`）。Math の `MatrixFreeOperator` の要件を満たす |
| Physics/Continuum/AveragedNodalPressure.h/.cpp | CA06: `AssembleAveragedNodalPressureStiffness`（下記の式の剛性を CSR で返す。失敗は `AssembleLinearElasticStiffness` と同じ） |
| Root/Tests/ContinuumMatrixFreeTests.cpp | CA05 の判定（下表） |
| Root/Tests/ContinuumLockingTests.cpp | CA06 の判定（下表） |
| Root/Tests/ContinuumTestSupport.h | 自由度だけを取り出す `FreeDofOperator`（テスト用） |
| Root/Tests/ContinuumAdvancedBenchmarks.cpp | (d) CA05 の構築・作用・保持バイト数・PCG の比較、(e) CA06 の製造解の L2 誤差（Release は n = 32 まで） |
| Raven.Runtime.Items.props、Raven.Runtime.vcxproj.filters、structure.txt、scripts/audit-continuum-includes.py、scripts/test-windows-continuum.ps1 | 新規ファイルの登録とテストの追加 |

### CA06 の式（出典: Joldes, Wittek, Miller 2009 §2.1 の式 (1)、(8)、(9)、(11)、(13)）

材料を偏差部（λ' = −2μ/3、μ）と体積弾性率 κ = λ + 2μ/3 に分ける。節点体積 V_a = Σ_e V_e/4、節点の体積ひずみ Θ_a = Σ_e (V_e/4) tr ε_e / V_a、節点圧力 p_a = κ Θ_a、要素の圧力 p_e = 4 節点の p_a の平均。この内力を線形化した剛性は K = Σ_e K_dev,e + Σ_a (κ / V_a) g_a g_aᵀ（g_a = Σ_{e∋a} (V_e/4) ∇N）。出典は有限変形の陽解法の文献で、線形化（微小ひずみ）は本実装で行った。Frâncu ほか 2021 の PDF は §3.4 で Bonet & Burton を候補として挙げるだけで、式は書かれていない。

### 検証結果

| 判定 | 閾値 | 結果（Linux） |
|---|---|---|
| CA05: 作用と CSR の K x の差（ν = 0.3、0.49、n = 4、8） | 相対 ≤ 1e−12（CA00 Baseline CA05） | 通過（4.4e−16〜9.0e−16）。対角の差は 0 |
| CA05: 片持ち立方体 n = 6 の PCG（同じ Jacobi） | 解の相対差 ≤ 1e−9 | 通過（反復 161 / 161、差 3.9e−14） |
| CA05: 失敗契約 | 空入力、範囲外、反転、退化（m_Element = 0）、NaN、孤立節点の対角 0、長さ違い・重なりの拒否 | 通過 |
| CA06: 厳密な対称性、剛体モード 6 本で K r = 0（箱 3 × 4 × 2） | ≤ 1e−12 | 通過（5.6e−16、5.1e−16）。非零数 12876（標準の P1 は 4278） |
| CA06: patch test（n = 4、アフィン変位を境界に与える、ν = 0.3、0.49、0.4999） | ≤ 1e−10 | 通過（4.5e−15、1.0e−14、4.6e−14） |
| CA06: 製造解（CM04 (b) と同じ）ν = 0.3 の n = 8 → 16 の L2 比 | ≥ 3.0 | 通過（3.54） |
| CA06: 製造解 ν = 0.49、0.499、0.4999 の n = 8 → 16 の L2 比（変更後の判定、下記） | ≥ 3.0 | 通過（4.69、5.77、5.54。標準の P1 は 2.73、1.47、1.14） |
| CA06: 失敗契約 | 空入力、範囲外、反転、退化、不正な材料、孤立節点の行は 0 | 通過 |
| 追加（テスト外）: 組み立てた K と式から直接計算した内力の差 | — | max\|K u − f\| / max\|f\| = 6.8e−16、5.6e−16 |

製造解の L2 誤差（平均節点圧力 / 標準の P1、n = 4、8、16）:

| ν | 平均節点圧力 | 標準の P1 |
|---|---|---|
| 0.3 | 4.65e−2、2.46e−2、6.96e−3 | 4.94e−2、1.07e−2、2.59e−3 |
| 0.45 | 2.08e−1、5.86e−2、1.41e−2 | 2.61e−2、5.86e−3、1.53e−3 |
| 0.49 | 4.62e−1、8.57e−2、1.83e−2 | 2.29e−2、9.24e−3、3.39e−3 |
| 0.499 | 9.26e−1、1.44e−1、2.49e−2 | 2.82e−2、1.70e−2、1.16e−2 |
| 0.4999 | 1.32、2.08e−1、3.76e−2 | 2.91e−2、1.91e−2、1.68e−2 |

### 判定の変更（CA06）

開始時に「ν = 0.49、0.499、0.4999 で n = 16 の L2 誤差が標準の P1 より小さい」を判定にしたが、初回実行で 3 件とも不成立だった（上表）。ユーザーが決定カードで「収束比 ≥ 3.0 に変更」を選択し、n = 8 → 16 の比 ≥ 3.0 に変えた。n = 32 の比較は Release の計測 (e) に記録する。テスト外の計測（Linux）では ν = 0.4999、n = 32 で平均節点圧力 7.23e−3（PCG 2639 反復）、標準の P1 1.43e−2（1981 反復）だった。

### 計測（Linux、他の処理と同時に実行したため時間は参考値）

| n | 構築 CSR / matrix-free | 作用 CSR / matrix-free | 保持バイト数 CSR / matrix-free | 片持ち PCG（許容値 1e−10）反復・時間 CSR / matrix-free |
|---|---|---|---|---|
| 8 | 35.6 ms / 2.4 ms | 0.066 ms / 0.383 ms | 2.11 MB / 0.39 MB | — |
| 32 | 4502 ms / 136 ms | 7.47 ms / 17.7 ms | 68.0 MB / 24.5 MB | 786 / 786、10.0 s / 19.8 s |

- matrix-free は構築が速く保持バイト数が少ないが、1 回の作用は CSR より遅い（要素ごとに Ke u を計算するため）。

実行構成: Linux（g++ 13.3.0 と clang++ 18.1.3 の `-std=c++23 -Wall -Wextra -Wpedantic -Werror -O2`、g++ の `-O1 -fsanitize=address,undefined`）で全通過。既存の Continuum テスト（Material、Element、Assembly、Elasticity、Dynamics、NeoHookean、Hyperelastic）も通過。include 監査は違反 0、新しい公開ヘッダーは単独でコンパイルできる。

### MSVC

commit 09d58b8 を利用者 PC の新規 clone で `scripts\test-windows-continuum.ps1 -Configuration Debug` と `-Configuration Release` を実行し、どちらも合格（exit 0、build.log の warning／error 行 0 件、cl 19.51.36260 x64）。ContinuumMatrixFreeTests・ContinuumLockingTests の報告値（Debug）は Linux と同じ。平均節点圧力 ν = 0.499、n = 8 の PCG 反復数は MSVC Release の計測 (e) で 171、Linux のテストで 172 だった。

Release の計測 (d)（MSVC）:

| n | 構築 CSR / matrix-free | 作用 CSR / matrix-free | 保持バイト数 CSR / matrix-free | 片持ち PCG（許容値 1e−10）反復・時間 CSR / matrix-free |
|---|---|---|---|---|
| 8 | 17.95 ms / 1.10 ms | 0.056 ms / 0.109 ms | 1.49 MB / 0.39 MB | 194 / 194、16.6 ms / 27.1 ms |
| 16 | 205.8 ms / 8.4 ms | 0.438 ms / 0.861 ms | 11.3 MB / 3.07 MB | 393 / 393、250 ms / 425 ms |
| 24 | 750.7 ms / 28.3 ms | 1.62 ms / 3.06 ms | 38.2 MB / 10.3 MB | 592 / 592、1395 ms / 2196 ms |
| 32 | 1887.7 ms / 67.3 ms | 3.85 ms / 7.28 ms | 85.9 MB / 24.5 MB | 786 / 786、4384 ms / 7086 ms |

Release の計測 (e)（MSVC）、製造解の L2 誤差 n = 8、16、32（括弧内は n = 16 → 32 の比）:

| ν | 平均節点圧力 | 標準の P1 |
|---|---|---|
| 0.49 | 8.57e−2、1.83e−2、4.34e−3（4.21） | 9.24e−3、3.39e−3、1.01e−3（3.34） |
| 0.499 | 1.44e−1、2.49e−2、5.04e−3（4.94） | 1.70e−2、1.16e−2、5.89e−3（1.96） |
| 0.4999 | 2.08e−1、3.76e−2、7.23e−3（5.21） | 1.91e−2、1.68e−2、1.43e−2（1.18） |

- n = 32 で平均節点圧力の誤差が標準の P1 より小さかったのは ν = 0.499、0.4999。ν = 0.49 は標準の P1 のほうが小さい。
- n = 32 の matrix-free は CSR に比べ構築が約 28 倍速く、保持バイト数は約 0.28 倍、作用 1 回は約 1.9 倍、PCG 全体は約 1.6 倍の時間。反復数は同じ。

### 変異試験（手動）

- CA05（6 種、すべて検出）: 作用の加算に係数 1.0000001、入力の成分の取り違え、対角に非対角要素、出力の 0 初期化の削除、重なりの拒否の削除、範囲外判定の `>=` → `>`。
- CA06（7 種、6 種検出）: 偏差部の λ' を 0、κ を λ、V_a の重みを 1/3、g_a の重みを V_e、重複自由度の和を上書き、g の z 成分に y。検出されなかったのは「係数の掛け順を scale·(g_i g_j) から (scale·g_i)·g_j に変える」で、このテストの格子では厳密な対称性の判定が通った（丸め順序だけの変更で、式は同じ）。

### 未検証・残課題

- 平均節点圧力は粗い格子（n ≤ 16）で標準の P1 より誤差が大きい。どの格子寸法から小さくなるかは ν = 0.4999 の n = 32 だけで確認した。
- 出典の手法は有限変形の陽解法用で、有限変形（CA04）・動的（CA02）への適用は行っていない。
- matrix-free を CA04 の Newton 補正や CA02 で使う接続は行っていない。
