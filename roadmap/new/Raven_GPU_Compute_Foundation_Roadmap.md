# Raven GPU Compute Foundation Roadmap

- 対象: kou42/Raven
- 作成日: 2026-11-30
- 状態: C0〜C8 完了。C9 の計測・検証と残課題は第14節。
- 関連: `roadmap/new/Raven_GPU_Physics_Optimization_Roadmap.md`、`roadmap/proceed/RHI_COMPUTE_SDF_ROADMAP.md`

## 1. 目的

GPU物理演算で必要になる並列アルゴリズムを、Animation、Rendering、Procedural Generation、画像処理でも再利用できる共通基盤として整備する。GPU常駐を基本とし、CPUへの全量Readbackや不要な同期を避ける。既存RHIを再利用し、実際の利用箇所から段階的に汎用化する。

## 2. 現状と課題

2026-11-30時点のmasterの `Renderer/RHI/RHICompute.h` と関連コード検索を確認した。

| 既存機能 | 内容 |
|---|---|
| RHIComputeCapabilities | Group数、LocalSize、Invocation数、Storage Slot・容量制限 |
| RHIComputePipelineSpecification | OpenGL GLSL、Vulkan SPIR-V、DirectX12 Bytecode、Binding Layout |
| RHIComputeCommandEncoder | Pipeline/Storage Buffer/3D Image生成、Dispatch、Barrier、Readback |
| RHIComputeTimestamp | 非同期PollによるGPU時間取得 |
| RHIComputeStatistics / CpuTimings | Dispatch、生成、Readback、Descriptor、CPU呼び出し時間 |
| QueueFrame / RHIComputeFrameWork | Explicit Backendの描画前記録と完了までの寿命管理 |
| GPUSPH / GPUGridFluid / DenseSDF / SparseSDF | 既存Compute利用箇所 |

現行ヘッダのBarrier consumerはStorage、TextureSampling、BufferReadback。Indirect Command、Vertex/Index入力などの追加用途はBackendごとの必要性を確認する。共通APIの存在は全Backendでの動作保証を意味しない。汎用アルゴリズムの既存実装有無はC0で全体調査する。

## 3. アーキテクチャ

```text
Physics / Animation / Rendering / Procedural / PostProcess
                         |
               GPU Parallel Algorithms
       Reduction / Scan / Compaction / Radix Sort
                         |
           Compute Resource / Scratch Management
                         |
                   RHI Compute
                         |
              OpenGL / Vulkan / DirectX12
```

RHIはリソース・コマンド・同期の抽象化、Compute層はアルゴリズムと一時領域の管理、各Subsystemはデータの意味と実行順序を担当する。Physics固有の粒子型を共通Compute層へ持ち込まない。

## 4. マイルストーン

| Phase | 内容 | 依存 | 概算 |
|---|---|---|---|
| C0 | RHI Compute現状調査・契約整理 | なし | 1–2週 |
| C1 | Pipeline・Scratch Buffer管理 | C0 | 1–2週 |
| C2 | Parallel Reduction | C1 | 1–2週 |
| C3 | Prefix Sum / Scan | C1 | 2–3週 |
| C4 | Stream Compaction | C3 | 1–2週 |
| C5 | Radix Sort | C3 | 2–4週 |
| C6 | Histogram | C1 | 1–2週 |
| C7 | Spatial Hash / Uniform Grid | C3、必要に応じC5/C6 | 2–3週 |
| C8 | Indirect Dispatch / Draw | C0、C4 | 2–4週 |
| C9 | Backend横断・性能最適化 | C1–C8 | 2–4週 |

逐次実施の概算15–28週。実測・既存機能の再利用範囲により改訂する。C6はC5で必要なら前倒し。C7のCount–Scan–Scatter方式にRadix Sortは必須ではない。

## 5. C0 — RHI Compute基盤の整理

- [x] C0-1: RHI、Backend実装、Shaderビルド、既存GPUテスト、Compute利用箇所を棚卸しする。
- [x] C0-2: Backend別Capability表を作る。Storage、Atomic、Shared Memory、Timestamp、Indirect、Subgroup等の対応と制限を確認する。
- [x] C0-3: Dispatch、Barrier、Readback、QueueFrame、Context/Device寿命の契約を文書化する。
- [x] C0-4: CPU/GPU計測を分離し、既存Timestamp/Statisticsを再利用する。非同期Pollを基本とする。
- [x] C0-5: 共通テスト用のCPU参照実装とGPU実行ハーネスを整備する。

完了条件: 対応Backend・未対応機能・必要なRHI変更が明確で、既存GPUテストを壊さず基準計測できる。

[C0 の調査結果、同期契約、検証手順と基準計測](Raven_GPU_Compute_Foundation_C0_Baseline.md)

## 6. C1 — Resource / Scratch管理

- [x] C1-1: Pipelineの再利用キー（Shader、LocalSize、Layout、Backend、Device）を定義する。
- [x] C1-2: Scratch必要サイズ照会、容量拡張、アラインメント、整数オーバーフロー検査を実装する。
- [x] C1-3: GPU完了前の一時Buffer再利用を禁止する。Frame/Fenceに対応した寿命管理を行う。
- [x] C1-4: 同時利用、別Encoder/Device、失敗時の解放を検証する。既存RHIリソース管理と重複させない。
- [x] C1-5: 定常実行でPipeline/Bufferの再生成を避け、統計で確認する。

完了条件: ウォームアップ後の同容量反復で不要な生成がなく、複数のCompute処理が安全にScratchを利用できる。

### C1 の利用契約

- `GPUComputeResources` を Encoder ごとに用意し、同じ Encoder を使う処理に共有する。Pipeline のキーは Shader ソース／バイナリと Entry Point、Local Size、順序付き Binding Layout を含む Specification 全体。Backend と Device の境界は生成元 Encoder の所有権で表す。
- 記録前に `QueryScratchBytes(要素数, ストライド, アラインメント)` で必要容量を照会し、`AcquireScratch` で Storage Buffer 全体を借りる。丸め後の容量が上限を超えた場合や積が表現できない場合は取得に失敗する。貸し出し先が初回の読み取り前に必要な範囲を書き込む。
- 最後の Dispatch／Readback を記録した直後に `RetireScratch` で返却する。Explicit Backend では Recorder 内で既存 Frame 完了通知を登録し、OpenGL は当該 Context で Fence を挿入する。準備時に非同期で完了を確認し、利用側の参照が解放された Buffer を再利用する。GPU 用の Barrier は引き続き処理側が発行する。
- 処理の中断時は `DiscardScratch` で貸し出しを破棄する。新しい Buffer の確保に失敗した場合は前の容量を保持する。Encoder と同じスレッド／Context で管理し、Context の破棄前に解放する。プールは同時貸し出し数に応じて拡張し、管理クラスの寿命まで空き容量を保持する。

### C1 の検証（2026-12-01）

