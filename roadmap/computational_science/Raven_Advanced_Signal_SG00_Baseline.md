# Raven Advanced Signal — SG00 Baseline

基準 master bfa3413b2b7d1a9d9492e9a79b70c9a5f0152422（PR #575 マージ後）。SG00 は設計文書を対象とする。[詳細ロードマップ](Raven_Advanced_Signal_Roadmap.md) の SG01〜SG06 でこの数値契約と固定 fixture を用いる。

## 1. 共通仕様・API 境界

対象は一定サンプルレートの実数離散信号。float/double、mono および同レートの独立複数 channel。サンプルは正規化 PCM 相当の無次元値または利用側の物理量を取り、振幅を暗黙 clamp しない。周波数は Hz、Fs>0、Nyquist=Fs/2、時刻 t=n/Fs（0 始まり）、角周波数 ω=2πf/Fs。channel ごとに state を持ち、設定を共有できる。新規 API は Math/Signal、namespace Raven::math::signal（既存 Raven::math の型・関数を再利用）。Audio/Renderer/Physics への依存を追加しない。

- 設計時に finite、周波数範囲、次数、係数、サイズ、設計が要求する正規化を検証。SignalStatus の候補は Success、InvalidInput、InsufficientOutput、NumericalFailure、InvalidState。設計結果は status と値、処理結果は status と消費/生成 frame 数を持つ名前付き型。既存 LowPassFilter/HighPassFilter の fallback、GaussianFilter の clamp、Convolve の full 出力契約は維持する。
- FIR/IIR の因果処理は開始時ゼロ状態で入力 N に出力 N、Reset で同じ状態。SG03 の resampling は明示的な左右 zero padding、長さ ceil(N L/M) の時刻整列出力。FIR の full tail は必要時に利用側が N_taps−1 個のゼロを明示供給する。IIR の無限 tail を暗黙 drain しない。
- 入出力 overlap は原則拒否。固定レート FIR/IIR に限り同一 span の完全 in-place を保証し部分 overlap は拒否。zero length は有効な no-op（終了済み stream では契約に従い拒否）。無効入力・出力容量不足の事前検証で state/output を変更しない。演算中の非有限は失敗と成功済み prefix frame 数を返し、失敗 frame の state を commit しない。処理済み prefix は利用側が再投入しない。
- coefficient/plan は prepare 時に所有し、state は個別 instance が所有。実行時の dynamic allocation は0。複数 thread が同一 mutable processor を共有しない。SG04 の multi-channel は frame 単位の一貫性を保持するため prepared scratch に候補 state/output を記録し、全 channel 成功後に commit。plan の参照の寿命を型で保証するか processor が値として所有する。
- 設計は double 以上で計算して T に変換、対称性・DC/基準周波数 gain と IIR 誤差・安定性を変換後も検証する。固定 fixture の double 値比較は abs+rel=1e-11+1e-10|reference|、float は 2e-5+2e-5|reference|（特記優先）。有限値を必須とする。性能試験以外の条件を計測後に緩めない。
- 初期の上限は FIR odd tap count 3〜4095、IIR 1〜32 SOS（Butterworth は偶数次数2〜8）、rational ratio の既約 L,M 各1024以下、resampler half-width R=8〜128、channel count 1〜8、最大ブロック 4096 frames。容量/積/整数時刻 overflow を事前検証。上限は初期 CPU workload の設計上限であり、実機制約の観測後に拡張する。
- fixture は deterministic impulse/DC/sine/cos、多音、および必要時 Pcg32 seed=20261223 stream701〜706。信号を global RNG に依存させない。参照は既存 Convolve、直接複素周波数応答、独立差分方程式、中心時刻の直接 sinc 和を利用する。測定する tone は定常区間の sine/cos 内積で振幅を求め、dB は 20 log10(|H|)。零振幅は −∞ dB として表示し合否は線形値で比較する。

## 2. SG01 — Windowed-sinc FIR

### 2.1 設計・処理

N=2R+1、k=−R..R、sinc(x)=sin(πx)/(πx)、sinc(0)=1。Blackman window w[k]=.42+.5 cos(πk/R)+.08 cos(2πk/R)（端は0）、Rectangular/Hann/Hamming も選べる。LP h[k]=2c sinc(2ck)w[k]、c=f_c/Fs、Σh=1に正規化。HP は δ[k]−LP[k]、Nyquist gain の符号付き補償で h の H(π) が e^(−iπR) となるよう正規化。BP は LP(f_high)−LP(f_low)、帯域中心の zero-phase real gain で正規化。片側の係数を計算して対称側へ写し、有限で小さすぎる正規化因子は拒否する。0<f_low<f_high<Fs/2、0<fc<Fs/2。

