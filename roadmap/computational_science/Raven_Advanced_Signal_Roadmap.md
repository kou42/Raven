# Raven Advanced Signal Roadmap — Phase 8

SG00 は PR #576 でマージ済み。SG01〜SG06 は一括承認に基づき実装・検証した。実施記録は §7。Phase 7 Advanced の PR #575 マージ後 master bfa3413b2b7d1a9d9492e9a79b70c9a5f0152422 を調査基準とする。[Master Roadmap](Raven_Computational_Science_Roadmap.md) の Phase 8 と CS0 の採用方針に従う。API契約・数式・固定入力・事前閾値は [SG00 Baseline](Raven_Advanced_Signal_SG00_Baseline.md) を優先する。SG01〜SG06 の当初計画と実施記録を本書に記載する。

## 1. 目的と既存資産

入力形式、境界、遅延、係数・状態の所有を明確にした CPU 信号処理を採用。初期 Application はノイズを含む浮動2ch計測信号のフィルタと resampling。固定レートの線形フィルタ、rational rate変換、そのブロック処理に必要な要素を採用する。

| 既存資産（Root/Root/Raven 配下） | 現状と再利用 |
|---|---|
| Math/Signal/Filter.h/.inl | 1次 RC LowPassFilter/HighPassFilter は sample 更新と Reset、パラメータ不正時の既存 fallback を持つ。GaussianKernel/GaussianFilter は clamp 境界。既存の意味を保持し、厳格な FIR/IIR 設計・state processor を追加 |
| Math/Signal/Convolution.h/.inl | 任意長の full 直接畳み込みと cross correlation。因果 FIR の offline 参照として再利用 |
| Math/Signal/Fourier.h/.inl | DFT と radix-2 FFT、順変換無正規化、逆変換1/N。周波数応答の解析参照に利用 |
| Math/Signal/FftPlan.h/.inl | arbitrary-size Bluestein/radix-2、実数スペクトル、利用側 scratch、Scalar/Simd。周波数領域の診断と後続高速畳み込み候補 |
| Math/Signal/FourierND.h/.inl | 2D FFT、STFT Rectangular/Hann/Hamming。完全 frame の既存 STFT 境界を維持 |
| Math/Signal/OrthonormalTransforms.h/.inl | Haar、DCT-II/III の既存変換と scratch 契約を維持 |
| Math/Statistics/RunningStatistics、Math/Random/RandomEngine/RandomDistribution | RMS/統計集計と固定 seed の試験信号に利用 |
| Audio/AudioService.h/.cpp、Core/Application.h/.cpp | Application が service を所有し backend の Start/Update/Stop を管理。PCM frame callback・rate変換の公開契約は存在しないため、SG05 は独立 CPU の計測信号実験とする |
| Root/Tests/MathStage7Tests.cpp、MathExpansionPhase5Tests.cpp、scripts/test-windows-math.ps1 | 既存 Filter/Convolve/FFT/ND/STFT/Haar/DCT の回帰を再実行 |
| Renderer/Compute/GPUFourierTransform.h/.cpp | GPU FFT は後続の FFT/overlap-add 高速化候補。CPU初期採用で依存を増やさない |

既存の signal 関連実装の製品内呼出は限られており、新しい PCM callback の追加は初期採用に必要ない。利用側の実データで求められる用途が明確になった時点で Audio/Animation/Ocean への接続を検討する。

## 2. 設計境界とデータフロー

```mermaid
flowchart LR
    A[固定入力形式・Fs・境界契約] --> B[FIR design / processor]
    A --> C[IIR Butterworth / SOS]
    A --> D[Rational resampler plan]
    B --> E[streaming state / channel]
    C --> E
    D --> E
    E --> F[2ch 計測信号 Application]
    F --> G[回帰・精度・性能・依存監査]
```

- 数値処理はすべて Raven.Foundation の Math/Signal。係数は immutable な準備値、mutable state/ring/scratch は processor が所有。呼出ごとの参照 span は保持しない。準備済み processor は別 stream ごとに生成。計画を跨いで state を暗黙共有しない。
- Fs と周波数は Hz、sample/frame を区別し、interleaved channel frame を扱う。時刻は整数 index、FIR の一定群遅延、IIR の周波数依存位相、resampler lookahead を区別。有限区間は左/右 zero padding、終端 frame 数を API の契約にする。
- SG01 FIR と SG02 IIR は既存 Math/Signal 基本処理を拡張し、SG03 は中心時刻の rational resampling plan、SG04 は状態保持・可変出力容量・multi-channel。SG05 は processor を組み合わせて実際の信号パスを検証。GPU や GUI は現状の初期採用で不要。
- SG04 の runtime 経路は Prepare で allocation/容量確定、Process/Drain で allocation0。callback 内の allocation や不定長 queue に依存する設計を採用しない。データの非有限や容量不足は explicit status、部分成功時の消費数・生成数を値で返す。状態・出力の整合を frame 単位で保持する。

## 3. 詳細マイルストーン

ファイル名は実装予定。Root/Root/Raven 内からの相対パス（Root/Tests、scripts はリポジトリ基準）。各開始前に目的・最終対象ファイル・ビルド/試験・完了条件・リスクを提示する。SG01〜SG06 の承認範囲に従い、作業ブランチから master への PR を作成する。

