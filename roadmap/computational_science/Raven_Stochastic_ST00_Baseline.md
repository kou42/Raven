# Raven Stochastic — ST00 Baseline

基準 master `67475390f1c7f3da8f9e5bbb4199177abc60cdda`（PR #571 マージ後）。ST00 の設計・文書 PR をユーザーが承認した。
[Master Roadmap](Raven_Computational_Science_Roadmap.md) Phase 7、[Stochastic Roadmap](Raven_Stochastic_Roadmap.md)、[CS0 Baseline](Raven_Computational_Science_CS0_Baseline.md) に基づく ST01〜ST05 の実装前契約と判定条件。製品の実施結果は各 milestone の記録に追加する。

## 1. 共通契約・seed

### 1.1 API と所有

Math/Stochastic の namespace は `Raven::math::stochastic`。固定次元 N（状態）、M（独立 Wiener noise）はそれぞれ正、最初の fixture は1〜3。T は float/double。DenseVector<T,N>、DenseMatrixRect<T,N,M> を再利用する。公開 API の値は named result struct（新規メンバーは m_）。型名・細部は候補とし、確定した公開契約は変更時にレビューする。

- 純粋な Step は計算した値を結果として返し、呼出側が成功時だけ状態に反映する。生成された値を利用側が所有。RNG を内部状態やグローバルに持たない。
- サンプリング関数は `RandomEngine E` の E& を呼出中だけ借用し、seed/stream の選定と寿命は利用側の責務。外部増分指定の積分器には RNG 依存を持ち込まない。独立した state/RNG の組ごとに実行可能。
- StochasticStatus の案は Success、InvalidInput、EvaluationFailure、NonFiniteResult。h=0 は有効な no-op として Success（前状態を返す、RNG/callback を呼ばない）。負または非有限 h、非有限状態、非有限パラメータ、次元・長さ不正は失敗。成功と非有限な値を同時に返さない。失敗時は state を変更せず、候補値に成功の意味を持たせない。
- RNG を使う関数は入力・variance 等の決定論的な中間値を先に検証し、生成後の arithmetic overflow 等で失敗した場合に RNG を巻き戻さない。入力拒否・h=0・完全決定論的遷移（σ=0）では RNG を消費しない。明示的に `DrawWienerIncrement` を呼んだ場合は h>0 なら sigma に依存せず規定数を消費する。
- IEEE 浮動小数点の有限性を確認する。積・和・sqrt の結果が非有限、時間増分が丸めで反映できない等は失敗として扱う。数値的に正の分散が representable な範囲で0へ underflow する場合は 0 の近似として扱い、極限 fixture で明示。一般の爆発する SDE の長期安定性は保証しない。
- 固定次元 Step は動的確保なし O(NM) または過程の次元に応じ O(N)。外部増分・caller の path storage 以外に経路全体を保持しない。統計集計は既存 RunningStatistics。非有限値を統計に混ぜず、失敗パス数を記録し0件を必須とする。

### 1.2 再現性と入力列

本試験は `Pcg32(seed=20261221, stream)` を利用。分布の標本生成は既存の `SampleNormal<T>(engine, 0, 1)`（Box–Muller、一様乱数2個、正規標本の cache なし）を使用する。エンジン実装の integer 出力完全一致は既存 RNG の契約、浮動小数点値と統計結果は同じ type/compiler/構成/演算順の再現性で評価する。

- Fixture ごとに stream を固定（ST01 は 101〜103、ST02 は 201〜205、ST03 は 301〜303、ST04 は 401〜410、性能は501）。各節の割当を参照。経路ごとに engine を再 seed せず、path-major、時刻昇順、noise component 昇順で逐次サンプルを消費する。比較方式は同じ初期値・必要な増分列を値コピーまたは span で共有する。
- 既存 SampleNormal<double> が Random01 の仕様に従って必要とする engine words を消費する。ST01 は h>0 の N 成分生成と、同 N 回の直接 SampleNormal 呼出後の Pcg32 state/increment を比較する。整数出力の固定規約を再定義しない。
- 統計は double で集計する。float fixture は N, h, σ 等を float に変換して Step を通し、適切な許容差で double 参照と比較する。性能・回帰を別計測し、統計試行の変更は記録する。

### 1.3 統計・精度 policy