FIRDesignConfig、FIRCoefficients<T>、DesignFIR、EvaluateFIRResponse、FIRFilter<T>::Prepare/Process/Reset を候補。係数順 h[0] に最新 x[n] が対応する因果 y[n]=Σ_i h[i] x[n−i]。準備 O(N)、ring buffer により step O(N)・保持 N・処理時確保0。対称 kernel の群遅延 R/Fs 秒。未知の任意係数について一般の一定群遅延を主張せず、design 由来の対称係数にだけ R を記録する。

### 2.2 固定 fixture

| ケース | 入力 | 合格条件 |
|---|---|---|
| SG01-A LP | Fs=48000、129 taps、Blackman、fc=6000 | DC=1、3000Hz gain [0.999,1.001]、6000Hz [0.49,.51]、9000Hz ≤.001 |
| SG01-B HP | 同じ Fs/N、fc=6000 | DC≤1e-11、3000Hz ≤.001、9000Hz [0.999,1.001]、Nyquist≈1 |
| SG01-C BP | Fs=48000、129 taps、fl=5000/fh=10000 | 2000/14000Hz gain≤.001、7500Hz≈1、DC≤1e-10 |
| SG01-D impulse/DC/位相 | 同3種、impulse 長さ256、DC 長さ1024；1kHz LP、tone 8192 | impulse 先頭129が係数に一致、後続0、DC 定常 gain、zero-phase の虚部≤1e-10、群遅延64 samples |
| SG01-E 独立参照 | stream701、4096 samples、LP/HP/BP、N=3/129/4095（性能は別） | 既存 Convolve の先頭4096と一致、in-place、Reset、odd count/無効周波数/nonfinite/短output、float |

追加で w の対称性と端値、Rectangular/Hann/Hamming の正規化を確認する。帯域全体の ripple/stop のグリッド（0〜Nyquist、4097点）を計測し、指定した guard band（LP pass 0–3000, stop 9000–24000、HP逆、BP pass 6500–8500、stop 0–2000/14000–24000）で pass gain [.998,1.002]、stop≤.002 を要求する。fir cutoff は遷移帯域中点の設計値であり、半電力点の契約とは区別する。

## 3. SG02 — Butterworth IIR / Biquad / SOS

### 3.1 係数・安定性・状態

偶数次数 n=2,4,6,8 の LP/HP Butterworth、cutoff fc はデジタル半電力点。ω0=2πfc/Fs、Q_j=1/(2cos((2j+1)π/(2n)))、j=0..n/2−1。α=sinω0/(2Q)、a0=1+α、a1=−2cosω0、a2=1−α。LP b=( (1−cosω0)/2, 1−cosω0, (1−cosω0)/2 )、HP b=( (1+cosω0)/2, −(1+cosω0), (1+cosω0)/2 )。すべて a0 で除算し、normalized BiquadCoefficients<T> {m_B0,m_B1,m_B2,m_A1,m_A2}。小角での桁落ちは sin²(ω0/2) または cos²(ω0/2) を使う。低 Q から高 Q の順に cascade。外部係数の入力には a0 を含む係数組を正規化する factory を設け、a0=0 は拒否する。係数を直接指定した場合も finite と正規化後の実数二次 Jury 条件 |a2|<1, 1+a1+a2>0, 1−a1+a2>0 を T で検証する。境界は拒否。内部の中間値 overflow は状態更新前に失敗。

Direct Form II Transposed の更新 y=b0 x+s1、s1'=b1 x−a1 y+s2、s2'=b2 x−a2 y。SOSFilter は section の係数・state を所有し、各 sample の cascade 成功時に commit、準備済み scratch を利用。Reset はすべて0。設計結果の cutoff response は half-power、LP DC/HP Nyquist≈1。IIR の遅延は周波数依存なので一定 sample delay を返さず、周波数応答と位相/数値 group delay を診断として扱う。初期採用は LP/HP、一般 biquad の外部係数入力を含む。notch、Chebyshev、elliptic、可変係数補間は後続候補。

独立参照は |H(e^jω)|=1/sqrt(1+r^(2n))、LP r=tan(πf/Fs)/tan(πfc/Fs)、HP r の逆数。端点は解析極限で計算。直接形 I の別実装 y[n]=Σb_i x[n−i]−Σ a_i y[n−i] と照合する。

