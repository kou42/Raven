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
| [GPU Compute Foundation Roadmap](../rhi/Raven_GPU_Compute_Foundation_Roadmap.md) | C0〜C9 の既存 resource/sync/計測の契約を継承。GPU 実機の能力と性能は STA08 で再検証 |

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

## 10. STA01〜STA08 実施記録

基準 master cdf35f6189ec0bc8a918ca4e8508a511771c5713（PR #574 マージ後）。ユーザーの一括承認により STA01〜STA08 を連続実施。製品コード・GPU統合試験・計測script の SHA は 183657d3b8a58589db766cd4a420a1aa950dc56c、追加 CPU 試験を含む最終検証・依存監査 SHA は 177f30476a35c01758356342a99b80dafc04384c。

| ID | 実装・検証結果 |
|---|---|
| STA01 | ScalarMilsteinStep。旧状態の drift・diffusion・derivative 評価、加法 noise の EM 一致、同一細分 Wiener 経路で GBM strong order を確認 |
| STA02 | BrownianBridgeSplit / SampleBrownianBridge、AdaptiveEulerMaruyama。有限の左優先 stack で棄却子を再使用し、候補予算・最小刻み・評価失敗を区別 |
| STA03 | MarkovChain の行確率検証・CDF・遷移・伝播・定常分布・周期。既存 GaussianElimination を利用 |
| STA04 | MetropolisHastingsStep / SampleMetropolisHastings、GaussianRandomWalk、ChainDiagnostics（ESS/MCSE/split R-hat）。対称/非対称 proposal と4 chain 検証 |
| STA05 | 固定件数 GaussianProcess の RBF kernel、fit、latent/observation 予測、明示 jitter・失敗時の fit 保持。既存 Cholesky/CholeskySolve を利用 |
| STA06 | CovarianceFactor、CorrelatedIncrement、CorrelatedEulerMaruyamaStep。SPD covariance を因子化し B L を旧状態の EM に渡す |
| STA07 | StrictImportanceSampling、AntitheticUniform、ControlVariateUniform。既存 MonteCarlo API と失敗契約を維持し、pilot/main に独立 RNG を指定 |
| STA08 | GPUStochasticEnsemble と GLSL/HLSL shader、既存 RHI 統合試験、CPU/GPU 性能・依存監査。Raven.Graphics に所有 |

Foundation の純粋な値型・アルゴリズムと Graphics の GPU resource 所有を分離した。GPU は Prepare で pipeline・各 chunk の定数 buffer と終端 buffer を準備し、Record で dispatch/barrier を記録する。一度の Record に対応する計画を caller が完了まで保持する。部分記録失敗は結果を公開しない。Shader binary は GPU 統合試験・計測 script の glslc/dxc 経路で生成し、ソースとテストは Visual Studio の既存プロジェクトへ登録した。

### 10.1 数値検証

使用 seed=20261222、STA00 Baseline §2〜9 の stream/試行数/時刻・許容値を使用。以下は x64 Release の代表値（Debug も合格）。

| h | Milstein RMS | EM RMS | Milstein weak bias | 95% CI 半幅 |
|---:|---:|---:|---:|---:|
| 1/8 | .0371538 | .104385 | −.00647976 | .00754843 |
| 1/16 | .0190512 | .0717188 | −.00272716 | .00772714 |
| 1/32 | .00962198 | .0492154 | −.000792033 | .00781979 |
| 1/64 | .00486487 | .0343869 | .000152942 | .00786664 |

