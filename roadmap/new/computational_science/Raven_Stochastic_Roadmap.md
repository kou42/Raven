# Raven Stochastic Roadmap — Phase 7

ST00 は PR #572 でマージ済み。ST01〜ST05 はユーザーの一括承認に基づき実装・検証した。実施記録は §8 を参照。
根拠は [Master Roadmap](Raven_Computational_Science_Roadmap.md) の Phase 7、CS-S01・S02・S06、[CS0 Baseline](Raven_Computational_Science_CS0_Baseline.md)。数値契約・固定 fixture・判定閾値は [ST00 Baseline](Raven_Stochastic_ST00_Baseline.md) を優先する。

## 0. 開始条件

調査基準 master `67475390f1c7f3da8f9e5bbb4199177abc60cdda`（Phase 6 Advanced Control の PR #571 マージ後）。Phase 7 の必須依存は CS0 と既存 Math RNG／統計／ODE。Phase 2 は適応的な確率積分・特殊な線形求解が必要になった場合に照合する。初期の固定刻みの陽的 SDE は追加の線形求解を必要としない。Phase 6 の Kalman Filter は後続の確率状態推定への利用候補として扱う。

## 1. Existing Assets

Root/Root/Raven/ からの相対パス。基準 checkout の公開ヘッダー・実装・呼出箇所を確認した。

| 既存資産 | 確認内容と利用 |
|---|---|
| Math/Random/RandomEngine.h/.inl | Pcg32、SplitMix64、Xoshiro 系、RandomEngine concept。Pcg32 は seed/stream と Advance を公開。新しい乱数エンジンは追加しない |
| Math/Random/RandomDistribution.h/.inl | SampleNormal（Box–Muller、標準偏差を指定、一様乱数2個を消費、状態キャッシュなし）、他の分布。Wiener 増分は既存 SampleNormal を利用 |
| Math/Statistics/RunningStatistics.h/.inl | Welford の平均・分散、Merge、Reset。Add は非有限値自体を除外しないため、試験の評価前に有限性を確認 |
| Math/Statistics/DescriptiveStatistics.h/.inl | VarianceKind により標本分散・母分散を区別。試験の標準誤差は標本分散、理論参照は母分散を使用 |
| Math/Sampling/MonteCarlo.h/.inl、LowDiscrepancy.h/.inl | MC/QMC と積分結果を既に提供。Phase 7 は時間発展と経路の結合を追加 |
| Math/Numerical/ODE/ExplicitODE.h/.inl | ExplicitEulerStep、RK4Step 等。拡散ゼロの Euler–Maruyama を既存 Euler と比較 |
| Math/Numerical/LinearAlgebra/DenseMatrix.h | 固定次元 DenseVector と DenseMatrixRect、DenseMultiply。多次元 SDE の状態・拡散作用に利用 |
| Math/Noise/FractalNoise.h/.inl | fBm 等の階層ノイズ。時間積分としての Wiener 過程を導入する際に重複させない |
| Geometry/Sampling/Sampling.cpp | Pcg32 を seed 付き幾何サンプリングで利用している既存製品経路。既存 RNG の回帰対象 |
| Math/Control/KalmanFilter | 雑音下の離散線形状態推定。CTA03 で Pcg32、SampleNormal の試験あり。Phase 7 の確率過程の初期利用から独立 |
| Physics/Numerical/Transport、Fluid | 格子拡散・輸送の既存決定論的実装。個別経路を確率化する需要は今回固定しない |

既存 Math/Physics の Brownian Motion、OU 過程、Wiener path、SDE 積分器に相当する製品 API は名称・実装検索で確認できなかった。既存 RNG・統計・ODE・MC の責務を保持し、確率増分の生成、過程の遷移、および経路を共有した確率積分を追加する。

## 2. Foundation / Application

Foundation は固定次元 Wiener 過程、Brownian Motion と OU の参照遷移、Itô 型 Euler–Maruyama（EM）を提供する。Master では EM は候補だが、今回の承認計画では OU の数値離散化・経路誤差を評価するため ST03 に含める。Milstein、適応法は発展候補。