| ID | 目的・対象ファイル（予定） | 実装手順 | 完了条件・既知のリスク |
|---|---|---|---|
| SG00 | 本書、Raven_Advanced_Signal_SG00_Baseline.md、Master Roadmap | 既存 API/責務/依存調査→設計→固定数値 fixture→差分検証 | 文書と予備参照を作成。製品コード・正式ビルド/テスト/性能は未実施 |
| SG01 | Math/Signal/SignalResult.h、FIRDesign.h/.inl、FIRFilter.h/.inl、Root/Tests/AdvancedSignalFIRTests.cpp、scripts/test-windows-advanced-signal.ps1 | 共通 status→windowed-sinc LP→HP/BP→周波数応答→causal ring processor→impulse/DC/Convolve照合 | Baseline §1〜2、129 tap の pass/stop・群遅延・対称性、float、Reset/不正状態。cutoff の意味、正規化因子、添字、演算overflow |
| SG02 | Math/Signal/Biquad.h/.inl、IIRDesign.h/.inl、SOSFilter.h/.inl、Root/Tests/AdvancedSignalIIRTests.cpp | normalized biquad→Jury stability→Butterworth2/4/6/8 LP/HP→DF-II-T→SOS cascade→解析応答/direct-I | §3、DC・Nyquist・半電力点、impulse/step・高/低 cutoff・float・失敗時保持。係数量子化、pole near unit circle、内部の中間値、section順と位相 |
| SG03 | Math/Signal/RationalResampler.h/.inl、Root/Tests/AdvancedSignalResamplerTests.cpp | gcd rate/整数時刻→phase kernel table→count/容量→offline span→direct参照→alias/image | §4、4 rate比、count/時刻、ID、DC/impulse、alias/image、bounds、float。位相 index・ceil count、端padding、積overflow、table容量 |
| SG04 | Math/Signal/StreamingResampler.h/.inl、InterleavedSignalProcessor.h/.inl、FIRFilter/SOSFilter 既存新規ファイル（必要時共通block処理を拡張）、Root/Tests/AdvancedSignalStreamingTests.cpp | zero alloc block→bounded history→可変出力とconsumed/produced→finish/drain→frame atomic channel→Reset/途中再試行 | §5、block=1/7/64/257/4096、短output、2/8ch、offline一致、容量/寿命/状態、latency。境界の重複/欠落、ring破棄、backpressure、channel state混在 |
| SG05 | Math/Signal/SignalProcessingPipeline.h/.inl、Root/Tests/AdvancedSignalPipelineTests.cpp | FIR/IIR→resampler の設定準備、offline/streaming entry、2ch synthetic signal、診断→雑音/alias/SNR/位相→partial output | §6、48→16k、2s、32000 frames、pass gain、alias≤.002、SNR改善≥35dB、block一致。遅延の二重加算、DSP stage間のpending、split channel timing |
| SG06 | Root/Tests/AdvancedSignalBenchmarks.cpp、scripts/test-windows-advanced-signal.ps1、実測・Master/Roadmap記録 | CPU/既存回帰→Release性能→固定SHA監査→登録照合→実施記録 | §7、Debug/Release、確保0、測定と必要容量、依存禁止、未検証。計測時間・回帰漏れ・測定ノイズ |

SG01〜SG05 は専用テストスクリプトを同じ作業内で順次更新する。追加 Foundation ファイルは Raven.Foundation.Items.props/.vcxproj.filters の既存 Raven\Math filter を使用し、structure.txt と実ファイルを照合する。Template 実装は .h/.inl に分離し、新規メンバー m_、生ポインタ p、明示的な namespace qualification を遵守する。

## 4. 検証・性能・マイルストーン終了

各実装では MSVC x64 Debug/Release の関連 CPU suite と既存 MathStage7Tests、MathExpansionPhase5Tests を実行し、Raven本体も incremental build。SG06 は全専用/関連 suite と固定 SHA include audit、Visual Studio登録、structure の確認をまとめる。ベンチマークは FIR tap数、SOS段数、rate、blockサイズ、channel数を変え、処理時間・実行中動的確保・必要memory・遅延・checksumを記録する。各マイルストーンの数値条件は Baseline §2〜7。悪化した場合は原因を調査し、固定判定値の変更には根拠と承認を必要とする。

Application 実装の完了は、準備した設定から2ch入力を読み込み、異なるblock境界でも同じ出力・時刻・生成数を得られ、期待するfilter gain/alias suppression/SNRが測定できる状態。採用範囲の各検証・依存・計測が揃った時点で SG01〜SG06 を完了とする。GPU・音声デバイス実行は初期採用に含めないため、実機利用や real-time deadline の検証は別段階で扱う。

## 5. Advanced Candidates

SG01〜SG06 の完了後、利用側の必要条件と性能測定を基に再評価する。

