# Raven Stochastic Advanced — STA00 Baseline

基準 master 1049daf014a7742f490799abaae77a627b41b400（PR #573 マージ後）。STA00 の承認範囲は設計文書。STA01〜STA08 の実装は開始承認後に行う。[ST00 Baseline](Raven_Stochastic_ST00_Baseline.md) の RNG、入力、統計、状態契約を継承する。[詳細計画](Raven_Stochastic_Roadmap.md#9-advanced-実装計画sta00sta08) と併せて使用する。

## 1. 共通契約と既存資産

- CPU の数値処理は Raven.Foundation の Math/Stochastic または Math/Sampling。固定次元 DenseVector/DenseMatrix、Pcg32、Random01、SampleNormal、RunningStatistics、StochasticResult を再利用する。Math→Physics/Renderer の依存は禁止。
- ItoModel の B は独立 Wiener の列を表す。既存 EulerMaruyamaStep の意味・乱数消費・公開 API を維持する。派生の結果型には step 数、拒否数、失敗種別、必要な統計量を名前付きで記録する。失敗時の部分結果を成功として公開しない。
- 入力は有限、刻み非負、確率は [0,1]、添字範囲・サイズ上限を検証。ゼロ刻みは状態保持。事前検証失敗では RNG を消費せず、モデル評価開始後の消費は巻き戻さない。呼出側所有エンジンを使い、暗黙 seed や global RNG は持たない。
- CPU は原則 double（float smoke も実施）、固定次元 step に動的確保を入れない。MCMC の chain、GP の学習データ、適応 integrator の有限 workspace は明示所有。新規テンプレートは .h/.inl、通常型は .h/.cpp。固定次元の設計で扱えない規模は測定に基づく別案とする。
- 固定 seed 20261222、下記 stream をケースごとに固有に割り当て、path-major・軸昇順。CPU Pcg32 の同一実装で再現性を検証。独立標本は平均の差 ≤6 sqrt(V/n)、Gaussian 分散の差 ≤6 V sqrt(2/(n−1))、共分散は ≤6 sqrt((V_i V_j+C_ij²)/(n−1))。非 Gaussian は解析第四モーメントまたは独立 batch の分散で評価する。95% CI は報告用。確率0/分散0は決定論的判定。閾値を結果に合わせて変更しない。
- double の決定論的結果は絶対＋相対許容 1e-12（特記は優先）、float 1e-5。NaN/Inf、退化、境界、失敗結果、安全な再試行を各 suite で確認。独立解析参照は実装と別の式・計算順を使用。

## 2. STA01 Milstein

### API と数式

ScalarMilsteinStep(model,time,state,WienerIncrement<T,1>) を既存 ItoModel<T,1,1> と EvaluateDiffusionDerivative(t,x,out) の制約で追加する。a,b,b' は旧時刻・旧状態で評価し、x'=x+a h+b ΔW+0.5 b b' (ΔW²−h)。加法 noise では補正ゼロ。h=0 では callback 不要。固定ステップは O(1)、確保0。可換多次元・Lévy area を要する非可換項は後続設計候補で、この API の対象はスカラー。

### 固定検証

| stream | 条件 | 完了基準 |
|---|---|---|
| 601 | GBM X0=1, μ=.3, σ=.5, T=1,h=1/8〜1/64, 32768 path | 累積 ΔW を共用し exact X=exp((μ−σ²/2)T+σW_T)。log2 RMS slope [.8,1.2]、同じ EM slope [.35,.75]、最細 Milstein RMS < EM RMS |
| 602 | 加法 OU θ=2, μ=1, σ=.5、旧状態・外部増分 | 同一 EM 更新と許容内一致、b'=0 |
| 603 | 既知 one-step X=2, μ=.3, σ=.5, h=.125, ΔW=.2 | 各項を手計算、callback 順・失敗・非有限 derivative、零刻み、float smoke |

GBM 弱偏差も平均の解析値 exp(μT) と比較し CI を記録。強次数の合否は同一細分経路で判断する。

## 3. STA02 Brownian Bridge と適応 SDE

BrownianBridgeSplit(parent,h1,Z) は h2=h−h1、ΔW1=(h1/h)ΔW+sqrt(h1 h2/h)Z、ΔW2=ΔW−ΔW1。独立各軸 Z~N(0,1)。端点分割はゼロ増分と元増分、乱数不要。親の和を保存し、丸め誤差はスケール付きで検証。任意時刻の無制限 bridge tree は扱わない。

