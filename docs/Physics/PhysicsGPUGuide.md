# 物理ライブラリのGPU利用ガイド

Raven本体のSceneやウィンドウを使わず、自分のCMakeプロジェクトから物理計算をGPUで動かすための手順である。

- 対象: `Raven::PhysicsGPU` と、OpenGL、Vulkan、DirectX 12のBackend
- 動く例: [`Root/Tests/PhysicsStandalone/ConsumerGPU`](../../Root/Tests/PhysicsStandalone/ConsumerGPU)
- 経緯と計測結果: [GPU Backendロードマップ](../../roadmap/physics/Raven_Physics_GPU_Backend_Roadmap.md)

ソースを `add_subdirectory` で取り込む方法と、インストールして `find_package` で使う方法（§3）がある。CPUの計算、版と互換、再配布の条件は[物理ライブラリの利用ガイド](PhysicsStandaloneGuide.md)を参照。

## 1. 必要なもの

共通: CMake 3.24以上、C++23に対応するコンパイラ（CIで確認しているのは、Visual Studio 2022とGCC）。

| Backend | OS | ビルドに必要 | 実行に必要 |
| --- | --- | --- | --- |
| OpenGL | Windows、Linux | GLFW 3.3以上 | OpenGL 4.3以上のContext（利用側が作る） |
| Vulkan | Windows、Linux | Vulkan SDKまたは同等のパッケージ（ヘッダー、Loader、`glslc`） | Vulkan 1.0、計算用のQueue |
| DirectX 12 | Windows | Windows SDK（`dxc` を含む） | Feature Level 11_0、Shader Model 6.0 |

Ubuntu 24.04では、次のパッケージで例をビルドし、GPUがなくてもCPUで動くVulkanで試せる。

```sh
sudo apt-get install cmake g++ libvulkan-dev glslc mesa-vulkan-drivers
# OpenGLも使う場合
sudo apt-get install libglfw3-dev
```

WindowsのVulkan SDKは、`scripts/bootstrap-windows-build.ps1 -InstallVulkanSdk` でも取得できる。この場合、環境変数 `VULKAN_SDK` は、実行したPowerShellの中だけで有効になる。

## 2. 例を動かす

`ConsumerGPU` フォルダを好きな場所へコピーし、その中で実行する。`<Raven>` は、リポジトリの絶対パスに置き換える。

Vulkan（Linux）:

```sh
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release -DRAVEN_SOURCE_DIR=<Raven> -DRAVEN_PHYSICS_ENABLE_GPU_VULKAN=ON
cmake --build build --parallel
ctest --test-dir build --verbose
```

DirectX 12（Windows）:

```powershell
cmake -S . -B build -G "Visual Studio 17 2022" -A x64 -DRAVEN_SOURCE_DIR=<Raven> -DRAVEN_PHYSICS_ENABLE_GPU_DX12=ON
cmake --build build --config Release --parallel
ctest --test-dir build -C Release --verbose
```

ほかのBackendは、`RAVEN_PHYSICS_ENABLE_GPU_OPENGL`、`RAVEN_PHYSICS_ENABLE_GPU_VULKAN`、`RAVEN_PHYSICS_ENABLE_GPU_DX12` を切り替える。複数を同時にONにできる。Visual Studioでは、`CMAKE_BUILD_TYPE` の代わりに `--config` を使う。

| 例 | ソース | 内容 |
| --- | --- | --- |
| `RavenPhysicsExampleCPU` | `CpuFallbackExample.cpp` | GPUを渡さずに、同じコードをCPUで動かす |
| `RavenPhysicsExampleOpenGL` | `OpenGLExample.cpp` | 表示しないウィンドウでContextを作り、GLSLを実行時に読む |
| `RavenPhysicsExampleVulkan` | `VulkanExample.cpp` | ウィンドウなしで動かす |
| `RavenPhysicsExampleDX12` | `DX12Example.cpp` | 同上 |

成功すると、`backend=2 reason=0` と表示される（`2` はGPU、`0` は失敗なし）。VulkanとDirectX 12の例は、使ったGPUの名前も表示する。`llvmpipe` や `Microsoft Basic Render Driver` は、CPUで動く実装である。

画面のないLinuxでOpenGLの例を動かす場合は、`xvfb-run -a ctest ...` のように仮想の画面を用意する。

## 3. 自分のプロジェクトへ組み込む

```cmake
set(RAVEN_BUILD_PHYSICS_STANDALONE ON)
set(RAVEN_PHYSICS_ENABLE_GPU ON)
set(RAVEN_PHYSICS_ENABLE_GPU_VULKAN ON)
add_subdirectory(<Raven> raven-physics)
target_link_libraries(<利用側> PRIVATE Raven::PhysicsGPUVulkan)
```

### インストールして使う

Backendを有効にして、ライブラリをインストールする。シェーダーも一緒に配置される。