| ID（候補） | 内容 | 再評価条件 |
|---|---|---|
| SGA01 | FIR 最適設計（Kaiser/equiripple） | pass/stop rippleとtransition widthから tap数を保証する必要 |
| SGA02 | Chebyshev I/II、elliptic、notch/peaking | Butterworth の次数または急峻性が不足した利用点 |
| SGA03 | Lanczos、可変 rate、multistage resampling | ratio上限やrate drift補償、テーブル容量の観測 |
| SGA04 | PSD/Welch・cross spectrum | 既存 STFT/FFT と窓・ENBW・one-sided scaling の照合 |
| SGA05 | Daubechies wavelet・多段境界 | 既存 Haar/DCT と係数・境界拡張・完全再構成を比較 |
| SGA06 | FFT overlap-add/save・partitioned convolution | 長いFIRの計測 crossover、frame latency、既存 FftPlan |
| SGA07 | SIMD、batched GPU FFT/convolution | CPU bottleneck、既存 Renderer/Compute/RHI と3 backend照合 |
| SGA08 | Audio/Animation/Ocean・画像への接続 | 実データ、所有権、rate/時刻、device callback と実時間条件が確定 |

## 6. SG00 実施記録

PR #575 マージ後の master で既存 Math/Signal、AudioService、プロジェクト登録、既存 Math テストを確認。Baseline で FIR/IIR、rational rate・境界・遅延・stream状態、Application、回帰・性能の契約を定義した。独立計算の予備値は Baseline §8 を参照。今回の差分は設計文書。SG01〜SG06 は承認後に実装・正式検証を行う。

## 7. SG01〜SG06 実施記録

基準 master 3214f4f14c165d84a03d3812ea233880b9544c5a（PR #576 マージ後）。ユーザーの一括承認により SG01〜SG06 を実施。製品実装・専用試験・登録・計測 script の検証対象 SHA は dce2014d47b976ec9ed6c581ad13844a355d8b04、SG02/05 追加試験と最終監査 SHA は 2460e6c7b8a7434b7678fa22f059a90338185acf。

| ID | 実装・結果 |
|---|---|
| SG01 | FIRDesign、FIRFilter。Blackman/Hann/Hamming/Rectangular、LP/HP/BP、周波数応答、因果 ring、群遅延、in-place |
| SG02 | Biquad、IIRDesign、SOSFilter。量子化後の Jury stability、Butterworth 2/4/6/8、DF-II-T、候補状態の成功時 commit |
| SG03 | RationalResamplerPlan、ResampleOffline。整数既約比、phase table、出力数、左右 zero padding、同率 identity fast path |
| SG04 | StreamingResampler、InterleavedSignalProcessor。有限 ring、consumed/produced/NeedOutput、Finish/Drain、各 channel の成功確認後に frame 単位 commit |
| SG05 | SignalProcessingPipeline。FIR/SOS と resampler を組み合わせ、2ch信号を処理。下流が消費した frame だけ上流 filter を commit。時刻・遅延とスケール付き RMS/gain 診断 |
| SG06 | 専用 script、CPU 5 suite、既存 Math 2 suite、性能計測、固定 SHA include audit、プロジェクト登録照合 |

Math/Signal の新規20ファイルは Raven.Foundation 所有。各 plan/processor は係数・state を所有し、caller の span を保持しない。固定レート mono の span entry は長さ任意のオフライン区間を受け付け、interleaved/streaming の Write は4096 frame 上限。可変rate Write は入力空でも保留出力が生成可能なら出力を進める。有限入力区間の count は ceil(NL/M)。FIR の256 sampleなどの block 内で見かけ上の出力時刻を移動させず、IIR と resampler の遅延の責務を区別する。

### 7.1 数値検証

SG00 Baseline の seed20261223、stream701〜706、固定入力と事前閾値を使用。MSVC x64 Debug/Release とも全専用 suite の failures=0。

| 129 tap Blackman, Fs=48000 | Guard pass gain の範囲 | 最大 stop gain |
|---|---:|---:|
| LP fc=6000 | .999967–1.00003 | .0000321840 |
| HP fc=6000 | .999977–1.00003 | .0000334310 |
| BP 5000–10000 | .999944–1.00020 | .0000391267 |

4097点の応答、対称性・zero phase、impulse、DC、Convolve と4096 sample の一致、float 設計を確認。N=3 では Blackman の両端が0となって HP/BP の設計が退化するため、3 tap の共通参照試験は Rectangular、129/4095は Blackman を使用した。129 tap の群遅延は64 samples（1.333333 ms at 48kHz）。Butterworth LP/HP の2/4/6/8次で4kHz gain .70710678（解析1/√2）。direct form I、impulse/DC/noise、20Hz/23900Hz の8次 double/float stress の有限性と設計時安定性を確認。

| Rate 変換 | 入力/評価周波数 | gain |
|---|---|---:|
| 48→16 kHz | 1k→1k | 1.00001 |
| 48→16 kHz | 10k→6k alias | .00000885657 |
| 32→48 kHz | 10k→10k | 1.00000 |
| 32→48 kHz | 10k→22k image | .0000212630 |
| 48→44.1 kHz | 18k→18k | .999894 |
| 48→44.1 kHz | 23.5k→20.6k alias | .0000113402 |

SG03 の48k→44.1k→48k、1kHz往復の interior RMS 1.33744e−7（許容.002）。4 rate比、同率、空・短入力、末端impulse/zero padding、独立 sinc 和、整数出力数・容量/overflow、floatを確認した。SG04 の 1/7/64/257/4096 block、出力容量0/1/13/257、2/8ch、Finish/Drain/Reset、無音ch隔離、失敗 frame の state/output 保持・再試行を検証。R=64 の ring は129入力 frames。

SG05 は48kHz、96,000入力 frames、2ch、16kHzへ32,000 output frames。端512 framesを除いた定常区間の結果。

