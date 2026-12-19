# CA00 — Continuum Advanced Candidates Plan

2026-12-19 / CA00 計画（文書のみ）。製品実装・コンパイル未実施。
基準 SHA: `52c72ba`（PR 561 マージ後の master。Phase 5 の CM00〜CM05 完了）。
関連: [Continuum Roadmap](Raven_Continuum_Roadmap.md) §6・§12・§13、[CM00 Baseline](Raven_Continuum_CM00_Baseline.md)、[Master](Raven_Computational_Science_Roadmap.md) L107〜108。

Master L107 の Advanced Candidates（有限変形、非線形 FEM、動的時間積分、matrix-free、粘弾性・塑性、MPM、fracture）のうち、根拠のあるものを CA01〜CA06 に分ける。各マイルストーンは AGENTS.md 1.1 に従い 1 件ずつ開始承認を受け、1 マイルストーン 1 PR とする。ファイル名・関数名は案で、各マイルストーンの開始時に確定する。出典（§7）とリポジトリで確認した事実と、本書で決めた方針を区別して書く。

## 1. 確認した事実

### CM04・CM05 の結果（原因は未調査）

| 事実 | 根拠 |
|---|---|
| ν = 0.49 の製造解で L2 誤差の比 2.48、2.73（ν = 0.3 で 4.61、4.13、ν = 0.45 で 4.46、3.83） | Roadmap §12 |
| 片持ち角柱の細かい 2 格子（1575、9963 自由度）で Jacobi PCG が許容値 1e−12 に届かず 10000 反復で停止。相対残差 1.2e−11、8.9e−11（節点質量の荷重）、5.5e−12、6.2e−11（一致荷重） | Roadmap §12、§13 |
| 立方体 n = 32 で組立 1988 ms、求解 1318 ms（MSVC Release）。Linux g++ でも全寸法で組立が求解より長い | Roadmap §13 |
| 立方体の PCG 反復数 59、124、188、251（n = 8、16、24、32） | Roadmap §13 |

### 需要と既存資産

| 項目 | 確認した事実 | 根拠 |
|---|---|---|
| 製品コードの利用点 | Physics/Continuum を include する製品コードはない | CM05 include 監査 (4) |
| SoftBody | 現行 SoftBody は XPBD。FEM では線形化した作用素が SPD となる条件で行列フリー PCG を候補にできる | NumericalPhysicsCore Roadmap L238 |
| Flesh/FEM | 受け渡しデータまでで、実ソルバーの時間発展は未検証。Flesh/FEM 側の責務は「質量、材料、変形勾配、solver」 | Computational Geometry Roadmap L574、L871 |
| Math の ODE 積分器 | すべて固定長 `DenseVector<T, N>`（ExplicitODE.h:13 ほか、ImplicitODE.h:24 ほか） | ソース |
| 大規模最適化 | `MinimizeNewtonCG`（NewtonCG.h:59）、`MinimizeTrustRegionNewtonCG`。span による動的次元、Hessian は作用だけ | ソース、LO Roadmap §11・§14 |
| Neo-Hookean | テスト専用 `NeoHookean`（MathTensorIntegrationTests.cpp:222〜）。ψ = μ/2 (F:F − 3) − μ ln J + λ/2 (ln J)²、P = μ(F − F⁻ᵀ) + λ ln J F⁻ᵀ、接線あり | ソース |
| Tensor AD | `EnergyGradient`、`EnergyHessian`、`EnergyHessianAction`（TensorAutoDiff.h:35〜47） | ソース |
| 集中質量 | `VolumeRestData::m_NodeMass`（ρV/4 の和、VolumeAsset.cpp:52〜63） | ソース |
| Krylov 固有値 | `LanczosEigenSolver`（AC06） | AN Roadmap §13 |

### 文献で確認した事実