AdaptiveEulerMaruyama は root interval を hMax 以下で生成し、1 full step と 2 half steps の差 e を比較。max_i |e_i|/(atol+rtol max(|x_i|,|xHalf_i|))≤1 で半 step 結果を受理。棄却時は既生成の2子を左から処理し、右を bounded stack に保持。既存区間の増分は再抽選不可。受理後も保留右区間を先に処理し、最終時刻の端数 root だけ新規生成する。純粋な model callback 契約を明記する。hMin と最大深度 D=20、最大候補評価 1,000,000 を設定し、未達は StepLimit/StepTooSmall 等を専用結果で返す。候補の有限性・終端時刻進行を検証。これは局所誤差判定であり一般 SDE の大域許容誤差保証はしない。

| stream | 条件 | 完了基準 |
|---|---|---|
| 611 | h=.5,h1=.125、親と独立Z、65536 path | 子分散 .125/.375、共分散0、親との共分散 .125/.375、親の和 |
| 612 | 3軸、不均等分割、端点0/h | 独立性、範囲エラー、同じ入力の再現性 |
| 613 | GBM μ=.3 σ=.5 X0=1,T=1,hMax=.25,hMin=2^-16、atol=rtol=.02/.005、8192 path | 各 tol に同じ seed で root/bridge を生成、各試行の exact は実際の全 root ΔW から算出。厳しい tol で RMS が低下し候補評価中央値が増加。失敗0、終端誤差・拒否を記録 |
| 614 | 強制棄却、決定論的 drift、hMin到達、callback失敗 | 左右保存、未受理 state の不変、終了理由、max depth/step budget |

tol 間の RNG 消費順は一致しないため同一 path の比較を強制しない。共通 path の追加照合は予め生成した深さ付き bridge の試験 fixture で行う。

## 4. STA03 有限 Markov Chain

行確率 P_ij=P(X_{n+1}=j|X_n=i)。固定状態数 N、非負・有限・各行和1を検証（double 1e-12、float 1e-5）。受理した丸め範囲内の行は明示正規化して CDF を準備、最終正値の辺へ丸め補正。Step(current,u) の u∈[0,1)、RNG 版は Random01 1回。分布ベクトルの更新 π'=πP、StationaryDistribution は P の正値辺を使う到達性・周期判定と線形系 (Pᵀ−I)π=0、Σπ=1。既存 GaussianElimination を使い残差を確認。可約 chain は非一意の可能性を報告し stationary solve を拒否、周期的な既約 chain は定常分布と非収束性を別々に返す。吸収状態の step は有効。O(N²) 準備、O(N) step、O(N³) 解法。

| stream | fixture | 完了基準 |
|---|---|---|
| 621 | P=[[.8,.2],[.3,.7]] | π=(.6,.4)、5 step の π0=(1,0) からの解析値 (.6125,.3875)、残差 ≤1e-12 |
| 622 | 各行65536独立 transition | 各行確率誤差 ≤6 sqrt(p(1−p)/n)、境界u、零の辺 |
| 623 | 65536独立 path、初期0、32 step | 終端 P(X=0)=.6+.4*.5^32、二項基準 |
| 624 | 2-cycle、identity、吸収、3状態 strongly connected、負値/行和違反 | 周期2、可約、吸収、周期1、入力拒否を分類 |

## 5. STA04 Metropolis–Hastings

固定次元 state と log target、proposal の candidate と forward/reverse log density を受け取る。log α=min(0,logπ(y)−logπ(x)+logq(x|y)−logq(y|x))、log(U)<logα（U=0 は明示分岐）。−∞ target は support 外として合法棄却、初期 log target は有限必須、NaN/+∞ や不正 proposal density は評価失敗。棄却も chain の1状態として記録。対称 Gaussian random walk は既存 SampleNormal を使い、一般 proposal で Hastings 補正を試験。burn-in は caller 設定、適応 proposal/tuning は初期採用外。

ChainDiagnostics は mean/variance、acceptance、lag autocorrelation、ESS を返す。各 chain の post-burn 標本を保存して lag 0..1024、ペア和が最初に非正になるまで積分自己相関 τ=1+2Σρ、τ≥1、ESS=n/τ。定数 chain は ESS 未定義を明示。chain ごとの ESS と pooled ESS 合計を記録。MCSE は標本分散/ESS の平方根。分散・二次モーメントの MCSE は x² の ESS も算出。4 chain の split R-hat（各前後半、between/within variance、rank変換なし）を診断値とする。