決定論的比較は double |a−b|≤1e−10+1e−9 max(|a|,|b|)、float ≤2e−6+2e−5 max(|a|,|b|) を基本許容差とする。特殊な近ゼロ比較は §3 等で個別定義。符号付きの量・単位は明示する。統計判定は以下で固定。M_path は独立な経路数で、同経路の複数時刻を合算した独立サンプル数とはみなさない。

| 指標 | 合格条件 |
|---|---|
| 正規参照の標本平均 | |mean−m| ≤ 6 sqrt(V/M_path) + 数値絶対許容差。V=0 の場合は決定論的比較 |
| 正規参照の不偏標本分散 | |s²−V| ≤ 6 V sqrt(2/(M_path−1)) + 数値絶対許容差 |
| 多次元の独立成分共分散 | |sampleCov(i,j)| ≤ 6 sqrt(V_i V_j/(M_path−1)) + 数値絶対許容差 |
| 正規 pair のラグ共分散 | |sampleCov−C| ≤ 6 sqrt((V_i V_j+C²)/(M_path−1)) + 数値絶対許容差 |
| 一般量の平均/paired bias | 同じ独立パス上の量 Y の標本平均と既知 E[Y] の差 ≤ 6 s_Y/sqrt(M_path) + 数値絶対許容差 |
| nominal 95% CI | 平均について mean±1.96 s/sqrt(M_path) を参考値で記録。6σ 判定は固定 seed の回帰における統計揺らぎの許容幅であり、同時信頼区間の保証ではない |

分散は標本分散（分母 M_path−1）、共分散も同じ分母。Strong terminal RMS は sqrt(mean(‖error‖²))。fit slope は least squares of log(error) vs log(h)、同じ h の試行数を揃える。分散の相対式の適用は Gaussian の fixture に限定する。理論値に恣意的な丸めを施さず、閾値変更は根拠と承認を伴う。

## 2. ST01 — Wiener 増分と経路

### 2.1 API 案

| 型・関数 | 契約 |
|---|---|
| WienerIncrement<T,M> | m_DeltaTime [s] と m_DeltaW [√s]（M 本の独立 Wiener 成分） |
| DrawWienerIncrement<T,M>(engine,h) | h>0 で ΔW_j=sqrt(h) Z_j。M 個の正規標本を決まった成分順で生成。h=0 は値0、消費なし |
| SumWienerIncrements(span<const WienerIncrement<T,M>>) | 入力順に Δt と ΔW を合成。empty は失敗。成分が有限・h≥0、h=0 なら ΔW=0 を要求 |
| AdvanceWiener(state,increment) | W_next=W+ΔW の値結果。増分の意味は caller が保証（疑似乱数の再生成をしない） |

粗い h の noise は独立な細かい Wiener 増分の和で生成する。外部増分の確率分布や独立性を1 step の値から検証できないため、量・時間の整合と有限性を確認する。合成は有限の入力順で再現し、丸め差についてのみ基本許容差を適用。

### 2.2 固定試験

| fixture | 入力 | 判定 |
|---|---|---|
| 生成・消費 | Pcg32 101、M=1,3、h=.125、1000増分 | 同じ engine のコピー、対応する直接 SampleNormal 呼出と一致。生成後 state/increment 一致 |
| 統計 | stream102、M_path=65536、M=3、h=.125 | 各成分の m=0、V=.125、全 cross covariance 0 を §1.3 で確認 |
| 合成 | stream103、M_path=65536、4分割を個別に生成（h=.03125） | Δt=.125、各パスの ΔW が和の参照に一致、合成後の平均・分散が理論値に一致 |
| ゼロ/不正 | h=0、h<0、Inf/NaN、empty、h=0で非zero ΔW、合計 overflow | zero/no-op と失敗を区別、生成前の不正入力は RNG 消費なし |
| float | 同じ決定論的増分合成と seed 再現を float で実行 | 基本許容差、同じ構成での自己比較、有限性 |

## 3. ST02 — Brownian Motion と OU 過程

### 3.1 Brownian Motion

`BrownianMotionConfig<T>`（m_Sigma≥0、有限）。`StepBrownianMotion(state,increment,config)` は X_next=X+σΔW。state/増分の次元は一致。draw+step の convenience を追加する場合も ST01 の消費契約に従う。t=0 の確定初期値 X0 に対し mean=X0、variance=σ²t。

### 3.2 Ornstein–Uhlenbeck（Itô、加法 noise）