| 項目 | 内容 | 出典 |
|---|---|---|
| Newmark 平均加速度法（γ = 1/2、β = 1/4） | 陰的で無条件安定 | Gavin 講義ノート p.5、Farhat AA242B Ch.7 slide 26・31、Wikipedia |
| 同上 | γ = 1/2 で少なくとも 2 次精度 | Gavin p.5 |
| 同上 | 保存系（C = 0、p = 0）で全エネルギーが保存される。振幅誤差 0、周期誤差 ω²h²/12 | Farhat slide 31・33 |
| Neo-Hookean | Ψ = μ/2 (I1 − 3) − μ log J + λ/2 log² J、P = μF − μF⁻ᵀ + λ log(I3)/2 F⁻ᵀ。J → 0 で Ψ → ∞、J < 0 ではエネルギーと応力が定義されない | Sifakis & Barbič 2012 §3.6 |
| 一次四面体の locking | 標準の一次 FEM は常に locking を示す（同論文 §2）。対策として要素ごと一定圧力の混合法（locking には最良でない、§4.6・§5・§10）、節点圧力の P1-P1 混合法（論文の提案、§4.3・§4.6・§11）、高次要素、低減積分・B-bar、MINI 要素、平均節点圧力（Bonet & Burton）などを挙げる（§3.3・§3.4） | Frâncu ほか 2021 |

P1 の L2 誤差の理論的な収束次数は、本書でも文献と照合していない（CM00 Baseline §9 と同じ）。

## 2. 製品コードからの呼び出し元と Application

Physics/Continuum の製品利用点はないため、各マイルストーンの Application はテストとする（Phase 5 と同じ）。SoftBody（XPBD、float）への接続は本計画の対象外とする。

## 3. マイルストーン

| ID | 内容 | 製品コード | 承認 |
|---|---|---|---|
| CA00 | 本書と Roadmap §6 の詳細化（文書のみ） | なし | 2026-12-19 承認 |
| CA01 | 計測と切り分け（記録のみ） | なし | 未 |
| CA02 | 動的時間積分（線形弾性、集中質量、Newmark 平均加速度法） | Physics/Continuum に追加 | 未 |
| CA03 | Neo-Hookean 材料 | Physics/Continuum に追加 | 未 |
| CA04 | 有限変形の静的 FEM | Physics/Continuum に追加 | 未 |
| CA05 | matrix-free の剛性作用 | CA01 (b) の結果で要否を判断 | 未 |
| CA06 | locking 対策 | 手法未選定 | 未 |

対象外: 粘弾性・塑性、MPM、fracture（Master L30「具体的な対象と回帰根拠が決まってから別途判断」）、float 版（呼出元なし。Roadmap §6）。

## 4. 各マイルストーンの内容

### CA00 文書のみ

本書、Roadmap §6 の表の詳細化と §14 の記録。ビルド・テストは対象外。

### CA01 計測と切り分け（記録のみ）

- 目的: CM04・CM05 で原因を調べなかった 3 点の事実を集め、CA02 以降と CA05・CA06 の判断材料にする。
- 対象ファイル（案）: Root/Tests/ContinuumAdvancedBenchmarks.cpp、scripts/test-windows-continuum.ps1。製品コードは変えない。
- (a) 角柱の PCG 停滞（CM04 (c) と同じ寸法・材料、格子 10m × 2m × 2m、m = 1、2、4）: PCG の許容値 1e−6、1e−8、1e−10、1e−12 ごとの反復数と状態、得られた変位から計算した真の残差 ‖f_f − K_ff u_f − K_fc u_c‖ / ‖f_f − K_fc u_c‖ と PCG の報告値の比較、Jacobi でスケールした K_ff の最大・最小固有値（`LanczosEigenSolver`。収束しない場合はその状態を記録）。
- (b) 組立の内訳（立方体 n = 8、16、24、32）: 要素計算（`BuildLinearTetElement` と `ComputeElementStiffness` の全セル分）だけの時間と、`AssembleLinearElasticStiffness` 全体の時間。差を COO の作成と `FromCOO` の時間として記録する。
- (c) ν の依存（製造解、CM04 (b) と同じ問題）: ν = 0.45、0.48、0.49、0.495、0.499、0.4999、n = 4、8、16 の L2 誤差、比、PCG の反復数と状態。
- 判定: 組立・求解が値を返すこと、立方体の PCG が収束することだけを Check で判定し、上の値は記録のみ。
- 完了条件: Linux（g++、clang、ASan は `--quick`）と MSVC Debug（`--quick`）/Release で判定が通り、Roadmap に記録すること。
- リスク: Lanczos が収束しない場合は固有値を記録できない（状態だけを記録する）。