| 経路・ch | 目的tone gain | alias gain（元の妨害toneを基準） | SNR改善 dB |
|---|---:|---:|---:|
| FIR ch0 | .999991 | 5.29009e−11 | 205.522 |
| FIR ch1 | .999994 | 2.67892e−11 | 211.392 |
| IIR ch0 | .999999 | 1.31676e−7 | 137.610 |
| IIR ch1 | 1.00001 | 3.27357e−8 | 149.700 |

ここで SNR は決定論的多音入力の目的tone fit に対する残差（倍精度・端除去）の診断値。一般音声に対する SNR 改善保証ではない。Gaussian σ=.05 の独立ノイズ fixture の実測入力RMS .0500984、FIR後 .0247243、IIR後 .0207022。線形分解誤差と block 分割時の offline 参照一致、RMS診断・Reset を確認。追加の位相試験は FIR の64 sample遅延、IIR の解析応答位相と比較し、4経路とも誤差の絶対値 2.49e−14 rad 以下（許容1e−6 rad）。

### 7.2 ビルド・回帰

Windows x64、MSVC toolset 14.44.35207、Intel Core i9-10900K。専用試験 /fp:precise、Debug /Od、Release /O2（既存 assert テスト /UNDEBUG）。

```powershell
& scripts/build-windows.ps1 -Configuration Debug -SkipBootstrap
& scripts/build-windows.ps1 -Configuration Release -SkipBootstrap
& scripts/test-windows-advanced-signal.ps1 -Configuration Debug
& scripts/test-windows-advanced-signal.ps1 -Configuration Release
```

Application 両構成 exit0、compiler/linker warning0。AdvancedSignalFIRTests、AdvancedSignalIIRTests、AdvancedSignalResamplerTests、AdvancedSignalStreamingTests、AdvancedSignalPipelineTests、AdvancedSignalBenchmarks、MathStage7Tests、MathExpansionPhase5Tests の計8対象/構成が成功、専用 script の compilation warning0。追加の SG02 極端cutoff impulse と SG05 位相試験は同一 MSVC flags で個別再コンパイル・実行し両構成 exit0、warning0（artifacts/advanced-signal/{Debug,Release}/sg-extra-{build,tests}.log）。ログは artifacts/advanced-signal/{Debug,Release}/{build,tests}.log および artifacts/logs/windows-application-{debug,release}-x64.log。

### 7.3 性能

seed20261223 stream706、100,000 samples/回×5、10,000 sample warmup。固定 rate は single sample state update、rational/pipeline は48,000 frames/回×5、10 block warmup。固定 rate の ns/sample（median/max）。

| 処理 | Debug | Release | 保持配列 bytes |
|---|---:|---:|---:|
| FIR 33 | 246.315 / 247.605 | 23.340 / 23.684 | 528 |
| FIR 129 | 884.330 / 906.301 | 94.428 / 94.735 | 2064 |
| FIR 513 | 3388.93 / 3402.78 | 403.768 / 407.882 | 8208 |
| FIR 4095 | 26343 / 26717.5 | 3293.26 / 3297.97 | 65520 |
| SOS 1 | 117.564 / 120.032 | 5.650 / 5.713 | 72 |
| SOS 2 | 181.300 / 182.281 | 8.882 / 9.787 | 144 |
| SOS 4 | 314.276 / 316.656 | 14.807 / 15.429 | 288 |

2ch block256 の rate/pipeline（ns/input frame median/max、Release output frame median）。

| 処理 | Debug input | Release input | Release ns/output |
|---|---:|---:|---:|
| 1/3 | 1293.54 / 1294.81 | 342.790 / 343.723 | 1028.37 |
| 3/2 | 4661.57 / 4673.49 | 1466.39 / 1488.40 | 977.592 |
| 147/160 | 2990.69 / 2995.91 | 900.367 / 901.442 | 979.991 |
| 160/147 | 3482.72 / 3524.76 | 1063.03 / 1065.45 | 976.652 |
| FIR pipeline 1/3 | 3669.60 / 3807.55 | 607.831 / 609.442 | 1823.49 |
| SOS pipeline 1/3 | 2318.43 / 2326.25 | 433.971 / 436.685 | 1301.91 |

1/3・2ch の Release block=1/64/256/1024/4096 の input median は401.038/343.908/342.790/342.644/342.569 ns。Release の準備時間は FIR 129 4.5 μs、4095 123.4 μs、SOS4 1.4 μs、1/3 resampler 4.5 μs、147/160=460.6 μs、160/147=519.6 μs。2ch resampler の保持配列は1/3=3096 B、3/2=5160 B、147/160=153768 B、160/147=167184 B（caller入出力を除く）。全固定step、rate、pipeline の処理区間の通常 operator new 計測は0。準備時 allocation、全mono/2ch、block、checksum、最大値は各構成 tests.log に記録。計測時の CPU 負荷による変動を含み、実時間 deadline は別の検証対象。

### 7.4 依存・残課題

```powershell
python scripts/audit-cs0-includes.py --commit 2460e6c7b8a7434b7678fa22f059a90338185acf --report artifacts/advanced-signal/sg06-include-audit.md --json artifacts/advanced-signal/sg06-include-audit.json
```