- RTX 3080、NVIDIA 610.60、Vulkan SDK 1.4.357.0。C0 に記載の手順で Smoke Shader を再生成し、Debug／Release x64 の GPU 統合テストをビルドした。C0 の PDB 回避設定を使用し、最終ビルドの警告は Debug で LNK4075／LNK4098 の2件、Release で0件。
- 3 Backend の Compute Smoke、Dense SDF、Sparse SDF は両構成で各9件すべて成功。Debug の DX12 GPU-Based Validation、Vulkan Validation ログのエラーは0件。
- Smoke は Shader が書き込んだ Scratch の整数19要素を確認した。初回後に同容量を再取得し、Pipeline／Buffer の生成数が増えず、別 Encoder の Scratch を Dispatch が拒否することも各 Backend で確認した。
- テスト用 Encoder で完了待ち中の再取得、容量拡張時の確保失敗、Frame 完了失敗、完了通知取得失敗、容量超過とオーバーフローを確認した。Device の分離は Encoder による所有権境界で保証し、実機の分離テストは同一物理 GPU 上の別 Encoder まで実施した。

## 7. C2 — Parallel Reduction

- [x] C2-1: uint32のSum/Min/Max、floatのSum/Min/Maxから必要な型を実装する。
- [x] C2-2: Workgroup内Reductionと複数Groupの階層Reductionを実装する。
- [x] C2-3: 空入力、端数、NaN/Inf、整数オーバーフロー、浮動小数点の丸め方針を定義する。
- [x] C2-4: SPH CFL最大速度・加速度集計への適用を比較する。既存専用実装が速ければ維持する。

完了条件: CPU参照との一致または許容誤差、GPU上の結果Buffer、不要なReadbackなし。既存CFLの安全性を維持する。

### C2 の利用契約

- `GPUParallelReduction` は固定の要素数・型・演算を `Prepare` で準備する。入力は同じ Encoder の Storage Buffer に先頭から連続した 32-bit 値として配置する。入力容量と直前の書き込みの同期は呼び出し側が保証する。0 要素は準備時に拒否する。
- 記録ごとに Frame の外で `PrepareScratch` を呼び、`Record` で 64 レーンの Group 内集約と段間の Storage Barrier を記録する。X 軸の Group 上限に達した場合は各レーンが一定間隔で追加入力を処理する。段間の部分結果は最大2本の Scratch を交互に使い、各段の有効要素数を明示する。
- 結果は `GetResult` の 4 バイト GPU Buffer に残る。成功時は後続 Compute 用の Storage Barrier まで発行される。同一計画の次の記録で結果を上書きするため、呼び出し側で結果の利用と再記録を順序付ける。
- `uint32` の Sum は 2³² を法とする。float32 は NaN を正規化した quiet NaN として伝播し、Min／Max は Inf を比較順序に含める。±0 が混在する場合の Min は -0、Max は +0。Sum の相反する Inf は NaN を返し、有限値の加算は GPU 上の木の順序で丸める。オーバーフローと打ち消しはその順序に従い、非正規化数は Backend の浮動小数点モードに従う。テストの有限 Sum は倍精度の CPU 参照に対して絶対誤差 `1e-6 + 1e-5 * sum(abs(input))` を確認する。

### C2 の再検証

リポジトリルートからテスト用の Shader を生成する。OpenGL は同じ GLSL ソースを実行時に読み込む。

```powershell
$out = New-Item -ItemType Directory -Force Root/Tests/x64/ComputeShaders
$shader = 'Root/Root/Raven/Assets/Shaders/Compute'
& "$env:VULKAN_SDK/Bin/glslc.exe" "$shader/Reduction.comp" -o "$out/Reduction.spv"
if ($LASTEXITCODE -ne 0) { throw 'Reduction SPIR-V compilation failed' }
& "$env:VULKAN_SDK/Bin/dxc.exe" -T cs_6_0 -E CSMain -Gis "$shader/Reduction.hlsl" -Fo "$out/Reduction.dxil"
if ($LASTEXITCODE -ne 0) { throw 'Reduction DXIL compilation failed' }
```

`RavenUIGPUTest=true` でビルドし、`Root/Root` から `RavenUIGPUTests.exe --reduction=<backend>` を実行する。Backend 名は `opengl`、`vulkan`、`dx12`。CFL の比較は `RAVEN_SPH_CFL_REDUCTION_BENCHMARK=1` を設定して同じ作業ディレクトリから `Root.exe --test-gpu-sph` を実行する。

### C2 の検証結果（2026-12-01）

- RTX 3080、NVIDIA 610.60、Vulkan SDK 1.4.357.0。Debug／Release x64 の GPU 統合テストをビルドし、Compute Smoke、Dense SDF、Sparse SDF、Reduction が各構成で12件すべて成功した。Debug の Vulkan／DX12 Validation エラーは0件。
- Reduction は各 Backend で51ケース。1要素から1,048,576要素までの境界・階層処理、Group 数を2に制限した経路、uint32 の折り返し、float32 の NaN／Inf／符号付きゼロを確認した。同じ Frame の後続 Compute が結果 Buffer を利用し、中間結果の Readback は0件だった。
- GPU 統合テストのビルドは C0 の PDB 回避設定を使用した。ビルドログの警告は既存コードの C4244 が Debug／Release 各10件、Debug リンクの LNK4075・LNK4098 が各1件。SPH 用の Release 通常ビルドは警告0件だった。
- Release の `--test-gpu-sph` は Density、固定ステップ、Adaptive CFL、Fallback の検証に成功した。CFL 比較の両経路で最大速度・加速度が CPU 参照と一致した。

OpenGL Release x64。固定粒子・力データを共有し、経路ごとに5回のウォームアップと30サンプルを実施した。単位は µs。共通版の範囲は、粒子からの速度・加速度の書き出しと、2回の Max Reduction。GPU Timestamp の観測、比較用 Readback、SPH の他のパスは計測区間外。

| 粒子数 | 専用 CFL 集計 中央値 / p95 | 入力準備＋共通 Reduction 中央値 / p95 |
|---:|---:|---:|
| 513 | 6.144 / 6.144 | 41.984 / 47.104 |
| 5,120 | 6.144 / 7.168 | 68.608 / 99.328 |
| 65,537 | 9.216 / 9.216 | 68.608 / 77.824 |

計測した3条件では、2成分を同じパスで集計する専用経路が速かったため、本番の CFL はこの経路を維持する。

## 8. C3 — Prefix Sum / Scan

- [x] C3-1: uint32 Exclusive Scanを優先し、Inclusive Scanは必要に応じ追加する。
- [x] C3-2: Block Scan → Block Sum Scan → Offset Addの階層方式を実装する。
- [x] C3-3: 任意長、非2冪、複数階層、空入力、合計値オーバーフローを検証する。
- [x] C3-4: In-place可否、入力/出力Alias制約、総和出力、Scratchサイズを明示する。
- [x] C3-5: Workgroup Size 64/128/256をCapability内で比較する。

完了条件: CPU Exclusive Scanと一致し、結果と総和をGPUに保持したまま次のDispatchへ渡せる。

### C3 の利用契約