Application は **自由な Langevin 粒子の速度と位置** に限定する。熱揺らぎを受ける1/3次元粒子（摩擦、熱エネルギー、質量）を独立した CPU fixture で時間発展させ、平衡速度分布・平均二乗変位・数値積分の偏りを理論と比較する。既存 PhysicsWorld の RigidBody、Collision、Fluid、GPU への配線は具体的な利用契約を得てから別途判断する。

```mermaid
flowchart TD
    R[既存 Random / Statistics] --> W[ST01 Wiener増分]
    W --> P[ST02 Exact Brownian・OU]
    W --> E[ST03 Euler-Maruyama]
    P --> L[ST04 Langevin粒子]
    E --> L
    L --> V[ST05 統計・収束・性能]
```

### 層と所有権

- Math/Stochastic は Raven.Foundation、namespace `Raven::math::stochastic`。固定次元の値型・純粋な状態更新・外部から借用した RNG を扱う。Math から Physics/Runtime へ依存しない。
- Physics/Numerical/Stochastic は Raven.Runtime、Langevin 粒子の質量・熱エネルギー・減衰率・位置/速度を担当する。Math の遷移を再利用し、物理単位・積分順はここで明示する。
- 乱数エンジンは利用側所有、内部で seed を自動生成しない。同一エンジンを並行更新しない。経路の再利用は caller の固定増分系列による。成功前に状態を変更しない。RNG 消費と状態更新は Baseline §1 の失敗契約に従う。
- 新規テンプレートは .h/.inl、非テンプレートは .h/.cpp。新規メンバーは m_、名前空間は修飾または名前空間エイリアスを用いる。

## 3. マイルストーン

対象パスは Raven 配下を基準とする（Root/Tests、scripts はリポジトリルートからの相対パス）。各開始時に最終ファイル・対象ビルド/テスト・完了条件・リスクを提示する。

| ID | 対象ファイル（予定） | 成果・検証 | リスク |
|---|---|---|---|
| ST00 | 本書、Raven_Stochastic_ST00_Baseline.md | 設計承認、固定統計閾値、差分照合 | C++ 実装、実測、性能が未検証 |
| ST01 | Math/Stochastic/WienerProcess.h/.inl、Root/Tests/StochasticWienerTests.cpp | スカラー/固定次元独立増分、外部増分系列の合成、seed/stream/消費、平均・分散・共分散、失敗契約（Baseline §1〜2） | float underflow、RNG の消費順、複数経路の独立性 |
| ST02 | Math/Stochastic/BrownianMotion.h/.inl、OrnsteinUhlenbeck.h/.inl、Root/Tests/StochasticProcessTests.cpp | 参照遷移、有限時刻・平衡分布、ラグ相関、極限・無効入力（§3） | θh→0 の桁落ち、大刻み、標準偏差の overflow |
| ST03 | Math/Stochastic/StochasticDifferentialEquation.h/.inl、EulerMaruyama.h/.inl、Root/Tests/StochasticSDETests.cpp | 固定次元 Drift/Diffusion、外部 Brownian 増分、決定論的 Euler、強・弱収束（§4）。共通 Brownian path の OU exact・GBM exact 参照 | Itô/Stratonovich の混同、刻みと noise の誤った scaling、統計揺らぎ、破綻の伝播 |
| ST04 | Physics/Numerical/Stochastic/LangevinParticle.h/.cpp、Root/Tests/StochasticLangevinTests.cpp | 1/3次元自由粒子、OU 速度＋台形位置と EM の比較、平衡速度分散・MSD・温度/質量 scaling（§5） | 単位、速度分散の倍係数、過渡と平衡の区別、位置離散化の偏り |
| ST05 | Root/Tests/StochasticBenchmarks.cpp、scripts/test-windows-stochastic.ps1、実施記録・Master のリンク | Debug/Release、RNG/Math 既存回帰、性能・allocation、固定 SHA include audit、プロジェクト登録・未検証範囲（§6） | 計測ノイズ、試行時間、大きな経路保持メモリ |