`OrnsteinUhlenbeckConfig<T>`（m_Theta≥0、m_Mean 有限、m_Sigma≥0）。初期はスカラーと同一パラメータの独立複数成分を対応対象。θ の次元 [1/s]、μ [state]、σ [state/√s]。
`EvaluateOUTransition(config,h)` は a=e^(−θh)、V=σ²φ₂(θ,h)、φ₂=(1−e^(−2θh))/(2θ)。θ=0 の極限 a=1,φ₂=h。`StepOrnsteinUhlenbeckExact(config,current,h,standardNormal)` は mean=current+(μ−current)*(1−a) と √V Z を合成。正規値は標準正規標本 Z。外部 Wiener 増分 ΔW をそのまま厳密 OU noise に置換しない（経路結合は §4）。
1−a は −expm1(−θh)、φ₂ は h * (−expm1(−2θh))/(2θh) の形で小引数の桁落ちを抑える。2θh が表現できない大きい値では θ 倍を先に溢れさせず、φ₂=0.5/θ の飽和極限を利用する。θh が丸めで0なら φ₂=h とする。σ² を先に作らず stddev=σ sqrt(φ₂) を検証し、標準偏差の overflow は失敗。公開 Transition は m_Decay、m_OneMinusDecay、m_StandardDeviation を返す案とし、理論分散 V を表現できない場合でも有限な標準偏差で遷移できる。θ=0 は Brownian と一致。θ>0 の理論定常分散 V∞=σ²/(2θ)。h=0 と σ=0 の convenience 実行は乱数を消費しない。有限状態差の overflow は検出する。

有限時刻の理論 mean(t)=μ+(x0−μ)e^(−θt)、variance(t)=σ²(1−e^(−2θt))/(2θ)。定常初期化の共分散 C(τ)=V∞exp(−θτ)。

### 3.3 固定試験

| fixture | 条件・参照 | 判定 |
|---|---|---|
| Brownian | stream201、M_path=65536、x0=−.25、σ=.5、h=.125、t=1,2,4 | 各時刻の mean=−.25、variance=.25t を §1.3。直接増分と累積値を照合 |
| OU 参照 | stream202、M_path=65536、x0=.3、θ=2、μ=1、σ=.5、h=.125、t=1,2,4 | 理論 mean/variance。terminal を1回の遷移で生成する独立 stream205 と逐次遷移の分布一致（各々の統計判定） |
| 定常 OU | stream203、X0=μ+sqrt(V∞)Z、h=.125、t=2、ラグ τ=.5,1 | mean=1、V∞=.0625、C(τ)=.0625 exp(−2τ)。独立 path の固定時刻 pair を集計 |
| θ極限/σ=0 | θ=0 / 1e−12 / 2、h=.125、Z=1.25、x0=.3 | θ=0 は x0+σ√h Z、θ=1e−12 の差≤1e−10、σ=0 は指数追従 |
| 無効 | θ<0、σ<0、NaN、h<0、stddev arithmetic overflow | 失敗。state 保持、生成前の不正で消費なし |
| float | stream204、同じ確定 Z と通常/近ゼロ θ、100 step | double 参照と基本許容差内、同型の再現、finite |

## 4. ST03 — Itô Euler–Maruyama

### 4.1 API と適用範囲

状態 x∈R^N、独立 Wiener W∈R^M。
dX=a(t,X)dt+B(t,X)dW。B は N×M（行が状態、列が noise）。EM:
x_next=x + h a(t,x)+B(t,x)ΔW。
`EulerMaruyamaStep(model,t,state,increment)`、model は `EvaluateDrift(t,state,outDrift)`、`EvaluateDiffusion(t,state,outDiffusion)`（bool で評価失敗を通知する concept/同期 call）を候補にする。どちらも更新前の同じ t,x を使う。外部増分は ST01 の値型を再利用。増分は生成せず、次の時刻も結果として検証。h=0 は callback を呼ばない。入力/時刻/増分不正は InvalidInput、callback false は EvaluationFailure、非有限結果は NonFiniteResult。出力 state の成功前 commit なし。
固定ステップ・Itô。Stratonovich の cross-term 補正や adaptive rejection を実装しない。無限次元/SPDE、任意係数での安定性や収束性を保証しない。

### 4.2 決定論的/失敗試験