- `GPUExclusiveScan::Prepare` は要素数と Workgroup Size を固定する。入力は同じ Encoder の Storage Buffer に連続した `uint32` として用意し、必要容量は `count * 4` バイト。容量の照会には C1 の `QueryScratchBytes(count, sizeof(uint32_t))` を使える。先行する書き込みの同期は呼び出し側が行う。
- 計画が入力と別の Prefix と1要素の Total を所有する。入力への両出力の Alias は拒否する。空入力は `nullptr` を渡し、有効な Prefix が0要素、GPU 上の Total が0になる。Prefix の格納領域には RHI Binding 用の1要素分を確保する。
- Workgroup 内の Exclusive Scan で Prefix と Block Sum を生成する。Block Sum が1要素になるまで上位を Scan し、その Prefix を下位へ加算する。X 軸の Group 数上限に達した場合は各 Group が複数 Block を担当する。
- `GetScratchBytes()` は準備済み計画の一時領域要求を返す。各階層の Block Sum と上位 Prefix を合わせた `8 * sum(ceil(levelCount / workgroupSize))` バイト（最上位の1 Block を除く）。出力・パラメータ Buffer、Scratch プールの既保有容量は別に管理する。
- Frame の記録前に `PrepareScratch` を呼ぶ。`Record` は最終 Storage Barrier まで記録し、`GetPrefix` と `GetTotal` の結果を後続 Compute に渡せる。同じ計画を再記録する場合は、前の結果の消費を先に記録する。結果の加算は各 Prefix と Total とも 2³² を法とする。

### C3 の再検証

リポジトリルートから、Workgroup Size ごとのテスト用 Shader を生成する。OpenGL は GLSL の実行時コンパイルで同じサイズのマクロを指定する。

```powershell
$out = New-Item -ItemType Directory -Force Root/Tests/x64/ComputeShaders
$shader = 'Root/Root/Raven/Assets/Shaders/Compute'
foreach ($width in @(64, 128, 256)) {
    & "$env:VULKAN_SDK/Bin/glslc.exe" "-DSCAN_WORKGROUP_SIZE=$width" "$shader/Scan.comp" -o "$out/Scan-$width.spv"
    if ($LASTEXITCODE -ne 0) { throw "Scan SPIR-V compilation failed ($width)" }
    & "$env:VULKAN_SDK/Bin/dxc.exe" -WX -T cs_6_0 -E CSMain "-DSCAN_WORKGROUP_SIZE=$width" "$shader/Scan.hlsl" -Fo "$out/Scan-$width.dxil"
    if ($LASTEXITCODE -ne 0) { throw "Scan DXIL compilation failed ($width)" }
}
```

`RavenUIGPUTest=true` でビルドし、`Root/Root` から `RavenUIGPUTests.exe --scan=<backend>` を実行する。Backend 名は `opengl`、`vulkan`、`dx12`。各サイズの正確性テストの後、4,097要素と1,048,576要素で GPU 時間を比較する。

### C3 の検証結果（2026-12-01）

- RTX 3080、NVIDIA 610.60、Vulkan SDK 1.4.357.0。Debug／Release x64 の GPU 統合テストをビルドし、Scan、Reduction、Compute Smoke、Dense SDF、Sparse SDF は各構成で15件すべて成功した。Debug の Vulkan／DX12 Validation エラーは0件。
- 3 Backend それぞれで64／128／256の Workgroup Size を使用し、各 Backend 24ケースを CPU 参照と照合した。空入力、Workgroup 境界、複数階層、総和・Prefix の折り返し、Group 数を2に制限した経路、出力 Alias 拒否を確認した。同じ Frame の後続 Dispatch で Prefix と Total の両方を利用した。
- C0 の PDB 回避設定を使用した。差分ビルドの警告は Debug リンクの LNK4075／LNK4098 が各1件、Release が0件。

Release x64 で3回のウォームアップ後に12サンプルを計測した。単位は µs、値は中央値 / p95。GPU Timestamp は Scan の記録区間を囲み、CPU での Scratch 準備と結果の Readback は区間外。

| Backend | 要素数 | 64 | 128 | 256 |
|---|---:|---:|---:|---:|
| OpenGL | 4,097 | 44.032 / 673.792 | 26.624 / 332.800 | 26.624 / 27.648 |
| OpenGL | 1,048,576 | 116.736 / 118.784 | 96.256 / 97.280 | 101.376 / 104.448 |
| Vulkan | 4,097 | 19.376 / 19.840 | 13.872 / 15.136 | 14.496 / 15.392 |
| Vulkan | 1,048,576 | 1992.03 / 2129.47 | 2070.53 / 2303.58 | 2018.90 / 2108.86 |
| DX12 | 4,097 | 24.544 / 25.600 | 16.384 / 17.408 | 16.384 / 17.408 |
| DX12 | 1,048,576 | 96.256 / 96.256 | 90.624 / 91.136 | 95.104 / 95.232 |

1,048,576要素の Scratch 要求はサイズ 64／128／256 の順に 133,152／66,048／32,896 バイト。今回の測定では、中央値の最小値は Backend と要素数で異なった。計画を準備する呼び出し側でサイズを指定する。

## 9. C4 — Stream Compaction

- [x] C4-1: Flag → Scan → Scatterにより有効要素のIndex Listを生成する。
- [x] C4-2: GPU上の有効要素数Bufferを出力し、CPUへの件数Readbackを必須にしない。
- [x] C4-3: 全有効、全無効、疎/密分布、出力容量不足を検証する。
- [x] C4-4: 順序保持を保証する方式と必要に応じ非安定方式を比較する。

完了条件: CPUフィルタ結果と一致し、Cullingや有効粒子抽出で再利用できる。

### C4 の利用契約

- `GPUStreamCompaction::Prepare` で入力要素数と出力容量を固定する。入力には同じ Encoder の `uint32` Storage Buffer を使い、先頭から入力要素数分の領域と、先行書き込みの同期を呼び出し側で保証する。空入力では `Record` に `nullptr` を渡す。
- 正規化 Dispatch が非ゼロのフラグを1に変換し、C3 の Exclusive Scan が書き込み先と全有効件数を生成する。Scatter は出力スロットが容量内の要素を書き込み、元のインデックス順を保持する。
- `GetTotalCount` は全有効件数、`GetWrittenCount` は全有効件数と出力容量の小さい方を GPU Buffer で返す。後段は `GetIndices` の有効範囲を `[0, writtenCount)` として扱う。空入力では両件数が0。容量0では書き込み件数が0で、全有効件数を取得できる。
- Frame 記録前に `PrepareScratch` を呼ぶ。`Record` が各パス間と Scatter 後の Storage Barrier を記録する。結果は次の記録で上書きするため、同じ計画での再記録は前の結果の消費後に順序付ける。順序保持版を採用し、非安定方式の比較は順序を問わない利用箇所で性能上の必要が生じた時点で行う。

### C4 の再検証

C3 の `Scan-64` と合わせて、リポジトリルートからテスト用 Shader を生成する。OpenGL は実行時に GLSL を読み込む。

```powershell
$out = New-Item -ItemType Directory -Force Root/Tests/x64/ComputeShaders
$shader = 'Root/Root/Raven/Assets/Shaders/Compute/StreamCompaction'
& "$env:VULKAN_SDK/Bin/glslc.exe" "$shader.comp" -o "$out/StreamCompaction.spv"
if ($LASTEXITCODE -ne 0) { throw 'Compaction SPIR-V compilation failed' }
& "$env:VULKAN_SDK/Bin/dxc.exe" -WX -T cs_6_0 -E CSMain "$shader.hlsl" -Fo "$out/StreamCompaction.dxil"
if ($LASTEXITCODE -ne 0) { throw 'Compaction DXIL compilation failed' }
```