| stream | 条件 | 完了基準 |
|---|---|---|
| 631〜634 | N(0,1)、初期 −4,−1,1,4、proposal σ=1、burn 4096、retain 32768/chain | |mean|≤6 MCSE、|E[x²]−1|≤6 MCSE(x²)、acceptance [.4,.85]、各 ESS≥1000、split R-hat≤1.02 |
| 635〜638 | 2D Gaussian mean=(1,−1), covariance=[[1,.6],[.6,2]]、開始 (−4,−4),(0,0),(4,4),(2,−2)、proposal σ=.8 各軸、burn4096、retain32768/chain | 各平均・二次中心モーメントと交差積の ESS/MCSE、各軸 ESS≥500、R-hat≤1.03 |
| 639 | 非対称独立 proposal N(1,2²)、target N(0,1)、burn4096 retain65536 | Hastings 比の決定論的照合および平均/二次モーメント≤6 MCSE、ESS≥500 |

追加固定試験で支持外、u=0、確率1、非有限 density、定数 diagnostics、棄却時の state 保持を確認する。

## 6. STA05 Gaussian Process

固定学習件数 N、入力次元 D、ゼロ mean、RBF k(x,y)=σ_f² exp(−||x−y||²/(2ℓ²))、noiseVariance≥0。σ_f²>0, ℓ>0。K=K_f+ (noiseVariance+jitter)I、jitter は利用側が明示し結果に記録、暗黙増加しない。対角と対称要素を一度計算し写し、既存 Cholesky/CholeskySolve を再利用。α=K^-1 y、posterior mean=k_*ᵀα、latent variance=k(**)−k_*ᵀ K^-1 k_*、observation variance は +noiseVariance。通常の予測で逆行列を生成しない。微小負分散は 64ε max(k(**),|k_*ᵀK^-1k_*|) の範囲のみ0に丸め、その他は失敗。学習失敗では旧 fit を保持。O(N³) fit、O(N²) predict、O(N²) 保持。初期は N≤128 の固定次元、ハイパーパラメータ最適化なし。

| stream | 条件 | 完了基準 |
|---|---|---|
| 641 | N=1 x=0,y=2, σ_f²=1,ℓ=1,noise=.25,jitter=0 | x*=0: mean=1.6, latent=.2, observation=.45。また x*=1 は k=e^−.5 の解析式 |
| 642 | N=2 x=[0,1],y=[1,−1],noise=.1 | 2×2 逆行列の独立式と照合、予測点 −1,0,.5,1,2、残差≤1e-12 |
| 643 | N=16, x_i=i/15, y_i=sin(2π x_i),ℓ=.2,noise=1e-6 | 65等間隔の latent mean RMSE<.05、有限非負 variance、学習点 latent variance≤noiseVariance |
| 644 | 重複点 noise=0、jitter=0 と 1e-8、非有限パラメータ | 前者失敗、後者成功と jitter 診断、旧 fit 保持、遠方 prior、float smoke |

## 7. STA06 相関 noise・多変量 SDE

CovarianceFactor<T,M> は symmetric SPD covariance C を確認して既存 Cholesky で L を準備（行列全体のスケールで 64ε 対称許容、範囲内の平均化と診断）。準正定値でゼロ pivot の covariance は初期 API では明示拒否し、低ランク因子が既知の利用者は直接 rectangular diffusion B を ItoModel に与える。相関係数行列は対角1の確認を追加。相関 noise ΔQ=LΔW は専用 CorrelatedIncrement 型で表現し、独立 WienerIncrement に詰め替えない。EM の既存独立契約を維持し、有効拡散 B_eff=B L で一般 N×M 係数に対応（非可換拡散も一次 EM、Milstein の多次元次数は主張しない）。準備 O(M³)、step は O(NM²)、固定次元確保0。

| stream | 条件 | 完了基準 |
|---|---|---|
| 651 | C=[[1,.6],[.6,2]], h=.125,65536 path | mean0、sample covariance hC、L Lᵀ 再構成 |
| 652 | 3×3 C=[[1,.25,−.4],[.25,1,.2],[−.4,.2,1]], h=.25 | 全軸分散と交差共分散、identity の独立再現 |
| 653 | N=3,M=2、B=[[1,0],[0,2],[1,−1]], drift=(.1,−.2,.3)、x0=0,t=1,h=.125,65536 path | 終端 mean=aT、cov=T B C Bᵀ、共通増分で一括/逐次を照合 |
| 654 | 非可換 diffusion b1=(1,0), b2=(0,x1)、x0=0 | EM step の旧状態、独立増分の列順、解析 E[X2²]=T(T−h)/2 と65536 pathを第四モーメントまたは独立16 batchで照合 |
| 655 | 符号・非対称・rank deficient・非有限・h=0 | 正しい失敗、因子再利用と再現性 |

