# 物理ライブラリの利用ガイド

Raven本体のScene、描画、ウィンドウを使わず、自分のCMakeプロジェクトから物理計算を使うための手順である。

- 動く例: [`Root/Tests/PhysicsStandalone/Consumer`](../../Root/Tests/PhysicsStandalone/Consumer)（CPU）、[`ConsumerGPU`](../../Root/Tests/PhysicsStandalone/ConsumerGPU)（GPU）、[`ConsumerExperiment`](../../Root/Tests/PhysicsStandalone/ConsumerExperiment)（描画なしの実験）
- GPU計算の使い方: [物理ライブラリのGPU利用ガイド](PhysicsGPUGuide.md)
- 経緯と検証結果: [Raven Physics Standalone](../../roadmap/physics/Raven_Physics_Standalone_Roadmap.md)

**配布について:** リポジトリにライセンスのファイルがない。インストールの機能は、第三者への再配布の許可を意味しない（§8）。

## 1. 必要なもの

- CMake 3.24以上
- C++23に対応する64 bitのコンパイラ
- CPUだけを使う場合、Graphics SDK、GLFW、ウィンドウは不要

| 環境 | 確認 |
| --- | --- |
| Windows、Visual Studio 2022、x64、Debug / Release | CIで毎回実行する |
| Ubuntu 24.04、GCC 13、x86-64、Debug / Release | CIで毎回実行する |
| Ubuntu 24.04、Clang 18の利用側と、GCC 13で作ったライブラリ（Release） | PHS09で1回実行した |
| 上記以外（ARM、macOS、32 bitなど） | 未確認 |

## 2. ビルドとインストール

`<Raven>` はリポジトリ、`<導入先>` は好きなフォルダの絶対パスに置き換える。

Linux:

```sh
cmake -S <Raven> -B build -DCMAKE_BUILD_TYPE=Release -DRAVEN_BUILD_PHYSICS_STANDALONE=ON
cmake --build build --parallel
cmake --install build --prefix <導入先>
```

Windows。DebugとReleaseは混ぜられないため、両方をインストールする。利用側をReleaseでしかビルドしない場合は、Releaseだけでよい。

```powershell
cmake -S <Raven> -B build -G "Visual Studio 17 2022" -A x64 -DRAVEN_BUILD_PHYSICS_STANDALONE=ON
cmake --build build --config Release --parallel
cmake --build build --config Debug --parallel
cmake --install build --config Release --prefix <導入先>
cmake --install build --config Debug --prefix <導入先>
```

Debugのライブラリは名前の末尾に `d` が付くため、同じ場所に置ける。インストールした後で、フォルダごと別の場所へ移してもよい。

| CMakeのオプション | 既定 | 内容 |
| --- | --- | --- |
| `RAVEN_PHYSICS_ENABLE_JOBS` | ON | 複数Threadでの計算（JobSystem、JobGraph） |
| `RAVEN_PHYSICS_USE_RAVEN_HEAP` | ON | 疎な格子の索引にRavenのHeapAllocatorを使う。OFFなら標準のHeap |
| `RAVEN_PHYSICS_ENABLE_GPU` など | OFF | GPU計算。[GPU利用ガイド](PhysicsGPUGuide.md)を参照 |
| `RAVEN_PHYSICS_INSTALL` | 直接ビルドするときだけON | インストールの規則を作る。`add_subdirectory` ではOFF |

静的ライブラリだけを作る。利用側の共有ライブラリへ組み込む場合、Linuxでは `-DCMAKE_POSITION_INDEPENDENT_CODE=ON` を付けてビルドする。

## 3. 自分のプロジェクトから使う

`CMakeLists.txt`:

```cmake
cmake_minimum_required(VERSION 3.24)
project(MyPhysics LANGUAGES CXX)
find_package(RavenPhysics 0.1 CONFIG REQUIRED)
add_executable(MyPhysics main.cpp)
target_link_libraries(MyPhysics PRIVATE Raven::PhysicsCPU)
```