`RavenUIGPUTest=true` でビルドし、`Root/Root` から `RavenUIGPUTests.exe --compaction=<backend>` を実行する。Backend 名は `opengl`、`vulkan`、`dx12`。

### C4 の検証結果

- RTX 3080、NVIDIA 610.60 で Debug／Release x64 をビルドした。Compaction、Scan、Reduction、Compute Smoke、Dense SDF、Sparse SDF は各構成で18件すべて成功した。
- 各 Backend の8ケースで CPU フィルタと順序・両件数が一致した。空、全有効、全無効、疎・密分布、非二値フラグ、容量不足と容量0を確認した。Group 数を最大2に制限し、同じ Frame 内で後段の Scan に一覧と書き込み件数を渡した。
- Debug の Vulkan／DX12 Validation エラーは0件。C0 の PDB 回避設定で、Debug リンクの LNK4075／LNK4098 が各1件、Release の警告は0件。

## 10. C5 — Radix Sort

- [x] C5-1: uint32 Key/Value（元Index）を対象とするLSD Radix Sortを実装する。
- [x] C5-2: Digit Histogram → Scan → Stable Scatter、Ping-Pong Bufferを構築する。
- [x] C5-3: 重複Key、全同値、逆順、乱数、最大値、端数を検証する。
- [x] C5-4: Radix幅、Pass数、Scratch、帯域を比較する。signed/float Keyは必要時に変換規則を追加する。

完了条件: Key順序とKey/Value対応を維持し、安定性をCPU参照で検証する。SPHやBVHへの適用は総時間で判断する。

### C5 の利用契約

- `GPURadixSort::Prepare` は要素数と Radix 幅（2 bit または 4 bit）を固定する。入力は同じ Encoder の Storage Buffer にある連続した `GPURadixPair`（8 byte、uint32 Key の後に uint32 Value）。呼び出し側で入力容量と先行書き込みの同期を保証する。Key は昇順、同値のペアは入力順を保持し、Value はペアとともに移動する。
- 各 Digit の Workgroup Histogram を Digit 優先の順に並べ、C3 Scan の Prefix を各 Block の開始位置に使う。Scatter では同じ Digit を持つ先行レーン数を加え、Block 間と Block 内の両方で順序を保つ。入力を読みながら結果と一時 Pair Buffer を交互に書く。
- Frame 記録前に `PrepareScratch` を呼ぶ。全 Digit が同じ Frame の Storage Barrier を通して Scan の作業領域を再利用する。`GetResult` は最終結果の GPU Buffer。結果の消費は同じ計画の次の記録より前に順序付ける。結果 Buffer を入力として渡す Alias は拒否する。空入力では `nullptr` を渡し、0要素の結果として扱う。
- `GetScratchBytes()` は一時 Pair、Histogram、Histogram の Prefix、C3 Scan の階層作業領域を合計する。結果、パラメータ、Scan Total の4 byte とプールの余剰容量は別に管理する。

### C5 の再検証

C3 の `Scan-64` と合わせて、リポジトリルートからテスト用 Shader を生成する。OpenGL は実行時に GLSL を読み込む。

```powershell
$out = New-Item -ItemType Directory -Force Root/Tests/x64/ComputeShaders
$shader = 'Root/Root/Raven/Assets/Shaders/Compute/RadixSort'
& "$env:VULKAN_SDK/Bin/glslc.exe" "$shader.comp" -o "$out/RadixSort.spv"
if ($LASTEXITCODE -ne 0) { throw 'Radix SPIR-V compilation failed' }
& "$env:VULKAN_SDK/Bin/dxc.exe" -WX -T cs_6_0 -E CSMain "$shader.hlsl" -Fo "$out/RadixSort.dxil"
if ($LASTEXITCODE -ne 0) { throw 'Radix DXIL compilation failed' }
```

`RavenUIGPUTest=true` でビルドし、`Root/Root` から `RavenUIGPUTests.exe --radix=<backend>` を実行する。Backend 名は `opengl`、`vulkan`、`dx12`。

### C5 の検証結果

- RTX 3080、NVIDIA 610.60 で Debug／Release x64 をビルドした。Radix Sort、Compaction、Scan、Reduction、Compute Smoke、Dense SDF、Sparse SDF は各構成で21件すべて成功した。
- 各 Backend で両幅合計16ケースを CPU の安定ソートと比較した。空、端数、全同値、重複、逆順、固定シードの乱数、最大 Key、Group 数を2に制限したケースを確認した。同じ Frame 内で後続 Sort に GPU 結果を渡した。
- Debug の Vulkan／DX12 Validation エラーは0件。C0 の PDB 回避設定で、Debug リンクの LNK4075／LNK4098 が各1件、Release の警告は0件。

Release x64 で各条件を3回ウォームアップし、8サンプルの GPU 時間を測った。表は中央値 / p95（µs）。Digit Histogram、Scan、Scatter を含み、Scratch の準備と結果 Readback は計測区間外。

| Backend | 要素数 | 2 bit、16 Digit | 4 bit、8 Digit |
|---|---:|---:|---:|
| OpenGL | 4,097 | 420.864 / 1366.02 | 943.616 / 1124.35 |
| OpenGL | 262,145 | 880.640 / 1263.62 | 662.528 / 1468.42 |
| Vulkan | 4,097 | 217.024 / 230.016 | 136.752 / 138.880 |
| Vulkan | 262,145 | 8323.82 / 8569.15 | 13319.4 / 14241.6 |
| DX12 | 4,097 | 303.520 / 305.152 | 151.424 / 156.672 |
| DX12 | 262,145 | 779.264 / 781.312 | 447.424 / 448.384 |

| 要素数 | 2 bit Scratch / 推定転送量（byte） | 4 bit Scratch / 推定転送量（byte） |
|---:|---:|---:|
| 4,097 | 34,896 / 1,936,320 | 41,232 / 1,119,072 |
| 262,145 | 2,230,360 / 123,833,664 | 2,629,912 / 71,504,928 |

推定転送量は Shader の論理 Buffer アクセスから集計し、GPU キャッシュや物理メモリの実測帯域とは区別する。262,145要素の推定有効帯域（2 bit / 4 bit）は OpenGL 140.6 / 107.9、Vulkan 14.9 / 5.4、DX12 158.9 / 159.8 GB/s。4 bit では一時領域が増える一方、Digit 数と推定転送量が減る。今回の中央値では最速幅が Backend と要素数で異なったため、利用側が幅を指定する。

## 11. C6 — Histogram

- [x] C6-1: 整数BinのHistogram、範囲外値の扱い、カウンタ容量を定義する。
- [x] C6-2: Global AtomicとWorkgroup局所集計を比較する。
- [x] C6-3: 偏りの強い分布、空Bin、全同値、総数保存を検証する。
- [x] C6-4: SortのDigit集計、セル占有率、将来の自動露出に利用する。

完了条件: Binごとの件数がCPU参照と一致し、競合の強いケースでも正確に動作する。

### C6 の利用契約

