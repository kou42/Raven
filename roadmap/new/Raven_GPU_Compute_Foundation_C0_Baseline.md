# Raven GPU Compute Foundation C0

## 既存実装

| 対象 | 確認箇所と再利用方針 |
|---|---|
| 共通 API | `Renderer/RHI/RHICompute.h` と `RHIDevice.h` が Capability、Pipeline、Encoder、Readback、Timestamp を定義する。Explicit の完了通知と参照保持は `RHIExplicitComputeFrame` に集約されている。 |
| OpenGL | `Platform/OpenGL/RHI/OpenGLCompute.cpp` が現在の Context 上で GLSL をリンクし、直ちに GL コマンドを発行する。 |
| Vulkan | `Platform/Vulkan/VulkanCompute.cpp` が SPIR-V から Pipeline を作り、Compute 対応の Graphics Queue に記録する。 |
| DirectX 12 | `Platform/DirectX12/DX12Compute.cpp` が Bytecode から Pipeline を作り、Scene の Direct Queue に記録する。 |
| Shader | OpenGL Smoke はテスト内の GLSL、Vulkan Smoke は `Root/Tests/ComputeShaders/Smoke.{comp,vert,frag}` を glslc でコンパイルし、DX12 Smoke は `Smoke.hlsl` の CSMain、VSMain、PSMain を DXC でコンパイルする。Explicit Smoke は `Root/Tests/x64/ComputeShaders` の成果物を読む。Scene 用 Shader の MSBuild ターゲットは `Root/Root/Root.vcxproj` にある。 |
| GPU テスト | `OpenGLComputeGPUIntegrationTests.cpp` と `UIFontTextureGPUIntegrationTests.cpp` に Compute Smoke がある。Dense／Sparse SDF は別ケースで検証する。 |
| 利用箇所 | `Application` と `SceneGame` が Compute の入口を提供する。OpenGL の `GPUSPH` と `GPUGridFluid`、`DenseSDF` と `SparseSDF` が演算を記録する。 |

`GPUSPH.comp` に CFL 用 Workgroup 最大値集計、整数 Atomic によるセル集計・配置、64 セル単位の局所 Exclusive Scan と 1 Invocation でのブロック Prefix 計算がある。これらは流体データのレイアウトと実行順に依存する。調査対象の RHI、Physics、Shader には独立した共通 Reduction、Scan、Compaction、Radix Sort、Histogram の API は見つからなかった。