ST01 で専用 test script を作り、順次対象を追加する。新規 Math は Raven.Foundation.Items.props/.vcxproj.filters、Physics は Raven.Runtime.Items.props/.vcxproj.filters、必要なら Root の test 登録を追加する。新規 Raven ファイルの配置と structure.txt を作業内で照合する。Rule AGENTS.md §1.1 に従い、各 milestone で関連する MSVC x64 Debug/Release ビルド、固定試験、差分の PR を作成する。

## 4. Verification

- 解析モーメント・退化極限を決定論的に確認してから、固定 seed の統計試験を行う。
- 独立パスごとの標本を集計し、理論平均・分散・共分散を参照に事前固定の標準誤差閾値を適用する。時間列の各 step を独立標本とみなさない。
- 強収束は同一 Brownian path を用いた terminal RMS 誤差、弱収束は選択した平均（test function g(x)=x）の期待値の偏りで判定する。OU における exact 遷移と EM の結合は条件付き Gaussian を利用し、粗い ΔW は細かい ΔW の和とする（Baseline §4）。
- 有限性、失敗理由、state/RNG 消費、刻みゼロ、正負のパラメータ、固定次元の契約を検証する。全状態の保持が不要な試験は RunningStatistics で集約。
- MSVC x64 Debug/Release、既存 MathStage7Tests 等、include audit と Foundation/Runtime 参照、固定 SHA・compiler・CPU・構成・seed/stream・試行数・時刻・誤差・時間・割当を記録。誤差閾値の変更は根拠と承認を伴う。

## 5. Advanced Candidates

| ID | 候補 | 再評価の条件 |
|---|---|---|
| STA01 | Milstein | スカラー/可換拡散、Diffusion derivative、GBM exact との強収束 |
| STA02 | 適応 SDE・Brownian Bridge | 棄却 step に同一 Brownian path を保持する契約、誤差推定、必要なら Phase 2 |
| STA03 | Markov chain | 状態数・遷移行列の確率性、既約性・周期性・定常分布 |
| STA04 | MCMC / Metropolis–Hastings | 具体的な分布、burn-in、自己相関・ESS、複数 chain |
| STA05 | Gaussian Process | kernel・PSD、Cholesky、観測数と安定性 |
| STA06 | 相関 noise・多変量 SDE | 共分散/相関行列と因子分解、一般の非可換拡散 |
| STA07 | Importance sampling・分散削減 | 既存 MonteCarlo API との重複確認、推定量の偏りと有効試行数 |
| STA08 | GPU 並列確率 simulation | 具体的 workload、RNG stream/counter、CPU との統計照合、GPU 基盤ロードマップ |

Stratonovich、Lévy 過程、fractional Brownian motion の時間発展、連成の熱浴、ステップの自動調整、GPU、既存 SimulationWorld への自動組込みは初期 Foundation/Application の完了条件に含めない。

## 6. Completion Criteria

ST00〜ST05 の承認済み Foundation と Application、Baseline の固定試験、関連回帰、MSVC x64 Debug/Release、登録・依存解析、計測記録と未検証事項の報告を揃えて Phase 7 の採用範囲を完了とする。Advanced Candidates の全実装は要求しない。

## 7. ST00 Record

ユーザーが ST00 の設計文書作成と PR を承認。基準 master 上の既存 API と利用箇所を確認し、[ST00 Baseline](Raven_Stochastic_ST00_Baseline.md) に公開契約と固定試験を定義した。独立参照の予備計算は Baseline §7 に記録。製品コードやプロジェクト構成の変更、C++ ビルド・正式テスト・性能測定は本 milestone に含まれない。ST01 以降は各開始承認を得る。

## 8. ST01〜ST05 実施記録

基準 master は PR #572 マージ後の 0eb3859244498226aa26542818fc90c9cee73430。実装・試験・プロジェクト登録を含む検証対象 SHA は `224c9d9a4855c0c5365cfade109413f396c39a95`。Baseline の固定 fixture と閾値を使用した。

