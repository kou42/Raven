# Raven Advanced Signal — SGA00 Baseline

基準 master ecd2b5156a1462feb770ffa92c3623dcffeab491（PR #577 マージ後）。SGA00 は設計文書の承認。SGA01〜SGA08 は [Advanced Signal Roadmap](Raven_Advanced_Signal_Roadmap.md) §8 の対象・順序と本書の固定契約を用いる。[SG00 Baseline](Raven_Advanced_Signal_SG00_Baseline.md) の Hz、sample/frame、status、境界、所有、失敗時 commit を継承する。

## 1. 共通契約

- CPU DSP は Math/Signal、namespace Raven::math::signal、Foundation。既存 FIRCoefficients、FIRFilter、BiquadCoefficients、SOSFilter、RationalResamplerPlan、SignalProcessResult を利用し既存 API の意味を保持する。GPU は Graphics、Application は Runtime/Animation を所有境界とする。
- float/double の有限入力、係数・境界・時刻・出力容量の検証、frame 単位の commit、準備時の所有と実行時確保0。計画の不成立・反復未収束・容量不足を明示 status で返す。再準備失敗時は旧計画を保持する。新規テンプレートは .h/.inl、通常型は .h/.cpp。
- double 決定論的比較 abs+rel=1e-11+1e-10|reference|、float=2e-5+2e-5|reference|。各節の閾値を優先し、結果を見て変更しない。seed=20261224、stream801〜860 を fixture ごとに指定。FFT の符号と逆変換1/Nは既存 FftPlan に一致する。
- 周波数応答は直接複素和または独立アナログ prototype、時間波形は独立直接和、統計は解析 power/独立反復で評価。検証では最大/RMS誤差・閾値・実測・失敗件数を記録。
- 大規模配列の積、FFT長・出力長・frame index overflow は準備/入力前に検証。GPU 端数 batch・barrier・readback・resource lifetime を実機で確認する。性能に一律の改善率を要求せず、利用条件に応じて方式を選ぶ。

## 2. SGA01 — Kaiser と Equiripple FIR

### 設計

KaiserFIRConfig は Fs、pass/stop edge（LP）、許容 ripple・attenuation、最大 odd taps を入力。delta=min(deltaP,deltaS)、A=−20log10(delta)、Δω=2π(f_stop−f_pass)/Fs。初期次数推定 ceil((A−8)/(2.285Δω)) を偶数へ切り上げ、tap数=order+1。β=0 (A≤21)、.5842(A−21)^.4+.07886(A−21) (21<A≤50)、.1102(A−8.7) (A>50)。窓 I0(β sqrt(1−(k/R)^2))/I0(β)、I0 は有限収束する級数、β≤20、tap数3〜4095。cutoff=(pass+stop)/2 の sinc を対称に構築し DC 正規化。推定は開始点であり、指定bandの独立 dense grid 8193点に各edgeを追加し実測が基準外なら2 tapずつ増やす（最大64試行・4095上限）。有限 grid の制約確認として報告し連続帯域の厳密最小次数は主張しない。

Equiripple は Type I（odd taps、even symmetric）LP/HP/BP。離散 zero-phase response A(ω)=a0+Σ a_k cos(kω)、h[R]=a0、h[R±k]=a_k/2。帯域ごと desired 0/1、正 weight、transition は評価外。Remez exchange で R+2 extrema、重み付き交互誤差 W_i(A_i−D_i)=(-1)^i E を解き、dense grid の局所極値から符号交互の最大誤差群を交換。既存の固定 DenseMatrix の GaussianElimination は小規模固定系に利用可能。可変次数は局所の pivot 付き dense workspace または barycentric Remez を用い、既存用途と照合して最小設計にする。上限257 taps、grid density≥32点/tap、最大64交換、残差・alternation・max weighted error spread≤1e-3 を停止条件。退化、重複極値、非有限・未収束は失敗と iteration/peak error を返す。係数の暗黙 DC 再正規化は minimax 特性を変えるため行わず、pass ripple を contract とする。

