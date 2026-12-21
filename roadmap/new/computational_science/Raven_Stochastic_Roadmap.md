# Raven Stochastic Roadmap — Phase 7

ST00 設計（文書のみ）。ユーザーが ST00 の着手を承認した。ST01〜ST05 は各開始承認後に実装する。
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
