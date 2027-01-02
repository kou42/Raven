# アニメーションライブラリの利用ガイド

Raven本体のScene、描画、物理、ウィンドウを使わず、自分のCMakeプロジェクトからアニメーションの計算を使うための手順である。

- 動く例: [`Root/Tests/AnimationStandalone/Consumer`](../../Root/Tests/AnimationStandalone/Consumer)
- 経緯と検証結果: [Raven AnimationSystem Separation](../../roadmap/animation/Raven_AnimationSystem_Separation_Roadmap.md)（§11 ANS07）

**配布について:** リポジトリにライセンスのファイルがない。インストールの機能は、第三者への再配布の許可を意味しない（§8）。

## 1. 必要なもの

- CMake 3.24以上
- C++23に対応する64 bitのコンパイラ
- Graphics SDK、GLFW、Threadのライブラリは不要

CIは、Windows（Visual Studio 2022、x64）とUbuntu 24.04（GCC 13、x86-64）の、DebugとReleaseを確認する。それ以外の環境（ARM、macOS、32 bitなど）は未確認である。

## 2. ビルドとインストール

`<Raven>` はリポジトリ、`<導入先>` は好きなフォルダの絶対パスに置き換える。

Linux:

```sh
cmake -S <Raven> -B build -DCMAKE_BUILD_TYPE=Release -DRAVEN_BUILD_ANIMATION_STANDALONE=ON
cmake --build build --parallel
cmake --install build --prefix <導入先>
```

Windows。DebugとReleaseは混ぜられないため、使う構成をすべてインストールする。

```powershell
cmake -S <Raven> -B build -G "Visual Studio 17 2022" -A x64 -DRAVEN_BUILD_ANIMATION_STANDALONE=ON
cmake --build build --config Release --parallel
cmake --build build --config Debug --parallel
cmake --install build --config Release --prefix <導入先>
cmake --install build --config Debug --prefix <導入先>
```

Debugのライブラリは名前の末尾に `d` が付くため、同じ場所に置ける。インストールした後で、フォルダごと別の場所へ移してもよい。

| CMakeのオプション | 既定 | 内容 |
| --- | --- | --- |
| `RAVEN_BUILD_ANIMATION_STANDALONE` | OFF | `Raven::AnimationCPU`（静的ライブラリ）を作る |
| `RAVEN_ANIMATION_BUILD_TESTS` | OFF | テストを作る。上のオプションが必要 |
| `RAVEN_ANIMATION_INSTALL` | 直接ビルドするときだけON | インストールの規則を作る。`add_subdirectory` ではOFF |

物理ライブラリも使う場合は、`-DRAVEN_BUILD_PHYSICS_STANDALONE=ON` を一緒に渡す。共通のヘッダーがあるため、同じ場所へ入れるときは、両方を同じ版のRavenから作る。

## 3. 自分のプロジェクトから使う

`CMakeLists.txt`:

```cmake
cmake_minimum_required(VERSION 3.24)
project(MyAnimation LANGUAGES CXX)
find_package(RavenAnimation 0.1 CONFIG REQUIRED)
add_executable(MyAnimation main.cpp)
target_link_libraries(MyAnimation PRIVATE Raven::AnimationCPU)
```

`main.cpp`:

```cpp
#include "Raven/Animation/AnimationSystem.h"
#include "Raven/Animation/Animator.h"

#include <cstdio>
#include <memory>

int main()
{
    auto clip = std::make_shared<Raven::AnimationClip>(1.0f);
    clip->GetTransformTrack().PositionKeys = {
        { 0.0f, Raven::math::Vec3(0.0f, 0.0f, 0.0f) },
        { 1.0f, Raven::math::Vec3(2.0f, 0.0f, 0.0f) }
    };

    Raven::Animator animator;
    animator.Play(clip);
    for (int step = 0; step < 30; ++step)
    {
        const Raven::TransformPose pose = Raven::AnimationSystem::Update(animator, 1.0f / 60.0f);
        std::printf("x=%f\n", pose.Position.x);
    }
    return 0;
}
```

```sh
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release -DCMAKE_PREFIX_PATH=<導入先>
cmake --build build
```

インストールせずに、`RAVEN_BUILD_ANIMATION_STANDALONE` をONにして `add_subdirectory(<Raven>)` する方法も使える。リンクする名前は同じである。

`Root.sln` は同じソースをRaven本体へ直接組み込み、このライブラリを使わない。Raven本体とこのライブラリを、同じ実行ファイルへ混ぜない。

## 4. 使える計算と入出力

名前空間は `Raven`、ヘッダーの場所は `Raven/Animation/` からの相対である。時間の単位は秒である。