- STA01 strong slope Milstein .978458（許容 .8〜1.2）、EM .534918（許容 .35〜.75）。初期値2・加法 noise・無効 derivative・零刻みと float を照合。
- STA02 Bridge 左/右の標本分散 .124119/.372981（理論 .125/.375）、共分散 −.000287783（理論0）。3軸独立性、端点の RNG 不消費、無効分割、棄却予算、最小刻み、定数 drift の増分和を確認。適応 GBM 8192 path は tol=.02 の RMS .0701552・候補中央値4・棄却5208、tol=.005 の RMS .0694700・候補中央値12・棄却40187。tol 間で RNG 消費は異なるため各 path の root 和から exact を計算する。
- STA03 2状態定常 π0=.6、32 step 終端 .598373（理論 .600000000093）。周期2、吸収・可約・3状態定常分布の試験を確認。
- STA04 1D normal の pooled mean −.0014613、第二モーメント .99821、ESS合計15764.7、split R-hat 1.00007。2D axes mean 1.00130/−1.00875、中心第二モーメント 1.00101/1.96585、ESS 8654.8/5894.91、R-hat 1.00018/1.00043。対称 proposal acceptance .704〜.709（1D）、.6527〜.6541（2D）。非対称 Hastings 補正、支持外、定数chain、交差モーメントも合格。
- STA05 16観測・65予測点の RMSE .000100218（許容 .05）、解析1/2観測、学習点分散、遠方 prior、明示 jitter、fit の再試行、float smoke を確認。
- STA06 h=.125 の2軸共分散 .0743212（理論 .075）、3軸全共分散・長さ1の3×2 SDE・共通増分の一括/逐次更新を確認。非可換 EM の第二モーメント .438862（理論 .4375、16 batch SE .00587419）。PSD・非対称入力は明示拒否。
- STA07 IS normal tail 推定 .00135581（理論 .001349898）、plain に対する分散比 .00448646（許容≤.1）、重み ESS 6.54397。Antithetic 分散比 .0325319（≤.2）、Control variate .0184100（pilot費用込み≤.2）、β=1.68762。IS の重み ESS は寄与の分散減少と異なる診断であり、極端な重みの集中を記録する。

STA08 の 3 Backend は 4096 counter の整数一致、1/127/128/129 path の固定 Z、65,536 OU、1,048,576 OU と dispatch 分割同一結果、隣接 cross covariance、h=0、σ=0、allocation/Record failure を確認した。CPU Pcg32 double と GPU counter FP32 は独立実験。

| OU 指標 | GPU | CPU Pcg32 double | 理論 |
|---|---:|---:|---:|
| 65,536 path terminal mean | .864460 | .864980 | .864664717 |
| 65,536 path terminal variance | .0609594 | .0610488 | .061355273 |
| 1,048,576 path terminal mean | .864890 | — | .864664717 |
| 1,048,576 path terminal variance | .0610860 | — | .061355273 |
| 1,048,576 path 隣接共分散 | .0000812224 | — | 0 |

CPU counter FP32 経路に対する GPU 65,536 path RMS 4.52296e−7、最大1.43051e−6（許容1e−4/.002）。3 backend で合格。独立同分布を一般の seed/stream 間に対して保証するものではなく、固定 counter workload の統計・再現性を確認した。

### 10.2 ビルド・回帰

Windows x64、Intel Core i9-10900K、MSVC toolset 14.44.35207、Raven 専用CPU試験 /fp:precise（Debug /Od、Release /O2）。RTX 3080、driver 32.0.16.1060、Vulkan SDK 1.4.357.0。

```powershell
& scripts/build-windows.ps1 -Configuration Debug -SkipBootstrap
& scripts/build-windows.ps1 -Configuration Release -SkipBootstrap
& scripts/test-windows-stochastic.ps1 -Configuration Debug
& scripts/test-windows-stochastic.ps1 -Configuration Release
& scripts/test-windows-gpu.ps1 -Configuration Debug -SkipBootstrap
& scripts/test-windows-gpu.ps1 -Configuration Release -SkipBootstrap
```

各構成で Application と RavenUIGPUTests の最終ビルド exit 0、compiler/linker warning 0。初回 Debug GPU 全体ビルドでは既存 AstroWorldSelfTests の C4244 が観測された。STA CPU 7 suite、新旧 CPU benchmark、既存 ST01〜ST04 4 suite、MathStage6/7・ControlAdvanced・GeometrySampling 4 suite の計17実行対象は両構成 exit 0。GPU 統合 script は両構成 exit 0、OpenGL/Vulkan/DX12 の各 STA08 で failures=0、既存 UI texture 回帰も合格。追加の Compute Smoke と Reduction を各 backend・各構成で計12実行し全て exit 0。

CPU ログ artifacts/stochastic/{Debug,Release}/{build,tests}.log、GPU ログ artifacts/logs/windows-gpu-tests-{debug,release}-x64.log、既存 compute 回帰 artifacts/stochastic/sta08-gpu-regression、Application/統合試験ビルド artifacts/logs/windows-{application,ui-gpu-tests}-{debug,release}-x64.log。

### 10.3 性能測定

CPU 固定 step は seed=20261222 stream691、10,000 warmup、100,000×5回。通常 operator new 計測は下表の全 step で0。

| 処理 | Debug median / max ns | Release median / max ns |
|---|---:|---:|
| Milstein external | 122.985 / 124.750 | 9.260 / 10.845 |
| Bridge RNG | 203.740 / 204.279 | 38.794 / 38.832 |
| Markov N=2 | 129.511 / 130.408 | 7.699 / 7.707 |
| Markov N=16 | 157.212 / 158.609 | 18.454 / 19.948 |
| Correlated EM | 187.559 / 190.637 | 10.261 / 10.278 |