`main.cpp`:

```cpp
#include "Raven/Physics/RigidBody/RigidBodyWorld.h"

#include <cstdio>

int main()
{
    Raven::ph::RigidBodyWorld world;
    Raven::ph::RigidBodyDescription floor{};
    floor.Shape.Type = Raven::ColliderType::Plane;
    floor.Type = Raven::BodyType::Static;
    world.CreateBody(floor);

    Raven::ph::RigidBodyDescription ball{};
    ball.Shape.Type = Raven::ColliderType::Sphere;
    ball.Shape.Radius = 0.5f;
    ball.Pose.Position = {0.0f, 2.0f, 0.0f};
    const Raven::ph::RigidBodyId ballId = world.CreateBody(ball);

    for (int step = 0; step < 180; ++step)
    {
        if (world.Step(1.0f / 60.0f) != Raven::ph::RigidBodyStepResult::Completed)
        {
            return 1;
        }
    }
    Raven::ph::ShapePose pose{};
    if (world.TryGetPose(ballId, pose) == false)
    {
        return 1;
    }
    std::printf("height=%f\n", pose.Position.y);
    return 0;
}
```

```sh
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release -DCMAKE_PREFIX_PATH=<導入先>
cmake --build build
```

- C++23、ヘッダーの場所、必要な定義、Threadのライブラリは、リンクするだけで設定される。定義（`RAVEN_PHYSICS_ENABLE_JOBS` など）を利用側で上書きしない。
- インストールせずに、`RAVEN_BUILD_PHYSICS_STANDALONE` をONにして `add_subdirectory(<Raven>)` する方法も使える。リンクする名前は同じである。

### 構成要素

`find_package(RavenPhysics 0.1 CONFIG REQUIRED COMPONENTS ...)` で選ぶ。省略するとCPUだけになる。

| 構成要素 | リンクする名前 | 利用側に必要 |
| --- | --- | --- |
| `CPU` | `Raven::PhysicsCPU` | なし（Jobsが有効な場合は、OSのThreadライブラリ） |
| `GPU` | `Raven::PhysicsGPU` | なし |
| `GPUOpenGL` | `Raven::PhysicsGPUOpenGL` | GLFW 3.3以上 |
| `GPUVulkan` | `Raven::PhysicsGPUVulkan` | Vulkan SDK |
| `GPUDX12` | `Raven::PhysicsGPUDX12` | Windows SDK |

ビルド時に有効にしなかった構成要素を要求すると、CMakeが使える構成要素を示して停止する。CPUだけを要求すれば、GPUを含む配布物でもGLFWとVulkan SDKは不要である。

### 構成の組み合わせ

| 利用側の構成 | 使われるライブラリ |
| --- | --- |
| Release、RelWithDebInfo、MinSizeRel | Release |
| Debug（Windows） | Debug。インストールしていなければ、リンクが `LNK2038` で失敗する |
| Debug（Linux） | Debug。なければReleaseを使う |

Windowsでは、Cランタイムの種類（`CMAKE_MSVC_RUNTIME_LIBRARY`）を、ライブラリと利用側で同じにする。

## 4. 使える計算

名前空間は `Raven::ph`、ヘッダーの場所は `Raven/Physics/` からの相対である。