C/C++監査対象1618ファイル、7286 include、登録欠落0、不在登録0、Math→Physics0、Foundation→Runtime0、ProjectReference循環0。既存 HandlePool/WeakHandle のファイル循環1。新規 Math/Signal の include は Math/Signal と標準ライブラリ内。追加20ファイル、Items.props/.vcxproj.filters と structure.txt を照合。新規 API・CPU初期 Application の採用範囲を完了した。

実機音声 callback・AudioService/Animation/Ocean 接続、GPU、SIMD高速化、FFT overlap-add、動的係数更新、可変ratio は未実施。今回の長さ上限・率上限・固定LP/HP/BP・偶数Butterworthの範囲は Baseline に従う。後続は §5 の SGA01〜SGA08 と Phase 9 の採用点を再評価する。

## 8. Advanced Candidates 詳細実装計画（SGA00〜SGA08）

SGA00 の着手をユーザーが承認。基準 master ecd2b5156a1462feb770ffa92c3623dcffeab491（PR #577 マージ済み）。SG01〜SG06 の採用範囲・実測は §7。Advanced の数値契約、固定入力と閾値は [SGA00 Baseline](Raven_Advanced_Signal_SGA00_Baseline.md) を優先する。SGA01〜SGA08 は開始承認後に実装する。

### 8.1 既存資産と採用先

| 既存資産 | 再利用・追加方針 |
|---|---|
| Math/Signal/FIRDesign、FIRFilter、SignalResult | 既存 windowed sinc、係数順・ring・status。Kaiser と Remez の設計を追加し既存 processor を共用 |
| Math/Signal/Biquad、IIRDesign、SOSFilter | 既存 Butterworth、normalized SOS、IsStableBiquad、EvaluateSOSResponse、準備・state commit を再利用 |
| Math/Signal/RationalResampler、StreamingResampler、SignalProcessingPipeline | 既存 fixed rate、count、lookahead、左右zero padding、consumed/produced/Drainを維持。Lanczos と variable/multistage の仕様を追加 |
| Math/Signal/Fourier、FftPlan、FourierND | FftPlan は radix-2/Bluestein、real FFT と caller scratch、Scalar/Simd。STFT は対称窓・完全segment・無補正。Welch scaling と FFT convolution を追加 |
| Math/Signal/OrthonormalTransforms | Haar と DCT。既存係数順を確認し Daubechies DWT の境界・level・完全再構成を追加 |
| Math/Numerical/LinearAlgebra/DenseMatrix | 小規模 dense pivot solve。Remez の可変サイズの数値条件・workspaceと照合 |
| Math/SIMD/SimdConfig、FftPlan::HasSimd | 既存 SSE2 と force scalar、CPU feature検出を利用。重複FFT実装を増やさない |
| Renderer/Compute/GPUFourierTransform、GPUComputeResources、RHICompute、Assets/Shaders/Compute/FourierFft.comp | 現在の OpenGL in-place 1〜256 FFT、local128、shared vec2[256]、caller buffer・barrier。既存APIを維持し HLSL/SPIR-V と3backend、分割batch、spectral multiplyを追加 |
| Root/Tests/OpenGLComputeGPUIntegrationTests.cpp、GPUStochasticIntegrationTests.cpp、DenseSDFGPUIntegrationTests.cpp、UIFontTextureGPUIntegrationTests.cpp | GPU FFT の既存OpenGL試験、STA08 の3backend test runner、shader loader、timestamp、CPU照合と同期経路 |
| Animation/AnimationTrack.h、AnimationClip.h/.cpp | AnimationCurve は keyとStep/Linear、QuaternionはSlerp、端clamp。Clipはデータ所有、Animatorは再生状態を所有。SGA08は単一Transform Positionのoffline bakeを採用しRuntime Sampleで検証 |
| Audio/AudioService、Core/Application | Audio backend lifecycleは存在するがPCM callback公開契約がない。実音声接続は用途・device要件確定後の候補 |

### 8.2 実装順と責務

```mermaid
flowchart TD
    A[SGA00 設計] --> B[SGA01 高度 FIR]
    A --> C[SGA02 高度 IIR]
    B --> D[SGA03 Lanczos / variable / multistage]
    A --> E[SGA04 Welch / Cross Spectrum]
    A --> F[SGA05 Daubechies DWT]
    B --> G[SGA06 FFT convolution]
    E --> G
    G --> H[SGA07 SIMD / GPU FFT]
    D --> I[SGA08 Animation bake / 総合検証]
    C --> I
    F --> I
    H --> I
```

Motion bake は初期対象を単一 Transform の position に絞る。AnimationCurve / AnimationClip をRuntimeで評価し、DSPはFoundationのまま使用する。sample時刻・端clamp・中心整列・回転/scaleの所有を明示し既存再生入口へ出力する。GPU FFT は既存 Graphics RHI の所有・同期と shader load 経路に従う。SGA02 の特殊関数、SGA01 の反復解法は Foundation 内の設計時演算であり失敗を明示する。

### 8.3 マイルストーン対象・実装手順・完了条件

対象パスは Raven 配下基準（Root/Tests、scriptsはリポジトリ基準）。ファイル名は予定。各マイルストーン開始前に対象・目的・実行するビルド/テスト・リスクと完了条件を提示する。