- `GPUHistogram::Prepare` で要素数、1〜256 の Bin 数、`GlobalAtomic` または `Workgroup` を指定する。入力は同じ Encoder の Storage Buffer に連続した `uint32` 値として並べる。値を Bin 番号として扱い、`binCount` 以上は除外する。入力容量 `count * 4` バイトと先行書き込みの同期は呼び出し側が保証する。
- 出力の先頭 `binCount` 要素が Bin 件数、末尾1要素が有効入力数。各入力は最大1回だけ加算するため、件数は入力要素数の上限 `UINT32_MAX` 以下になる。実際の要素数は Encoder の Storage Buffer 容量にも制約される。
- 各 `Record` は出力をクリアし、集計、Bin 合計の順に記録する。空入力では `nullptr` を渡し、クリアだけで全 Bin と有効入力数を0にする。`GetResult` は後続 Compute が参照できる GPU Buffer を返す。同じ計画で再記録する場合は結果の消費を先に順序付ける。
- Workgroup 版は共有メモリ上で集計し、非ゼロ Bin を Global Atomic で出力へ加算する。C5 の Radix Sort は同じ共有 Bin 初期化・加算処理を用い、Workgroup ごとの件数を Scan 用に保持する。セル占有率ではセル ID を入力にできる。自動露出への適用では、明度から Bin 番号への写像を呼び出し側で定義する。

### C6 の再検証

C3 の `Scan-64` と合わせて、リポジトリルートから Histogram と Radix Sort の Shader を生成する。OpenGL に渡す GLSL は `HistogramGroup.inc` を展開する。テストローダーが展開を行う。

```powershell
$out = New-Item -ItemType Directory -Force Root/Tests/x64/ComputeShaders
$shader = 'Root/Root/Raven/Assets/Shaders/Compute'
foreach ($name in @('Histogram', 'RadixSort')) {
    & "$env:VULKAN_SDK/Bin/glslc.exe" "$shader/$name.comp" -o "$out/$name.spv"
    if ($LASTEXITCODE -ne 0) { throw "SPIR-V compilation failed ($name)" }
    & "$env:VULKAN_SDK/Bin/dxc.exe" -WX -T cs_6_0 -E CSMain "$shader/$name.hlsl" -Fo "$out/$name.dxil"
    if ($LASTEXITCODE -ne 0) { throw "DXIL compilation failed ($name)" }
}
```

`RavenUIGPUTest=true` でビルドし、`Root/Root` から `RavenUIGPUTests.exe --histogram=<backend>` と `--radix=<backend>` を実行する。Backend 名は `opengl`、`vulkan`、`dx12`。

### C6 の検証結果

- RTX 3080、NVIDIA 610.60 で Debug／Release x64 をビルドした。Histogram、Radix Sort、Compaction、Scan、Reduction、Compute Smoke、Dense SDF、Sparse SDF は各構成で24件すべて成功した。
- 各 Backend で両方式合計12ケースを CPU 参照と照合した。空入力、範囲外値のみ、空 Bin、1／256 Bin、全同値、疎なセル ID 相当、Group 上限と再記録後のクリアを確認した。後続 GPU Scan で Bin 件数を合計し、有効入力数と一致することを確認した。
- Debug の Vulkan／DX12 Validation エラーは0件。PDB 回避設定で Debug リンクの警告は LNK4075／LNK4098 が各1件、Release は0件。

Release x64 で524,288要素・256 Bin を比較した。表は3回のウォームアップ後の8サンプルの中央値 / p95（µs）。クリア、集計、Bin 合計を含む。均等分布は全 Bin に同数を配分し、集中分布は全入力を Bin 7 に入れた。

| Backend | 分布 | Global Atomic | Workgroup |
|---|---|---:|---:|
| OpenGL | 均等 | 37.888 / 38.912 | 26.624 / 27.648 |
| OpenGL | 集中 | 23.552 / 32.768 | 25.088 / 25.600 |
| Vulkan | 均等 | 224.752 / 319.264 | 224.736 / 229.856 |
| Vulkan | 集中 | 416.976 / 940.448 | 262.864 / 265.664 |
| DX12 | 均等 | 58.336 / 59.392 | 58.368 / 59.392 |
| DX12 | 集中 | 342.016 / 342.016 | 30.720 / 30.720 |

集中分布では Workgroup 版が Vulkan と DX12 の中央値を短縮した。OpenGL は Global Atomic 版の中央値が短く、Workgroup 版の p95 が短かった。利用側は分布と Backend の測定値に基づいて方式を指定できる。

## 12. C7 — Spatial Hash / Uniform Grid

- [x] C7-1: Cell ID生成、Count、Scan、Scatter、Cell Rangeを構築する。
- [x] C7-2: 座標範囲、負座標、セル境界、Hash衝突、容量超過を定義する。
- [x] C7-3: Dense GridとSparse/Hash方式を分離し、粒子型に依存しないIndex/Range出力にする。
- [x] C7-4: 既存SPH Linked CellとCompact Cell Listを比較する。元粒子IDを維持する。
- [x] C7-5: SoftBody、Cloth、群衆への再利用条件を整理する。

完了条件: 近傍集合がCPU参照と一致し、構築と探索を含む総時間が改善する。小規模で有利な既存方式は残す。

### C7 の利用契約

- 入力は同じ Encoder の Storage Buffer に連続する `GPUGridPosition`（float32 XYZ と16バイト境界の Padding）。有限の原点、正の有限セル幅、各軸1〜2²⁴のセル数を指定する。セル座標は `floor((position - origin) / cellSize)`。下端を含み上端を含まない。格子外および非有限の座標は除外する。境界判定は float32 の演算に従う。
- Cell ID は X を最内周とした線形番号。セル数の積を `UINT32_MAX` 以下に制限し、`UINT32_MAX` を無効点専用に予約する。各 Buffer のサイズを準備時に検査する。入力容量と先行アクセスの同期は呼び出し側が保証する。
- Dense は Clear → Count → Exclusive Scan → Range／Cursor 初期化 → Scatter。全セル分の Range をセル番号で直接引ける。Sparse は Cell ID／元 Index の Radix Sort → Run の開始位置を Compaction → 占有 Range の生成。Range は Cell ID 昇順なので二分探索で引ける。線形 Cell ID をキーにするため有効なセル間にハッシュ衝突はない。
- `GetRanges` は `{cell, begin, end}` の配列、`GetIndices` は元 Index の配列。Range は半開区間で、同一セル内の順序に依存しない。`GetValidCount` と `GetRangeCount` は GPU Buffer。Dense の Range 件数は全セル数、Sparse は占有セル数。空入力に対しては `nullptr` を渡し、両方式とも有効点数0を返す。
- Frame 記録前に `PrepareScratch` を呼ぶ。同じ計画の出力を再利用する場合は、既存結果の消費を次の書き込みより先に順序付ける。GPU が使う位置とインデックスの元となる配列は、利用側の Frame が完了するまで同じ順序で保持する。
- SoftBody／Cloth／群衆は、局所点を共通座標にそろえ、粒子等の元 Index と位置を対応付けて使う。探索では半径とセル幅からセルの探索幅を決め、候補を距離・形状・自己衝突の条件で絞る。面・辺・大型オブジェクトの複数セル登録には別の列挙処理が必要。