### 3.2 固定 fixture

| ケース | 条件 | 判定 |
|---|---|---|
| SG02-A LP | Fs48000, fc4000, n=2/4/6/8 | 1000/2000/4000/8000/12000 Hz の上記解析 gain、cutoff 1/√2 ±1e-10、DC≈1 |
| SG02-B HP | 同条件 | DC≈0、Nyquist≈1、同周波数の解析 gain、次数を上げると stop gain 低下 |
| SG02-C time | impulse / DC / stream702 white noise 16384、direct-I 参照 | sample 比較、impulse 後半最大≤1e-10（初期 fixture の n=2/4/6/8 fc=4000）、DC 定常、Reset、in-place |
| SG02-D stress | Fs48000 fc=20/23900, n=8、double と float、131072 DC/impulse | accepted 係数は strict pole stability、finite bounded、double cutoff 誤差≤1e-7、float は係数丸めを含め基準 gain 相対誤差≤.05を目安に照合。表現不能設計は明示失敗し silent unstable を許容しない |
| SG02-E invalid | a2=1、a1=±2/a2=1、nonfinite、a0=0の正規化入力、fc=0/Nyquist、odd order、section count0 | 事前失敗、既存 state/output 保持 |

float の低 cutoff で strict stability は満たしても gain 誤差が閾値を越える場合、設計時に変換後の DC/Nyquist/cutoff response を照合して NumericalFailure を返す。同一入力に対して再現性があり、float を double の暗黙演算結果へ置き換える保証はしない。

## 4. SG03 — Rational windowed-sinc resampler

### 4.1 時刻・kernel・境界

入力 Fin、出力 Fout を正の整数 Hz で指定し gcd で L=Fout/gcd、M=Fin/gcd に簡約。出力 n=j の入力時刻 p=jM/L、i=floor(p)、phase=(jM mod L)/L。整数分子または quotient/remainder で進め、浮動時刻累積による drift を避ける。j=0 は入力時刻0。finite input N に対し jM < NL の j を生成、出力数 ceil(NL/M)（N=0→0、積と上限チェック）。同率 L=M=1 は明示 identity fast path、遅延0。

本採用は固定 rational polyphase table、R=64（129 taps/phase）、cutoff c=.45 min(1,L/M) cycles/input-sample。phase q∈[0,1)、k=−R..R、w(k)=.42+.5cos(πk/R)+.08cos(2πk/R)、g_q[k]=2c sinc(2c(k−q))w(k)。各 phase を Σg=1 に正規化し DC を維持。入力 x[i+k] の加重和を求める。左/右範囲外は0。準備 O(L(2R+1))、出力1つ O(2R+1)。table を使用し output ごとの sin/cos や coeff allocation を避ける。端の欠落 tap を再正規化しない。中心時刻へ整列した出力のため group delay を時刻へ足さず、通常 streaming の lookahead は最大 R 入力 samples (=R/Fin 秒)。整数時刻に対する正味 signal delay と処理可能時刻を区別する。

RationalResamplerConfig、RationalResamplerPlan<T>::Create/GetOutputCount/GetLookahead、ResampleOffline(plan,input,output) 候補。caller が容量を確保し、処理は確保0。独立 CPU 参照は各 j に対し phase と全 sinc を直接評価、同じ table を参照しない。

### 4.2 固定 fixture

| ケース | 条件 | 判定 |
|---|---|---|
| SG03-A identity | 48000→48000、空/1/1001 samples | 数値・長さ一致、lookahead0 |
| SG03-B count/timing | 48000→16000 (1/3)、32000→48000 (3/2)、48000→44100 (147/160)、44100→48000 (160/147)、N=0/1/127/1001/48001 | ceil(NL/M)、整数時刻、phase wrap、出力末尾の参照一致、overflow拒否 |
| SG03-C direct/impulse/DC | 各率、N=4096、impulse at 0/1536/4095、DC、seed stream703 の入力 | 直接 sinc 和と一致、guard 内 DC gain≈1、左右 zero padding、phaseごとの DC |
| SG03-D downsample alias | 48k→16k、1秒、1kHz pass と10kHz stopを別々に入力、出力先頭/末尾256 samples除去 | 1kHz gain [.995,1.005]、10kHz→6kHz alias gain≤.002 |
| SG03-E interpolation image | 32k→48k、1秒、10kHz tone | 10kHz gain [.995,1.005]、22kHz image gain≤.002（端256除去） |
| SG03-F noninteger | 48k→44.1k、1秒、1kHz/18kHz pass と23.5kHz input stop を別々に入力 | pass [.995,1.005]、alias20.6kHz ≤.002、48k→44.1k→48k の1kHz interior RMS≤.002 |
| SG03-G validation | invalid rates/ratio>1024/R範囲外、input nonfinite、output短、部分overlap、float | 明示失敗、事前不変、finite、count一致 |