| fixture | 条件 | 合格 |
|---|---|---|
| 801 | Kaiser LP Fs48k、pass5k stop8k、δp=.005、δs=.001 | 8193点+edge の pass deviation≤.005、stop≤.001、対称、delay、tap数・試行数記録 |
| 802 | Kaiser narrow 4k/4.5k、δp=.01、δs=1e-4 | 同 criteria、max taps を意図的に短くした失敗、float変換後の検証 |
| 803 | Remez LP 63 taps、5k/8k、weight 1/10 | 4097点+edge 独立grid、weighted max error≤.02、alternating extrema R+2、spread≤1e-3（設計grid）、Kaiser同tapとの比較 |
| 804 | Remez HP 63 taps 5k stop/8k pass、BP 95 taps stop≤3k/≥13k、pass5–10k、weights10/1/10 | 各区間 weighted max≤.02、交互性、impulse/Convolve、非有限/不正band/iteration limit |
| 805 | stream801 seed noise4096、各 design の FIRFilter 経由 | 時間直接和・block一致、既存 SG01 回帰、処理確保0 |

## 3. SGA02 — Chebyshev I/II・Elliptic・notch/peaking

### Design

偶数次数 2/4/6/8、低域 normalized analog prototype の pole/zero/gain を double で準備。Chebyshev I は ε=sqrt(10^(Rp/10)−1)、μ=asinh(1/ε)/n、θ_k=π(2k+1)/(2n)、p_k=−sinhμ sinθ_k+i coshμ cosθ_k、有限zeroなし。Chebyshev II は ε=1/sqrt(10^(Rs/10)−1)、μ=asinh(1/ε)/n、p_k=1/(−sinhμ sinθ_k+i coshμ cosθ_k)、z_k=i/cosθ_k、DC unity。Type I cutoff は pass edge、Type II cutoff は stop edge。独立 amplitude は I: [1+ε² T_n(r)²]^−1/2、II: [1+1/(ε² T_n(1/r)²)]^−1/2（T_n Chebyshev polynomial、端点は極限）。

Elliptic は Rp>0、Rs>Rp と order を入力。ε²=10^(Rp/10)−1、m1=ε²/(10^(Rs/10)−1)。完全楕円積分 K(m) を AGM で求める。degree equation K(1−m)/K(m)=K(1−m1)/(nK(m1)) を bisection（max128）で解く。Jacobi sn/cn/dn は AGM または単調な不完全楕円積分 F(φ|m) の bounded inverse（周期を明示）で準備。j=1,3,...,n−1、u=jK(m)/n、s=sn(u|m)、c=cn(u|m)、d=dn(u|m)。zero = ±i/(sqrt(m)s)。r は sc(r|1−m)=1/ε の 0<r<K(1−m) における逆、v0=K(m)r/(nK(m1))、sv/cv/dv=sn/cn/dn(v0|1−m)。pole=−(c d sv cv + i s dv)/(1−(d sv)^2) と共役。DC gain=10^(−Rp/20)（偶数次数）。有限入力範囲 .1≤Rp≤3dB、20≤Rs≤100dB、反復相対残差≤1e−12、特異/未収束を拒否。normalized stop edge は1/sqrt(m)。独立 dense 応答は pass max1、min10^(−Rp/20)、stop max10^(−Rs/20)、次数と設計edgeを診断する。

デジタル LP: prewarp Ωc=2Fs tan(πfc/Fs)、analog p/z を Ωc 倍。HP は s→Ωc/s の変換、無限zeroを0へ写す。bilinear z=(2Fs+s)/(2Fs−s)、無限zeroは z=−1。共役 pair から実 SOS、section 順は低 pole radius→高 radius。gain は DC/HP Nyquist の設計値に分配し、量子化後の既存 IsStableBiquad/EvaluateSOSResponse を通す。零点/極 pairing は決定論的、極半径<1、gainの有限性を確認。Notch/Peaking は normalized biquad、ω0=2πfc/Fs、α=sinω0/(2Q)、A=10^(gainDb/40)。notch b=(1,−2cosω,1), a=(1+α,−2cosω,1−α)。peaking b=(1+αA,−2cosω,1−αA), a=(1+α/A,−2cosω,1−α/A)。Q>0、|gain|≤24dB、NormalizeBiquadを利用。

| fixture | 条件 | 合格 |
|---|---|---|
| 811 | Cheb I LP/HP Fs48k fc4k Rp1dB n=2/4/8 | 0/1k/2k/4k/8k/12k/Nyquist 独立式と相対1e−8、pass ripple≤1dB+1e−6 |
| 812 | Cheb II LP/HP Fs48k fc8k Rs40dB n=2/4/8 | 同解析、stop max≤.01+1e−8、zero、DC/Nyquist |
| 813 | elliptic LP/HP Fs48k pass edge4k Rp1 Rs40 n4/6 | stop edge を prototype degreeから写し dense 16385 point+edge で pass/stop 達成（double 1e−6 margin、float .005）、zero/pole count、pass min/maxとedge値を記録 |
| 814 | notch fc4k Q10、peaking ±6dB Q2 | DC/Nyquist unity、notch center≤1e−10、peak center=10^(±6/20)、Q・周波数不正拒否 |
| 815 | 各family impulse/DC/stream815 noise16384、fc20/23900 stress131072 | independent direct-I、finite、Reset/block、float は安定・精度基準を満たすか明示失敗 |