### C7 の再検証

C3 の `Scan-64`、C4 の `StreamCompaction`、C6 の `RadixSort` を用意し、リポジトリルートから Grid Shader を生成する。

```powershell
$out = New-Item -ItemType Directory -Force Root/Tests/x64/ComputeShaders
$shader = 'Root/Root/Raven/Assets/Shaders/Compute/UniformGrid'
& "$env:VULKAN_SDK/Bin/glslc.exe" "$shader.comp" -o "$out/UniformGrid.spv"
if ($LASTEXITCODE -ne 0) { throw 'Grid SPIR-V compilation failed' }
& "$env:VULKAN_SDK/Bin/dxc.exe" -WX -Gis -T cs_6_0 -E CSMain "$shader.hlsl" -Fo "$out/UniformGrid.dxil"
if ($LASTEXITCODE -ne 0) { throw 'Grid DXIL compilation failed' }
```

`RavenUIGPUTest=true` でビルドし、`Root/Root` で `RavenUIGPUTests.exe --grid=<backend>` を実行する。OpenGL のケースは同一粒子配置・支持半径・セル幅で、Linked Cell、Compact Cell List、Dense、Sparse の構築＋Poly6 密度計算を比較する。

### C7 の検証結果

- RTX 3080、NVIDIA 610.60 で Debug／Release x64 をビルドし、Grid と既存の GPU 統合テストを各構成で27件実行した。各 Backend で Dense／Sparse の合計6ケースを照合し、空、境界、負座標、範囲外、NaN／Inf、Group 上限、容量と Cell ID の検査を確認した。
- GPU が出力した Cell Range・元 Index を CPU 参照と照合した。その Range を使って得た近傍集合も CPU の全点探索と一致した。OpenGL の GPU 密度計算は4方式で CPU SPH と一致した（許容誤差は `0.0005 * (1 + abs(expected))`）。
- Release の `Root.exe --test-gpu-sph` で既存 Density、固定ステップ、Adaptive CFL、Fallback の回帰が成功した。Debug の Vulkan／DX12 Validation エラーは0件。PDB 回避設定での最終ビルド警告は Debug の LNK4075／LNK4098 各1件、Release 0件。

OpenGL Release x64、支持半径0.25、セル幅0.5。SPH の Cell 境界と同じ1セルの余白を含む一様配置で、3回のウォームアップ後に12サンプルのグリッド構築＋Poly6 密度計算を計測した。単位は µs、中央値 / p95。

| 粒子数 | SPH Linked Cell | SPH Compact Cell List | 共通 Dense | 共通 Sparse |
|---:|---:|---:|---:|---:|
| 64 | 29.696 / 30.720 | 37.888 / 37.888 | 39.936 / 40.960 | 163.840 / 806.912 |
| 4,096 | 432.128 / 435.200 | 405.504 / 422.912 | 337.920 / 423.936 | 609.792 / 876.544 |

4,096粒子の中央値は全回帰後の初回で Dense が Compact Cell List より約17%短く、全回帰後の再測定でも 385.024 µs 対406.528 µs だった。一方、Grid 単独で再測定すると Dense 968.704 µs、Compact Cell List 406.528 µs と逆転し、全回帰後の再測定でも Dense の p95（1134.59 µs）は Compact（421.888 µs）を上回った。64粒子の最速は各測定で Linked Cell だった。SPH での本採用には、異なる分布・GPU と Force／Integration を含む計測で改善の再現性を確認する。

## 13. C8 — GPU Indirect Dispatch / Draw

- [x] C8-1: Backend別Indirect Command形式、Alignment、Usage、同期・Resource Stateを確認する。
- [x] C8-2: GPU生成の要素数からDispatch引数を生成し、上限・容量を検証する。
- [x] C8-3: Compaction結果からIndirect Draw Commandを生成する。
- [x] C8-4: Compute→Indirect/Graphicsの可視性をRHIで保証する。未対応Backendには明示的な代替経路を用意する。
- [x] C8-5: ゼロ件、最大件数、異常値、複数Frame、Resource寿命を検証する。

完了条件: 対応BackendでCPUへの件数Readbackなしに後続Dispatch/Drawを実行できる。未対応機能は明示する。

### C8 の利用契約

- `GPUIndirectArguments` は C4 の書き込み件数 Buffer（uint32 1要素）を入力とする。実容量、`maxGroups.x * localSize.x`、符号付き32 bitの上限から有効件数を制限する。後続の Compute は指定した Local Size X、Y/Z は1でコンパイルし、`GetEffectiveCount` で余剰レーンを除外する。Graphics も同じ件数を上限に一覧を参照する。
- 1コマンド、offset 0、ワード単位のアラインメントに固定する。Dispatch は `{groupX, 1, 1}` の12バイト、非 Indexed Draw は `{vertexCount, instanceCount, 0, 0}` の16バイト。0件では Group／Instance 数を0に設定する。Draw の Triangle List Pipeline と一覧の Graphics Binding は呼び出し側が用意する。
- 生成は `SupportsIndirectDispatch`／`SupportsIndirectDraw` を参照する。対応時は専用 Storage Buffer へ記録し、未対応時は既知の上限で直接実行し、Shader が有効件数を超える処理を除外する。両経路とも CPU の件数 Readback を必要としない。
- Explicit Backend は `QueueFrame` の Recorder で引数を生成し、同じ Frame の Compute または Graphics で使う。`PrepareIndirect` が引数 Buffer を Frame 完了まで保持する。次の利用で引数を書き換える際も各 Backend が Indirect から Compute への依存を扱う。一般の一覧 Buffer は C4 の同期・寿命契約に従う。

| Backend | 引数の用途と実行 | Compute → Indirect／Graphics |
|---|---|---|
| OpenGL | Storage Buffer を `GL_DISPATCH_INDIRECT_BUFFER`／`GL_DRAW_INDIRECT_BUFFER` に bind | `GL_COMMAND_BARRIER_BIT` と Shader Storage Barrier |
| Vulkan | `VK_BUFFER_USAGE_STORAGE_BUFFER_BIT` と `VK_BUFFER_USAGE_INDIRECT_BUFFER_BIT` | Compute Shader Write → Draw Indirect Read、Graphics Storage は Vertex／Fragment Shader Read へ可視化 |
| DX12 | UAV として作成し Dispatch／Draw 用 Command Signature から `ExecuteIndirect` | `D3D12_RESOURCE_STATE_INDIRECT_ARGUMENT` へ遷移。Graphics の UAV アクセスには UAV Barrier |

### C8 の再検証

C3 の `Scan-64`、C4 の `StreamCompaction`、C0 の Smoke と合わせて、リポジトリルートから Shader を生成する。Smoke の Vertex／Fragment も再生成する。