| 分野 | 主な入口 | 入力 → 出力 |
| --- | --- | --- |
| Clip | `AnimationClip.h` | キーと時刻 → `TransformPose`、`SkeletonPose` |
| 骨格 | `Skeleton.h`、`SkeletonPose.h` | 各Boneの親からの姿勢 → 骨格全体の行列 |
| 再生、CrossFade | `Animator.h` | Clip、`BlendTree1D` と時間刻み → 姿勢 |
| 状態の切り替え | `AnimatorStateMachine.h` | 状態、条件、変数 → `Animator` の更新 |
| 1件、複数件の更新 | `AnimationSystem.h` | `AnimationUpdateTarget` の列 → 同じ順番の `TransformPose` |
| Motion Matching | `MotionDatabase.h`、`MotionQueryBuilder.h`、`MotionMatcher.h` | Clipの集まりと検索条件 → `SkeletonPose` |
| Skinning | `Skinning.h` | 骨格、姿勢、頂点と重み → 行列、変形後の位置 |
| Bake | `AnimationSignalBake.h` | 全体の移動だけを持つClip → 一定間隔のキーを持つClip |

Bakeは、BoneやPropertyのTrackを持つClipを受け付けない。

### 座標の規約

- 行列は列ベクトルへ左から掛ける（`p' = M * p`）。格納は行優先である。
- 子の全体行列は `親の全体行列 * 子の行列`、Skinningの行列は `現在の全体行列 * Bindの逆行列` である。
- 回転はQuaternion（`math::Quat`）で扱う。長さの単位と上方向の軸は、変換しない。渡したデータの規約のまま計算する。

### 公開の範囲

- **公開ヘッダー:** [`cmake/RavenAnimationSources.cmake`](../../cmake/RavenAnimationSources.cmake) の `RAVEN_ANIMATION_STANDALONE_HEADERS`。
- **補助ヘッダー:** それ以外のインストールされるファイル（`Raven/Core` と `Raven/Math`）。公開ヘッダーが見せる型（`math::Vec3` など）は使えるが、直接includeする使い方は保証しない。

## 5. 所有、Thread、失敗

- **共有して所有:** `Animator` などは、渡されたClip、Blend Treeを `shared_ptr` で保持する。
- **借用:** `Animator::SetSkeleton` に渡す骨格は `Animator` より、`AnimatorStateMachine` に渡す `Animator` は `AnimatorStateMachine` より長く生存させる。
- **Thread:** 1つの `Animator` や `AnimatorStateMachine` を、複数のThreadから同時に使わない。別々の `Animator` は同時に更新でき、変更しないClip、骨格、Blend Treeは共有できる。
- **並列実行:** ライブラリはThreadを作らない。RavenのJobSystemを使う `AnimationBatchExecutor` は含まれない。

| 入口 | 失敗の示し方 | 失敗後の状態 |
| --- | --- | --- |
| `AnimationSystem::TryUpdateBatch` | `AnimationBatchResult` | 入力の誤りでは、どの対象も出力も変わらない |
| 登録や切り替え（`AddState`、`CrossFade` など） | `false`、または無効な番号 | 各ヘッダーの説明を参照 |
| `EvaluateSkinnedPositions` | `false` | 入力の誤りでは、出力は変わらない |
| `BakeAnimationPosition` | `SignalResult` の `m_Status` | 入力のClipは変わらない |

メモリの確保に失敗した例外は、そのまま伝わる。評価の途中で例外が起きた場合、それまでに更新した対象は元へ戻らない。

## 6. 対応していないもの

- Scene、Component、キャラクターの移動、Ragdoll、物理との連成
- GPUでのSkinning、描画、アニメーションのファイル（FBX、glTFなど）の読み込み
- 共有ライブラリ（DLL）、C言語のAPI、Python、C#

コンパイラや構成の違いで、結果がビット単位で一致することは保証しない。

## 7. 版と互換

版は `CMakeLists.txt` の `project(... VERSION ...)` に1つだけ置き、物理ライブラリと共有する。現在は0.1.0である。

- 保証するのは、0.1の中でのソースの互換だけである。`find_package(RavenAnimation 0.1)` は0.2.0を受け付けない。
- **バイナリの互換は保証しない。** 版、コンパイラ、オプションのどれかを変えたら、ライブラリと利用側の両方を作り直す。
- 補助ヘッダーと、計算結果のビット単位の一致は、互換の対象に含めない。

## 8. ライセンス

リポジトリにRavenのライセンスのファイルがない。配布物に第三者のコードは含まれない。第三者へ渡す前に、Ravenの権利者がライセンスを決める必要がある。

## 9. ライブラリを変更したとき

次のコマンドが、ビルド、テスト、インストール、外部からの利用をまとめて確認する。`<出力先>` は、リポジトリの外にある新しいフォルダを指定する。

```sh
python scripts/test-animation-standalone.py --package --with-physics --output <出力先>
```

ソースやヘッダーを追加する場合は、`cmake/RavenAnimationSources.cmake` と `scripts/audit-animation-includes.py` の両方へ加える。片方だけでは、このコマンドが失敗する。