### CA02 動的時間積分（線形弾性、集中質量）

- 目的: M ü + K u = f(t) を時間積分し、Master L108 の時間収束を検証する。
- 方式: Newmark 平均加速度法（γ = 1/2、β = 1/4）。選んだ根拠は §1 の文献の事実（無条件安定、少なくとも 2 次精度、保存系でエネルギー保存）。各ステップの線形系は K + (4 / Δt²) M で、M は対角正値の集中質量、K は Dirichlet 消去後に SPD なので（CM00 Baseline §6）、既存の Jacobi PCG で解く。
- 対象ファイル（案）: Physics/Continuum/LinearElasticDynamics.h/.cpp、Root/Tests/ContinuumDynamicsTests.cpp。
- API の方針（案）: 状態（u、v、a）、節点質量（3n ではなく n 要素、各軸に同じ値）、K（CSR）、荷重、Dirichlet（固定値。拘束自由度の v・a は 0）、Δt を受け取り 1 ステップ進める。初期加速度は M a0 = f0 − K u0 から求める。減衰（Rayleigh など）は含めない。
- 判定（閾値。開始時に固定し、実施中に緩めない）:
  - 時間収束: 単位立方体（n = 4、片面固定、初期変位を静的解から与えて自由振動）で、Δt を半分ずつにした 4 段（基準解は最小 Δt のさらに 1/16）の変位の誤差の比 ≥ 3.0（CM04 (b) と同じ基準値。2 次精度の比 4 は理論値ではなく §1 の「少なくとも 2 次」から決めた下限）。
  - エネルギー: 荷重なし・減衰なしで 1000 ステップの全エネルギー ½vᵀMv + ½uᵀKu の相対変化 ≤ 1e−8（PCG 許容値 1e−12 の解誤差を見込んだ値。Farhat slide 33 の保存は厳密解の場合）。
  - 静的平衡の保持: 一定荷重で静的解 u0 = K⁻¹f、v0 = 0 から始めると、100 ステップ後も ‖u − u0‖ ≤ 1e−9 × ‖u0‖。
  - 失敗契約: Δt ≤ 0・非有限、質量 ≤ 0・非有限、長さ不一致。
- リスク: CA01 (a) で PCG の停滞が細かい格子の問題として確認された場合、時間積分の検証も同じ停滞の影響を受ける可能性がある（そのため CA01 を先にする）。

### CA03 Neo-Hookean 材料

- 目的: 有限変形の構成則を Continuum の材料層に加える。
- 式: Sifakis & Barbič 2012 §3.6 の Ψ = μ/2 (I1 − 3) − μ log J + λ/2 log² J、P = μ(F − F⁻ᵀ) + λ log J F⁻ᵀ（テスト専用 `NeoHookean` と同じ）と、その接線 ∂P/∂F。
- 対象ファイル（案）: Physics/Continuum/NeoHookeanMaterial.h/.cpp、Root/Tests/ContinuumNeoHookeanTests.cpp。λ・μ は CM01 の `MakeLinearElasticMaterial` と同じ (E, ν) からの換算を使う。
- J ≤ 0 の扱い: エネルギーと応力が定義されないため（§1）、`InvertedElement` 相当の失敗として返す（F̃ への置換は行わない）。
- 判定（閾値案）: P と Tensor AD の勾配の差 ≤ 1e−12 × max|P|、接線と AD Hessian ≤ 1e−12 × max|C|、有限回転 R に対し P(RF) = R P(F) ≤ 1e−12、F = I + ε（|ε| = 1e−6）で CM01 の線形応力との差が |ε|² の桁（相対 ≤ 1e−5）、J ≤ 0 の失敗。
- リスク: CM01 で AD 参照の F = I + ε が桁落ちした事実（Roadmap §9）。参照の作り方は CM01 と同じく桁落ちを避ける形を開始時に決める。

### CA04 有限変形の静的 FEM