| ID | 対象ファイル（予定） | 実装順序 | 完了条件・リスク |
|---|---|---|---|
| SGA00 | 本書、Raven_Advanced_Signal_SGA00_Baseline.md、Master Roadmap | 最新master/既存API・依存・数値契約→固定fixture→文書照合 | 文書PR、C++・GPU実測は未実施 |
| SGA01 | Math/Signal/KaiserFIRDesign.h/.inl、EquirippleFIRDesign.h/.inl、Root/Tests/AdvancedSignalOptimalFIRTests.cpp | I0/β/次数推定→window/検証→Remez exchange・alternation診断→既存FIRFilter | Baseline §2、pass/stop指定、固定grid、交互性・失敗、既存FIR回帰。条件悪化、狭い遷移域、収束 |
| SGA02 | Math/Signal/AdvancedIIRDesign.h/.inl、EllipticPrototype.h/.inl（必要な特殊関数）、Root/Tests/AdvancedSignalIIRDesignTests.cpp | Chebyshev ZPK→elliptic degree/AGM/Jacobi→prewarp/BLT→SOS→notch/peaking | §3、解析応答・pole・gain・stress、float。共役pair、極近接、特殊関数反復、量子化 |
| SGA03 | Math/Signal/LanczosResampler.h/.inl、VariableRateResampler.h/.inl、MultistageResampler.h/.inl、Root/Tests/AdvancedSignalRateTests.cpp | fixed kernel→整数phase→variable scheduleとbound→multistage count/trim→既存stream契約 | §4、alias/image、時刻、部分出力、chunk不変。phase wrap、cutoff、累積時刻overflow、段間余剰 |
| SGA04 | Math/Signal/SpectralEstimation.h/.inl、Root/Tests/AdvancedSignalSpectralTests.cpp | prepared segment FFT→one-sided PSD→Welch→cross phase/coherence→独立参照 | §5、Parseval、ENBW、DC/Nyquist/odd、Gaussian power、zero-energy。窓補正、共役向き、単位 |
| SGA05 | Math/Signal/WaveletTransform.h/.inl、Root/Tests/AdvancedSignalWaveletTests.cpp | db2/db4 QMF→periodic level→transpose inverse→係数順/energy→denoise実験 | §6、完全再構成、境界、Haar回帰、float。係数向き、level長、位相・周期端 |
| SGA06 | Math/Signal/FFTConvolution.h/.inl、OverlapConvolution.h/.inl、PartitionedConvolution.h/.inl、Root/Tests/AdvancedSignalConvolutionTests.cpp | FFT full→OLA/OLS→uniform partitions→bounded stream/drain→direct参照・latency | §7、全長・末尾・chunk、長いFIR性能、確保0。padding、inverse正規化、overlap、spectrum history |
| SGA07 | Math/Signal/BatchedFft.h/.inl、Renderer/Compute/GPUFourierTransform.h/.cpp、GPUFFTConvolution.h/.cpp、Assets/Shaders/Compute/FourierFft.comp/.hlsl、FourierMultiply.comp/.hlsl、Root/Tests/AdvancedSignalBatchedFftTests.cpp、GPUSignalIntegrationTests.cpp、AdvancedSignalAdvancedBenchmarks.cpp、既存GPU runner/測定script | CPU batch/Scalar/Simd→既存 GPU FFT portable shader→split dispatch→FFT multiply/IFFT→3backend readback/計測 | §8、CPU/GPU数値、実機3backend、capacity/障害・寿命、CPU fallback。shared sync、layout、実機driver、転送費用 |
| SGA08 | Animation/AnimationSignalBake.h/.cpp、Root/Tests/AnimationSignalBakeIntegrationTests.cpp、既存GPU/Runtime test runner・scripts/test-windows-advanced-signal.ps1、実績・Master Roadmap記録 | clip source評価→端padding・DSP→target時刻key生成→Runtime Sample→Animation/Scene回帰→全体検証・監査 | §9〜10、61keys、alias、位置・端時刻、rotation/scale、source保持、実測。float時刻、Step、duration、既存clip所有 |

追加 Math は Raven.Foundation.Items.props/.vcxproj.filters の Raven\Math、Graphics は Raven.Graphics.Items.props/.vcxproj.filters の Compute、Animation は Raven.Runtime.Items.props/.vcxproj.filters の Animation の既存 filter。Shader・GPU/Runtime 統合test は Root.vcxproj/.filters の既存 test 条件に登録する。structure.txt を実ファイルと同時に更新。CPU script は SGA01 から順次 suite を登録する。GPU script は SGA07 で3backend と Shader 生成、SGA08 で採用ApplicationのCPU/Runtime試験を追加する。

### 8.4 ビルド・終了条件

SGA01〜SGA06 は MSVC x64 Application Debug/Release incremental build と専用CPU suite、既存SG01〜SG06・MathStage7/MathExpansionPhase5 回帰。SGA07 は Scalar/Simd・force scalarの追加検証、GPU統合runner Debug/Release、OpenGL/Vulkan/DX12の実機、既存Compute/SG/STA08回帰と性能。SGA08 はRuntimeのAnimation Clip/Curve/Scene関連回帰、SGA01〜SGA07の採用範囲、CPU/GPU実績と固定SHA依存監査をまとめる。性能条件と未検証時の扱いは Baseline §10。閾値の変更は根拠と承認を得る。PRに結果・差分対象・既知リスクを残し、採用範囲完了後に Phase 9 を再評価する。