## 8. STA07 Importance Sampling・分散削減

既存 Math/Sampling/MonteCarlo::ImportanceSamplingIntegrate は pdf<=0 を零寄与として数える契約を有するため維持。新規 strict estimator は log weight と integrand の有限性、proposal support の契約を明示し不正 density を失敗にする。既知正規化定数の推定 E_q[w f]（ordinary IS）を採用、重み総和で割る self-normalized IS は別候補。重みの ESS=(Σw)^2/Σw² は log-sum-exp で安定計算、寄与の標準誤差は独立標本 Welford。真の0重み（log w=−∞）は受理。非表現可能な寄与は NonFiniteResult。重み分散・最大相対重みを報告し、support 全域の被覆は利用者の責務。Antithetic estimator は pair の平均を独立標本とする。Control variate は既知 E[g] と固定係数 β または独立 pilot で β を決定し、本標本の平均・分散に pilot を混ぜない。

| stream | 条件 | 完了基準 |
|---|---|---|
| 661/662 | P(Z>3), Z~N(0,1)、plain 131072、IS q=N(3,1), log w=−3z+4.5、同じ n | 理論 .00134989803163、誤差≤6 SE、IS variance/ plain variance≤.1、ESS finite |
| 663/664 | E[exp(U)]=e−1, U~U(0,1)、131072評価、antithetic 65536 pair | 誤差≤6 SE、等評価予算の SE² 比≤.2 |
| 665〜667 | E[exp(U)]、control g=U, E[g]=.5、pilot8192、main65536、plain73728 | 誤差≤6 SE、pilot費用込み SE² 比≤.2、β/残差・実評価数を記録 |
| 668 | identity weights、zero、invalid pdf log、極端 weight、n=0/1 | ESS=n、zero-support failure/有効零寄与の区別、overflow、標準誤差未定義を区別 |

## 9. STA08 GPU 並列確率実験

対象は独立 1D OU trajectory ensemble。初期 x=0, θ=2, mean=1, σ=.5,h=1/64、64 step（T=1）。Graphics の GPUComputeResources/RHIComputeCommandEncoder、RHISceneFrameLifecycle、RHIShaderBinaryLoader を利用。Renderer/Compute の GPUStochasticEnsemble は FP32 terminal buffer を所有し、caller の encoder/frame で Prepare/Record する。Shader は Assets/Shaders/Compute の GLSL/HLSL、OpenGL/Vulkan/DX12 の既存 shader test 経路を使用。CPU 数値 API や PhysicsWorld に graphics 依存を導入しない。CPU 側で OU 係数を double で計算し FP32 に変換・検証して upload。1 invocation=1 path、workgroup size128、末尾の path guard、dispatch 上限で chunk、path ID は global base+local index。

GPU の RNG は unsigned 32-bit counter hash を固定して overflow を modulo 2^32 と定義する。初期方式は counter=(pathIndex*128+2*step+lane) mod 2^32（最大 path 数2^20、step=64、lane=0/1 で重複なし）、seedKey=0x01352D0E XOR stream、v=counter XOR seedKey、v ^= v>>16; v *= 0x7feb352d; v ^= v>>15; v *= 0x846ca68b; v ^= v>>16。CPU 試験参照にも uint32 演算を実装し、0,1,127,128,末尾および 4096 counter の bit 一致を要求。固定 key 内の組み替えであり暗号・独立 stream の数学的保証はない。stream 間を同一集合の独立 RNG と仮定せず、試験 workload は1 key で評価。別 seed/stream の回帰は別実験とする。u=(float(v>>9)+.5)*2^-23 は厳密に (0,1)、Box-Muller Z=sqrt(−2 log u0) cos(2πu1)。各 path の同一 counter の結果は dispatch 分割に依存しない。CPU double Pcg32 と GPU はビット一致を求めず分布で照合、CPU counter FP32 参照との経路差も検証。