```sh
cmake -S <Raven> -B build -DCMAKE_BUILD_TYPE=Release -DRAVEN_BUILD_PHYSICS_STANDALONE=ON \
  -DRAVEN_PHYSICS_ENABLE_GPU=ON -DRAVEN_PHYSICS_ENABLE_GPU_VULKAN=ON
cmake --build build --parallel
cmake --install build --prefix <導入先>
```

```cmake
find_package(RavenPhysics 0.1 CONFIG REQUIRED COMPONENTS GPUVulkan)
target_link_libraries(<利用側> PRIVATE Raven::PhysicsGPUVulkan)
```

構成要素の名前は `GPU`、`GPUOpenGL`、`GPUVulkan`、`GPUDX12` である。§2の例は、`RAVEN_SOURCE_DIR` の代わりに `-DCMAKE_PREFIX_PATH=<導入先>` を渡すと、インストールしたライブラリで動く。

### 手順

手順はどのBackendでも同じである。

1. Contextを作る。VulkanとDirectX 12は `VulkanComputeContext::Create()`、`DX12ComputeContext::Create()`。OpenGLは利用側が作り、`gladLoadGLLoader` で関数を読み込む。
2. シェーダーを読む（§4）。
3. `SPHExecution::GpuDevice` に、Encoder、能力、シェーダーを渡す。
4. `Initialize()` で始め、`Advance()` で進める。

```cpp
const auto context = Raven::VulkanComputeContext::Create();
const auto shaders = Raven::ph::LoadGPUSPHShaderBinaries(directory, Raven::ph::GPUPhysicsShaderFormat::VulkanSpirv);
if (context != nullptr && shaders != nullptr)
{
    const Raven::ph::SPHExecution::GpuDevice device{context->CreateCommandEncoder(), context->GetCapabilities(), {},
        std::nullopt, shaders};
    Raven::ph::SPHExecution simulation;
    simulation.Initialize(particles, settings, 1.0f / 60.0f, Raven::ph::PhysicsExecutionMode::Auto, &device);
    simulation.Advance(1);
}
```

### 守ること

- 1つのContextは、1つのスレッドから使う。OpenGLでは、そのContextをCurrentにしたスレッドである。
- OpenGLでは、計算とEncoderをContextより先に破棄する。VulkanとDirectX 12では、Contextの後に破棄してもよい。
- `IsValid()` がfalseになったContextは復帰しない。計算、Encoder、Contextを破棄して作り直す。
- DirectX 12のDeviceは、同じGPUではプロセス内で共有される。Deviceを失った場合は、そのGPUを使うすべてのContext、Encoder、Resourceを破棄してから作り直す。
- DirectX 12のDebug Layerは、プロセスで最初のDeviceを作る前に有効にする。

## 4. シェーダー

| Backend | 読むもの | ソースから使う場合の場所 | `find_package` が設定するCMake変数 |
| --- | --- | --- | --- |
| OpenGL | GLSLのソース | `<Raven>/Root/Root/Raven/Assets/Shaders` | `RavenPhysics_SHADER_SOURCE_DIR` |
| Vulkan | `.spv` | CMake変数 `RAVEN_PHYSICS_GPU_SHADER_BINARY_DIRECTORY` のフォルダ | `RavenPhysics_SHADER_BINARY_DIR` |
| DirectX 12 | `.dxil` | 同上 | 同上 |

- `.spv` と `.dxil` は、ライブラリのビルドで作られる。実行時にコンパイラは使わない。
- フォルダの既定の場所はない。プログラムが絶対パスで渡す。
- SPHは `LoadGPUSPHShaderBinaries()`、それ以外は `LoadGPUPhysicsShaderBinary()` で読む。OpenGLはどれも `LoadGPUPhysicsShader()` を使う。
- 最後の引数にGLSL / HLSLのフォルダを渡すと、ソースより古いバイナリを読み込まない。この確認は、ソースから使う場合だけにできる。インストールした場合は、引数を省略する。

## 5. 対応表

| 計算 | OpenGL | Vulkan | DirectX 12 |
| --- | --- | --- | --- |
| SPH、固定刻み | ○ | ○ | ○ |
| SPH、可変刻み | ○ | ○（倍精度に対応するGPU） | ○（倍精度に対応するGPU） |
| 格子の流体 | ○ | ○ | ○ |
| SDF（密、疎） | ○ | ○ | ○ |
| Poisson、縮約、AMR拡散（1次元） | ○ | ○ | ○ |
| SPHの比較用の近傍探索（Compact系）と計測用カウンター | ○ | × | × |
| 計算結果を使う間接描画 | ○ | × | × |
| ウィンドウなし | 利用側のContextによる | ○ | ○ |

×の2つは、独立したBackendでの対応である。剛体、柔体、連成、熱などの計算は、CPUだけで動く。

## 6. 制限