| ID | 実装・確認結果 |
|---|---|
| ST01 | WienerProcess に固定次元の独立増分、外部増分の合成・状態更新、入力検証、零刻みの扱いを追加。既存 RandomEngine/NormalDistribution を利用 |
| ST02 | BrownianMotion と OrnsteinUhlenbeck に解析遷移を追加。OU は expm1 によって微小な刻みの分散を安定して計算する。外部標準正規と scalar RNG convenience を提供 |
| ST03 | ItoModel、固定次元状態、EulerMaruyama を追加。両係数を旧時刻・旧状態で評価し与えられた Wiener 増分を使用。OU と GBM の共通経路強収束・弱偏差を検証 |
| ST04 | Raven.Runtime の LangevinParticle に OU 速度＋台形位置と EM を追加。外部 Z と ΔW の型の違いを表す StepLangevinExactVelocityTrapezoid、StepLangevinEulerMaruyama の各 API を採用。γh≥2 の EM は入力エラー |
| ST05 | 専用試験・ベンチマーク、関連回帰、固定 SHA の include audit、プロジェクト登録確認を実施 |

StochasticDifferentialEquation.h は concept と状態宣言のみなので独立した .inl は不要。Math の固定次元値型を Foundation に、物理パラメータと時間積分の選択を Runtime に置いた。状態更新の結果は status と値で返し、RNG は呼び出し側が所有する。

### 8.1 数値検証

Pcg32 seed=20261221、Baseline §2〜5 の stream/時刻/刻み、独立 path 数 65,536（強・弱収束は 32,768）。全試験で失敗数 0。

- Wiener h=.125 の三軸標本分散 .126025/.124447/.124023（理論 .125）、交差共分散 −.000578036/−.0000448102/.000243238（理論 0）。
- Brownian t=1 の終端標本平均 −.251506、分散 .250728（理論 −.25/.25）。OU 平衡平均 .998807、分散 .0624304（理論 1/.0625）。OU ラグ .5/1 秒の共分散 .0227214/.00812851（理論 .0229925/.00845846）。
- 強収束、弱偏差（EM−exact の標本平均）と 95% CI 半幅は次表のとおり。解析偏差の符号と閾値は Baseline §4 を使用。

| h | OU RMS | GBM RMS | OU weak mean ± CI half | GBM weak mean ± CI half |
|---:|---:|---:|---:|---:|
| 1/8 | .0385733 | .171087 | .0243416 ± .000323998 | −.0142615 ± .00184604 |
| 1/16 | .0187484 | .117140 | .0120593 ± .000155435 | −.00744271 ± .00126580 |
| 1/32 | .00925790 | .0818374 | .00597157 ± .0000766012 | −.00387404 ± .000885120 |
| 1/64 | .00459826 | .0583263 | .00296992 ± .0000380107 | −.00223067 ± .000631080 |

強収束の回帰傾きは OU 1.02233（許容 .8〜1.2）、GBM .517494（許容 .35〜.75）。弱偏差の解析値との照合、および解析偏差の隣接比も合格。

Langevin の基準条件は質量 2 kg、熱エネルギー .5 J、減衰率 2 /s、t=2 s、平衡速度分散 .25 (m/s)²。連続 MSD は .377289 m²。h=.25/.125/.0625 s の台形離散参照 .382518/.378611/.377621 m² に対する実測 .379642/.379942/.377637 m²。連続値に対する離散参照偏差の縮小比は 3.95763/3.98936（許容 3〜5）。3 軸平衡・軸間共分散、確定初期値からの過渡分布、質量・熱エネルギー・減衰率の変更、決定論的退化と不正入力も固定試験で合格した。

### 8.2 ビルド・回帰・性能

Windows x64、Intel Core i9-10900K @ 3.70 GHz、MSVC toolset 14.44.35207。専用試験は /fp:precise、Debug /Od、Release /O2。実行コマンドは以下。

```powershell
& scripts/build-windows.ps1 -Configuration Debug -SkipBootstrap
& scripts/build-windows.ps1 -Configuration Release -SkipBootstrap
& scripts/test-windows-stochastic.ps1 -Configuration Debug
& scripts/test-windows-stochastic.ps1 -Configuration Release
```

Application ビルドは両構成 exit 0、compiler/linker warning 0。各構成の新規 4 試験、ベンチマーク、既存 MathStage6Tests、MathStage7Tests、ControlAdvancedTests、GeometrySamplingTests を実行。既存 assert ベース試験は Release でも /UNDEBUG で有効。ログは artifacts/stochastic/{Debug,Release}/build.log、tests.log および artifacts/logs/windows-application-{debug,release}-x64.log。