- a(t,x)=(-.5 x0, x0+2t)、B=0、初期 [1,2]、h=.1。既存 ExplicitEulerStep との値一致と、同時に callback が旧 state を観測していることを確認。
- N=2,M=3 で B=[[1,2,3],[−1,0,.5]]、a=[2,−1]、h=.1、ΔW=[.1,−.2,.3]。期待状態増分 [.8,−.05]（BΔW=[.6,.05]、h a=[.2,−.1]）。次元の掛け方向を明示する。
- h=0 no-op、負/非有限 h、ΔW 非有限、callback が false を返す場合、callback が非有限な値を返す場合、時間 t+h で overflow、状態の演算 overflow。前状態と callback 順序を確認。外部 RNG は積分に含まれない。

### 4.3 共通 path の strong 試験

T=1、h={1/8,1/16,1/32,1/64}、M_path=32768（統計定常試験の65536とは区別）。最細粒度の 64 個の Brownian 増分 ΔW_j を同一 path に生成し、粗い刻みはその隣接2/4/8個の和。別 seed の独立な経路間の誤差を strong error として扱わない。

**OU exact との結合（stream301）**
θ=2、μ=1、σ=.5、x0=.3。最細 h_f=1/64。厳密OUの各 noise integral I_j=∫_0^h_f exp(−θ(h_f−s)) dW_s と ΔW_j の共分散 c=(1−exp(−θh_f))/θ、Var(I_j)=v=(1−exp(−2θh_f))/(2θ)。この joint Gaussian を次式で構成する。

I_j = (c/h_f) ΔW_j + sqrt(v−c²/h_f) Z'_j

Z'_j は独立標準正規。各細 step で ΔW_j を生成した後に Z'_j を生成する。この固定 fixture では v−c²/h_f>0 を事前に確認。参照の厳密遷移 x_next=μ+(x−μ)e^(−θh_f)+σ I_j を64回進める。ST02 の exact transition へ標準化 Z=I_j/sqrt(v) を渡す形でもよい。粗い EM とは ΔW を共有する。この補助 Gaussian は検証専用であり、一般の Brownian Bridge/adaptive API は後続候補。

**Geometric Brownian Motion（stream302）**
dX=αXdt+βXdW、x0=1、α=.4、β=.6。解析 terminal X_T=exp((α−β²/2)T+βW_T)。W_T=Σ ΔW_j を共有する。粗い EM は各 step で上記 a,B を使用。

**判定**
- 各 h の terminal RMS error が有限、hを半減した全隣接レベルで単調に減少する。
- 最小二乗 fit slope は OU [0.8,1.2]、GBM [0.35,0.75]。OU の additive noise の場合と乗法 noise の GBM を区別する。
- 各 h の RMS とその sample count、実験 seed/stream、fit slope を記録。GBM の有限ステップでの負の標本は正に clamp しない（この EM の離散化の性質を測定する）。

### 4.4 weak 試験

同じ path を用い、test function g(x)=x の期待値の偏りを計測する。強収束の算出には使った各 path の値を double で集計し、弱誤差は独立 path 間の平均。OU と GBM の EM の理論平均は、指定の線形 drift と平均ゼロの独立増分から以下の再帰で求められる。

- OU: m_EM(h)=μ+(x0−μ)(1−θh)^(1/h)。
- GBM: m_EM(h)=(1+αh)^(1/h)。
- exact m は §3 の OU mean、GBM は e^(αT)。解析弱誤差 |m_EM−m_exact| の各 h の比（前/次）が [1.7,2.3]。
- ST03 の実装から得た平均を m_EM と照合する。加えて paired error Y=g(x_EM)−g(x_exact) の標本平均が理論 bias m_EM−m_exact に対し §1.3 の6標準誤差内であることを各 h で確認する。
- paired bias・標準誤差・nominal 95% CI、解析 bias を併記する。微小な weak bias を確率揺らぎと混同しないため、標本の slope のみを一律合格条件にしない。
- stream303 の float smoke では同じ Brownian 増分列を float へ変換して固定係数の短い path を比較する。大規模な全 float 経路の性能・統計は対象に応じて測定する。

## 5. ST04 — 自由 Langevin 粒子の Application

### 5.1 物理契約

粒子の質量 m>0 [kg]、速度緩和率 γ≥0 [1/s]、熱エネルギー E=k_B T≥0 [J]。API は E を明示入力し、物理単位を持つ温度 T からの変換は利用側が行う。初期の検証は数値スケールを扱いやすくした人工の物理条件（室温の分子を直接再現する実験ではない）。
独立各軸:
dv = −γv dt + sqrt(2γ E/m) dW、dx=v dt。
S=E/m [(m/s)²]。γ>0 の平衡速度分散 S。時間 t における初期確定 v0 の mean=e^(−γt)v0、variance=S(1−exp(−2γt))。γ=0 は自由直線運動（σ=0）、E=0 は決定論的減衰。