| stream | 条件 | 完了基準 |
|---|---|---|
| 681 | counter bit fixture、N=1/127/128/129、固定 Z | bounds、layout、shader各 backend、CPU counter bit 一致、固定 Z terminal abs error ≤2e-5 |
| 682 | N=65536、64 step、上記 OU | 理論 mean=1−e^−2、variance=.0625(1−e^−4)、6σ、CPU independent Pcg32 同じ理論。CPU counter FP32 参照との差 RMS≤1e-4、max≤.002 |
| 683 | N=2^20、64 step、複数 dispatch 分割、同一 seed 再実行 | bit一致（同一 backend）、非有限0、理論分布、path index 隣接共分散 ≤6V/sqrt(N−1)、作業サイズ変更で値保持 |
| 684 | h=0、σ=0、invalid/unsupported、allocation・Record失敗、readback | 決定論、部分結果非公開、リソース寿命、readback fence の確認、サイズ上限エラー |

Shader buffer は 32-bit lane のみ、padding と binding を明記して host layout static_assert。Prepare は frame 前、Record は encoder 内、storage barrier を後続 readback 前に記録。完了 fence 前に buffer 破棄・再利用不可。RHI の対応 capability を確認し、非対応時は専用失敗を返す。複数 frame 同時実行は caller が別 prepared instance で管理。CPU fallback は既存 OU の明示的な別経路。

GPU 性能は N=2^16,2^20、64 step、warmup5、計測30、各 backend の GPU timestamp median/p95、CPU記録時間、fence完了込み、upload/readback bytes、scratch、dispatch/barrier 数。CPU Release 単一 thread と同じ FP32 counter workload を比較し、CPU Pcg32 double は数値参照。全 terminal readback と GPU 常駐時間を両方報告する。速度比に一律の合格値は設けず実測を採用判断に使う。実機は既存 GPU script の interactive Windows と3 backend を使用。能力不足・実行環境不足の場合は対象と理由を明記し、GPU実機検証は未完了とする。

## 10. STA00 予備計算

設計値の照合として JavaScript の独立参照で GP N=16 の Cholesky と 65 点予測を計算し RMSE=.000100218、Markov 5 step の状態0確率=.6125、OU 理論 mean=.8646647168、variance=.06135527257、exp(U) の等評価予算 antithetic 分散比=.0323299 を確認した。GPU counter stream682 の 65,536 path ×64 step を double の独立数値計算で照合し mean=.864460463、variance=.060958494、隣接共分散=.00000663951。これらは事前閾値の確認であり Raven C++、RHI、GPU Shader の検証結果ではない。

## 11. 共通検証・終了条件

- STA01〜STA07 は scripts/test-windows-stochastic.ps1 に各専用 suite を順次追加し Debug/Release（Release assert 有効化または明示失敗）で実行。既存 ST01〜ST05、MathStage6/7、ControlAdvanced、GeometrySampling を継続回帰。関連 suite は変更点に応じ追加。scripts/build-windows.ps1 -Configuration Debug/Release -SkipBootstrap で Raven Application の incremental build。
- STA08 は scripts/test-windows-gpu.ps1 -Configuration Debug/Release -SkipBootstrap で RavenUIGPUTests の既存3 backend を利用し新規ケースを登録。DenseSDFGPUIntegrationTests.cpp の RunComputeTest と UIFontTextureGPUIntegrationTests.cpp の backend 分岐に接続し、新規 PASS marker を script で確認する。GLSL source と glslc/dxc による SPIR-V/DXIL の生成を Root.vcxproj と既存計測 script に接続し、生成物欠落を検出する。既存 GPU 回帰も実行する。
- Release CPU 性能は固定 step 100000×5（warmup 10000）、GP fit/predict N=16/64/128、Markov N=2/16、MCMC 4 chains、adaptive path8192、IS 131072 を計測。時間・候補評価数・RNG消費数・保持容量・通常 operator new・checksum を記録。固定 step 確保0、可変 workspace は上限と寿命を確認する。
- 各 PR に対象 SHA、compiler/CPU/GPU/driver、構成、seed/stream、閾値と実測、終了コード・warning、未実行、差分、性能を記録。新規 Raven ファイルの structure.txt、Items.props、.vcxproj.filters を照合し、固定 SHA include audit で禁止依存0、ProjectReference循環0を確認。
- STA00 は本書と詳細計画の静的照合、差分確認で完了。C++/GPU 実測、性能、実装は未実施。STA01以降は個別の開始承認に従う。