ベンチマークは単一 CPU thread、h=1/60、seed=20261221 stream501、1万 step warmup、10万 step×5 回。単体再計測値（ns/step、中央値 / 最大）。

| 処理 | Debug | Release |
|---|---:|---:|
| Wiener 1D RNG | 115.749 / 119.268 | 24.570 / 24.707 |
| Wiener 3D RNG | 233.434 / 233.817 | 72.812 / 74.098 |
| EM 3D 外部増分 | 355.294 / 361.306 | 32.582 / 32.599 |
| OU 1D 外部 Z | 119.942 / 126.275 | 32.113 / 32.272 |
| OU 1D RNG | 173.149 / 173.555 | 57.137 / 57.420 |
| Langevin 3D 外部 Z | 372.211 / 374.778 | 62.485 / 62.505 |

OU 65,536 path ×16 step ensemble は Debug .180129 s（363,829 path/s）、Release .0556799 s（1,177,010 path/s）。集計値型 40 bytes、全処理で計測対象の通常 operator new 呼び出し 0。性能値は当該 CPU・構成の測定値。

### 8.3 依存と残課題

```powershell
python scripts/audit-cs0-includes.py --commit 224c9d9a4855c0c5365cfade109413f396c39a95 --report artifacts/stochastic/st05-include-audit.md --json artifacts/stochastic/st05-include-audit.json
```

監査対象 1,576 ファイル、7,213 include、登録欠落・不在登録各 0。Math→Physics、Foundation→Runtime 専有ソース、Foundation→Runtime ProjectReference、ProjectReference 循環はいずれも 0。既存 HandlePool/WeakHandle のファイル循環 1 件は保守候補。Raven 配下の追加 11 ファイルと structure.txt、Items.props、.vcxproj.filters の登録を照合した。

初期採用範囲は独立した CPU 自由粒子の数値実験。GUI/GPU、既存 PhysicsWorld での接触・拘束、並列 RNG、大規模 float ensemble、相関拡散・適応 SDE の実機検証は未実施。後続候補は §5 の STA01〜STA08。初期 Foundation/Application の成果と検証結果は本節に記録した。

## 9. Advanced 実装計画（STA00〜STA08）

STA00 の着手をユーザーが承認。調査基準 master 1049daf014a7742f490799abaae77a627b41b400（PR #573 マージ済み）。初期採用範囲 ST01〜ST05 の CPU 実装・テスト結果を §8 に記録済み。Advanced の公開契約・固定 fixture・事前判定閾値は [STA00 Baseline](Raven_Stochastic_STA00_Baseline.md) を優先する。以下のファイル名は実装時の予定であり、STA00 では文書のみ変更する。

### 9.1 既存資産・変更理由

| 既存資産（Root/Root/Raven 内） | 利用方針 |
|---|---|
| Math/Stochastic/WienerProcess、EulerMaruyama、StochasticDifferentialEquation | 独立 Wiener 増分、ItoModel、status と旧状態評価を維持。Milstein、Bridge、適応、多変量を追加する |
| Math/Stochastic/OrnsteinUhlenbeck、BrownianMotion | exact 参照と GPU OU 係数の計算を共用 |
| Math/Random/RandomEngine、RandomDistribution、WeightedRandom | Pcg32、Random01、SampleNormal と重み付き抽選の既存契約を照合。Markov は遷移行列を検証・準備し、固定1回の一様乱数で CDF を照会する |
| Math/Numerical/LinearAlgebra/DenseMatrix | DenseMatrixRect、DenseMultiply、GaussianElimination、Cholesky、CholeskySolve を再利用。厳密対称・SPD の既存 Cholesky を変更せず、入力側で検証する |
| Math/Statistics/RunningStatistics、DescriptiveStatistics | 独立標本の集計に再利用。MCMC の自己相関・ESS は時系列診断を追加 |
| Math/Sampling/MonteCarlo | 既存 ImportanceSamplingIntegrate の invalid pdf に対する零寄与の契約を保ち、厳格な失敗診断と分散削減を追加 |
| Renderer/Compute/GPUComputeResources、GPUParallelReduction、Renderer/RHI/RHICompute、RHIExplicitComputeFrame、RHISceneFrameLifecycle、RHIShaderBinaryLoader | GPU リソース・pipeline・encoder・explicit frame・同期・Shader 読み込みを再利用。GPU の計算責務は Graphics に置く |
| Physics/Numerical/Execution/GPUGridPoisson | Prepare と Record の分離、部分記録失敗、readback の既存実装例として参照 |
| Root/Tests/GPUParallelReductionIntegrationTests.cpp、Root.vcxproj、scripts/test-windows-gpu.ps1 | 既存 OpenGL/Vulkan/DX12 の統合試験と Shader ビルドを利用 |
| [GPU Compute Foundation Roadmap](../Raven_GPU_Compute_Foundation_Roadmap.md) | C0〜C9 の既存 resource/sync/計測の契約を継承。GPU 実機の能力と性能は STA08 で再検証 |