| 分野 | 主な入口 | ヘッダー |
| --- | --- | --- |
| 剛体 | `RigidBodyWorld` | `RigidBody/RigidBodyWorld.h` |
| 固定Stepと連成 | `SimulationWorld` | `Standalone/SimulationWorld.h` |
| 衝突形状、接触、候補 | `ShapeContact`、`TriangleBVH`、`ProxyBroadPhase` など | `Collision/` |
| 流体 | `SPHSolver`、MAC格子 | `Fluid/SPHSolver.h`、`Fluid/MacFluidReference.h` |
| 柔体 | `SoftBodySolver` | `SoftBody/SoftBodySolver.h` |
| 連続体（FEM） | `ContinuumWorld`、線形・超弾性の静解析 | `Continuum/` |
| 熱 | `ThermalWorld`、格子の温度場 | `Thermal/` |
| 電磁気 | `ElectromagneticWorld`、Yee格子 | `Electromagnetism/` |
| 天体 | `AstroGravityWorld` | `Astro/AstroGravityWorld.h` |
| 場、距離場（SDF） | `DenseSDFGrid`、`SparseSDFSnapshot` | `Field/` |
| 格子の数値計算 | 輸送、Poisson、AMR、線形ソルバー | `Numerical/` |
| 質量特性、保存量 | `ConservationLedger` など | `Conservation/` |
| 並列実行 | `Raven::JobSystem` | `Raven/Core/Jobs/JobSystem.h`（Jobsが有効な場合だけ） |

### 描画なしの実験で使う

[`ConsumerExperiment`](../../Root/Tests/PhysicsStandalone/ConsumerExperiment) は、剛体の計算を、Ravenの実験の仕組み（記録、再生、一括実行）から使う例である。

```sh
cmake -S <Raven>/Root/Tests/PhysicsStandalone/ConsumerExperiment -B build-experiment -DCMAKE_BUILD_TYPE=Release \
  -DCMAKE_PREFIX_PATH=<導入先> -DRAVEN_SOURCE_DIR=<Raven>
cmake --build build-experiment --parallel
build-experiment/ExperimentPhysicsTests
build-experiment/ExperimentPhysicsBenchmark
```

- 実験の仕組み（`Raven/Experiment`）はパッケージに含まれない。リポジトリのソースからビルドするため、`RAVEN_SOURCE_DIR` を渡す。
- `RAVEN_PHYSICS_ENABLE_JOBS` をONにしてインストールしたライブラリが必要である。
- 別の実験を作る場合は、`RigidBodyPushEnvironment` と同じように `Environment` を実装し、`RunEnvironmentBatch` へ渡す。環境ごとにWorldを1つ所有させる。
- 再生は、初期状態から同じ操作を与え直す。途中の状態の保存と復元には対応しない（§6）。

### 公開の範囲

- **公開ヘッダー:** [`cmake/RavenPhysicsSources.cmake`](../../cmake/RavenPhysicsSources.cmake) の `RAVEN_PHYSICS_STANDALONE_HEADERS` と、上の `JobSystem.h`。GPUは [`cmake/RavenPhysicsGPUSources.cmake`](../../cmake/RavenPhysicsGPUSources.cmake) の `..._HEADERS`。
- **補助ヘッダー:** それ以外のインストールされるファイル（`Raven/Math` を含む）。公開ヘッダーのコンパイルに必要な分だけを置く。公開ヘッダーが見せる型（`math::Vec3` など）は使えるが、直接includeする使い方は保証しない。
- `JobGraph` の型は公開しない。計算の実行方法として `JobGraph` を選ぶことはできる。

## 5. 所有、Thread、失敗

- **所有:** 各Worldは、自分で作った剛体、接触などを所有する。`Register...` で渡す物体、場、流体の参加者は利用側が所有する。破棄する前に登録を外す。
- **借用:** `span` や参照を返す関数の結果は、対象を変更する次の操作までに使う。
- **Thread:** 1つのWorldを、複数のThreadから同時に使わない。別々のWorldは同時に使える（剛体で確認）。JobSystemは利用側が所有し、計算中は破棄しない。
- **例外:** メモリの確保の失敗や、利用側の処理の例外は、そのまま伝わる。