## 4. SGA03 — Lanczos・可変レート・多段変換

Lanczos kernel sinc(x) sinc(x/a) for |x|<a、a=8/16/32。downsample は c=min(1,ratio) を掛けた sinc(c x) sinc(x/R)、R=ceil(a/c)（上限256、超過は失敗）。phase ごと DC 正規化、固定 rational は既存整数時刻/zero padding/count を維持。可変レートは input coordinate を Q32.32 fixed point（整数32bit、分数32bit）で保持、step=round(2^32/ratio)（ratio 0.5〜2、有限）。outputごとの ratio schedule または事前指定の開始/最終 step の線形補間、chunkサイズによらない output index 規約。phase table 1024相の隣接補間、最後のphaseは q=1 を格納し境界を明示。カットオフは宣言した最小ratioに基づく固定設計で aliasを抑制。入力時刻 t<N の出力だけ生成、Finish/Drain、bounded history、出力 count は schedule の整数時刻シミュレーションから決定。rate 更新を入力block境界に隠さない。

Multistage は caller 指定の既約比列、各段 SG03 rational plan、最大4段、各 L/M≤1024。combined ratio の gcd・overflow、各 stage の出力端 ceil を診断し、最終段の余分な output は元入力の時間区間 ceil(N Ltotal/Mtotal) に trim。各段の zero-padding と時刻整列、lookahead は入力時間へ換算した合計（保守上界）、中間buffer容量は上限を準備。任意比の最適自動分解は後続候補。

| fixture | 条件 | 合格 |
|---|---|---|
| 821 | Lanczos a16、48→16k/32→48k/48→44.1k、1s、1kHz pass、10kHz down alias、10kHz up/22kHz image | pass gain [.99,1.01]、alias/image≤.01、direct sinc reference、出力count |
| 822 | variable ratio 1→.9→1.1（各16384 output step、終端余剰はtrim）、1kHz tone Fs48k、N48000 | 整数座標との位相/時刻照合、interior RMS≤.005、block1/7/257/4096とbackpressure一致、monotonic time |
| 823 | 48→8k ステージ1/2×1/3、48→44.1k 3/4×49/40、N=1/1001/48001 | count、constant interior、各段直接参照、一段との1kHz interior RMS≤.005、alias<.005（48→8k 10kHz→2kHz） |
| 824 | invalid ratio・上限・step overflow・float・Finish/Reset・rate schedule nonfinite | 明示失敗、前処理state不変、History上限・allocation0 |

## 5. SGA04 — PSD/Welch・Cross Spectrum

FftPlan/ExecuteReal と既存 StftWindow の対称窓を共用。完全な segment N、hop H、Fs、窓、detrend None/RemoveMean。N≥2、H∈[1,N]、空/短入力は明示失敗、窓エネルギー U=Σw²>0。periodogram Pxx[k]=d_k |X[k]|²/(Fs U)、d=2 内点、DC と偶数N Nyquist=1。Welch は全有効segmentの arithmetic mean。bin width Fs/N、ENBW=Fs U/(Σw)²、detrend後の windowed power と ΔfΣPSD を照合。Cross Pxy=d X conj(Y)/(FsU)、phase=arg(Pxy)、coherence=|Pxy|²/(Pxx Pyy)、零power は未定義を明示。丸め範囲内の coherence clampのみ許容。prepared FFT/scratch、segmentごと確保0。結果は frame count、bin width、units amplitude²/Hz、complex units、window、ENBW。

| fixture | 条件 | 合格 |
|---|---|---|
| 831 | Fs1024,N1024 rectangular、DC=2、bin64 sine振幅2、Nyquist単独、odd N255 | 各power 4/2/1（Nyquist振幅1）、DC/Nyquist scaling、Parseval誤差≤1e−10、odd one-sided |
| 832 | Fs1024,N256 H128、Hann/Hamming、65536 sample white Gaussian σ=.5 stream832 | floor((65536−256)/128)+1=511 segment、integrated power [.23,.27]、全bin averageとENBW記録、直接 DFT 参照 |
| 833 | x bin32 sine、y=2x を3 samples遅延した周期信号、N256,H128, rectangular | Pyy/Pxx=4、coherence≈1、phase +2π*32*3/256 modulo2π、2本の独立Gaussian列（65536 sample、stream833/835）のWelch coherence 内点平均≤.02、zero power は未定義 |
| 834 | DC removal、非有限、N>input/H=0/zero-energy window、float、FFT plan長 | failure、detrend DC、既存 STFT 回帰 |