Foundation の固定次元 API を優先する。MCMC は chain と診断、GP は固定件数の学習、適応 SDE は bounded stack、GPU は Renderer の prepared resource に所有権を持たせる。CPU から Renderer/Physics に依存する構成は禁止。STA08 の Application は独立 OU ensemble とし、既存 PhysicsWorld の更新順・衝突・熱浴統合は別の Application 候補とする。

### 9.2 依存順と承認範囲

```mermaid
flowchart TD
    ST[ST01〜ST05 完了] --> A[STA00 設計]
    A --> B[STA01 Milstein]
    B --> C[STA02 Bridge / Adaptive EM]
    A --> D[STA03 Markov]
    D --> E[STA04 MCMC]
    A --> F[STA05 GP]
    F --> G[STA06 相関 SDE]
    A --> H[STA07 分散削減]
    C --> I[STA08 GPU OU ensemble / 全体監査]
    E --> I
    G --> I
    H --> I
```

実装順序は STA01→STA08。STA03〜STA07 は数学上の必須依存が少ないが、共通 status と統計診断の整合・回帰範囲確認を順次行う。STA02 は固定 EM に Bridge を重ねる設計なので Milstein の多次元一般化を前提にしない。STA05/06 は同じ Cholesky を利用するが GP fit を相関 noise の前提にしない。STA08 は他の CPU solver を GPU 化する計画ではなく、既存 OU に限定した GPU 実験と全体回帰を担当する。

### 9.3 実装対象と手順

パスは Raven 配下基準、Root/Tests と scripts はリポジトリ基準。各 STA01〜STA07 は test-windows-stochastic.ps1 を更新し新規 suite を登録する。追加 Math は Raven.Foundation.Items.props/.vcxproj.filters、Renderer は Raven.Graphics.Items.props/.vcxproj.filters、Shader と GPU test は既存 Root.vcxproj/.filters と生成スクリプトに従う。Raven 新規ファイルと structure.txt を同じ PR で更新する。