tone 振幅は端256以上を除去後、既知周波数で正弦・余弦を2列とした小さな正規方程式を直接解く（非整数周期区間の直交性を仮定しない）。定常多音の試験では対象波すべてを同時 fit し cross leakage の影響を避ける。

## 5. SG04 — Streaming と複数 channel

FIR/IIR は sample/block entry point を同じ update kernel で実装。SG03 streaming resampler は理想出力 j の中心 i の右端 i+R が受信済みになった時点で生成（出力容量の範囲で処理）、受信済みサンプルを ring で保持する。未処理 output が必要とする左端より前だけを破棄。有限 ring capacity=2R+1+最大入力block、あるいは1 frameずつ入力・利用可能出力を生成して保持上限2R+1を守る設計。最終端は Finish が end-of-input を宣言し、右を零相当として jM<NL を満たす残出力を Drain する。End の再宣言は成功した no-op、入力追加は InvalidState、Drain が全部完了すれば以降は生成0。Reset で phase/count/state を初期化。Write/Drain の戻り値は consumedFrames/producedFrames、NeedOutput/Completed 等の継続状態を区別する。

複数 channel は interleaved frame [frame0-ch0..chC−1, frame1..]。各 channel の係数・rate は共通、filter/resample state は独立、時刻・phase は frame 単位で共通。入力/出力容量を frame として計数し、samples%channels=0 を検証。固定 rate filter block は output>=input frames が必要。可変 rate stream は output が短いとき消費数を返し、必要な入力履歴を保持。消費0/生成0 の NeedOutput は output 容量ゼロ等でのみ許可。最大ブロック超過、サイズ overflow、partially overlapping spans を拒否。計画切替/coeff smoothing は後続候補。

| ケース | 条件 | 判定 |
|---|---|---|
| SG04-A | stream704、8193 frames、FIR/IIR SG01/02、block 1/7/64/257/4096、途中の空block | offline 同じ時系列と一致、Reset 再実行、FIR 群遅延・IIR定常性 |
| SG04-B | SG03 3率＋identity、N=1001/8193、block 1/7/64/257/4096、出力容量 0/1/13/257 の交互 | 全消費/生成、drain後 countとofflineの一致、phase/時刻、bounded history、空入力 |
| SG04-C | 2/8 ch、ch0 impulse、ch1 zero、他は別 sine/seed、FIR/IIR/resampling | 独立mono参照とinterleaved出力が一致、無音 ch の cross-talk=0、同時刻 |
| SG04-D | output不足・overlap・非有限 input・各境界のFinish/Reset/Drain・整数カウンタ上限 | state/outputの事前不変、partial prefix と再試行、drain冪等、確保0 |
| SG04-E | impulse at block boundary、DC、N<R、N=R、N=R+1 | 左右zero padding、lookahead R、最後の生成時刻、identity遅延0 |

## 6. SG05 — 計測信号 Application

採用 Application は再利用できるオフライン/分割入力の2ch浮動計測信号処理。製品側は Math の DSP に依存する軽量な Application helper（予定 Math/Signal/SignalProcessingPipeline.h/.inl）。AudioService は backend の Start/Update/Stop を扱い sample callback の契約が未定義のため、今回の CPU 試験では device/Scene/実時間 playback に接続しない。SG05 の利用入口は Root/Tests/AdvancedSignalPipelineTests.cpp とコマンドラインの数値結果。入力は caller span、preset は値型設定、出力は caller buffer、診断は sample count/latency/RMS と gain。stageごとに準備/Reset/Process/Finish の順序を明示。streaming FIR→resampler と IIR→resampler を選択可能。全stageの state は instance が所有、stage間 scratch は準備時確保。処理中の中間出力不足時は pending を保持し、入力を二重消費しない。

