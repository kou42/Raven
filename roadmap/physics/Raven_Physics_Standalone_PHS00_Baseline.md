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
status_evidence: "本文§1〜§8。静的監査、Linux の三つの回帰、公開候補64ヘッダー、試験用静的ライブラリを検証。Windows/GPU/全体回帰・正式レビューは未実施。"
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

§4.1の直接リンク再現は同じmainを使い、Massには MassProperties/*.cpp（3件）、Continuumには ContinuumTypes/LinearElasticMaterial.cpp（2件）、Numericalには上の33行からMass3とContinuum2を除いた28件を直接渡す。最適化なしとRelease相当でそれぞれ実行する。上のarchiveはRelease相当のみ実施。CMake target、install/export、独立ディレクトリ用正式ConsumerはPHS01/PHS09で追加する。一時生成物はリポジトリに登録しない。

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

正式性能基準には同一PC・compiler/flags・CPU affinity/電源モード・同一入力/seed/dt・ウォームアップと反復、solve p50/p95、割当数とworkspace/peakを揃えた前後比較が必要。既存 ContinuumBenchmarks（通常サイズ）、AdvancedNumericalBenchmarks、SPH/SoftBody/JobGraph 計測、Profiler有無の比較は未実行。親計画§6の p95 +5%以内は暫定目安であり、今回の共有環境の値を合否閾値に設定・緩和していない。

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
| Linux CPU単体h と3回帰 | PASS（64×2、3×2） | Linux全Domain、Clang、別アーキテクチャ、sanitizer |
| Linux候補archive | PASS（33 object、3 consumer tests、whole archive） | CMake正式target/独立Consumer/install、Debug archive |
| 所有権・外部依存 | 主要境界調査済み | 全呼出元・状態遷移・ライフタイムの実行比較 |
| Windows x64/MSVC | NOT_RUN | 既存build-windows.ps1、test-windows-advanced-numerical/continuum.ps1、Root.sln/Scene/Muninn回帰 |
| GPU | NOT_RUN | GPUの既存計測結果・Backend/SDK/実機条件を別軸に記録 |
| 性能 | PARTIAL（起動込・Continuum quick） | 代表workload、Profiler on/off、JobGraph on/off、割当・p95・peakの条件固定と承認 |
| 外部配布 | 未対応 | ライセンス/依存配布条件の確認、PHS09 |

本資料の追加と監査スクリプトで現状を固定した。PHS00完了の正式レビュー、Windows/GPU/既存実行回帰の取扱いと性能基準の確定は残る。未検証を PASS と扱わず、ユーザーの確認後に次のマイルストーンの開始承認を得る。