## 6. SGA05 — Daubechies 多段変換

db2/db4 orthonormal DWT（filter length4/8）、periodic extension を初期採用。Haar は既存 HaarTransform を利用または同一係数順と照合。analysis low-pass h を固定係数として保持し、g[k]=(-1)^k h[L−1−k]。a[j]=Σ h[k] x[(2j+k) mod N]、d[j]=Σ g[k] x[(2j+k) mod N]。synthesis は同じ係数の transpose scatter（直交行列）、coarse approximation と各 level detail を [a_L,d_L,d_{L-1},...,d1] に格納。level の入力長は偶数かつ filter length以上、Nとlevelを事前検証。N=power-of-two を初期採用。Caller scratch N、input/output aliasは既存 in-place方式に統一。各level の commit、準備失敗・実行非有限値を明示。db4 analysis h の順序は [.2303778133088965,.7148465705529154,.6308807679298589,−.027983769416859854,−.18703481171909309,.030841381835560764,.0328830116668852,−.010597401785069032]。係数は向きを明示し、相互QMF、sum sqrt2、orthonormality を決定論的に検証。追加の symmetric padding は対応する synthesis と perfect reconstruction が確認できる別契約を必要とする。

| fixture | 条件 | 合格 |
|---|---|---|
| 841 | db2 h=((1+sqrt3),(3+sqrt3),(3−sqrt3),(1−sqrt3))/(4sqrt2)、N8 impulse各index | 独立行列の analysis/synthesis、再構成≤1e−12、energy差≤1e−12 |
| 842 | db4 N64/1024/4096、level1/最大（level入力≥8）、stream842 noise、constant/ramp | DC detail≈0、Parseval、double RMS≤1e−11、float RMS≤2e−5、端periodic impulse |
| 843 | Haar N256/levels、既存 HaarTransform | 係数順・符号照合（必要なら明示変換）、inverse、invalid size/scratch/level、処理確保0 |
| 844 | denoise experiment N4096、smooth tone+Gaussian .1、db4 4level soft threshold固定 .15 | clean との RMS 改善を記録、閾値操作はutility、任意信号への改善保証なし |

## 7. SGA06 — FFT overlap-add/save・partitioned convolution

既存 Convolve の full length N+M−1 と FFT の1/N inverse を維持。Offline FFT convolution 長 nextpow2(N+M−1)、prepared kernel spectrum、real FFT 利用、直接和との照合。OLA block B、K≥B+M−1、zero padding、逆変換の overlap M−1 を保持。OLS K≥M、出力 B=K−M+1、先頭 M−1 を破棄し直前 M−1 入力を保持。Uniform partitioned convolution B power-of-two、K=2B、P=ceil(M/B)、kernel各区間FFT、circular spectrum history、Y_block=Σ H_p X_{block−p}、IFFT first B + previous overlap、last Bをoverlapとして保持。終端 Finish/Drain は N=0→0、それ以外で厳密 N+M−1 出力、paddingは内部のみ、group delayはkernel由来、block収集 latency B−1 input samples（出力容量不足の待ち時間を別記）。prepared workspace、FFT/tail/pendingのstateは消費・生成数一貫性を保つ。block 32〜4096、kernel上限65536、offline FFT上限2^22、容量overflowチェック。

| fixture | 条件 | 合格 |
|---|---|---|
| 851 | N=1/127/1001/8193、M=1/33/129/513、impulse/random stream851 | full Convolve と double max≤1e−9、RMS≤1e−10、float relative RMS≤2e−5 |
| 852 | OLA B128 K≥B+M−1、OLS K512 M129、partition B64 M513 | 同一input、direct/reference、block境界 impulse、Finish/Drain count、空/noop |
| 853 | M4095/16384/65536、N48000、partition B128/256/1024、stream853 | 短い直接参照区間・独立FFT full、全出力長、RMS≤1e−9 double、tail、latency |
| 854 | 入力chunk1/7/257/4096、output0/1/13/257、Reset/reprepare、invalid overlap/nonfinite | offline一致、失敗prefix、allocation0、処理容量・FFT roundtrip |

