# Raven Advanced Signal Roadmap — Phase 8

SG00 はユーザー承認済み。Phase 7 Advanced の PR #575 マージ後 master bfa3413b2b7d1a9d9492e9a79b70c9a5f0152422 を調査基準とする。[Master Roadmap](Raven_Computational_Science_Roadmap.md) の Phase 8 と CS0 の採用方針に従う。API契約・数式・固定入力・事前閾値は [SG00 Baseline](Raven_Advanced_Signal_SG00_Baseline.md) を優先する。SG01〜SG06 の実装は開始承認後に行う。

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