GPU 物理 M1 の既存計測では、RTX 3080 の OpenGL Release x64 で均一 5,120 粒子の Linked Cell が中央値 0.562 ms、p95 0.899 ms、AoSoA が 0.408 ms、0.412 ms だった。疎な 64 粒子では Linked Cell 0.037 ms、AoSoA 0.047 ms（中央値）だった。C3 で Scan を共通化する際は、局所 Scan だけでなく、ブロック Prefix、Scatter、後続の近傍探索まで含めて比較する。[GPU 物理 M1 の計測条件と結果](Raven_GPU_Physics_Optimization_Roadmap.md#m1の検証結果と採用方針)

## Capability

| 機能 | OpenGL | Vulkan | DirectX 12 |
|---|---|---|---|
| Compute の前提 | 現在の GL 4.3 Context とロード済みの関数 | 有効な Device と Compute を実行できる Graphics Queue Family | 有効な D3D12 Device |
| Group 数、Local Size、Invocation | ドライバー問い合わせ | 物理デバイスの limits | Group 数各軸 65535、Local Size 最大 1024×1024×64（各軸別）、総数最大 1024 |
| Storage Buffer | SSBO の Binding 上限・Block サイズを問い合わせ | Stage の Storage Buffer 上限と 8 の小さい方、`maxStorageBufferRange` | 8 slots、4 バイト単位。RHI の上限は UINT 最大値 |
| R32F Storage 3D Image | Image Unit 数と 3D Texture サイズを問い合わせ | Sampled／Storage 用途の R32_SFLOAT 形式を照会。Stage 上限と 8 の小さい方 | R32_FLOAT の 3D Texture、Sample、Typed UAV Load／Store を照会。対応時 8 slots |
| 整数 Atomic／Shared Memory | GLSL の機能。GPUSPH で使用 | GLSL／SPIR-V の機能。追加型の Atomic は Device Feature に依存 | HLSL の整数 Interlocked／groupshared。追加型は Shader Model と Feature に依存 |
| Timestamp | GL Timer Query | Graphics Queue の timestampValidBits が非ゼロの場合。timestampPeriod で ns に変換 | Queue の Timestamp Frequency が取得できる場合 |
| 間接 Dispatch／Draw | 共通 RHI 経路なし | 共通 RHI 経路なし | 共通 RHI 経路なし |
| Subgroup／Wave | 共通 Capability なし | 共通 Capability なし | 共通 Capability なし |

Atomic の型、Workgroup Shared Memory サイズ、Subgroup の対応は現行の `RHIComputeCapabilities` から取得できない。共通アルゴリズムが必要とする条件に合わせて照会を追加し、Shader の Pipeline 作成と実行で確認する。間接実行を追加する際は、引数 Buffer の Usage・Alignment、Compute 書き込みから Indirect への可視性と状態遷移を RHI に追加する。頂点・インデックス入力に転用する場合も用途ごとの同期契約が必要になる。

## 記録、可視性、寿命

- Pipeline の Local Size、Binding Slot、型、アクセスを Shader と一致させる。Dispatch は Group 数を指定する。呼び出し側で切り上げ、Shader で端数を境界チェックする。0 Group は拒否される。戻り値の成功はコマンド発行または記録の成功を示す。
- Pipeline と Storage の共用範囲は生成元 Encoder／Device の契約に従う。C1 のキャッシュキーと Scratch の再利用判定には生成元の識別と GPU 完了状態の両方が必要になる。Storage Buffer は全体を Binding する。
- Producer の後に、次のアクセスに対応する `Barrier(Storage)`、`Barrier(TextureSampling)`、`Barrier(BufferReadback)` を置く。Dispatch、Barrier、Readback は Graphics Pass の外で呼ぶ。OpenGL は Consumer ごとの Memory Barrier、Vulkan は Stage／Access と Image Layout、DX12 は UAV Barrier と用途に応じた Resource State を扱う。Vulkan／DX12 の Buffer Readback 用同期は Readback 側が記録する。
- `RequestBufferReadback` は Buffer 範囲を指定し、Ticket を返す。CPU 側では `Poll` が Ready のときだけ出力を読む。Pending は CPU 出力を変更しない。Failed は異常終了として扱う。Readback は検証または CPU が必要とする結果に限定する。
- OpenGL のハンドル操作・解放は生成元の Context が current の間に行う。Encoder、Pipeline、Resource、Timestamp と Readback Ticket を Context 破棄前に解放する。
- Vulkan／DX12 は Resource を準備し、`QueueFrame` で次の Scene Frame の描画前に Recorder を予約する。Recorder が後で実行されるため、必要な参照を値で Capture する。Context は記録済みリソースを Frame Slot の GPU 完了まで保持する。Scene の切り替えと Frame の GPU 完了は別のイベントであり、参照を保持することと Buffer を上書きして安全なことも別の条件である。Encoder 自体は Scene Context の参照を持つため、呼び出し側でも Context の生存期間を守る。
- `MeasureGpuWork` は計測能力のない環境でも処理を記録できる。Timestamp が得られた場合は GPU を待機させず `Poll` し、Ready 時だけ ns を採用する。Explicit Backend では Frame の完了処理によって結果が公開される。

## 基準計測の見方

Compute Smoke は 19 要素を Local Size 8、3 Group で処理する。CPU 参照と全要素を比較し、Storage Barrier、3D Image の描画サンプリング、Readback、統計を検証する。Explicit は 3 Dispatch を 2 Frame、GL は 2 Dispatch を 1 回記録する。これは回帰確認用のサンプルであり、異なる処理量や提出モデルを持つ Backend の性能順位には使用しない。

GPU 時間は `MeasureGpuWork`、CPU 記録時間は Recorder 内の `steady_clock`、Readback はコピー要求から Ready 観測までを別々に記録する。Readback と描画用 Barrier は GPU 計測の外に置く。統計のバイト数は論理ペイロードであり、実際の VRAM 配置量は表さない。OpenGL の `RHIComputeCpuTimings` は個別 API 呼び出しの追加診断に使える。Explicit では同じ詳細カウンターが提供されていない。

最初の Dispatch に付随する初期 Upload や状態遷移は測定に含まれうる。Explicit の Readback 観測時間には既存テストの描画と Frame 完了確認も含まれる。性能比較では Warmup 後に同じ演算・同じ Dispatch 数を計測し、GPU 時間、CPU 記録時間、Readback 観測時間を独立に集計する。

リポジトリルートで SDF ロードマップの Phase 04〜06 に従ってテスト Shader を生成し、`scripts/build-windows.ps1 -RavenUIGPUTest` でビルドする。実行時は `Root/Root` を作業ディレクトリにし、`../x64/<構成>/RavenUIGPUTests.exe` に `--opengl-compute`、`--vulkan-compute`、`--dx12-compute`、または `--dense-sdf=<backend>`／`--sparse-sdf=<backend>` を指定する。SDF の Backend 名には `opengl`、`vulkan`、`dx12` を使う。 [Shader 生成と Validation の設定](../proceed/RHI_COMPUTE_SDF_ROADMAP.md#phase-04--directx-12--vulkan-compute)

## 実機検証（2026-12-01）

- 基点 `d0b8277d`。Windows x64、RTX 3080、NVIDIA 610.60、OpenGL 4.3、Vulkan SDK 1.4.357.0、MSVC v143。
- 変更前後とも Debug／Release でビルド成功。各構成で OpenGL、Vulkan、DX12 の Compute Smoke、Dense SDF、Sparse SDF がすべて終了コード 0（各9件）。Smoke は固定入力の整数19要素を CPU 参照と完全一致で検証した。
- Debug の DX12 GPU-Based Validation と Vulkan Validation のログにエラーはなかった。Vulkan Loader は重複する Epic Online Services Overlay Layer の警告を出した。
- Debug の差分ビルドは警告 0 件。Release の差分ビルドでは既存ライブラリの PDB 型レコードに関する LNK4020 が 70 件あり、リンクと GPU テストは成功した。`RavenGenerateLinkDebugInformation=false` と `LinkIncremental=false` を指定した再リンクでは警告 0 件で、GPU テスト9件も再度通過した。

以下は変更後の既定リンク設定で取得した Smoke の1実行分。各時間は µs。OpenGL は2 Dispatch、Vulkan と DX12 は2 Frame 合計6 Dispatch。

| 構成 | Backend | GPU | CPU 記録 | Readback 観測 | Readback bytes |
|---|---|---:|---:|---:|---:|
| Debug | OpenGL | 20.480 | 319.7 | 166.8 | 76 |
| Debug | Vulkan | 17.856 | 525.8 | 18405.5 | 152 |
| Debug | DX12 | 58.016 | 57396.4 | 53781.6 | 152 |
| Release | OpenGL | 19.456 | 225.9 | 149.5 | 76 |
| Release | Vulkan | 15.264 | 84.0 | 15379.7 | 152 |
| Release | DX12 | 20.480 | 627.1 | 7650.1 | 152 |

実測範囲は上記 GPU とドライバーの Smoke／SDF。追加の Atomic 型、Shared Memory の上限、Subgroup、Indirect は、利用する後続フェーズで個別に検証する。
