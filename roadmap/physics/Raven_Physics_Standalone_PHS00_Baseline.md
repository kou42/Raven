---
schema_version: 1
id: raven-physics-standalone-phs00-baseline
title: "Raven Physics Standalone — PHS00 依存・ビルド・外部利用基準"
category: physics
document_type: baseline
parent_id: raven-physics-standalone
verification: partial
reviewed_at: "2027-01-01"
scope: "Physics の静的依存閉包・MSBuild 所属、Linux CPU の独立リンク試験、PHS01 の初期ソース集合と未検証事項。"
status_evidence: "本文§1〜§9。静的監査、Linux 33/57 cpp archive、64 h、拡張23回帰×2、外部main、ASan/UBSan部分検証、既存Windows build CIを確認。Windows独立・GPU・Scene全回帰、正式レビューは未完了。"
tags: [physics, standalone, baseline, dependency, cpu]
---

# PHS00 — Physics 独立化の基準調査

- 親計画: [Raven Physics Standalone Roadmap](Raven_Physics_Standalone_Roadmap.md)
- 調査日: 2027-01-01 JST。ユーザーからは PR #679 マージ報告と継続調査・必要情報の追記依頼を受領。今回の承認対象は調査と記録・監査のみ。PHS01以降の製品変更は対象外。
- 固定基準: [master ee55b92e2ca35807c6cca862a19e069f2dbd7209](https://github.com/kou42/Raven/commit/ee55b92e2ca35807c6cca862a19e069f2dbd7209)。[#679](https://github.com/kou42/Raven/pull/679) はマージ済み（merge dca532e5d28416289f26decea5161a3a5f0c02cd）。初版の基準 2defbb6569b4b2bc6583a4a69455361b4bba32fe からの差分には AI/Experiment とロードマップの更新があるが、Physics 製品ソースの変更はない。
- 取得方法: GitHub Connector で構成・対象ファイル・依存ヘッダー・MSBuild/テストスクリプトを固定SHAから取得し、Linuxの一時ディレクトリに復元。取得時の Git blob SHA を照合し、検証に使用した製品・テスト・ヘッダーが固定SHAに一致することを確認。全リポジトリの checkout や Windows ビルドは行っていない。製品ソースを変更せず、既存の閾値を維持した。
- 結論: **CPUの数学・保存則・材料・数値解法には既に独立リンク可能な実体がある。一方、Physics 全体は外部配布可能なライブラリではなく、公開境界とビルド境界は未整備。** PHS00 は部分検証・レビュー待ちであり、PHS01の着手や正式な対応環境の保証ではない。

## 1. 監査対象と計数規約

監査用スクリプト: [audit-physics-standalone-includes.py](../../scripts/audit-physics-standalone-includes.py)。

```bash
python scripts/audit-physics-standalone-includes.py --json /tmp/physics-include-audit.json
```

- `Root/Root/Raven/Physics` 469件の全ファイル（C++ 467、Markdown 2）。製品320（cpp 143 / h 171 / inl 6）、Tests 92（cpp 52 / h 40）、Debug 55（cpp 25 / h 30）。Tests/Debug はパスのディレクトリ要素で区分し、製品パス内の Debug というファイル名だけで除外しない。
- literal の include をファイルの相対位置、Root/Root、Root/Root/include から解決し、再帰的に到達するリポジトリ内 C++ 712ファイルと include edge 1,775件を監査。自己参照・循環は訪問集合で打ち切り。各ファイルでモジュールごとに1件、同一ファイルの複数 include は重複計数しない。Raven/ で始まる未解決 include は0件。現在の基準では literal でない include 指示も0件（外部/標準ヘッダーは名前を記録）。
- 静的な include グラフなので条件分岐の両側を数える。実際のプリプロセッサ、マクロ展開、コンパイル・リンク・実行依存の代替ではない。第三者ヘッダーの SDK include は解決していない。JSON の `files`・`include_graph`・`unresolved` から各ファイルの依存・所有ターゲット・途中の経路を確認できる。
- MSBuild の literal Items.props と .filters の所属を照合。条件式の評価やビルド実行は別の検証。依存の存在そのものは現状の基準でありエラー扱いしない。製品 cpp の所有なし・重複、Raven/ 未解決 include は失敗。今回は監査終了コード0。

## 2. 直接 include と推移的依存

製品320ファイルのうち、該当モジュールに到達するファイル数（重複あり）。推移には直接も含む。

| 対象モジュール | 直接 | 推移的 |
| --- | ---: | ---: |
| Math | 62 | 200 |
| Core | 22 | 87 |
| Graph | 0 | 2 |
| Scene | 45 | 85 |
| Renderer | 10 | 86 |
| Diagnostics（Raven/Diagnostics） | 7 | 7 |
| Animation | 1 | 10 |
| **Scene または Renderer（和集合）** | **55** | **114** |

製品 h/inl 177件では Scene/Renderer の直接依存29件、推移的依存56件。製品全体の直接 17.2% から推移 35.6% へ増えるため、単純な include 置換の件数だけでは独立性を評価できない。静的なモジュール到達のない206件も、外部リンク・forward declaration・実行時サービス・ライフタイムが独立であることを意味しない。

| Domain（製品パス） | 全件 | Scene/Renderer 推移 | cpp数 | 初期判断 |
| --- | ---: | ---: | ---: | --- |
| Physics直下 | 23 | 20 | 11 | World/Contact/Runtime統合の境界 |
| Astro | 16 | 13 | 6 | EntityHandleを分離 |
| Collision | 25 | 22 | 13 | Component非依存形状・識別子が必要 |
| Conservation | 26 | 0 | 11 | Core候補、PHS01で必要集合のみ |
| Continuum | 29 | 0 | 14 | 材料・要素・数値の独立候補 |
| Coupling | 16 | 16 | 8 | PHS07で採用連成のみ |
| Electromagnetism | 22 | 3 | 10 | CPU場は候補、Grid/Scene適用を分離 |
| Field | 6 | 4 | 2 | CPU SDFとRHI資源を分離 |
| Fluid | 24 | 12 | 10 | SPH計算とGPU/Scene参加契約を分離 |
| Numerical | 71 | 8 | 28 | CPU 24 cppを機械的に全採用せず実リンクを確認 |
| Particle | 2 | 0 | 1 | CPU候補 |
| Ragdoll | 10 | 4 | 6 | Animation/Scene adapterを保持 |
| SoftBody | 28 | 0 | 14 | Scene/RHI include はないが計測/allocator/参加型に注意 |
| Solver | 5 | 4 | 2 | 接触/JointのScene依存を分離 |
| Spatial | 2 | 0 | 1 | CPU候補 |
| Thermal | 15 | 8 | 6 | ThermalWorld と Scene/Grid 境界を分離 |
| **合計** | **320** | **114** | **143** | |

Tests は92件中29件直接・35件推移、Debug は55件中28件直接・37件推移（いずれもScene/Renderer和集合）。Debugからはさらに Assets、Audio、UI、Platform、GLFW/GLAD等へ到達する。CPU配布にこれらのDebug/Testsを含めない。

### 2.1 重点経路（静的到達・型・実行責務）

| 入口 | 主な依存・状態の問題 | 対応 |
| --- | --- | --- |
| `PhysicsWorld.h` / `PhysicsSimulationWorld.h` | Components、Contact、BroadPhase、持続するsolver state、Scene固定step。Sceneを正本とする既存経路を切り捨てない。 | PHS04A/B, PHS05A/B, PHS07 |
| `Collision/AABB.h`、`OBB.h`、`Capsule.h` | 各形状ヘッダーが Scene/Components.h を直接 include。DynamicAABBTree は Node 経由で同じ境界に到達。Contact.h は Entity.h を直接 include。 | PHS04A/B |
| `Field/DenseSDF.h`、`SparseSDF.h` | CPUデータ・問い合わせとGPU generator/updater が同居。DenseSDFGrid::Size と normal の引数が RHIComputeExtent（RHICompute.h の std::array<uint32_t,3>）型。GridTemperature / GridElectromagnetism / ConservativeGridTransferもRHIへ到達。 | PHS03（CPU型とGPU資源を分ける）, PHS08 |
| `Astro/Gravity/GravitySolver.h` | AstroBodyState::Entity が EntityHandle。AstroWorld、双方の重力ソルバー、Octree、OrbitalDiagnostics に波及。 | PHS06A（世代/識別・SI/double・cacheを保つ） |
| `Fluid/SPHSolver.cpp`、`FluidSpatialHashGrid.cpp`、`SoftBody/SoftBodySolver.cpp` 等 | CPUProfiler::Get、Diagnostics::ProfiledTraceScope/RecordCounter、Jobs、FrameAllocator等。include 上 Scene/RHIを回避しても外部リンクでサービス依存が残る。 | PHS02, PHS06B |
| `Fluid/FluidSimulationParticipant.h` | FluidCouplingBinding の実体がScene/Rendererへ到達。SceneRewindParticipant は forward declaration のため include 計数だけでは検知できない。GetRewindParticipant の nullptr はScene保存拒否契約と関連。 | PHS06B, PHS07 |
| `Thermal/ThermalWorld.h` | RegisterBody / UnregisterBody、借用 ThermalBody* と交換ログポインタ。Step(float) を持ちSceneなしの入口候補だが、登録解除前の破棄を防ぐ必要。ThermalSystemはScene接続。 | PHS06A |
| `Continuum/ContinuumWorld.h` / `ContinuumDynamicsParticipant.h` | 参加者の登録・解除と m_pWorld（非所有）。静的Scene/RHI閉包なし。World/ParticipantのライフタイムとScene側復元接続は別途確認し、材料Coreと同一視しない。 | PHS06B |
| `Numerical/Execution/CPU/CpuDotProduct.cpp` | JobSystem/JobGraph参照の実体。Serialのみを実行しても同一翻訳単位の他関数がリンク依存を持つ。 | PHS01で限定依存を許容、PHS02で分離 |

これらは分割順序を正当化する根拠であり、すべての呼出元・所有破棄順を実行で証明したものではない。実際の変更は各マイルストーンの承認後、外部Consumerと既存Scene回帰で個別に確認する。

## 3. 現在のビルド境界とソース所有

[Runtime Items](../../Root/Root/Raven.Runtime.Items.props)、[Root Items](../../Root/Root/Raven.Root.Items.props)、[Runtime project](../../Root/Root/Raven.Runtime.vcxproj)、[Foundation project](../../Root/Root/Raven.Foundation.vcxproj)、[Library props](../../Root/Root/Raven.Library.props)、[Common props](../../Root/Root/Raven.Common.props)。

| 所有 | cpp | h/inl | 備考 |
| --- | ---: | ---: | --- |
| Raven.Runtime（製品） | 143 | 177 | 全ファイルがRuntime Items/filtersに1件ずつ |
| Raven.Runtime（Debug） | 25 | 30 | 全ファイルがRuntime Items/filtersに1件ずつ |
| Root（Tests） | 52 | 40 | 全ファイルがRoot Items/filtersに1件ずつ |
| その他 / 未登録 / 重複 | 0 | 0 | 今回の Physics 内 literal 登録監査 |

Runtime は StaticLibrary。Foundation / Data / Diagnostics / Graphics / Audio の ProjectReference、include に Vulkan SDK、Root 実行ファイルに GLFW、Windows SDK系ライブラリ（DX12/Vulkan等）の依存がある。Foundation は Math/Graph/Jobs/Allocator を所有するが、全Foundationを外部CPU利用のために一括取り込みする必要はない。既存VSプロジェクトの所有を変更しない PHS01 では別の検証用CMake構成を採用し、同一プロセスに Runtime と同じ定義を二重リンクしない。実際の CMake/VS併存と統合は後続の承認で扱う。

固定基準ツリーに CMakeLists.txt / Raven.Physics.*.vcxproj はない。GitHub repository metadata の license は null、ルートに LICENSE/COPYING は確認できなかった。埋込の第三者ライセンスを含む全利用条件の監査・外部配布の許諾確認が必要であり、独立ビルド成功を配布許可と解釈しない（PHS09）。

## 4. Linux CPU 独立ビルド基準

### 4.1 条件と既存テスト

Debian GNU/Linux 13 (trixie) / GCC 14.2.0 / x86-64、C++23、CPUのみ、`-pthread -IRoot/Root -Wall -Wextra`。最適化なし（`-O0 -g`、MSVC Debug とは別）と Release 相当（`-O2 -DNDEBUG`）。Graphics/Window/Vulkan/DirectX SDK の include path / lib を指定せず、既存テストの Check/判定・許容値を変更していない。MSVCの `_DEBUG` やCRT構成は未再現。

| テスト | -O0 -g | -O2 -DNDEBUG | 証拠 |
| --- | --- | --- | --- |
| MassPropertiesSelfTests | 0 / PASS | 0 / PASS | MP01-T01〜T10 |
| ContinuumMaterialTests | 0 / PASS | 0 / PASS | all passed |
| ConservationNumericalTests | 0 / PASS | 0 / PASS | N01–N07, N09 CPUのみ |
| build warning/error | 0/0 | 0/0 | 上記6ビルドの GCC 出力 |

N05 residual 7.521e-13、shifted 7.496e-13、50 iterations。N07 total_residual -5.551e-17、minimum 3.883e-10、l1_error 2.685e-01、34 iterations（両構成同じ表示値）。N08/GPU N09 は対象外。

ソース・設定根拠: [test-windows-advanced-numerical.ps1](../../scripts/test-windows-advanced-numerical.ps1) の transportSources + conservationSources、[test-windows-continuum.ps1](../../scripts/test-windows-continuum.ps1) および ContinuumMaterialTests.cpp 冒頭にある最小材料ソース、MassPropertiesSelfTests.cpp。Windowsスクリプトそのものは実行していない。

### 4.2 PHS01 の最小候補33翻訳単位（実証済み）

下記は§4.1の3テストを満たす最小化候補の和集合（数学的に最小個数である証明ではない）。25 Physics cpp と 8 Foundation 側 cpp。Physics 製品、Debug、Tests を混在させない。既存テストmainは利用側へ置く。

すべて `Root/Root/Raven/` 相対:

```text
Core/Jobs/Graph/CompiledJobGraph.cpp
Core/Jobs/Graph/JobGraphBuilder.cpp
Core/Jobs/Graph/JobGraphExecution.cpp
Core/Jobs/Graph/JobGraphExecutor.cpp
Core/Jobs/JobSystem.cpp
Core/Memory/HeapAllocator.cpp
Graph/Core/AdjacencySnapshot.cpp
Graph/Core/GraphResult.cpp
Physics/Conservation/Diagnostics/ConservationTolerance.cpp
Physics/Conservation/MassProperties/CompositeMassProperties.cpp
Physics/Conservation/MassProperties/InertiaTensor.cpp
Physics/Conservation/MassProperties/PrimitiveMassProperties.cpp
Physics/Continuum/ContinuumTypes.cpp
Physics/Continuum/LinearElasticMaterial.cpp
Physics/Numerical/AMR/AMRFluxRegister.cpp
Physics/Numerical/AMR/AMRHierarchy.cpp
Physics/Numerical/AMR/AMRPatch.cpp
Physics/Numerical/AMR/AMRTransfer.cpp
Physics/Numerical/Execution/CPU/CpuDotProduct.cpp
Physics/Numerical/Grid/GridGeometry.cpp
Physics/Numerical/Grid/GridLayout.cpp
Physics/Numerical/Grid/SparseTileGrid.cpp
Physics/Numerical/Interpolation/Interpolation.cpp
Physics/Numerical/Linear/LinearSolver.cpp
Physics/Numerical/Linear/PoissonOperator.cpp
Physics/Numerical/NumericalConservation.cpp
Physics/Numerical/Operators/GridDifferential.cpp
Physics/Numerical/Transport/AMRDiffusion1D.cpp
Physics/Numerical/Transport/AMRDiffusion2D.cpp
Physics/Numerical/Transport/AMRDiffusion3D.cpp
Physics/Numerical/Transport/GridTransport.cpp
Physics/Numerical/Transport/ImplicitGridTransportOperator.cpp
Physics/Numerical/Transport/Scheme/TransportSchemes.cpp
```

アーカイブの Release 相当実験: 33 cppを個別コンパイル（33/33、警告/エラー0）、GNU arで `libRavenPhysicsCore_candidate.a` を一時生成（485,588 B）、3テストをそれぞれ別の利用側実行ファイルとしてリンク・実行（3/3成功）。空mainに `--whole-archive` で33オブジェクトをすべて強制リンクして実行も成功（0）。従ってテストから参照されないオブジェクトまで、この構成での未解決シンボルがないことを確認した。 `-MMD` の実依存は129異なるリポジトリファイル（Physics70、Math28、Core22、Graph9。cppを含み、標準ヘッダー除外）で、Raven/Scene、Renderer、Platform、UI、Assets、Audio、Diagnostics は0。Physics/Conservation/Diagnostics は Physics 自身の数値診断であり、Raven/Diagnostics サービスとは別。

`readelf -d` の NEEDED は libstdc++.so.6 / libm.so.6 / libgcc_s.so.1 / libc.so.6 の部分集合のみ（Numericalは4つ、Massは stdc++/m/c、Continuumはm/c）。`nm -C -u` に Raven/GLFW/Vulkan/D3D の未解決記号なし。アーカイブの `nm -C --defined-only` でも Raven::Scene/Renderer/RHI/Application/Diagnostics の対象文字列を検出せず。これらは現在のLinux ELFに限定した確認であり、WindowsリンクやGPU実行、全APIの独立性、ABI安定性の証明ではない。

実行手順（固定SHAの checkout で実行する。以下の sources.txt は上の33行をそのまま保存したファイル、1行1相対パス）:

```bash
# Linux / Bash
mkdir -p /tmp/phs00/obj
srcroot=Root/Root/Raven
lib=/tmp/phs00/libRavenPhysicsCore_candidate.a
flags=(-std=c++23 -O2 -DNDEBUG -pthread -IRoot/Root -Wall -Wextra)
while IFS= read -r file; do
  obj="/tmp/phs00/obj/${file//\//_}.o"
  g++ "${flags[@]}" -MMD -MF "$obj.d" -c "$srcroot/$file" -o "$obj" || exit 1
done < /tmp/phs00/sources.txt
ar rcs "$lib" /tmp/phs00/obj/*.o
cat >/tmp/phs00/mass_main.cpp <<'CPP'
#include "Raven/Physics/Tests/MassPropertiesSelfTests.h"
int main()
{
    return Raven::ph::tests::RunMassPropertiesSelfTests() ? 0 : 1;
}
CPP
g++ "${flags[@]}" /tmp/phs00/mass_main.cpp \
  "$srcroot/Physics/Tests/MassPropertiesSelfTests.cpp" "$lib" -o /tmp/phs00/mass
g++ "${flags[@]}" Root/Tests/ContinuumMaterialTests.cpp "$lib" -o /tmp/phs00/material
g++ "${flags[@]}" Root/Tests/ConservationNumericalTests.cpp "$lib" -o /tmp/phs00/numerical
/tmp/phs00/mass && /tmp/phs00/material && /tmp/phs00/numerical
printf 'int main() { return 0; }\n' >/tmp/phs00/whole.cpp
g++ -std=c++23 -pthread /tmp/phs00/whole.cpp \
  -Wl,--whole-archive "$lib" -Wl,--no-whole-archive -o /tmp/phs00/whole
/tmp/phs00/whole
readelf -d /tmp/phs00/numerical
nm -C -u /tmp/phs00/numerical
```

§4.1の直接リンク再現は同じmainを使い、Massには MassProperties/*.cpp（3件）、Continuumには ContinuumTypes/LinearElasticMaterial.cpp（2件）、Numericalには上の33行からMass3とContinuum2を除いた28件を直接渡す。最適化なしとRelease相当でそれぞれ実行する。初回時点の上のarchiveはRelease相当のみ実施（追加のDebug相当・外部main等は§9を参照）。CMake target、install/export、独立ディレクトリ用正式ConsumerはPHS01/PHS09で追加する。一時生成物はリポジトリに登録しない。

## 5. ヘッダー候補・有効なプリプロセッサ依存

製品 Conservation / Continuum / Numerical の h のうち、静的な Scene/Renderer 到達がない64件（15 / 14 / 35）をそれぞれ単独翻訳単位として GCC `-std=c++23 -pthread -IRoot/Root -fsyntax-only -MMD -MF ... -x c++ -` で確認した。`-O0` / `-O2 -DNDEBUG` 各64/64成功、計128件。同時に取得した実ヘッダー閉包は118異なるリポジトリファイル（Physics69、Math49）で Core / Graph / Scene / Renderer / SDKのヘッダーを含まない。これは CPU版の公開宣言を切り出す強い根拠。cppにはCore/Graph依存があるため、ヘッダーの独立性とリンク独立性を混同しない。

検証対象は上の監査JSONで `kind == production`、末尾 `.h`、Domainが3つのいずれか、`transitive_modules` に Scene/Renderer がないもの。以下の例で1ヘッダー単位に再現できる（実行環境では64件の一覧へ適用）。

```bash
printf '#include "Raven/Physics/Numerical/Linear/LinearSolver.h"\n' | \
  g++ -std=c++23 -pthread -IRoot/Root -O2 -DNDEBUG -fsyntax-only \
  -MMD -MF /tmp/phs00-linear-headers.d -x c++ -
```

64件は自給自足 include の**候補**であって、すべてを安定した公開APIとして配布するものではない。PHS01では §4.2 のリンク済み実体から先に公開入口を選ぶ。例:

| 用途 | 推奨初期入口 | 注意 |
| --- | --- | --- |
| 質量・慣性 | `Conservation/MassProperties/{PrimitiveMassProperties,CompositeMassProperties,InertiaTensor}.h` | Validity、単位・回転・質量基準、非有限入力の既存契約 |
| 連続体材料 | `Continuum/{ContinuumTypes,LinearElasticMaterial}.h` | 材料の弾性率・Poisson比の有効範囲、double/Math Tensor |
| CPU格子・保存 | `Numerical/{NumericalConservation,Grid/GridGeometry,Grid/GridLayout,Transport/GridTransport}.h` | viewの容量・所有者寿命、境界、総量/収支の区別 |
| 線形求解 | `Numerical/Linear/{PoissonOperator,LinearSolver}.h` | 収束理由/残差/許容値・Job実装は初期リンク依存 |
| AMR/輸送 | `Numerical/Transport/{AMRDiffusion1D,AMRDiffusion2D,AMRDiffusion3D,ImplicitGridTransportOperator}.h` | 対応する格子・境界とCFL/安定条件 |

追加の Balance/Core/Observation、Continuum要素/Assembly、MultigridやGPU実行、他Domainはヘッダーが通るだけで対応済み扱いしない。個別リンク検証とAPIレビューの後に追加する。Core側とCPU Domain側の型・所有権、optional Jobs/standalone Serial（PHS02）、エラー型、座標系/単位は公開前に明記する。

## 6. 性能の暫定基準（合否閾値ではない）

実験環境は AMD EPYC 9V74（ホスト表示）、9 logical CPUs の共有実行環境。CPU affinity、負荷、周波数、MSVC、GPU、実ゲームの workload は固定できていない。上記archiveのRelease相当テストを各5回ウォームアップ後30回、1プロセスずつ起動・終了を `time.perf_counter_ns` で計測、p50は中央値、p95はnearest-rank、`os.wait4` の ru_maxrss 最大を記録した。

| 実行ファイル | p50 ms | p95 ms | 最大 child RSS (KiB) |
| --- | ---: | ---: | ---: |
| MassPropertiesSelfTests | 1.681 | 3.299 | 10,752 |
| ContinuumMaterialTests | 1.470 | 4.934 | 10,752 |
| ConservationNumericalTests | 2.546 | 4.371 | 10,752 |

起動・停止コストを含み、RSSは起動時の親プロセス状態にも影響されるため、Solver単体の速度やメモリ量として使用しない。再現手順: §4.2で作った3実行ファイルの各35回を、stdout/stderrを /dev/null にして `os.posix_spawn` → `os.wait4(pid, 0)`、開始と終了を perf_counter_ns で挟む。先頭5回を捨て、残り30回の median と第29順位、最大RSSを計算する。

より意味のある問題サイズに対して既存 ContinuumBenchmarks を Release相当で `--quick` 実行（既存PCG tolerance 1e-12、iteration limit 10000、各項目5回中央値）。§4.2のarchiveに下記3 cppを追加リンクした参考値であり、PHS01の33件最小集合とは別。全判定 PASS。Warning/Error 0。

```bash
g++ "${flags[@]}" Root/Tests/ContinuumBenchmarks.cpp \
  "$srcroot/Physics/Continuum/LinearTetElement.cpp" \
  "$srcroot/Physics/Continuum/LinearElasticAssembly.cpp" \
  "$srcroot/Physics/Continuum/LinearElasticStatic.cpp" \
  "$lib" -o /tmp/phs00/continuum-bench
/tmp/phs00/continuum-bench --quick
```

| workload | cells / DOFs | CSR等 storage B | assemble ms | load ms | solve ms | iterations / residual |
| --- | ---: | ---: | ---: | ---: | ---: | --- |
| cube n=4 | 384 / 375 | 265,152 | 1.493 | 0.037 | 0.141 | 21 / 5.215e-14 |
| cube n=8 | 3,072 / 2,187 | 2,114,656 | 30.436 | 0.322 | 4.078 | 59 / 4.870e-13 |
| beam 10x2x2 | 240 / 297 | 133,456 | 0.892 | 0.023 | 2.270 | 155 / 8.995e-13 |

正式性能基準には同一PC・compiler/flags・CPU affinity/電源モード・同一入力/seed/dt・ウォームアップと反復、solve p50/p95、割当数とworkspace/peakを揃えた前後比較が必要。既存 ContinuumBenchmarks（通常サイズ）、AdvancedNumericalBenchmarks、SPH/SoftBody/JobGraph 計測、Profiler有無の比較は初回時点では未実行（JobGraphの追加計測は§9.5）。親計画§6の p95 +5%以内は暫定目安であり、今回の共有環境の値を合否閾値に設定・緩和していない。

## 7. PHS01開始時の推奨仕様（承認待ち）

- §4.2の33 cpp を明示的な初期 manifest にし、ヘッダーと実リンク依存の和集合を維持する。Math は必要な h/inl を利用し、既存自給自足型を重複定義しない。PHS01では Core/Jobs/Graph の8 cpp を暫定許容（PHS02で分離）。この時点でヘッダーのみライブラリや完全なJobsなしを約束しない。
- CMake はCPU限定opt-in、C++23、Threads と scoped include root のみを基本にする。Scene/Renderer/UI/Platform/Assets/Audio/Diagnostics に対する実依存なし、Windowsでの標準SDK以外のGraphics SDK探索なしを検証。既存MSBuildは変更しない案を優先し、同一実行ファイルで二重リンクしない。ターゲット名 `Raven::PhysicsCore` は提案。
- 33 cpp の静的ライブラリと既存3回帰、独立した小さな main の CTest を実装対象とする。まず Linux Debug/Release、次に利用可能な Windows MSVC x64 Debug/Release。GCCで成功しただけで正式なWindows動作を保証しない。headersの単独include、実依存 -MMD / MSVC /showIncludes、全オブジェクトリンク、最小Consumerを再現。
- API候補は§5を一度レビューし、全64 h をライブラリの正式な公開APIとして無条件公開しない。追加する解法・Domain/Field/GPUは根拠とテスト付きで段階採用。新規定義を増やすより既存型、数値許容、メモリ所有を維持する。
- PHS01の目的はソースセットとビルド入口の正式化。実装・CMakeファイル作成・ブランチ変更の開始承認は別途必要。PHS00中は製品C++/VSプロジェクトや新規CMakeを変更しない。

## 8. 残課題・終了判定

| 検証軸 | 現在の結果 | 残り |
| --- | --- | --- |
| 全Physics静的include / MSBuild所属 | PASS（監査条件内） | 実ビルド時の条件評価、公開候補の契約レビュー |
| Linux CPU単体h と回帰 | PASS（64×2、拡張23×2、§9） | Linux全Domain、Clang、別アーキテクチャ、全回帰sanitizer |
| Linux候補archive | PASS（33/57 object、両構成・whole archive・Checkout外main、§9） | CMake正式target / 正式Consumer / install |
| 所有権・外部依存 | 主要境界、Continuum登録/破棄・状態、CPU 4mode、ASan/UBSan部分確認（§9） | Domain全経路、Scene/Muninn、リーク/スレッド検査 |
| Windows x64/MSVC | 既存Root.sln CI Debug/Release PASS（基準SHA）、独立ビルドと実行回帰 NOT_RUN（§9） | 独立CPU/MSVC、test-windows-advanced-numerical/continuum/jobs.ps1、Scene/Muninn回帰 |
| GPU | NOT_RUN | GPUの既存計測結果・Backend/SDK/実機条件を別軸に記録 |
| 性能 | PARTIAL（起動込、Continuum quick、JobGraph/Serial比較とprofile計測、§9） | 同一実機の代表workload、Raven CPUProfiler on/off、割当・p95・peakの条件固定と承認 |
| 外部配布 | 未対応 | ライセンス/依存配布条件の確認、PHS09 |

本資料の追加・監査スクリプトと§9の再現ハーネスで現状を固定した。PHS00完了の正式レビュー、Windows独立/GPU/既存実行回帰の取扱いと性能基準の確定は残る。未検証を PASS と扱わず、ユーザーの確認後に次のマイルストーンの開始承認を得る。

## 9. 同一PRでの追加調査・再現ハーネス（2027-01-01 JST）

[#681](https://github.com/kou42/Raven/pull/681) が未マージの状態で、ユーザーから継続調査・同一PRへの集約依頼を受領。製品基準は変更なし（master ee55b92e、調査開始時のPR head 179ff19da460981044fbf2d43119ee7530cb6557）。前回の記録（§1〜§6）を保持し、Linux の追加検証、既存Windows CIの確認、所有権契約、警告・性能の基準を補足する。**PHS01のCMake/製品実装には着手していない。**

固定SHAの実内容を Git blob SHA で検証した1,036ファイルだけを別の作業ディレクトリに復元して使用した。依存先をファイル名だけで補った空ファイルはコンパイル環境に含めていない。Linux GCC 14.2/C++23 x86-64、同じ33ソース候補と、以下の拡張候補を実行した。

### 9.1 最小33 cppと拡張57 cpp — 両方の独立性

拡張候補は Conservation の製品11 cpp、Continuum の製品14 cpp、Numerical のGPU実装4 cppを除くCPU製品24 cpp（Physics計49）、既存 Foundation側8 cppの計57。Debug/Tests/Scene/RHIを入れない。33 cppは従来の最小候補のまま保持する。追加24 cpp（`Root/Root/Raven/` 相対）は以下の通り。

```text
Physics/Conservation/Balance/ConservationBudget.cpp
Physics/Conservation/Balance/ConservationLedger.cpp
Physics/Conservation/Core/ConservationContext.cpp
Physics/Conservation/Core/ConservedQuantity.cpp
Physics/Conservation/Diagnostics/ConservationResidual.cpp
Physics/Conservation/Observation/ConservationCollector.cpp
Physics/Conservation/Observation/ConservationSnapshot.cpp
Physics/Continuum/AveragedNodalPressure.cpp
Physics/Continuum/ContinuumConservation.cpp
Physics/Continuum/ContinuumDynamicsParticipant.cpp
Physics/Continuum/ContinuumWorld.cpp
Physics/Continuum/HyperelasticStatic.cpp
Physics/Continuum/HyperelasticTetElement.cpp
Physics/Continuum/LinearElasticAssembly.cpp
Physics/Continuum/LinearElasticDynamics.cpp
Physics/Continuum/LinearElasticMatrixFree.cpp
Physics/Continuum/LinearElasticStatic.cpp
Physics/Continuum/LinearTetElement.cpp
Physics/Continuum/NeoHookeanMaterial.cpp
Physics/Numerical/Interpolation/GridSampling.cpp
Physics/Numerical/Linear/GeometricMultigrid.cpp
Physics/Numerical/Linear/MultigridKernels.cpp
Physics/Numerical/Operators/Stencil/Laplacian7Point.cpp
Physics/Numerical/Stochastic/LangevinParticle.cpp
```

| 構成 | cpp | -O0 -g archive | -O2 -DNDEBUG archive | 全object強制リンク実行 |
| --- | ---: | ---: | ---: | --- |
| 最小 | 33 | 15,610,144 B | 485,588 B | 両方 PASS |
| 拡張 | 57 | 31,621,076 B | 1,020,016 B | 両方 PASS |

全57 cppが両構成で個別コンパイル成功。最小archiveは同じ57個のobjectから33個だけ、拡張archiveは57個すべてを登録。Debug相当のサイズはデバッグ情報を含むので、配布サイズの推測には使用しない。全objectのリンク・空mainの実行が0で完了。拡張側の `-MMD` 実依存は両構成とも202ファイル（Physics115、Math56、Core22、Graph9、cppを含む）。Scene/Renderer/Platform/UI/Assets/Audio/Raven Diagnosticsなし。Releaseの全objectリンク実行ファイルの ELF NEEDED は libstdc++.so.6 / libm.so.6 / libgcc_s.so.1 / libc.so.6 のみ。 `nm -C -u` に Raven/GLFW/Vulkan/D3D 対象記号なし、archiveの定義済み対象シンボルにも Scene/Renderer/RHI/Application/Raven Diagnostics を検出しない。静的 include の到達と有効なヘッダー/リンク閉包を別々に検証できた。

この拡張集合には ContinuumWorld / ContinuumDynamicsParticipant の独立World、Conservation の Observation / Balance、Numerical の Multigrid / Langevin まで含められる。ただし、全関数の動作、全Domain、正式なABI/公開APIの保証ではない。NumericalのGPU4 cppは非採用。

### 9.2 独立リンク回帰・外部main・sanitizer

| 検証（同一ソース、既存閾値維持） | -O0 -g | -O2 -DNDEBUG |
| --- | --- | --- |
| 最小33 cpp: 既存3テスト | 3/3 PASS | 3/3 PASS |
| 拡張57 cpp: 既存19テスト（上の3件を含む） | 19/19 PASS | 19/19 PASS |
| 拡張57 cpp: Conservation Core / Budget / Ledger / Snapshot（別mainに4 self-testsをリンク） | 4/4 PASS | 4/4 PASS |
| Checkout外の独自main / 最小archive | PASS | PASS |
| Checkout外の独自main / 拡張archive | PASS | PASS |
| 既存19テスト＋4 self-tests の重複なし対象 | **23/23** | **23/23** |

既存19件: MassPropertiesSelfTests、ConservationNumericalTests、ContinuumMaterialTests、ContinuumAssemblyTests、ContinuumElementTests、ContinuumDynamicsTests、ContinuumConservationTests、ContinuumHyperelasticTests、ContinuumLockingTests、ContinuumMatrixFreeTests、ContinuumNeoHookeanTests、PhysicsNumericalComparisonTests、AdvancedNumericalGmresTests、AdvancedNumericalTransportTests、AdvancedCandidatesBiCGStabTests、AdvancedCandidatesEigenTests、AdvancedCandidatesIncompleteFactorizationTests、AdvancedCandidatesLeastSquaresTests、AdvancedCandidatesMinresTests。Mathのヘッダーのみの回帰も含まれるので、19件すべてが物理Domain実行とは言わない。

保存則4追加テストの内訳は CC01-01〜11、B01〜B09、L01〜L10、S01〜S10（合計40ケース）。PhysicsNumericalComparisonTests は N11〜N14、N14計68 records（計画68、収束26、非収束42）。非収束を含む既存の失敗契約の判定が成功したのであり、全68求解が収束したわけではない。ContinuumElasticityTests は Geometry Volumetric の別製品ソースをテスト入力生成で要求するため、この57 cpp構成の回帰には含めていない。Scene/Muninn連携、全Domain、GPUは別軸。

外部mainは repository の外の作業ディレクトリに作成し、Checkoutのinclude rootとarchiveだけを指定（テストヘッダー、Scene、Rendererなし）。確認事項:

- 球の質量・中心慣性、負の半径を拒否。材料の作成と Poisson比0.5拒否。GridGeometry の上端排他、SparseTileGrid の値・active tile追加/削除・削除後の背景0。
- CPU Serial / Simd / Jobs / JobGraph の4モードで奇数長の内積が同じ70。長さ不一致はNaN、Jobsポインタnullの直列fallback、JobSystemの明示Stop。
- 拡張側では1四面体の固定拘束/荷重による ContinuumDynamicsParticipant を Prepare して固定stepを採用・公開、異なるdtで拒否し採用済み状態を保持、次step採用、RuntimeStateのCapture/CanRestore/Restore、重複/異なるWorldへの登録拒否、参加者先破棄時の自動解除、World先破棄後にも参加者が準備済み、Resetで未準備に戻ることを確認。既存コードの runtime state 借用ポインタを無効化後に使用する試験は行わない。World/Scene統合のRewind回帰とは別のテスト。

ASan/UBSan の拡張57 cppを `-O0 -g1 -fsanitize=address,undefined -fno-sanitize-recover=all -fno-omit-frame-pointer` で個別コンパイル。57/57、最小3既存テストを拡張archiveから実行、4 Conservation self-tests、拡張外部mainはPASS。さらに Release相当（-O2 -DNDEBUG）の AdvancedNumericalGmresTests をASan/UBSan付きで別実行しPASS。今回の対象で sanitizer error はなし。空mainのASan初期確認では LeakSanitizer が環境の制約で fatal error となり、`ASAN_OPTIONS=detect_leaks=0:halt_on_error=1 UBSAN_OPTIONS=halt_on_error=1` で再実行した。**漏れ検査を無効化しているのでリーク無しとは判定しない。** ThreadSanitizer/Windows ASan/全23回帰のsanitizer実行は未実施。

### 9.3 既存Warningと採用時の取り扱い

| 発生箇所 | Warning数と内容 | 判断・対応候補 |
| --- | --- | --- |
| Physics/Conservation/Diagnostics/ConservationResidual.cpp | 拡張の -O0/-O2 各48件、sanitizerも48件。GCC -Wmissing-field-initializers | invalid returnの集成体初期化で optional が省略される。既定の disengaged / NotEvaluated の契約を変えずに明示初期化できるか確認。33件最小archiveにはこのcppを含まない。 |
| Root/Tests/AdvancedNumericalGmresTests.cpp:148 | -O2 1件、-Warray-bounds | MaxDifference は left.size() で両方にアクセスする。既存テストの実行とsanitizerは成功したが、最適化診断の真偽やサイズ一致契約までは未確定。サイズの明示検証とコンパイラ別再現を後続の承認範囲で行う。 |
| Root/Tests/JobGraphTests.cpp / JobGraphBenchmarks.cpp | -O2 52件 / 16件、-Wmismatched-new-delete | テスト/計測のグローバル割当フック（new/delete/malloc/free）に関するGCC診断。製品33/57 objectには該当しない。計測フックの対応保証を確認し、無条件のwarning抑制はしない。 |

製品最小33 cppのwarningは0、拡張57 cppは上の既存48件。コンパイルエラーは0。警告収束を目的とした製品コードの改変はPHS00の対象外で、今回のPRでは行わない。

### 9.4 API契約・ライフタイムと移植時の追加注意点

| API | コード上の実情 | 外部環境での契約・対応 |
| --- | --- | --- |
| ConservationCollector / Selection / Snapshot | Selectionのexpected/verifiedEmpty/unsupportedは借用span、Collectorは作業vectorを自分で保持、Snapshotは固定配列を値で所有する。Findの戻り値はsnapshot内部へのポインタ。 | Collectの間は入力を維持し、並行呼び出しは別Collector、Find参照はSnapshot寿命内。欠落と既知ゼロを混同しない。PHS01拡張候補。 |
| DenseGridView / FieldView / SparseTileGrid | FieldViewはspanを借用し、layoutとstrideは値保持。SparseTileGridはtileを所有するがGetActiveTilesは借用spanで追加/削除後は取り直し。 | 配列を再確保/破棄する前にviewを解放。格子演算中のactive変更なし。viewを所有データと誤認しない。 |
| CpuDotProduct / CpuExecution / DotWorkspace | JobSystem* は借用。Jobs/JobGraphはspanを分割し同期完了後戻る。Graphの同一Worker再入は直列fallbackがある一方、Jobsの分岐は個別Submit＋future待ちで同一Worker再入のガードがない。ヘッダーの契約では両方禁止。 | PHS01で既存契約を明記し、同一pool workerから同期Jobs呼出を許可しない。PHS02で安全なfallback/拒否と再入試験、Workspaceの同時共有禁止、JobSystemの生存期間を定義。今回、意図的なデッドロック誘発は行っていない。 |
| ContinuumWorld / DynamicsParticipant | 一参加者一World、双方非コピー、Participantデストラクタで登録解除、WorldのClearで所属ポインタを解除。Prepareは入力spanの借用だけで準備済みモデルを所有。GetAcceptedState/GetOutputは次の更新までの借用。RestoreはCanRestore成功が条件。 | 試験mainで正順/逆順破棄・複数World・状態拒否/復元を確認。独立利用に有力。ただし Scene/Muninn や並行 step の契約は別。 |
| ThermalWorld | h単体はScene/Renderer非依存だが cpp が ThermalExchange.h → FluidRigidBodyExchange.h → Scene/Entity.h に到達。交換ログの Begin/Complete/Recordを実際に呼ぶ。ThermalBodyの登録はraw pointer、UnregisterBodyで関連接触を消す。Clearでも非所有ExchangeLogの紐付けは残る。 | PHS06AでGeneric ExchangeStepLogをDomain非依存ヘッダーへ限定分離し、熱単体の記録契約/adapterを分ける。ログnullptrを渡すだけでは実リンクの切断にならない。Body破棄前に解除、Log破棄前にSetExchangeLog(nullptr)。WorldとParticipantの相互デストラクタ解除と同一視しない。 |
| GPU / Scene type contamination | DenseSDFGridはRHIComputeExtent、形状はComponents、AstroBodyStateはEntityHandle。 | CPUデータ・GPU資源/lifetime・Scene識別と抽出を各後続Stageで分離。CPU独立性だけでGPU/Scene互換を保証しない。 |

所有権については、上記の主要な公開候補の実装・ドキュメントを読み、外部mainで確認できた経路と未実行の制約を分けた。特に Thermal の依存は header-only 監査やログ未使用の実行設定だけでは検出できない。

### 9.5 JobGraph / CPU実行方式の参考性能

固定基準の [JobGraphTests.cpp](../../Root/Tests/JobGraphTests.cpp) を既存 [test-windows-jobs.ps1](../../scripts/test-windows-jobs.ps1) の JobGraph用ソース集合・`RAVEN_JOB_GRAPH_TESTS` 定義に合わせて Linux Release相当で直接ビルド・実行し、DG01–09 / OPT01–02 PASS。テスト用マクロを持つオブジェクトは実験用archiveに重複リンクしない。既存 [JobGraphBenchmarks.cpp](../../Root/Tests/JobGraphBenchmarks.cpp) は拡張archiveと別の JobGraphProfile.cpp をリンクし、4 workers、affinity指定なしで実行、全判定PASS。

```bash
# §9.6 のハーネスで作成した Release の expanded archive を指定する。
r=Root/Root/Raven
lib=/tmp/phs00-followup/release/libPhysics_expanded.a
g++ -std=c++23 -pthread -O2 -DNDEBUG -Wall -Wextra -IRoot/Root \
  Root/Tests/JobGraphBenchmarks.cpp "$r/Core/Jobs/Graph/JobGraphProfile.cpp" \
  "$lib" -o /tmp/phs00-jobs-bench
/tmp/phs00-jobs-bench 4
```

内積の p50/p95 [µs]（既存 benchmark、5回ウォームアップ＋100サンプル、4方式を順序交替。割当数は別の1回の計測、全方式で既存の結果照合を維持）。

| N | Serial p50/p95 | Jobs p50/p95 | JobGraph p50/p95 | Compiled reuse p50/p95 |
| ---: | ---: | ---: | ---: | ---: |
| 4 | 0.05 / 0.09 | 22.13 / 44.44 | 41.02 / 56.36 | 42.71 / 57.03 |
| 1,024 | 3.38 / 3.56 | 22.22 / 77.36 | 41.55 / 56.10 | 41.83 / 45.27 |
| 65,536 | 213.30 / 240.71 | 64.02 / 87.15 | 72.33 / 110.84 | 65.05 / 91.79 |
| 1,048,576 | 3,640.11 / 5,563.08 | 344.43 / 631.88 | 364.00 / 603.16 | 329.45 / 548.57 |

N=1,048,576の割当数/bytes: Serial 0/0、Jobs 16/672、JobGraph 34/2912、Compiled reuse 2/216。Compiled reuseはbenchmarkの再利用方式であり、現行DotProductに新しい公開モードがあるという意味ではない。N=4〜1024は起動/スケジュール負担が大きくSerialが有利、観測した大規模入力では並列方式が有利。PHS02でworkloadに応じた切替・再利用の評価を推奨するが、ここで自動閾値は決めない。

JobGraphのprofile on/offの参考（chain micro、V=256/A=255、workers4、200サンプル＋5 warmup）:

| 方式 | p50 [µs] | p95 [µs] | alloc / bytes |
| --- | ---: | ---: | ---: |
| rebuild | 78.40 | 143.82 | 295 / 102600 |
| reuse（profile off） | 41.52 | 88.11 | 2 / 216 |
| profile（reuse） | 61.00 | 154.22 | 3 / 10456 |

この測定は共有実験環境で他の検証と並行しており、CPU affinity/周波数/負荷を固定していない。JobGraph自身のprofile切替を見たもので、Raven全体のCPUProfiler/Diagnostics有効・無効の比較ではない。PHS02の測定プロトコルとして形状・題材・回数・割当を固定するが、現値を正式合否閾値として採用しない。Solverの通常サイズ/SPH/SoftBody/GPUの基準、ピークメモリは別途必要。

### 9.6 再現ハーネスとWindows/GPU確認

[Linux調査用ハーネス](../../scripts/test-linux-physics-standalone-baseline.py) を追加。明示33/57リストを使い、GCCで各翻訳単位をcompile → GNU arでarchive → 全objectリンク → 既存CPU回帰 → Checkout外consumer実行を再現する。生成物・ログ・実依存一覧・コマンド/終了コードはリポジトリ外の新規directoryに置く。ソースの一括glob追加、製品変更、MSBuildの変更、CI登録、install/export、既存閾値改変は行わない。旧テストの判定を使用し、警告はreportに残す。実行結果は `report.json` で追跡する。合成mainは調査用であり正式なCMake Consumerの代わりではない。

```bash
# Linux/GCC: 最小・拡張 Debug/Release 相当
python scripts/test-linux-physics-standalone-baseline.py \
  --scope both --configuration both --jobs 4 --output /tmp/phs00-followup
# ASan/UBSan: LeakSanitizer を実行できない環境のみ次のオプションを使用
python scripts/test-linux-physics-standalone-baseline.py \
  --scope expanded --configuration sanitizer --disable-leak-check \
  --jobs 4 --output /tmp/phs00-followup-san
```

追加ハーネス自体を固定SHAに一致するソース集合で `--scope both --configuration release --jobs 6` により再実行し、57/57 object、最小5/5・拡張22/22 executable（最小3回帰＋外部main＋whole-archive、拡張19回帰＋4保存則selftestをまとめた1 executable＋外部main＋whole-archive）のcompile/link/runが成功した。実依存は129/202ファイルで、いずれもCore/Graph/Math/Physicsのみ。archiveサイズ485,588/1,020,016 bytes。拡張objectの48 warningとGMRESテストの1 warningも再現した。Debug/ASan・UBSanについては§9.2〜9.4の個別コマンドで検証済みで、この新ハーネス自体をその構成で再実行した結果ではない。生成したreport.json/ログは一時ディレクトリにのみ保存（リポジトリへは追加しない）。

GitHub Actions の既存記録を確認（調査時点、実際のWindowsコマンドを当地で実行したのではない）。

| 対象 | 状況 | 意味 |
| --- | --- | --- |
| 基準 master ee55b92e Windows Build [run 53111908707](https://github.com/kou42/Raven/actions/runs/53111908707) | Debug x64 / Release x64 とも success | 現行 Root.sln の既存ビルドに関する証拠。物理独立archive/実行テストではない。 |
| 基準 master Roadmap validation [run 53111908688](https://github.com/kou42/Raven/actions/runs/53111908688) | success | 基準文書のCI |
| #681 初回head 179ff19d Roadmap validation [run 53113300935](https://github.com/kou42/Raven/actions/runs/53113300935) | success | 追記前のPR head。今回の追加コミットのCIではない。 |
| #681 初回head Windows Build [run 53113300901](https://github.com/kou42/Raven/actions/runs/53113300901) | in_progress（確認時点） | 完了とみなさない。追記後の新head CIを再確認する。 |
| Windows GPU Integration Tests | workflow_dispatch、self-hosted Windows X64 raven-gpu | 今回の基準SHA/PR head に実施記録なし。OpenGL GPU実機が必要。DX12/Vulkan実行保証ではない。 |

Windows Build は bootstrap（Vulkan SDK含む）と MSBuild の既存Root.sln build、ログuploadだけで、Continuum/Advanced Numerical/Jobs/Scene/Muninnの独立回帰実行とは異なる。[windows-build.yml](../../.github/workflows/windows-build.yml)、[windows-gpu-tests.yml](../../.github/workflows/windows-gpu-tests.yml)、[build-windows.ps1](../../scripts/build-windows.ps1)。Windowsの独立ビルドにはVS/MSVC、CPU standaloneにGraphics SDKを要求しない条件が必要。PHS01でWindows実機または承認済みCIに CPU独立target/Consumer の Debug/Release を追加確認。既存回帰は test-windows-continuum/advanced-numerical/jobs/scene/scene-rewind/engine-integration の対象条件に沿い、GPUは専用実機の別確認とする。

### 9.7 PHS00のレビュー判断と次の範囲

- PHS00の現行設計監査、固定SHA・独立source set・Linux CPUの基準、公開候補、既存Windows build証拠、warning、回帰と性能の参考値、未検証一覧はレビューに提出可能。保留していた Debug archive/独立main/代表CPU回帰/ASan・UBSan（リーク除外）/JobGraph比較を追加確認した。
- PHS01の最初の提案は引き続き33 cpp最小構成。57 cppは確認済みの拡張候補として同じmanifestで管理できるため、33が成立してからユーザーが承認した範囲で拡張を検討する。Core/Graphの8 cppはPHS02まで暫定許容。既存Runtimeと同じプロセスに二重リンクする設計、無条件のglob、未確認のABI/配布は避ける。
- PHS00の完了判定はレビュー承認を待つ。全体の検証はpartialのまま（Windows独立/Scene/Muninn/実機GPU、正式性能閾値、ライセンス・配布、漏れ検査は未検証）。後続マイルストーンを先行実装しない。