```powershell
$out = New-Item -ItemType Directory -Force Root/Tests/x64/ComputeShaders
$sources = @{
    IndirectArguments = 'Root/Root/Raven/Assets/Shaders/Compute/IndirectArguments'
    IndirectCheck = 'Root/Tests/ComputeShaders/IndirectCheck'
}
foreach ($name in $sources.Keys) {
    $shader = $sources[$name]
    & "$env:VULKAN_SDK/Bin/glslc.exe" "$shader.comp" -o "$out/$name.spv"
    if ($LASTEXITCODE -ne 0) { throw "SPIR-V compilation failed ($name)" }
    & "$env:VULKAN_SDK/Bin/dxc.exe" -WX -T cs_6_0 -E CSMain "$shader.hlsl" -Fo "$out/$name.dxil"
    if ($LASTEXITCODE -ne 0) { throw "DXIL compilation failed ($name)" }
}
```

`RavenUIGPUTest=true` でビルドし、`Root/Root` で `RavenUIGPUTests.exe --indirect=<backend>` と `--<backend>-compute` を実行する。Backend 名は `opengl`、`vulkan`、`dx12`。

### C8 の検証結果

- RTX 3080、NVIDIA 610.60 で Debug／Release x64 をビルドし、Indirect と既存の GPU 統合テストが各構成で30件すべて通過した。
- 各 Backend の Dispatch 8ケースで、C4 の一覧、実行レーン数、書き込み範囲を検証した。容量65、入力0・1・65・`UINT32_MAX` を使い、Capability を無効にした直接方式では Group 上限を1に絞って有効件数64への制限も確認した。
- Compute Smoke は3 Backend で C4 の件数と異常値から Draw を生成し、0・2・上限3インスタンスの描画行を確認した。OpenGL では直接方式で Graphics Shader が GPU の有効件数を超えるインスタンスを除外することも確認した。Explicit では同じ引数 Buffer を複数 Frame で利用した。
- Dispatch の検証用出力と Draw のピクセルを読み戻して判定した。入力件数の CPU Readback は0件。Debug の Vulkan／DX12 Validation エラーは0件。PDB 回避設定で Debug リンクの LNK4075／LNK4098 が各1件、Release の警告は0件。

## 14. C9 — 性能最適化・Backend横断

- [x] C9-1: GPU Timestamp、CPU記録時間、Dispatch/Barrier数、Readback量、Scratch容量を計測する。
- [ ] C9-2: Shared Memory、Occupancy、Register Pressure、Atomic競合、メモリ局所性を調査する。Occupancy・Register Pressure・キャッシュの実機カウンターは未計測。
- [x] C9-3: Subgroup/Wave最適化はCapability付きの追加経路とし、Portable経路を維持する。今回は Portable 経路を維持し、Subgroup/Wave 経路の追加を見送った。
- [x] C9-4: Backend間の数値差、Shader Layout、Resource寿命、エラー処理を回帰検証する。
- [x] C9-5: 実利用SubsystemのEnd-to-End時間を測定し、改善のない最適化を採用しない。

完了条件: 対応Backendの正確性と性能結果を記録し、共通API利用による過剰な同期・生成・転送がない。

### C9 の計測手順

1. `RavenUIGPUTest=true` で x64 Release の `RavenUIGPUTests.exe` をビルドする。
2. リポジトリのルートで `./scripts/measure-windows-gpu-compute.ps1` を実行する。Vulkan SDK の `glslc`／`dxc` で比較対象を生成し、3 Backend の生ログ・CSV・実行環境を出力する。
3. SPH は通常の x64 Release ビルドで、`RAVEN_SPH_COMPACT_BENCHMARK=1` を設定し、`Root/Root` から `../x64/Release/Root.exe --test-gpu-sph` を実行する。`sph_compute_benchmark` はセル構築から積分までの固定ステップ全体を集計する。

Scan／Radix／Histogram はウォームアップ3回、計測12回。GPU Timestamp と CPU コマンド記録時間を μs で出力する。CPU 記録区間から Scratch の準備・Timestamp 操作・Frame 提出・完了待ちを外す。Dispatch／Barrier／Readback／Storage Buffer 生成の差分は12回の合計。Barrier は成功した共通 RHI 呼び出しを数えるため、ネイティブ API の遷移命令数とは別の値になる。Scratch は一時 Buffer の容量。推定バイト数は Scan／Radix の1回あたりの論理アクセス量で、キャッシュや DRAM の実測値は含まない。Histogram の推定値は未算出で、CSV では 0 とする。

SPH はウォームアップ完了後、固定ステップ30回を連続提出する。CPU 提出時間と GPU 完了を待った経過時間は1ステップあたりの平均。GPU Timestamp は per-step の中央値と p95 を出力する。初期化と正確性検証の結果 Readback は計測区間の外で行う。

### C9 の調査対象

- Scan の Shared Memory は1 Workgroup あたり 256／512／1024 B（64／128／256 lanes）。入力・出力を連続アクセスし、階層化によって部分和と追加 Dispatch が発生する。
- Radix の Shared Memory は既存経路が 320 B、試作が 192 B。試作では桁ごとの lane mask を2語に分け、Atomic OR と popcount で安定順位を求める。同じ桁の lane が同じ語を更新するため、桁分布によっては Atomic が競合する。試作は計測スクリプトまたは `RAVEN_RADIX_MASK_BENCHMARK=1` でテスト時に有効になる。
- Histogram の Shared Memory 宣言は 1024 B。Global Atomic と Workgroup 内集約を一様・偏り分布で比較し、同一 Bin に集中するケースの影響を見る。
- Shared Memory はシェーダーの宣言から算出する。Occupancy・Register Pressure・キャッシュのハードウェアカウンターは GPU プロファイラーで未計測。試作は OpenGL／Vulkan／DX12 で動作する Workgroup 内演算を使用し、Subgroup／Wave 経路は追加しない。

### Backend 横断の結果

Windows x64 Release、RTX 3080、ドライバー 610.60、Vulkan SDK 1.4.357.0。Validation を環境変数で明示的に有効化せず、3プロセス分の中央値をさらに集計した。表は GPU 時間（μs）。

| 入力・方式 | OpenGL | Vulkan | DX12 |
|---|---:|---:|---:|
| Scan 1,048,576件、64 lanes | 116.7 | 1275.4 | 96.3 |
| Scan 同入力、128 lanes | 97.3 | 1401.4 | 88.1 |
| Scan 同入力、256 lanes | 102.4 | 1312.9 | 95.2 |
| Radix 262,145件、4 bit、既存 | 680.4 | 9221.3 | 514.6 |
| Radix 同入力、lane mask | 1016.8 | 9335.1 | 1358.3 |
| Histogram 524,288件、偏りあり、Global Atomic | 22.5 | 557.9 | 342.0 |
| Histogram 同入力、Workgroup 集約 | 24.6 | 255.5 | 30.7 |

- Scan 64／128／256 lanes の Dispatch／Barrier は大規模入力で各7／5／5回、Scratch は 133,152／66,048／32,896 B。CPU 記録時間も含めて最適な幅は Backend に依存した。
- Radix 試作と既存方式は大規模 4 bit の1回あたり Dispatch／Barrier 各56、Scratch 2,629,912 B。DX12 で試作が約2.6倍遅く、OpenGL も実行ごとのばらつきが大きかったため、既定の Shader を切り替えない。
- 偏りのある Histogram は Vulkan／DX12 で Workgroup 集約が短縮した。一様入力の両方式は同じ2 Backend では同程度で、偏り時の差は Global Atomic の競合と整合する。OpenGL を含む一律の方式変更は行わない。
- 162行すべてで計測区間中の結果 Readback と追加 Storage Buffer 生成は 0 B。SPIR-V の試作は `spirv-val` を通過し、DXIL の試作は DXC でコンパイルされた。Radix の各方式について、2／4 bit と端数を含む16ケースで CPU 安定ソートと照合した。