### 8.5 SGA00 実施記録

PR #577 マージ後の master で既存 DSP、GPUFourierTransform、AnimationCurve/AnimationClip、AudioService、テスト登録を確認し、本節と SGA00 Baseline に詳細方針を定義した。Kaiserの次数推定とdense grid、db4係数の直交性を独立予備計算で照合（Baseline §11）。今回の変更は設計文書。正式C++・GPU実機試験、数値確認、性能測定は各実装時に行う。

## 9. SGA01〜SGA08 実施記録

実装・測定の基準コミットは `adb38c3d9de6489d3c60c9f0ff02dbd39b0b6e07`。SGA00（PR #578）の master を起点とした一括実装。既存 Math/Signal、FftPlan、Graphics RHI、AnimationClip/Curve の契約を利用した。

| ID | 実装・主要検証結果 |
|---|---|
| SGA01 | Kaiser FIR と Remez equiripple LP/HP/BP 設計。63 tap の pass偏差 .00134667、stop .000937839。狭帯域487 tap は .0000938441/.0000991293。Remez は7/9/10反復、独立応答のpeak .00120519/.00117739/.000936088 |
| SGA02 | Chebyshev I/II・elliptic LP/HP、notch/peaking、SOS設計。Rp1 dB の pass最小 .891251、Rs40 dB の stop最大 .01。ellipticの4/6次、Chebyshev独立多項式、float stressを確認 |
| SGA03 | Lanczos、Q32.32 variable rate、multistage。48→16 kHz の alias .000627331、variable rate の出力47521、RMS 1.48155e-7、chunk/backpressure一致 |
| SGA04 | periodogram、Welch、cross spectrum/coherence。白色雑音power .251527（期待 .25）、511 segment、ENBW 6.02353 Hz、独立列coherence .00313593。DC/Nyquist/oddとcross phaseを確認 |
| SGA05 | Haar/db2/db4 periodic DWT、caller scratch、転置逆変換。db4 N4096 RMS約5.99e-16、db2約7.66e-16、denoise RMS .0997346→.0321561 |
| SGA06 | offline FFT、OLA/OLS/uniform partitioned streaming、drain。直接和との誤差≤1.6e-15（M1/33/129/513/4095）。M16384/65536 のRMS 7.14e-18/3.25e-18。処理中確保0 |
| SGA07 | BatchedFft、既存 Scalar/Simd、GLSL/HLSL FFTとGPU畳み込み、OpenGL/Vulkan/DX12、分割dispatch。N256 batch4096 FFT相対RMS約2.66e-7、逆変換RMS約2.25e-7、畳み込み相対RMS 5.48e-7〜5.53e-7 |
| SGA08 | AnimationSignalBake。120→30 Hzで241→61 keys、位置RMS 8.52324e-5、最大 .000163158、gain 1.00016、alias 7.73753e-6、位相誤差3.22e-16 rad。Runtime Sample、端、線形、duration0、Step拒否、rotation/scaleおよびsource保持を確認 |

### 9.1 ビルド・テスト・依存

環境 Windows x64、Intel Core i9-10900K、MSVC 14.51.36231（CPU専用suite）、RTX 3080 driver 32.0.16.1060、Vulkan SDK 1.4.357.0。

| 検証 | Debug | Release |
|---|---|---|
| scripts/build-windows.ps1 -SkipBootstrap | exit 0 | exit 0 |
| scripts/test-windows-advanced-signal.ps1（新規7 suite・benchmark・既存8 suite・force scalar） | 17/17 | 17/17 |
| scripts/test-windows-gpu.ps1 -SkipBootstrap（既存UI/Compute/STA08、SGA07、Animation） | exit 0 | exit 0 |
| 最終 GPU runner の Animation、3backend compute/reduction 追加回帰 | 7/7 | 7/7 |
| 最終 FIR suite 再ビルド・実行 | exit 0 | exit 0 |

Applicationビルドは両構成warning 0。途中のテスト変数shadowingとfloat変換warningを修正し最終対象再ビルドwarning 0。Debug GPU初回のLNK4098は最終incremental runnerビルドで再現せずwarning 0。Applicationビルド後の差分は参照されない新規転送用ヘッダの削除・登録整理のみ。固定SHA include audit は1646 C/C++ファイル、7333 include、97 conditional、missing/unregistered 0、Math→Physics 0、Foundation→Runtime 0、ProjectReference循環0。既存 HandlePool/WeakHandle ファイル循環1。追加31 Ravenファイルをstructure.txt、実ファイル、Items.props/Root.vcxprojとfiltersに照合済み。

### 9.2 CPU 性能

Release、seed 20261224 stream860、各workloadを1回warmupして5試行（Baselineの10000 sample/10 block固定warmupとは異なる）。単位 μs、各行はmedian/max。設計時確保は許容し、prepared処理の確保を別測定した。