Release の GP fit/predict (μs) は N=16 3.9/.4664、64 83.9/4.583、128 424.4/17.218。fit 値型の sizeof は2344/33832/133160 byte。Adaptive 8192 path .0065274 s、候補評価66492、最大深度20の固定stack。MCMC 4 chain .116514 s、benchmark は chain 1本ずつ保持し post-burn 32768 double=262144 byte、lag 診断の別 vector を使用。IS 131072 sample .0064638 s。

GPU 単独再計測は SHA 183657d3b8a58589db766cd4a420a1aa950dc56c、clean tree で実施した（後続差分はCPU試験のみ）。

```powershell
& scripts/measure-windows-gpu-compute.ps1 -StochasticOnly -Repeats 1 -OutputDirectory artifacts/stochastic/sta08-gpu-measure-final
```

64 step、warmup5、30試行のGPU timestamp median/p95 (μs)、完了込みmedian (μs)。readback=0 はGPU常駐、readback=1 は全終端をCPUへ転送。完了込みはテストの frame submit/resize と ticket poll を含む。

| Backend / paths | GPU median / p95 常駐 | GPU median / p95 readback | 完了込み 常駐 / readback |
|---|---:|---:|---:|
| OpenGL 65,536 | 28.672 / 29.696 | 29.696 / 30.720 | 19866.9 / 16737.4 |
| OpenGL 1,048,576 | 2154.50 / 2502.66 | 1773.57 / 1956.86 | 31265.3 / 23199.4 |
| Vulkan 65,536 | 29.632 / 31.200 | 29.120 / 31.488 | 9971.7 / 9185.5 |
| Vulkan 1,048,576 | 913.664 / 921.440 | 1059.52 / 2039.33 | 8547.3 / 21367.9 |
| DX12 65,536 | 26.624 / 27.648 | 26.624 / 27.648 | 16472.8 / 16104.2 |
| DX12 1,048,576 | 978.944 / 1015.81 | 1055.74 / 1139.71 | 16437.2 / 16272.9 |

CPU FP32 counter 参照は65,536 pathsで72.9〜79.8 ms、1,048,576 pathsで1.159〜1.169 s（経路ごとの係数準備も含む）。同一 GPU 計画で30試行あたり dispatch30、storage barrier30、readback時のみ追加 barrier30。パラメータ upload 32 bytes/dispatch、readback 4 bytes/path、専用 scratch0（RHI内部の staging/driver allocation を除く）。CPU記録時間・転送量・測定器のメタデータ・Shader hash・実行ファイルhash は artifacts/stochastic/sta08-gpu-measure-final/{metadata.json,stochastic.csv,各backendログ}。GPU timestamp と完了込みは異なる指標であり、実運用時の GPU 利用率・フレーム構成に応じて変動する。

### 10.4 登録・依存・未検証範囲

```powershell
python scripts/audit-cs0-includes.py --commit 177f30476a35c01758356342a99b80dafc04384c --report artifacts/stochastic/sta08-include-audit.md --json artifacts/stochastic/sta08-include-audit.json
```

C/C++監査対象1598ファイル、7247 include、登録欠落0、不在登録0、Math→Physics0、Foundation→Runtime0、ProjectReference循環0。既存 HandlePool/WeakHandle のファイル循環1。Shader2件を含む Raven 追加24ファイルについて実ファイル、structure.txt、Items.props または Root.vcxproj、対応 filters を照合。Math の新規 include は既存 Math と標準ヘッダー内に収まる。

初期 Advanced 採用範囲を実装し、固定 CPU/GPU 数値試験と関連回帰を完了。多次元 Milstein/Lévy area、適応 SDE の大域誤差保証・任意時刻 bridge tree、GP hyperparameter最適化・動的件数、rank deficient covariance の直接因子化、self-normalized IS、一般GPU SDE/多独立stream・PhysicsWorld統合は後続候補。MCMC診断は有限 lag・split R-hat（rank変換なし）であり、任意の多峰分布の収束保証は行わない。GPU実機は上記1台、異なるベンダー・driverの検証は未実施。STA02 の tol 比較は root 和による各経路の exact 参照を使う。別途の固定深度 bridge tree による tol 間の完全共通経路比較は未実施。既存GPU回帰は UI・Compute Smoke・Reduction を対象とし、他の全 workload の再計測は今回の検証範囲外。