### SPH 固定ステップの結果

OpenGL の Release で既存の近傍5方式を比較した。GPU 欄は30回の中央値、完了込みは30回をまとめて提出した経過時間の1ステップ平均。表は LinkedCell と、各入力で完了込み時間が最短だった代替方式を抜粋した。

| 入力 | LinkedCell GPU / 完了込み (μs) | 代替方式 | 代替方式 GPU / 完了込み (μs) |
|---|---:|---|---:|
| 一様 5120粒子 | 560.1 / 591.2 | Sorted SoA | 398.3 / 432.6 |
| 密集 513粒子 | 468.0 / 475.4 | Sorted AoSoA | 374.8 / 408.0 |
| 疎 64粒子 | 37.9 / 48.3 | Sorted SoA | 48.1 / 55.6 |
| 境界 8粒子 | 31.7 / 39.5 | Sorted SoA | 44.0 / 54.8 |

30回の Dispatch／Barrier は LinkedCell が各150、Compact 系が各240。計測中の結果 Readback は全方式 0 B。一様ケースの近傍 Buffer は LinkedCell 22,272 B と Sorted SoA 189,724 B だった。密集の Sorted AoSoA は GPU p95 が 692.2 μs で、LinkedCell の 469.0 μs を上回った。入力規模によって得失が変わるため、既定方式は維持する。C7 の汎用 Grid 接続は Density までの実証であり、この表は既存 SPH の近傍方式を比較した結果。

Debug／Release それぞれで3 Backend の GPU 回帰30件が通過した。SPH の Density、固定ステップ、Adaptive CFL、Fallback の回帰も Release で通過した。ビルドでは既存の型変換警告 C4244 と、Debug の PDB 回避設定に伴うリンク警告 LNK4075／LNK4098 が発生した。

## 15. API・ディレクトリ設計案

```cpp
// 概念API。既存APIではなく、C0/C1で型・所有権を確定する。
GPUScan::Exclusive(encoder, input, output, count, scratch);
GPUReduction::Max(encoder, input, output, count, scratch);
GPUCompaction::Execute(encoder, flags, indices, outputCount, count, scratch);
GPUSort::RadixSort(encoder, keys, values, count, scratch);
```

結果はGPU Resourceとして返し、Readbackは呼び出し側が必要時に要求する。記録成功とGPU完了を区別し、失敗理由、対応型、容量、Alias制約、Barrier責務を明文化する。アルゴリズム内部のPass間Barrierと、呼び出し側の後続ConsumerへのBarrierを区別する。

```text
Raven/Renderer/
  RHI/                     # 既存
  Compute/                 # 提案
    GPUComputeScratch.h
    GPUReduction.h/.cpp
    GPUScan.h/.cpp
    GPUCompaction.h/.cpp
    GPUSort.h/.cpp
    GPUHistogram.h/.cpp
    GPUSpatialGrid.h/.cpp
Raven/Assets/Shaders/Compute/
    Reduction.comp
    Scan.comp
    Compaction.comp
    RadixSort.comp
    Histogram.comp
    SpatialGrid.comp
```

配置・名称は提案。既存ビルドとShader生成経路に合わせ、必要なBackend向けバイナリ/ソースを整備する。既存Shaderの一括移動は行わない。

## 16. テスト・ベンチマーク

| 観点 | 基準 |
|---|---|
| 要素数 | 0, 1, 63, 64, 65, 255, 256, 257, 1K, 4K, 16K, 64K, 128K, 1M（容量内） |
| 分布 | 均一、乱数固定seed、重複、偏り、全同値、逆順 |
| 正確性 | 整数完全一致、floatは演算別許容誤差・非有限値方針 |
| 安全性 | 容量不足、未対応、Alias、異なるDevice、GPU完了前再利用 |
| 性能 | Warmup後の中央値/p95、GPU時間、CPU時間、転送量、Scratch、Dispatch数 |
| 再現性 | GPU、Driver、Backend、Build、commit、設定、seedを記録 |

計測用Readbackは計測区間から分離し、必要なEnd-to-End測定も別途行う。GPU実測前に固定の性能閾値を設定しない。Debug/Releaseと利用可能なBackendで回帰テストを行う。

## 17. GPU物理演算ロードマップとの連携

| Physics側 | Compute側 | 方針 |
|---|---|---|
| M0 計測 | C0 | Timestamp・統計・検証ハーネスを共用 |
| M0.5 / M0.6 | C0/C1 | 実行方式・Scene統合はPhysics側、寿命とResource管理は共通側 |
| M1 近傍探索 | C3/C7、必要に応じC5/C6 | Count–Scan–Scatterを共通化しSPHで実証 |
| M2 Shader | C2/C9 | CFL ReductionやWorkgroup最適化を比較 |
| M3 Resident | C1/C8 | Scratch再利用、GPU常駐、Indirect対応 |
| M4/M5 | C7/C9 | Grid/SDF・大規模化で必要な機能を再利用 |

C0/C1 → C3 → C7をSPH M1の必要最小限のクリティカルパスとする。C2はCFL計測結果に応じ並行実施する。C4/C5/C8の全完了をSPH M1の前提にしない。既存Physicsロードマップの変更は別作業とする。

## 18. 将来の利用先

- Animation: Compute Skinning、Morph Target。
- Rendering: Frustum/Occlusion Culling、LOD、Indirect Draw、Clustered Lighting。
- Procedural: Marching Cubes、地形・植生生成。
- PostProcess: Histogram、自動露出、Blur。
- Physics: SPH、SoftBody、Cloth、Broad Phase。

これらは共通基盤の利用候補であり、各Subsystemの実装は別ロードマップで管理する。FFT、BVH構築、GPU AI等は具体的な需要が生じた時点で追加する。

## 19. 次の実装単位

次の Subsystem への適用時は、GPU Physics ロードマップに沿って固定ステップ全体を計測する。既存経路と同じ粒子入力を用い、セル構築の短縮が Density・Force・積分を含む時間に反映されるか確認する。

## 20. 参照

- [RHICompute.h](https://github.com/kou42/Raven/blob/master/Root/Root/Raven/Renderer/RHI/RHICompute.h)
- [RHIDevice.h](https://github.com/kou42/Raven/blob/master/Root/Root/Raven/Renderer/RHI/RHIDevice.h)
- [Physics/Fluid](https://github.com/kou42/Raven/tree/master/Root/Root/Raven/Physics/Fluid)
- [GPU Physics Roadmap](https://github.com/kou42/Raven/blob/master/roadmap/new/Raven_GPU_Physics_Optimization_Roadmap.md)
- [RHI Compute SDF Roadmap](https://github.com/kou42/Raven/blob/master/roadmap/proceed/RHI_COMPUTE_SDF_ROADMAP.md)

C0 の調査・実機計測は基準文書、C1〜C9 の利用契約・検証条件・計測結果は第6節〜第14節に記録した。