## 8. SGA07 — SIMD・GPU batched FFT / convolution

FftPlan の既存 FftExecution::Scalar/Simd と SimdConfig/CPU feature dispatchを利用。新規 batched CPU adapter は同一planを複数連続/stride行へ実行、scratch caller所有、行重複とstride overflowを拒否。既存 Scalar/Simd が利用可能な範囲で実装し、SIMD強制build fallbackを試験。FFT convolution の multiply-accumulate は scalar/既存 SIMD primitive を比較し実測で選択、既存 default を変更する場合は同値・実用優位を確認する。

既存 GPUFourierTransform は OpenGL の shared vec2[256]・local128、一batch一workgroup、in-place、storage barrier。これを Graphics の portable plan として拡張し、既存 API を保つ。GLSL FourierFft.comp を再利用し HLSL FourierFft.hlsl（RWByteAddressBuffer、8B complex layout、groupshared float2、reversebits、GroupMemoryBarrierWithGroupSync）を追加。Vulkan SPIR-V は GLSL から glslc、DXIL は dxc、shader loader と各backend capability。lengthはpower-of-two 1〜256、batchは1〜2^16、dispatchが上限を超える場合は global batch base パラメータで分割。既存 GPUComputeResources/encoder/QueueFrame/readback completion を利用。callerが入力capacityを保証する既存経路に加え、準備済み convolution plan の所有bufferを検証。kernel spectrum multiply 用 GLSL/HLSL を追加、FFT→multiply→inverse→storage/readback barrier、各batchは独立の circular convolution（linearの場合 N+M−1≤FFT長になるようzero pad）。SGA06 の長い partitioned convolution の全面GPU化は測定後の候補。

| fixture | 条件 | 合格 |
|---|---|---|
| 861 | CPU N1/127/256/1024/4096、batch1/7/64、real/complex、stride余白 | Scalar/SimdとDFT/FftPlan、float relative RMS≤2e−5、inverse同値、force scalar |
| 862 | GPU N1/2/64/128/256、batch1/7/129/4096、stream862 complex | 3 backend CPU FP32 FFT との relative RMS≤5e−5、max abs≤.005（振幅≤1）、roundtrip RMS≤5e−5、batch間干渉0 |
| 863 | N256、input128、kernel33/129、batch4096、impulse/random | zero-pad linear full direct convolution（最後の出力範囲）、relative RMS≤1e−4、max≤.005、forward/multiply/inverse barrier |
| 864 | forced dispatch maxGroups=7、invalid length/batch/容量/unsupported、allocation/Record failed、timestamp/readback | 分割比較、失敗時結果公開・resource lifetime、全backend実機 |

CPUベンチ batch length256/1024、count256/4096、Scalar/Simd・prepared FFT convolution。GPU N256 batch256/4096/65536、warmup5、30試行、GPU timestamp median/p95、CPU記録・fence完了込み・upload/readback・scratch bytes、常駐と全readback。CPU単一thread的同 workload と比較。RTX3080等実測adapter/driver/SDKを記録し、OpenGL/Vulkan/DX12各 Debug/Release の成功を要求する。環境/capability不足は未検証として明記。

## 9. SGA08 — Animation Application 統合

採用先は Animation の単一 Transform Position Track のオフライン低域化・固定rate bake。既存 AnimationClip::Sample(float)、AnimationCurve<math::Vec3>::Sample と Linear/Step、端 clamp、clipデータ所有を利用。AudioService は backend lifecycleのみで PCM callback契約がない。Ocean の同等の実運用対象は現状確定していないためこのApplicationは Animation を選ぶ。

AnimationSignalBake.h/.cpp（Runtime/Animation）は const source clip、source/target 整数 sample rate、resampler半幅と任意の FIR prefilter config、有限 duration を受け、別の出力 AnimationClip の position keys を生成。source Transform track の Position を t=n/Fs で sample、duration がsource/target格子に乗る場合を初期採用（float time許容1e−6秒、数値丸めは正規化して整数frame数を確定）。時刻0..durationを含む N=duration*Fs+1、targetも duration*Ft+1。anti-alias は SG03 rational（既定半幅32）、任意の SGA01 Kaiser prefilter を中心整列で適用可能とし、3座標を独立処理。範囲外は AnimationCurve の clamp に合わせ、端値で十分な左右 padding を明示し、任意の中心整列 FIR を用いる場合は因果遅延を補正、rational の padding offset を既約Mの倍数に揃え、出力を target時刻0..durationへ切り出す。回転は既存 quaternion Slerp と位置の線形処理を混同しない。回転・scale・property・bone track は sourceの値をそのままコピーするか API が対象外構成を拒否（初期は単一Transformのみ、bone/propertyは拒否、rotation/scaleキーはコピー）。出力 position interpolation=Linear、sourceのStep position は意味変化を避け拒否。source変更なし、出力は全成功時だけ返す。Scene/Animatorの再生時刻・Loop・Speedを変更しない。