- 目的: CA03 の材料で、Dirichlet 境界付きの静的な有限変形問題を解く。
- 方式: 要素の F = Ds Dm⁻¹、内力 f_a = V P ∇N_a（CM02 の線形版と同じ形）、接線の作用。全体のエネルギー最小化を既存の `MinimizeNewtonCG` または `MinimizeTrustRegionNewtonCG` で解く（どちらにするかは開始時に CA01 の結果と合わせて決める）。荷重増分の分割数は呼出側が与える。
- 対象ファイル（案）: Physics/Continuum/HyperelasticTetElement.h/.cpp、HyperelasticStatic.h/.cpp、Root/Tests/ContinuumHyperelasticTests.cpp。Math/Numerical/Optimization への依存が増えるため、audit-continuum-includes.py の許可範囲は Raven/Math のままで足りる。
- 判定（閾値案）: 有限回転（90° など）の剛体運動で内力 ≤ 1e−12 × 代表値、要素の接線と内力の有限差分、小荷重で CM03 の線形解との相対差が荷重に比例して減ること、エネルギーが反復で増えないこと、反転した要素を含む試行点を直線探索が拒否すること。
- リスク: 直線探索の試行点で J ≤ 0 になる場合、目的値を非有限として刻みを縮める既存の扱い（NewtonCG.h のコメント）に依存する。

### CA05 matrix-free の剛性作用

CA01 (b) で COO・`FromCOO` が組立時間の大半を占めることが確認された場合に、組立なしの K 作用（要素ごとの Ke u の和）を作り、CSR との一致（≤ 1e−12）と時間・メモリを比較する。確認されなかった場合は実施しない。

### CA06 locking 対策

手法は選定していない。§1 の Frâncu ほか 2021 が挙げる候補のうち、どれを採るかは CA01 (c) の記録と合わせて、別の計画と承認で決める。

## 5. 依存関係と推奨順序

CA00 → CA01 → CA02 → CA03 → CA04 を推奨する。CA05 は CA01 の後、CA06 は CA01 の後でいつでもよい。

- CA02・CA04 は Jacobi PCG（または Newton-CG の内側 CG）を使うため、CM04 の角柱で上限に達した事実の切り分け（CA01 (a)）を先にする。
- CA03 → CA04 は、材料と要素を分ける層構成（Master L105）の順序。

## 6. 未確認事項（各マイルストーンの開始時に確認）

- P1 の L2 誤差の理論的な収束次数（CM00 Baseline §9 から継続）。
- Newmark 平均加速度法の 2 次精度について、Gavin は「少なくとも 2 次」、Farhat は「漸近的に最高精度」とし、正確な次数の表現は出典ごとに異なる。
- CA04 で Newton-CG と trust region のどちらを使うか。
- locking 対策の手法の選定（CA06）。

## 7. 出典

- H. P. Gavin, "Numerical Integration in Structural Dynamics", Duke University 講義ノート, p.5: https://people.duke.edu/~hpgavin/StructuralDynamics/NumericalIntegration.pdf
- C. Farhat, AA242B Chapter 7（Stanford University 講義資料）, slide 26・31・33: https://web.stanford.edu/group/frg/course_work/AA242B/CA-AA242B-Ch7.pdf
- Newmark-beta method, Wikipedia: https://en.wikipedia.org/wiki/Newmark-beta_method
- E. Sifakis, J. Barbič, "FEM Simulation of 3D Deformable Solids", ACM SIGGRAPH 2012 Courses, §3.6: https://viterbi-web.usc.edu/~jbarbic/femdefo/sifakis-courseNotes-TheoryAndDiscretization.pdf
- M. Frâncu, A. Asgeirsson, K. Erleben, M. Rönnow, "Locking-Proof Tetrahedra", ACM TOG 40(2), 2021: https://research.chalmers.se/publication/524762/file/524762_Fulltext.pdf

## 8. CA00 Record

2026-12-19 ユーザーが計画書（Claude Doc）を確認のうえ、CA00 の着手を承認。文書のみのためビルド・テストは対象外。CA01 以降は未着手で、それぞれ開始承認を要する。