| workload | median | max |
|---|---:|---:|
| Kaiser design | 4012.8 | 4060.6 |
| Remez design | 722.7 | 732 |
| Elliptic design | 20.1 | 20.4 |
| Lanczos N48000 1/3 | 1486.7 | 1492.4 |
| Welch N256 / N1024 | 1345.2 / 1597.9 | 1389.6 / 1609.6 |
| DWT N256 / 4096 / 65536 | 11.5 / 182.3 / 2958.2 | 11.7 / 183.3 / 2970 |
| Partitioned M33 / 513 / 4095 | 2324.7 / 2471.6 / 3444.7 | 2344.1 / 2503.5 / 3469.5 |
| Partitioned M16384 / 65536 | 8087.7 / 40278.4 | 8095.9 / 40528.8 |
| FFT N256×256 Scalar / Simd | 594.3 / 469.9 | 598.9 / 472.2 |
| FFT N256×4096 Scalar / Simd | 9960.6 / 7728.1 | 10018 / 7981.2 |
| FFT N1024×256 Scalar / Simd | 2803.6 / 2163.4 | 2844.9 / 2182.8 |
| FFT N1024×4096 Scalar / Simd | 48185.8 / 38237.2 | 48665.6 / 38372.9 |

Lanczos、DWT、partitioned は5試行のprepared処理確保0。Welchは呼出し準備・結果を含め5試行40回確保、segmentごとの確保0。Animation bake の追加試験はRelease 70.5 μs、Debug 907.6 μs。CPU FFTはforwardのみ。

### 9.3 GPU 性能

同じ固定SHAのclean worktreeで `scripts/measure-windows-gpu-compute.ps1 -SignalOnly -Repeats 1` を実施。N256、warmup5、30試行、forward+inverse pair。GPU timestamp median/p95、CPU記録時間、完了込み時間の単位はμs。readback列の1は全出力取得。readback bytesは30試行の総量（256/4096/65536 batchでそれぞれ15728640/251658240/4026531840 bytes）。CPU forward単独との直接速度比は算出しない。

| backend | batch | readback | GPU median | GPU p95 | CPU record | complete |
|---|---:|---:|---:|---:|---:|---:|
| opengl | 256 | 0 | 15.36 | 16.384 | 87.8 | 17675.2 |
| opengl | 256 | 1 | 16.384 | 17.408 | 127.1 | 14196.6 |
| opengl | 4096 | 0 | 729.088 | 812.032 | 140.6 | 25062 |
| opengl | 4096 | 1 | 714.752 | 736.256 | 77.4 | 30528 |
| opengl | 65536 | 0 | 12952.6 | 13884.4 | 66.4 | 18222.6 |
| opengl | 65536 | 1 | 1112.06 | 1747.97 | 56.1 | 66341.2 |
| vulkan | 256 | 0 | 134.688 | 136.96 | 15.7 | 10722.5 |
| vulkan | 256 | 1 | 136.256 | 147.744 | 17.9 | 8614 |
| vulkan | 4096 | 0 | 5644.29 | 5914.02 | 15.6 | 11267.9 |
| vulkan | 4096 | 1 | 5425.34 | 5852.48 | 20.4 | 38287.8 |
| vulkan | 65536 | 0 | 94618.1 | 95535.4 | 20 | 102260 |
| vulkan | 65536 | 1 | 95775.4 | 99674.3 | 21.2 | 548214 |
| dx12 | 256 | 0 | 17.408 | 18.432 | 68 | 16568.5 |
| dx12 | 256 | 1 | 18.432 | 18.432 | 70.4 | 16482.7 |
| dx12 | 4096 | 0 | 88.064 | 89.088 | 99.8 | 16637 |
| dx12 | 4096 | 1 | 237.568 | 754.688 | 96.1 | 16158.3 |
| dx12 | 65536 | 0 | 3080.19 | 3172.35 | 148.6 | 16775.5 |
| dx12 | 65536 | 1 | 11558.9 | 11711.5 | 98.2 | 81995 |

完了込み時間・GPU timestampは同期、readback、driverの影響を含む実機観測。特にOpenGLの65536 batchはreadback有無でGPU timestampが大きく異なるため、単一測定から一般的な優劣を決めない。GPU FFT/convolutionの対象adapterは今回のRTX 3080のみ。

### 9.4 実装範囲と追加検証事項

- Lanczosとmultistageはprepared offline、variable-rateは事前定義した有限schedule。任意のlive rate変更は今後の候補。
- Welchは呼出しごとの準備と結果確保を伴う。DWTの境界はperiodic。
- OLA/OLS/partitionedは共通のStreamingFFTConvolutionで提供。GPU畳み込みは長さ256以下の独立circular FFT（linearはcallerがzero pad）。長いpartitionedのGPU化は今後の候補。
- Animationの対象は単一Transform positionのoffline bake。実音声deviceやOceanへの接続は対象外。
- 専用suiteおよび既存回帰は合格した。Baselineに列挙した全パラメータ組合せ・最大長/floatストレスの網羅、全CPU計測条件、GPUの分割/非分割bitwise比較、人工的なGPU allocation/Record失敗注入、他adapter、Scene実行全体のlifecycleは未検証。分割dispatchはmaxGroups=7でCPU参照との数値一致を確認した。
- 生ログはローカルの artifacts/advanced-signal/{Debug,Release}/、sga08-regression/、sga07-gpu-final/（signal.csv、metadata.json、3backend log）、artifacts/logs/windows-application-*.log、windows-gpu-tests-*.log、artifacts/advanced-signal/sga08-include-audit.{md,json} に保存。metadataに実行ファイルとshader SHA256を記録した。

次はPhase 9の対象用途・契約・既存Math基盤を再評価する。