| 入口 | 失敗の示し方 | 失敗後の状態 |
| --- | --- | --- |
| `RigidBodyWorld` の変更 | `false`、または無効なID | 呼ぶ前のまま |
| `RigidBodyWorld::Step` | `RigidBodyStepResult` | 呼ぶ前のまま |
| `SimulationWorld::Step`、`Advance` | `SimulationStepResult` | 種類によって異なる。途中まで変わった場合は、`ClearFault()` まで次のStepを拒否する |
| `SPHSolver`、`SoftBodySolver`、`ThermalWorld` のStep | 有限でない時間刻みでは何もしない | 呼ぶ前のまま |
| 電磁気、天体の力の計算 | `false` | 各ヘッダーの説明を参照 |
| 連続体、格子の計算 | `ContinuumStatus`、`GridTransportStatus` など | 各ヘッダーの説明を参照 |
| 保存量の観測と台帳 | `...ObservationError`、`LedgerError` など | 各ヘッダーの説明を参照 |

## 6. 対応していないもの

- 保存と復元（Scene Replay、Muninn）、Scene、Component、Ragdoll、キャラクターの移動
- 剛体とSDFの衝突、Capsule Sweep、接地の判定、関節モーター、動くMesh形状。Meshと接触する形は、Capsuleだけである
- 柔体と剛体の連成、格子の流体と剛体の連成。`SimulationWorld` が扱う連成は、流体と剛体、剛体の接触による熱伝導の2つだけである
- `SparseSDFSnapshot` の作成。CPUのライブラリだけでは作れず、GPUの構成要素を使う
- 共有ライブラリ（DLL）、C言語のAPI、Python、C#
- `Raven::PhysicsCore`（基礎の計算だけを分けたライブラリ）。`Raven::PhysicsCPU` が全分野を含む

CPUとGPU、Jobsの有無、コンパイラの違いで、結果がビット単位で一致することは保証しない。

## 7. 版と互換

版は `CMakeLists.txt` の `project(... VERSION ...)` に1つだけ置く。現在は0.1.0である。

| 変わる数字 | 意味 |
| --- | --- |
| 0.1.0 → 0.1.1 | 公開ヘッダーを使うコードは、書き換えずに再コンパイルできる |
| 0.1.0 → 0.2.0 | 公開の型や関数が変わる場合がある。`find_package(RavenPhysics 0.1)` は0.2.0を受け付けない |

- 保証するのは、ソースの互換だけである。**バイナリの互換は保証しない。** 版、コンパイラ、オプションのどれかを変えたら、ライブラリと利用側の両方を作り直す。
- 補助ヘッダーと、計算結果のビット単位の一致は、互換の対象に含めない。

## 8. ライセンスと第三者のコード

事実だけを記す。再配布してよいかの判断は含まない。

| 対象 | 状態 | 配布物に入る条件 |
| --- | --- | --- |
| Raven | リポジトリにライセンスのファイルがない | 常に |
| `glad.h`、`glad.c`（生成物） | ファイルに著作権とライセンスの記載がない | `GPUOpenGL` を有効にした場合 |
| `khrplatform.h` | Khronosの許諾文がファイルにある | `GPUOpenGL` を有効にした場合 |
| GLFW、Vulkan Loader、Windows SDK | 配布物に入れない。利用側が用意する | — |
| `glslc`、`dxc` | ビルドだけに使い、配布物に入れない | — |

第三者へ渡す前に、Ravenの権利者がライセンスを決める必要がある。それまでは、配布物を公開しない。

## 9. 困ったとき

| 症状 | 対応 |
| --- | --- |
| `Could not find a package configuration file provided by "RavenPhysics"` | `CMAKE_PREFIX_PATH` に導入先を渡す |
| `RavenPhysics was installed without the component ...` | その構成要素を有効にして、ライブラリを作り直す |
| `... compatible with requested version` | 版が合わない。§7を参照 |
| `LNK2038`（`_ITERATOR_DEBUG_LEVEL` の不一致） | 利用側の構成（DebugかRelease）に合うライブラリもインストールする |
| `LNK2038`（`RuntimeLibrary` の不一致） | `CMAKE_MSVC_RUNTIME_LIBRARY` をライブラリと利用側で揃える |