配置は Physics/Numerical/Stochastic/LangevinParticle.h/.cpp、namespace `Raven::ph::numerical`。通常非テンプレートの double 値型、1軸試験と3軸に共通な処理を採用（例えば Vec3 相当の既存 double 数値ベクトルを利用し、1軸は該当成分だけを検証）。`LangevinParticleConfig`（m_Mass,m_RelaxationRate,m_ThermalEnergy）、`LangevinParticleState`（m_Position,m_Velocity）、`LangevinStepMode { ExactVelocityTrapezoid, EulerMaruyama }`、`StepLangevinParticle...` の案。

- ExactVelocityTrapezoid は OU velocity の厳密離散遷移 v'=a v+sqrt(S(1−a²))Z を ST02 で求め、x'=x+h(v+v')/2。位置は台形近似。この区別を API と診断で明示。
- EulerMaruyama は旧 v を用い x'=x+h v、v'=v−γh v+sqrt(2γE/m)ΔW。ST03 の (x,v) 系の drift/diffusion を再利用する。step 順やノイズ強度を変更しない。
- σ の生成は sqrt(2γE/m) の overflow/underflow を確認。mass/thermal/rate/h の前提、有限な位置・速度を先に検証。値型 state の成功 commit と外部増分/標準正規を明示する。γ=0, E=0 の決定論的な step で RNG を消費しない convenience を選択可能。γh が EM の安定制約を超えた場合は一般の SDE solver に暗黙の clamp を入れず、Application 側で 0≤γh<2 の入力契約（γ=0 は許容）を設ける。gamma h≥2 は拒否する。
- PhysicsWorld や既存 RigidBody の torque/force、collision、step、sleep の契約は直接変更しない。Application は自由粒子の独立な CPU 数値実験。接触、拘束、他粒子、温度境界と熱収支は後続の検討対象。

### 5.2 MSD の独立参照

平衡速度から開始（軸ごとに v0~N(0,S)、x0=0）。各軸の stationarity から C_v(τ)=S exp(−γτ)。連続の自由粒子における軸ごとの MSD:

E[(x(t)−x0)^2] = (2 S/γ)[t−(1−exp(−γt))/γ] （γ>0）。

ExactVelocityTrapezoid の位置は有限 h で近似なので、独立な離散参照は a=e^(−γh)、n=t/h、台形重み w0=w_n=1/2、それ以外1 として

V_x,tr(h) = h² S Σ_(i=0)^n Σ_(j=0)^n w_i w_j a^|i−j|。

各 path の終端位置の標本分散および平均二乗変位を記録する。正規線形遷移のため位置も Gaussian。離散参照を §1.3 で判定し、連続 MSD は離散誤差と別に比較。h を半減した参照値の連続 MSD との absolute bias は減少すること。減衰の極限や非平衡初期化の MSD をこの平衡式に混同しない。

### 5.3 固定 fixture

| ケース | 条件 | 判定 |
|---|---|---|
| 平衡1軸 | stream401、M_path=65536、m=2、E=.5、γ=2、h=.125、t=2、x0=0、v0~N(0,.25) | 各軸速度 m=0,V=.25（§1.3）、位置 m=0,V_x,tr（§5.2）、MSD の理論/実測 |
| 平衡3軸 | stream402、同条件、3軸 independent | 全軸 mean/variance、cross covariance、合計理論 MSD=3 V_x,tr |
| 刻み変更 | stream405〜407 を h=.25,.125,.0625 に順に割当。同パラメータ、t=2 | 離散参照の V_x,tr と連続 MSD の差が単調に減少し、隣接の誤差比 [3,5]。実測は離散参照へ統計判定 |
| 確定初期/EM 比較 | stream403、M_path=65536、v0=[1,0,−1]、x0=0、h=.125、t=2 | exact velocity の理論有限時刻 mean/variance。EM は係数 b=1−γh と Var(σΔW)=2γ S h の再帰による mean v0 b^n、variance=2γ S h Σ b^(2j)。stable 条件を確認し、exact との偏差を記録 |
| パラメータ scaling | stream404/408/409/410 を順に m の2倍、E の2倍、γ=1、γ=4 の各単独変更に割当、基準 h=.125,t=2、平衡初期 | 速度定常分散は E/m、ラグτ=.5 の共分散は S exp(−γτ)、MSD は個別参照。各条件の初期速度は変更後の S から独立に生成 |
| 退化 | γ=0 および E=0、確定初期 v、h=.1 | γ=0 では x+h v、v保持。E=0 では exact の指数追従、EM の決定論的再帰。負 mass、E、γ、非有限 h、EM γh≥2 は失敗 |

旧値の x/v 成分の更新順が異なる場合、値テストで検出する。各 path failure は count し0を必須にする。パラメータごとの実際の SI 単位と数値スケールを計測時に記録。

## 6. ST05 — 検証と計測

- scripts/test-windows-stochastic.ps1 を ST01 から延長し、`-Configuration Debug`、`-Configuration Release` で StochasticWienerTests、StochasticProcessTests、StochasticSDETests、StochasticLangevinTests、StochasticBenchmarks を実行。明示的な失敗判定を使用し、Release の既存 assert ベース試験は /UNDEBUG 等で有効にする。
- 既存 MathStage7Tests（乱数、分布、統計）と関連する Math の sampling/ODE の試験、ControlAdvancedTests の fixed-seed Kalman regression、GeometrySampling の既存試験または関連 suite を再実行する。対象コマンドとリンクする既存ソースは ST01/各開始時に実際の script から確定する。新規 Math/Runtime と依存先は `scripts/build-windows.ps1` の MSVC x64 Debug/Release incremental build で確認する。
- 性能: 単一 thread、CPU、Release /O2・/fp:precise、固定 seed 20261221 stream501。1/3軸、h=1/60、σ=.5、θ=2、状態の結果を checksum へ反映。ウォームアップ1万 step、10万 step×5回の中央値・最大、ns/step を記録する。Wiener 生成、外部増分 EM（固定有限増分）、OU exact（外部 Z と RNG convenience）、Langevin について個別に計測し、RNG 生成込み/なしの条件を明示。path ensemble M=65536 の総時間/試行数、集計に使用した動的保持容量と通常 operator new 計測も記録。固定次元の Step は動的確保0。絶対性能の一律な改善率や実時間保証を要求しない。
- `scripts/audit-cs0-includes.py --commit <SHA>` を実施。Math/Foundation→Physics/Runtime 禁止依存、ProjectReference 循環0。追加 Raven ファイルは実ファイル、structure.txt、Items.props/.vcxproj.filters を確認する。基準に存在する HandlePool/WeakHandle の既存ファイル循環は別課題。
- すべての試験で固定 commit SHA、compiler/CPU、構成、/fp、seed と stream、試行数、h、物理単位、理論値・実測値、誤差・適用閾値、終了コード、未実行項目を記録。GUI や GPU は採用 Application の完了に不要だが、実機範囲と未検証を明記する。

## 7. ST00 独立参照の予備照合

設計前の閾値選定のため、JavaScript の独立スカラー参照を実行した。これは Raven の RNG API や C++ テストの結果ではない。seed=20261221 の試験専用 xorshift と Box–Muller、8192 path、最細 h=1/64、§4 の OU/GBM と同じ数値式・経路結合を用いた。正式 C++ 試験は §4 の Pcg32 と32768 path で実行する。

| h | OU strong RMS | GBM strong RMS | OU 解析 weak absolute bias | GBM 解析 weak absolute bias |
|---:|---:|---:|---:|---:|
| 1/8 | .0395221 | .171723 | .0246557 | .0143693 |
| 1/16 | .0188772 | .124482 | .0120877 | .00731908 |
| 1/32 | .00927069 | .0819075 | .00598255 | .00369419 |
| 1/64 | .00460149 | .0581439 | .00297588 | .00185589 |

隣接 strong slope は OU 1.066/1.026/1.011、GBM .464/.604/.494。解析 weak error の隣接比は OU 2.040/2.020/2.010、GBM 1.963/1.981/1.991。§4 の閾値の実現性を予備確認した。試験の合格を事前認定するものではない。Langevin の離散/連続 MSD も独立計算で照合した。基準 t=2,γ=2,S=.25 における連続 MSD は .3772894549 m²。h=.25/.125/.0625 の台形離散参照は .3825183945/.3786106857/.3776206436 m²、連続値との差の比は3.9576、3.9894。ST04 の合格条件を予備確認し、実装時に分布を実測する。

ST00 は設計文書差分のレビューで完了する。C++ ビルド・製品の数値品質・CPU 性能は ST01〜ST05 の検証結果で判定する。
