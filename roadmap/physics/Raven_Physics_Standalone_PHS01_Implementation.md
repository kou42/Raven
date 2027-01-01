---
schema_version: 1
id: raven-physics-standalone-phs01-implementation
title: "Raven Physics Standalone — PHS01 独立CPUターゲットと外部Consumer実装記録"
category: physics
document_type: implementation-record
parent_id: raven-physics-standalone
verification: passed
reviewed_at: "2027-01-01"
scope: "PHS00の明示33 cpp、opt-in CMake静的ライブラリ、CTest、別CMakeプロジェクトでの利用、MSBuild所有監査。"
status_evidence: "Linux GCC 14.2 / CMake 4.5.2 Debug・Release、各4 CTest＋別Consumer 1 CTest、18 header×2、実依存129ファイル、所有監査成功。Windows/Linux独立CIは#682とmasterで各4/4成功、#682マージ済み。既存PR Windows Debug/Release buildも成功。master Debug追跡中（全体実行回帰は別ゲート）。"
tags: [physics, standalone, cmake, cpu, consumer]
---

# PHS01 — 独立CPU Coreライブラリの最小成立

- 親計画: [Raven Physics Standalone Roadmap](Raven_Physics_Standalone_Roadmap.md)
- 基準: [master cd602ad7](https://github.com/kou42/Raven/commit/cd602ad7f8aef83029480a49c2497acf0c954b8e)（[#681](https://github.com/kou42/Raven/pull/681) マージ済み）。2027-01-01 JST、ユーザーから #681 マージ報告とPHS01着手の明示的依頼を受領。
- 対象: [PHS00 Baseline §4.2](Raven_Physics_Standalone_PHS00_Baseline.md#42-phs01-の最小候補33翻訳単位実証済み) の33 cppのみ。57 cpp拡張採用、製品アルゴリズムの変更、PHS02以降の分離・正式配布は行わない。
- 実装完了、Linuxの採用範囲のテスト成功。Windows独立構成をCIで確認するまで検証は `partial`、PHS01の正式完了はレビュー待ち。

## 1. ビルド境界

| 項目 | 決定 |
| --- | --- |
| CMake入口 | [CMakeLists.txt](../../CMakeLists.txt)、CMake 3.24以上、`RAVEN_BUILD_PHYSICS_STANDALONE=ON` でのみC++を有効化 |
| ライブラリ | `RavenPhysicsCPU`（STATIC）、利用側の名前 `Raven::PhysicsCPU`。C++23を公開使用要件、Threads::Threadsを伝播。 |
| ソース一覧 | [RavenPhysicsSources.cmake](../../cmake/RavenPhysicsSources.cmake) の明示33件。Physics 25 / Core 6 / Graph 2。Math はヘッダー経由。 |
| CMake/MSBuild | 独立プロセスのsource-buildと既存Root.slnは別。従来の `Raven.Runtime.Items.props`（25 CPP）・`Raven.Foundation.Items.props`（8 CPP）は一切変更しない。同じ実行ファイルへの両構成の二重リンクは禁止。 |
| 公開 include | `Root/Root`、既存 `#include "Raven/Physics/..."` をそのまま利用。全ヘッダーを安定APIとして公開する意味ではない。 |
| 組込み | `add_subdirectory`（ソース利用）と `target_link_libraries`。install/export/find_package、DLL ABI、配布許諾、バイナリ互換はPHS09。 |
| 依存 | CPUのみ。Graphics/Vulkan/GLFW/DirectX/Editorを探索・初期化しない。PHS01では既存リンク依存のJobs/Graph/HeapAllocatorを残し、PHS02で任意化する。 |
| MSVC | 既存Raven.Common.propsの `/utf-8`, `NOMINMAX`, `_ENABLE_EXTENDED_ALIGNED_STORAGE` と同じ設定を伝播。Debug/Releaseを同じツールチェーン・CRTでビルドする。 |
| Tests | `RAVEN_PHYSICS_BUILD_TESTS=ON` は明示opt-in。CTestの既存3回帰と全object強制リンク、18のヘッダー単独TUを、製品archiveとは別に構築。 |

```mermaid
flowchart TD
    EX[外部 CMake project] --> CPU[Raven::PhysicsCPU STATIC]
    CPU --> P[Physics 25 cpp]
    CPU --> S[Core 6 + Graph 2 cpp]
    P --> M[Math headers]
    S --> T[Threads]
    TEST[CTest / header checks] --> CPU
    ROOT[既存 Root.sln] --> MS[Runtime / Foundation 既存構成]
```

`Raven::PhysicsCore` の独立した別ターゲットはまだ作らない。同じ翻訳単位を複数archiveに入れないため、PHS01の最小CPU対象を1つの正確な名前とmanifestで管理する。将来のCore/CPU/Execution分割はPHS02以降で承認する。

## 2. 外部プロジェクトからの利用方法

必要環境: CMake 3.24以上、C++23対応コンパイラ、Python 3.10以上（検証スクリプト用）。WindowsはVisual Studio 2022 x64のC++ツールセット、LinuxはGCC/Make/binutils。Ravenのcheckoutを用意するが、Window/GPU SDKやRoot.slnのビルドは不要。

Linuxでライブラリと回帰検証をビルド:

```bash
cmake -S . -B /tmp/raven-physics-release \
  -DRAVEN_BUILD_PHYSICS_STANDALONE=ON \
  -DRAVEN_PHYSICS_BUILD_TESTS=ON -DCMAKE_BUILD_TYPE=Release
cmake --build /tmp/raven-physics-release --parallel 4
ctest --test-dir /tmp/raven-physics-release --output-on-failure
```

Windows/Linux共通の一括検証（WindowsはVS 2022 x64、LinuxはUnix Makefiles。出力先はcheckout外の未作成ディレクトリ）:

```bash
python scripts/test-physics-standalone.py --configuration both --jobs 4 \
  --output /tmp/raven-physics-verification
```

Windows PowerShellでは `--output "$env:TEMP/raven-physics-verification"` を指定。構成毎にCMake configure/build/CTest、checkout外 Consumer コピー・別 configure/build/CTest、ログ/report.jsonを生成する。CMakeがPATHにない場合は `--cmake` を指定できる。

外部CMake projectの最小例（[実際のConsumer CMakeLists](../../Root/Tests/PhysicsStandalone/Consumer/CMakeLists.txt) と [smoke](../../Root/Tests/PhysicsStandalone/Consumer/ExternalConsumerSmoke.cpp)）:

```cmake
cmake_minimum_required(VERSION 3.24)
project(MySimulation LANGUAGES CXX)
set(RAVEN_BUILD_PHYSICS_STANDALONE ON)
set(RAVEN_PHYSICS_BUILD_TESTS OFF)
add_subdirectory("${RAVEN_SOURCE_DIR}" raven-physics)
add_executable(MySimulation main.cpp)
target_link_libraries(MySimulation PRIVATE Raven::PhysicsCPU)
```

```cpp
#include "Raven/Physics/Conservation/MassProperties/PrimitiveMassProperties.h"

int main()
{
    namespace Conservation = Raven::ph::conservation;
    const auto result = Conservation::ComputeSphereMassProperties(2.0, {Conservation::MassInputKind::Mass, 5.0});
    return result.m_Value.has_value() ? 0 : 1;
}
```

`cmake -S <外部プロジェクト> -B <ビルド先> -DRAVEN_SOURCE_DIR=<Ravenのcheckout>` として利用。Consumerに物理CPPを直接追加したりGraphicsのinclude、リンク設定を持ち込んだりしない。`Root/Tests/PhysicsStandalone/Consumer` をcheckout外へコピーして同じ手順で検証できる。

## 3. 検証記録

環境: Debian 13 x86-64、GCC 14.2.0、CMake/CTest 4.5.2、GNU Make、GNU binutils。固定基準SHAの対象ソースとヘッダーをGitHubから取得しblob SHAを照合した部分checkout相当で実行。変更したのはCMake・テスト・検証・記録のみ。Windows Root.slnはLinuxでビルドしていない。出力は一時ディレクトリでリポジトリへ登録しない。

実行: `python scripts/test-physics-standalone.py --configuration both --jobs 6 --output <checkout外の新規ディレクトリ> --cmake <CMake 4.5.2の実行ファイル>`。スクリプトの終了コード0。

| テスト | Debug | Release |
| --- | --- | --- |
| 33 CPP CMake static archive | PASS | PASS |
| PhysicsStandaloneMassProperties | PASS | PASS |
| PhysicsStandaloneContinuumMaterial | PASS | PASS |
| PhysicsStandaloneConservationNumerical | PASS | PASS |
| PhysicsStandaloneWholeArchive | PASS | PASS |
| 18ヘッダー単独compile（専用OBJECT target） | 18/18 | 18/18 |
| Checkout外の別CMake Consumer | PASS | PASS |
| 実コンパイル依存・ELF記号/NEEDED | PASS | PASS |
| archive bytes | 15,611,670 | 474,368 |

合計: Root CTest 8/8、外部Consumer CTest 2/2、ヘッダー36/36。新規CMake buildの標準設定ログでwarning/errorなし（追加の網羅的警告監査ではない）。CMake標準Releaseの最適化設定とPHS00の手動`-O2`は異なり、サイズ差は性能改善を示さない。CPU option OFFのconfigure/build成功、TestsのみONで明示エラーになることも確認。

スモークは球の慣性・不正半径、線形弾性材料・不正Poisson比、半開格子、借用FieldViewの更新・範囲外・短いstorage、SparseTileGrid追加/削除、2セルPoissonの既知解、Serial/SIMD/Jobs/JobGraphの内積、長さ不一致、null Jobs fallback、明示Stopを確認。Releaseでもチェックは無効化しない。WholeArchiveはLinux/MSVCでサポートされるCMakeの`LINK_LIBRARY:WHOLE_ARCHIVE`を利用して未使用objectも含める。

[検証スクリプト](../../scripts/test-physics-standalone.py) はPHS00の固定manifestとの完全一致、全 `.Items.props` のソース所有、Linuxのarchive各翻訳単位のdepfile、製品archiveの定義・consumer未解決symbol、リンク済みELF NEEDEDを確認する。今回Debug/Releaseとも異なる実依存129ファイル（Physics70 / Math28 / Core22 / Graph9、CPP含む）。Scene / Renderer / RHI / Platform / UI / Audio / Raven Diagnostics / Debug / Testsへの到達なし。NEEDEDは `libstdc++.so.6`, `libm.so.6`, `libgcc_s.so.1`, `libc.so.6` のみ。既存MSBuild所有は一致。CIのWindowsではGNU depfile/ELF監査を実行しない（対象外）、whole-archive/独立実行は同様に試験する。

## 4. CI と残りのゲート

- [Physics Standalone CPU CI](../../.github/workflows/physics-standalone.yml) を既存Windows Build/GPU/roadmap workflowとは別に追加。ubuntu-24.04 / windows-2022 × Debug / Release。SDK bootstrapなし。既存Windows Buildは変更なし。ジョブはログとreport.jsonをartifactとして保存。
- Windows MSVC x64のCPU独立 configure/build/run、既存Root.sln回帰の新PR CI結果を確認待ち。GitHub Actions実行前に成功扱いにしない。Clang・他OS/CPUは未検証。
- Scene/Muninn/GPU全回帰、他のPhysics Domain、ASan/UBSan/リーク再実行、性能閾値、install/export/ABI/ライセンス条件は今回の検証対象外。PHS00の部分検証記録を維持する。
- 33件以上のDomain追加・Jobs任意化・Runtimeとの共通target移行は独立承認。PHS02以降は自動着手しない。

## 5. #682 マージ後の追記（2027-01-01 JST）

- [#682](https://github.com/kou42/Raven/pull/682) マージ済み（[master bfb8ef7c](https://github.com/kou42/Raven/commit/bfb8ef7c3064909878ddc464466ac8025b1d7494)）。ユーザーからPHS02開始依頼を受領。PHS01の独立CPU構成は [PR CI](https://github.com/kou42/Raven/actions/runs/53117606683) および [master CI](https://github.com/kou42/Raven/actions/runs/53118268012) のWindows/Linux Debug/Release各4/4成功。 [roadmap CI](https://github.com/kou42/Raven/actions/runs/53117606792) も成功。
- [既存Windows Build（PR）](https://github.com/kou42/Raven/actions/runs/53117606599) はDebug/Releaseとも成功。 [master Windows Build](https://github.com/kou42/Raven/actions/runs/53118268040) はRelease成功、Debug実行中。Root.sln全体の実行検証まで完了したとは扱わない。
- PHS01採用範囲の独立CPUゲートを通過。残る全体回帰・追跡を明記して [PHS02実装記録](Raven_Physics_Standalone_PHS02_Implementation.md) に引き継ぐ。