固定 fixture 48kHz、N=96000 (2s)、2ch、ch0=sin(2π1000t)+.5sin(2π10000t)、ch1=.5sin(2π500t)+.25sin(2π12000t)。LP FIR129 fc6000 または LP Butterworth4 fc4000、48k→16k、R64。FIR 群遅延64入力 samples (=1.333ms)、resampler lookahead64 (=1.333ms)、合計最初の安定処理待ちと signal位相を別々に報告。FIR の出力 tone の位相は入力時刻から64/Fs遅延、resamplerは時刻整列。IIR は周波数ごとの応答を使用し一定群遅延は定義しない。出力32000 frames、各 channel の既知周波数 (1000/500, alias 6000/4000) を同時 fit、出力の端512除去。FIR path pass gain [.99,1.01]、alias の入力振幅比≤.002、SNR改善 35dB以上。IIR path は解析 gain×resampler参照に対して pass gain相対誤差≤.01、alias比≤.002、SNR改善35dB以上。SNR は目的 tone fit の二乗和/残差二乗和で、元入力と処理結果の各定常区間で記録する。

stream705 seed20261223 の追加 white-noise fixture（Gaussian σ=.05、独立ch）、入力の既知信号とノイズ成分を同じ線形 pipeline の別参照で比較し分解誤差≤1e-8 double、RMS低下、noise の実測改善を報告。主合否は deterministic tone。block 1/7/64/257/4096 で offline参照一致、Finish/Reset、partial output、cross-talk、sample count/時刻、input無効値の扱いを検証する。生成/評価のコードを test 内に置き、PCM/音声ファイルの外部 asset を増やさない。

## 7. SG06 — 検証・性能・依存

- scripts/test-windows-advanced-signal.ps1 を SG01 から追加し、SG01〜SG05 の専用試験および SG06 benchmark、既存 MathStage7Tests（Filter/Convolve/FFT）、MathExpansionPhase5Tests（FftPlan/ND/STFT/Haar/DCT）を MSVC x64 Debug/Releaseで実行。既存 assert テストは Release /UNDEBUG を設定、専用試験は明示失敗判定を採用。同一数値 API を変える既存 regression は追加選定する。
- Application は scripts/build-windows.ps1 -Configuration Debug/Release -SkipBootstrap で incremental build。新規 C++ は Math/Foundation の Items.props/.vcxproj.filters と structure.txt を同時更新。Raven 配下を追加・変更するファイルの実在と登録を照合。固定 SHA に対し scripts/audit-cs0-includes.py を実行し Math→Physics/Renderer 等の禁止依存なし、Foundation→Runtime なし、ProjectReference循環0。既存循環 HandlePool/WeakHandle は保守候補。
- 性能は単一 CPU thread、/fp:precise、Release /O2、seed20261223 stream706、ウォームアップ1万 sampleまたは10ブロック、計測5回中央値/最大。FIR taps 33/129/513/4095、IIR SOS1/2/4、rational 1/3、3/2、147/160、160/147、N=48000、block 1/64/256/1024/4096、mono/2ch（必要時8ch）。頻度の高い step は10万 samples×5、resampling/pipeline は48000 frames×5。処理時間 ns/input frame と ns/output frame、生成数、計画と state/scratch bytes、係数設計時間、通常 operator new 呼出数、checksum を記録。処理区間の確保数0を必須にする。準備時の確保は測定対象として別計数する。絶対的な実時間保証は設けない。
- 各 PR に SHA/compiler/CPU/構成・閾値/入力と結果・終了コード/warning・未検証事項・実測を記録。GPU、actual audio device、SIMD、FFT高速畳み込みは初期採用条件に含めない。

## 8. SG00 予備照合

JavaScript の独立直接和で SG01 の Blackman 129 tap、48kHz fixture を計算。LP 3k/6k/9kHz gain は 1.00002504/.49999619/.0000321840、HP 3k/6k/9kHz は .0000250423/.50000381/1.00003218、BP 2k/7.5k/14kHz は .0000391181/1/.00000741414。4097点の guard band では LP/HP/BP の pass gain の範囲は .99996657–1.00002504 / .99997671–1.00003192 / .99994438–1.00020106、最大 stop gain は .0000321840/.0000334310/.0000391267。事前の判定値の妥当性を予備確認した。SG03 の独立 phase kernel・1秒 tone・端256 samples除去の直接和では、48→16k の1kHz gain=1.000005585、10kHz→6kHz alias=.00000885657、32→48k の10kHz gain=1.000000774、22kHz image=.0000212630、48→44.1k の18kHz gain=.999893590、23.5kHz→20.6kHz alias=.0000113402。

これは Raven C++ の実測ではない。SG00 は既存コード調査、数値契約・テスト条件定義、文書差分確認で完了する。正式な C++・Application のビルド、数値検証、性能測定は SG01〜SG06 の実装時に実施する。