- `SPHExecution` でGPUを使えるのは、外部との連成がない場合だけである。連成を要求すると `UnsupportedFeature` になる。
- GPUの近傍の格子は、開始時の粒子と箱の範囲で固定される。粒子がその範囲を出ると `InvalidSnapshot` になる。箱の境界（`BoundaryEnabled`）を有効にすると、格子が箱全体を含む。
- 可変刻みで途中の失敗が起きた場合、Autoでも自動でCPUへ切り替わらない。固定刻みのAutoだけが、最後に確定した状態からCPUで計算し直す。
- 命令は64 Dispatchごと、または結果の確認のときにまとめて送る。完了を待つ送信は8件までで、待ち時間の上限は5秒である。
- VulkanのBufferは、CPUから書けるメモリに置かれる。
- CPUとGPUの結果は、完全には一致しない。比較の条件と許容差は、[PGB04の記録](../../roadmap/physics/Raven_Physics_GPU_Backend_PGB02_PGB04_Implementation.md#5-確認結果)にある。
- 確認済みのGPUと環境は、[PGB07の記録](../../roadmap/physics/Raven_Physics_GPU_Backend_PGB07_PGB08_Implementation.md)にある。

## 7. 失敗の理由

### Contextを作れない

`Create()` は `nullptr` を返し、2番目の引数へ理由を書く。

| `VulkanComputeError` | 意味 | 対応 |
| --- | --- | --- |
| `InstanceUnavailable` | Vulkanを初期化できない | GPUドライバーとVulkan Loaderを確認する |
| `ValidationUnavailable` | 検証レイヤーを要求したが、環境にない | SDKを入れるか、`m_IsValidationEnabled` をfalseにする |
| `DeviceNotFound` | 計算に対応するDeviceがない | GPUドライバーを確認する |
| `CpuDeviceOnly` | CPUで動くDeviceだけがある | CPUで動かす。試験では `m_IsCpuDeviceAllowed` をtrueにする |
| `DeviceUnavailable` | GPUはあるが、Deviceを作れない | GPUドライバーを確認する |

| `DX12ComputeError` | 意味 | 対応 |
| --- | --- | --- |
| `FactoryUnavailable` | DXGIを初期化できない | WindowsとGPUドライバーを確認する |
| `ValidationUnavailable` | Debug Layerを要求したが、環境にない | Windowsの「グラフィックス ツール」を入れるか、`m_IsValidationEnabled` をfalseにする |
| `SoftwareDeviceOnly` | 使えるGPUがない | CPUで動かす。試験では `m_IsWarpAllowed` をtrueにする |
| `DeviceUnavailable` | Feature Level 11_0とShader Model 6.0に対応するDeviceを作れない | GPUとドライバーの対応を確認する |

### シェーダーを読めない

`LoadGPUPhysicsShader()` と `LoadGPUPhysicsShaderBinary()` は `std::nullopt`、`LoadGPUSPHShaderBinaries()` は `nullptr` を返す。原因は、フォルダの指定の誤り、ファイルの不足、途中で切れたファイル、別の形式、ソースより古いバイナリのどれかである。

### 計算を始められない、続けられない

`GetSelectionReason()` は今の計算先を選んだ理由、`GetLastError()` は直前の操作の結果を返す。Autoで始めてCPUになった場合、`Initialize()` はtrueを返し、`GetSelectionReason()` に理由が残る。

| `SPHExecution::Reason` | 意味 |
| --- | --- |
| `None` | 失敗なし |
| `Unsupported` | GPUを渡していない、または能力が足りない（Bufferの数、Workgroupの大きさ、可変刻みでの倍精度） |
| `CapacityExceeded` | 粒子の数、座標の範囲、格子がGPUの上限を超える |
| `PrepareFailed` | 設定の値、シェーダー、Resourceの作成に問題がある |
| `DispatchFailed` | 命令を記録または送信できない。Deviceの喪失を含む |
| `ReadbackFailed` | 結果を読み戻せない。Deviceの喪失を含む |
| `ReadbackTimedOut` | 指定した時間に結果が届かない |
| `InvalidSnapshot` | 粒子が格子の範囲を出た、または結果に有限でない値があるため、確定できない |
| `UnsupportedFeature` | 外部との連成を要求した、または可変刻みの途中で計算先を変えようとした |
| `InvalidArgument` | 引数が正しくない、または初期化していない |
| `CpuLowerMeasuredCost` | 渡した計測値（`AutoCost`）ではCPUの方が速い。失敗ではない |

### CMakeが停止する

| メッセージ | 対応 |
| --- | --- |
| `... requires RAVEN_BUILD_PHYSICS_STANDALONE`、`... requires RAVEN_PHYSICS_ENABLE_GPU` | 示された変数もONにする |
| `RAVEN_PHYSICS_ENABLE_GPU_DX12 is only available on Windows` | Windows以外ではOFFにする |
| `Could NOT find Vulkan` | Vulkan SDKを入れ、`VULKAN_SDK` を設定する |
| `Could not find RAVEN_PHYSICS_GLSLC`、`Could not find RAVEN_PHYSICS_DXC` | `glslc` / `dxc` を入れるか、同じ名前の変数で絶対パスを渡す |
| `glfw3` が見つからない | GLFWを入れるか、先に `glfw` ターゲットを用意する |