| fixture | 条件 | 合格 |
|---|---|---|
| 871 | duration2s、120→30Hz、position x=sin(2π2t)+.25sin(2π22t)、y=.5sin(2π3t)、z=constant 2、241 source keys、R32、任意 prefilterなし | 61 target keys、先頭/末尾時刻0/2、interior（端9 target samples除外）2/3Hz gain [.98,1.02]、22→8Hz alias≤.005、constant≤1e−5、位相誤差≤.01 rad |
| 872 | duration2s 60→30Hz、constant/linear、R16、任意 prefilterなし、rotation/scaleの原Track | source unchanged、clamp/endpoint・Linear sample時刻、rotation/scale Sample一致、constant、linear interior（端9 target samples除外）max≤1e−4 |
| 873 | N=1 duration0、empty Position、非有限key、非単調時刻、Step、non-grid duration、bone/property tracks | 退化仕様（duration0は1 key、empty Positionは既定値）/明示拒否、出力失敗時source保持 |
| 874 | 既存 AnimationClip/AnimationCurve の Sample と、baked clip の時間比較、Scene/Runtime 回帰 | 純粋な clip bakeから実際のRuntime Sampleへ接続、走行再生契約維持、120Hz/30Hz key数とメモリ、準備/bake時間 |

## 10. 統合検証・性能・完了

- scripts/test-windows-advanced-signal.ps1 を拡張し SGA01〜SGA06 の専用 suite、SGA07 CPU suite、既存 SG01〜06、MathStage7/MathExpansionPhase5 の Debug/Release を実行。Release は明示失敗または /UNDEBUG。SGA08 は Runtime とリンクする既存 test runner に追加（Root.vcxproj/.filters・tests runner登録）し、AnimationClip/Curve/Scene lifecycle の関連回帰も実行。指定の scripts/build-windows.ps1 -Configuration Debug/Release -SkipBootstrap で Raven本体 incremental build。
- SGA07/08 は scripts/test-windows-gpu.ps1 -Configuration Debug/Release -SkipBootstrap に3backendの対象を登録し、glslc/dxcと既存 GPU regression、既存 STA08 GPU OUも再確認。scripts/measure-windows-gpu-compute.ps1 の任意 workload switch を追加。既存GPU testの shader/entrypoint/working directoryを維持。
- CPU性能は stream860、warmup10000 sample/10 block、5回 median/max、N48000/8192、FIR tap33/129/513/4095、SOS1/2/4、rate/block、FFT M33/513/4095/16384/65536、DWT N256/4096/65536、Welch N256/1024。準備時間・runtime ns/frame・確保数・scratch/plan bytes・checksum。FFTの固定処理 allocation0、SGA08 はoffline asset準備時の確保数と時間を記録。GPU計測は §8。
- 変更ファイルを structure.txt と実在、Items.props/.vcxproj.filters に照合。固定 commit SHA include audit、Math→Physics/Renderer、Foundation→Runtime禁止・ProjectReference循環0、既存循環は別記。各 PR へ実測・環境・未実行項目を記録。
- SGA00 は文書・既存資産の静的照合、数値契約と事前 fixture 定義を完了条件とし、C++・GPU・実機計測は SGA01〜SGA08で実施する。

## 11. SGA00 独立予備計算

JavaScript の独立 sinc/I0 と8193点 grid で fixture 801 を照合。59/61/63 tap の pass最大偏差 .00121822/.00134765/.00134667、stop最大 .00112619/.00101593/.000937839。推定だけで終了せず候補数を増やす必要を確認した。db4 固定係数の総和1.4142135623730951、二乗和.9999999999999998、lag2内積1.49e−17を確認。SGA08 の120→30Hz、R32、固定 rational kernel の直接応答は2/3Hz gain=1.00016325/1.00007253、22Hz gain=.00000771415。これらは事前の設計照合であり Raven製品C++・GPU性能・正式試験の実測ではない。