| ID | 対象ファイル（予定） | 実装順序・公開境界 | 完了条件・既知リスク |
|---|---|---|---|
| STA00 | 本書、Raven_Stochastic_STA00_Baseline.md、Master Roadmap | PR #573 マージ確認、現状 API/依存、各 fixture の定義、文書相互参照 | 差分・数式・閾値を静的照合。実機・C++は未実施 |
| STA01 | Math/Stochastic/Milstein.h/.inl、Root/Tests/StochasticMilsteinTests.cpp | scalar derivative concept→外部増分 step→既存 EM と共通経路→性能 | Baseline §2、強次数・退化・callback失敗。非可換拡散への誤適用、ΔW² の overflow |
| STA02 | Math/Stochastic/BrownianBridge.h/.inl、AdaptiveEulerMaruyama.h/.inl、Root/Tests/StochasticAdaptiveTests.cpp | bridge分割→stack管理→step doubling→reject/retry→終了理由 | §3、子共分散・経路保存・tol実測・予算終了。丸めによる時間停滞、棄却時のRNG再抽選 |
| STA03 | Math/Stochastic/MarkovChain.h/.inl、Root/Tests/StochasticMarkovTests.cpp | 行確率検証→CDF→外部u/engine step→分布伝播→到達性/周期→定常方程式 | §4、解析π・多段遷移・吸収/周期・可約。行/列の転置、零確率の境界 |
| STA04 | Math/Stochastic/MetropolisHastings.h/.inl、Math/Statistics/ChainDiagnostics.h/.inl、Root/Tests/StochasticMCMCTests.cpp | log acceptance→対称/非対称proposal→固定chain実行→burn-in/acceptance→ESS/MCSE/R-hat | §5、複数chainと解析分布、Hastings補正。underflow、自己相関、定数chain・support外 |
| STA05 | Math/Stochastic/GaussianProcess.h/.inl、Root/Tests/StochasticGaussianProcessTests.cpp | kernel→covariance組立→fit→latent/observation予測→失敗時fit保持 | §6、解析1/2観測・補間RMSE・重複点。SPD劣化、noise/jitterの混同、負分散 |
| STA06 | Math/Stochastic/CorrelatedNoise.h/.inl、CorrelatedEulerMaruyama.h/.inl、Root/Tests/StochasticCorrelatedTests.cpp | SPD検証・因子準備→transform→有効拡散 adapter→既存 EM→多次元試験 | §7、共分散・rectangular B・非可換EM。独立増分二重変換、PSD退化、次元順 |
| STA07 | Math/Sampling/VarianceReduction.h/.inl、Root/Tests/StochasticVarianceReductionTests.cpp | strict weighted estimator→log weight診断→antithetic→独立pilot control variate→公平な評価数比較 | §8、解析積分・費用込み分散比・ESS。support欠落、重み爆発、同標本pilotによる偏り |
| STA08 | Renderer/Compute/GPUStochasticEnsemble.h/.cpp、Assets/Shaders/Compute/StochasticOU.comp/.hlsl、Root/Tests/GPUStochasticIntegrationTests.cpp、DenseSDFGPUIntegrationTests.cpp（RunComputeTest 接続）、UIFontTextureGPUIntegrationTests.cpp（runner 分岐）、Root/Tests/StochasticAdvancedBenchmarks.cpp、scripts/test-windows-stochastic.ps1、scripts/test-windows-gpu.ps1、scripts/measure-windows-gpu-compute.ps1（Shader生成・計測） | CPU counter参照→GPU pipeline/準備→dispatch/readback→統計・境界→3 backend→性能→全体監査 | §9・§11、counter一致・OU分布・分割再現・寿命・CPU/GPU回帰。shader transcendental差、capability、frame同期、readback費用 |

### 9.4 ビルド・完了判定

- STA01〜STA07 の各マイルストーンで MSVC x64 Debug/Release Application incremental build、専用 CPU 試験および ST00〜ST05/既存 Math/Control/Sampling 回帰を実施する。STA08 は同 CPU suite に加え GPU test runner の Debug/Release、OpenGL/Vulkan/DX12 の実機確認を実施する。
- STA00 Baseline §2〜9 の固定数値契約、§11 の性能とログ要件に従う。成果は各 PR に記録し、結果による閾値の変更は根拠と承認を必要とする。実機環境がない場合は未検証と報告する。
- STA08 終了時、全追加ファイルと登録、固定 SHA include audit、禁止依存0、ProjectReference循環0、既存循環、CPU/GPU性能、各 milestone の未検証事項をまとめる。STA01〜STA08 の採用範囲が全て合格した時点で Phase 7 Advanced を完了とする。
- 各マイルストーンの開始前に目的・対象ファイル・実行予定の試験・完了条件・リスクを提示し承認を得る。開始承認の範囲を超える変更は再承認を求める。

### 9.5 STA00 実施記録

PR #573 のマージ後 master に対し既存コード、プロジェクト登録、GPU統合試験と既存ロードマップを調査。固定数値契約・試験条件を STA00 Baseline に記録した。今回の成果は設計文書、C++・Shader実装、ビルド、CPU/GPU性能の実測は STA01〜STA08 で行う。
