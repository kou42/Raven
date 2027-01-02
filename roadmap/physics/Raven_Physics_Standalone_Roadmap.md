---
schema_version: 1
id: raven-physics-standalone
title: "Raven Physics Standalone — 外部環境向け独立ライブラリ化ロードマップ"
category: physics
document_type: roadmap
status: in-progress
verification: partial
reviewed_at: "2027-01-02"
scope: "既存PhysicsのCPU独立ビルド、実行・データ・Scene/RHI境界、外部利用API、および任意のGPU/Integration提供。"
status_evidence: "本文§2.3〜§2.14・§8。#682マージ、PHS01独立Windows/Linux CI 4/4×2成功。PHS02の33/25 cpp、Linux4構成24+4 CTest、混合2構成、Jobs/Allocator/計測比較・依存監査成功。#683マージ、PHS02独立CPU CI成功。PHS03はField/Grid/SDFの7 cppを追加した40/32 cppでLinux Debug/Release・依存監査・分割前後のビット一致を確認。#684マージ、PHS03のWindows/Linux独立CPU CIとWindows Build成功。PHS04A/PHS04Bは衝突形状・接触・衝突候補の11 cppを追加した51/43 cppでLinux Debug/Release・依存監査・変更前後のビット一致を確認。#685マージ、PHS04のWindows/Linux独立CPU CIとWindows Build成功。PHS05A/PHS05Bは剛体計算と独立RigidBodyWorldの9 cppを追加した60/52 cppでLinux Debug/Release・依存監査・変更前後と新旧Worldのビット一致を確認。#686マージ、PHS05のWindows/Linux独立CPU CIとWindows Build成功。PHS06A/PHS06Bは各Domainの63 cppを追加した124/116 cppでLinux Debug/Release・依存監査・変更前後のScene経路のビット一致を確認。#688マージ、PHS06のWindows/Linux独立CPU CIとWindows Build成功。PHS07は流体と剛体の連成、剛体接触の熱伝導、固定Step、保存量の観測の7 cppを追加した131/123 cppでLinux Debug/Release・依存監査・変更前後のScene経路のビット一致を確認。#689マージ、PHS07のWindows/Linux独立CPU CIとWindows Build成功。PHS08はGPU計算13 cppとOpenGLの実行環境3 cppを、CPUライブラリから分けた任意ターゲットとして追加し、失敗時のCPU切り替えと、ソフトウェア描画でのCPU計算との一致を確認。#690マージ。PHS09はインストール、find_package、公開APIの文書、外部からの利用のCIを追加。ライセンスが未定のため外部への配布は停止。#697マージ。PHS10は描画なしの剛体の実験を、インストールしたライブラリと既存の実験の契約で実行し、Sceneの経路とのビット一致と処理量を確認して採用。GPU実機、Windowsでの全体回帰は未確認。"
tags:
  - physics
  - standalone
  - portability
  - headless
  - build
  - api
---

# Raven Physics Standalone — 外部環境向け独立ライブラリ化ロードマップ

- 作成日: 2027-01-01 JST
- 対象: `kou42/Raven` / `master` / [基準コミット 2defbb6569b4b2bc6583a4a69455361b4bba32fe](https://github.com/kou42/Raven/commit/2defbb6569b4b2bc6583a4a69455361b4bba32fe)（PR #678 マージ後）
- 前回調査基準: [79859168d0b02f1803e426ff620e76c36c800aa3](https://github.com/kou42/Raven/commit/79859168d0b02f1803e426ff620e76c36c800aa3)。比較した差分はロードマップ・一覧・legacy分類のみで、Physics製品コードに変更なし。
- 主対象: `Root/Root/Raven/Physics`、その依存する Math / Core / Graph、Scene / RHI / Diagnostics の接続境界、MSBuild / CMake / テスト。
- ステータス: **in-progress（PHS00/PHS01マージ済み、PHS01 Windows/Linux独立CI成功、PHS02マージ済み・独立CI成功、PHS03マージ済み・CI成功、PHS04A/PHS04Bマージ済み・CI成功、PHS05A/PHS05Bマージ済み・CI成功、反発係数とSleepの修正（#687）マージ済み・CI成功、PHS06A/PHS06Bマージ済み・CI成功、PHS07マージ済み・CI成功、PHS08マージ済み（GPU実機は未達）、PHS09マージ済み（外部への配布はライセンスが決まるまで停止）、PHS10マージ済み、GPU実機/全体回帰は未確認）**。PHS（Physics Headless / Standalone）番号は既存 Phase、PSI、CC、MP、CM、CA、AN、EI、JG、RC、RA、RL 等と独立する。

## 1. 目的・採用範囲

既存の数学、数値解法、物理モデル、保存則、JobSystem、RHIを再利用し、Raven本体を起動・リンクしなくても外部のC++アプリケーションが物理計算を実行できるようにする。ゲーム、計算科学、ロボット、RavenAI/RavenLabのヘッドレス実験等を想定する。既存Ravenのゲーム挙動・Scene/Muninn・デバッグ機能と性能を維持する。

### 1.1 終了時の能力（候補）

| レベル | 採用範囲 | 判断条件 |
| --- | --- | --- |
| L1 Core | Conservation、Continuum、CPU Numerical、Fieldの基本契約 | 独立プロセスでCPUの解析・求解・診断を実行。Scene/Graphics/Audio/UI/Editor/Window不要。 |
| L2 Domain | CPU SPH、XPBD、Thermal、EM、Astro、幾何衝突、独立剛体World | 各Domainを生成・設定・Step・破棄できる。データ/所有権契約明示。 |
| L3 Coupled | 採用するDomainの連成・固定stepスケジューリング、観測 | Scene非依存の入力で交換・保存診断・成果公開を再現。対応外を明記。 |
| L4 Integration | Raven Scene/ECS/Animation/Muninnと上記計算入口の接続 | 既存公開APIと回帰維持。Raven旧入口との比較成功。 |
| L5 Distribution | Windows MSVC、Linux GCC/Clang（検証した組合せのみ）、CMake、外部サンプル | インストール先のみを参照して新規プロジェクトのConfigure/Build/Runが成功。CPUのみでGPU SDK不要。 |
| Optional GPU | RHI Computeを使う別ターゲット。対応Backend/Shaderを明記 | RHIの既存契約・GPU実機試験に従い、CPUターゲットから逆依存なし。 |

**初期リリースはL1を優先**。L2以降は各ゲート通過後に採否を確定し、未採用・未検証のDomainを完了扱いしない。GPUはCPU配布の必須条件にしない。

### 1.2 非目標

- 既存数学・物理アルゴリズムの再発明、Solverの全面書き換え、全Domainに万能仮想基底を導入すること。
- 全ファイルをテンプレート化、全精度の組合せを保証、実測根拠のない最適化やSIMD/GPUの強制。
- Sceneの廃止・独立Gameplay Worldの新設・Muninn機能の再設計・Animation/Ragdollの丸ごと独立化。
- RHI統合・GPU Compute/SDF・JobGraphのロードマップを置き換えること。
- 初期からDLL ABI、C ABI、Python/C#、UE Plugin、macOS、ARM、産業規格適合を保証すること。必要になれば別マイルストーンで承認する。数値テスト合格は用途別妥当性/安全認証ではない。
- 既存のフォルダを今すぐ一括移動すること。ビルド境界を先に決め、物理配置の変更は必要な箇所だけ実施する。

## 2. 現状調査と根拠

以下の件数は前回基準の GitHub tree とソースのinclude行を機械抽出した結果。比較範囲内でPhysicsソースは不変。間接include・すべてのプリプロセッサ分岐・リンク記号・実際のランタイム依存を含めた完全な監査ではない。PHS00で測り直す。

| 区分 | ファイル数 |
| --- | ---: |
| Physics配下の追跡ファイル | 469 |
| 製品C++（.h/.cpp/.inl、Tests/Debug除外） | 320 |
| Tests配下のC++ | 92 |
| Debug配下のC++ | 55 |
| その他（README） | 2 |

| 直接include先 | 製品C++ファイル数 | 課題 |
| --- | ---: | --- |
| Math | 62 | 正当な下位依存。逆依存は禁止。 |
| Scene | 45 | うち公開ヘッダー等23件。物理状態・ID・Step・衝突Contactの境界。 |
| Core | 22 | うちヘッダー等5件。Jobs、Graph、メモリ、CPUProfiler。 |
| Renderer | 10 | うちヘッダー等6件。RHI ComputeとMeshGeometry、CPU格子型への波及。 |
| Diagnostics | 7 | すべて.cpp。SPH、XPBD、World等の計測リンク。 |
| Animation | 1 | RagdollRuntime.h。Integrationに残す。 |

同一ファイルが複数モジュールをincludeすると重複計数。SceneまたはRendererを直接参照する製品ファイルは55件（和集合）。数値計算の独立性と製品ライブラリの独立性は別に判定する。

### 2.1 既存資産と境界

以降ソースパスの「Physics/」「Math/」「Core/」「Scene/」「Renderer/」等は `Root/Root/Raven/` からの相対パス、MSBuild設定は `Root/Root/` からの相対パス。新規名は候補でありPHS00および各着手承認時に固定する。

| 対象 | 既存の入口・状態 | 再利用/改善方針 |
| --- | --- | --- |
| Conservation | `Conservation/MassProperties/PrimitiveMassProperties.h`、`CompositeMassProperties.h`、Context、Collector、Ledger、Budget | SI、観測時刻・原点・有効性・残差契約維持。Coreを先行。Scene特有の観測は上位層。 |
| Continuum | `LinearElasticMaterial.h`、`LinearTetElement.h`、`LinearElasticStatic.h`、`LinearElasticDynamics.h`、`NeoHookeanMaterial.h`、`ContinuumWorld.h`、`ContinuumDynamicsParticipant.h` | 既存span/Result、材料・組立・求解・Participantをそのまま再利用。非線形動的FEM等は別計画。 |
| Numerical | `GridGeometry`、`GridLayout`、`DenseGridView`、`FieldView`、`LinearSolver::SolveStatic`、AMR、Transport、Stochastic、`NumericalConservation` | CPU数値契約を維持。CPU内積のJobs/JobGraphとGPU Executionを分ける。Conservationへの診断依存は明示的に許容、Domain/Sceneへの逆依存は不可。 |
| Field | `PhysicsField.h`、`DenseSDF.h`、`SparseSDF.h` | ScalarField/VectorFieldは独立。DenseSDFGrid.SizeはRHIComputeExtent、CPUとGPU型/実装を分離。 |
| Fluid | `SPHSolver.h`のStep(particles,dt,pJobSystem=nullptr)、`MacFluidReference.h`、`SPHExecution.h`、`GPUSPH.h`、`SceneFluidSimulation.h`、`FluidSimulationParticipant.h` | CPU入口を活かし、計測・Jobs・SceneRewind・GPU・Shaderロードを任意にする。 |
| SoftBody | `SoftBodySolver.h`、XPBD拘束、Cloth/Jelly、`SoftBodySimulationParticipant.h` | SolverはSceneなしのStepを持つ。FrameAllocatorと計測・外部Collider同期を切り分ける。 |
| Thermal | `ThermalWorld.h`のRegisterBody/Contact/Step、`ThermalSystem.h`、`GridTemperatureField.h` | ThermalWorldの非所有参照・解除契約を維持。ECS同期のThermalSystemはIntegrationへ。 |
| EM | `CoulombForce.h`、`BarnesHutCoulombSolver.h`、`YeeFDTD.h`、`GridElectromagnetism.h`、`ElectromagneticSystem.h` | 場と電荷の計算を利用。Scene上の力の付与をAdapter化。 |
| Astro | `Gravity/GravitySolver.h`、Direct/BarnesHut、`AstroWorld.h` | ComputeForcesは配列入力だがAstroBodyStateがEntityHandleを含む。外部ID/世代と場の計算を分離、既存キャッシュ契約維持。 |
| Collision | `AABB.h`、`OBB.h`、`Capsule.h`、`CollisionDetection.h`、`StaticMeshTriangleBVH.h`、`DynamicAABBTree.h`、`BroadPhase.h`、`Contact.h` | 幾何入力から純粋な接触結果を得る入口。Scene Component/Entityから変換する互換経路、Renderer MeshGeometryの入力Adapter。 |
| Rigid | `PhysicsWorld.h/.cpp`、`PhysicsWorldControl.cpp`、`RigidBodyDynamics.h`、`ContactSolver.*`、`JointVelocitySolver.*`、`RigidBodyMassProperties.*`、`PhysicsWorldState.*` | Scene/ECSが状態を所有する現行経路を保持。計算カーネルとWorldの状態アクセスを分離し、独立所有Worldを追加。 |
| Coupling | `FluidColliderContact.h`、`FluidRigidBodyCoupling.h`、`FluidStaticColliderCoupling.h`、`GridThermalCoupling.h`、`ConservativeGridTransfer.h`、交換ログ | 幾何入力・交換値・Source/Target IDを汎用化。Scene適用、GPU速度世代はAdapter。 |
| Integration | `PhysicsSimulationWorld.h/.cpp`、`Scene/Scene.h/.cpp`、`Scene/Components.h`、`PhysicsConservationMonitor.*`、`ConservationObservationController.*` | Sceneが統合Worldを所有。現在の更新順・Transform再評価・tick・観測・Rewindの契約を維持。 |
| Ragdoll/Debug | `Ragdoll/RagdollPhysicsBridge.*`、`RagdollRuntime.h`、`Debug/PhysicsDebugRenderer.*`、Domain Debug | Animation/描画のIntegration/Debug用機能。Standalone CPUに含めない。 |

### 2.2 ビルドと既存独立テスト

- `Raven.Runtime.vcxproj` は `Raven.Library.props` によるStaticLibrary。Physicsの多くは `Raven.Runtime.Items.props`、テストは `Raven.Root.Items.props` に属する。Foundation / Data / Diagnostics / Graphics / AudioのProjectReferenceがある。RuntimeビルドにVULKAN_SDK include設定がある。既存のPhysics専用vcxproj/CMakeListsは確認されなかった。ソース所有ターゲットを確定せずに二重登録してはならない。
- 前回調査で取得した必要なソースのみを Linux x86-64 / GCC 14.2 / C++23 / -O1 / -pthread でビルド・実行。次の3件はリンク・実行ともexit 0。これは単独コード集合の検証であり、正式なライブラリ、インストール、全Physics、GPU、Windowsの独立検証ではない。PHS00で完全なコマンド、入力ファイル一覧、ログ、環境を固定して再現し、証拠を保存する。

| 既存テスト | 確認結果（前回基準） | 依存・制約 |
| --- | --- | --- |
| `Physics/Tests/MassPropertiesSelfTests.cpp` | MP01-T01〜T10 pass | Primitive/Composite/InertiaTensorと独立main。 |
| `Root/Tests/ContinuumMaterialTests.cpp` | all passed | ContinuumTypes、LinearElasticMaterial、Mathヘッダー。 |
| `Root/Tests/ConservationNumericalTests.cpp` | N01〜N07、N09 CPU pass | AMR/Transport/Poisson/Linear、Core JobGraph/HeapAllocator、Graph。GPU N08等なし。 |

既存 `scripts/test-windows-continuum.ps1`、`test-windows-advanced-numerical.ps1`、`audit-continuum-includes.py`、`audit-advanced-numerical-includes.py` を起点にする。新しいStandaloneの検証状況は not-run。前回の結果を本計画の完了根拠へ流用しない。

### 2.3 PHS00 継続調査（2027-01-01 JST）

[#679](https://github.com/kou42/Raven/pull/679) マージ後の [master ee55b92e](https://github.com/kou42/Raven/commit/ee55b92e2ca35807c6cca862a19e069f2dbd7209) を基準に、[PHS00 Baseline](Raven_Physics_Standalone_PHS00_Baseline.md) と [監査スクリプト](../../scripts/audit-physics-standalone-includes.py) を追加。初版の現状調査を上書きせず、新たに以下を確認した。

- 全Physics469ファイル、C++467ファイル。製品320件のうちScene/Rendererへの直接依存55件に対して、推移的到達114件（h/inlは29→56件）。静的な依存閉包は712リポジトリ内C++ファイル。実プリプロセッサの確認と区別する。
- 現行の製品143 cpp / Debug25 cpp は Raven.Runtime、Tests52 cpp は Root の Items.props/filters に登録され、Physics内登録漏れ・重複はない。
- Linux GCC14.2 C++23の最適化なし・Release相当で3既存CPU回帰が成功（6/6）。3DomainのScene/RHI非依存候補64 hを両構成で単独include（128/128）。
- 25 Physics cpp + 8 Core/Graph cpp（計33）を試験用Release相当静的archiveにして3回帰をそれぞれconsumerとしてリンク・実行。全オブジェクト強制リンクも成功。実依存129ファイルにScene/RHI/Graphicsなし。これはPHS01の出発点であり正式CMake/配布の完了ではない。
- 既存ContinuumBenchmarksの小規模計測と起動込みp50/p95を参考記録。Windows/GPU/全体Scene回帰・正式性能閾値・ライセンス確認・レビューは未完了。

最初の採用範囲を Baseline §4.2 の33 cpp と §5 の公開入口候補の必要集合に絞る。テスト成功だけで全Domainの独立化を宣言しない。PHS00の残課題・開始承認は §8 と Baseline §8 に従う。

### 2.4 PHS00 同一PRへの追加調査（2027-01-01 JST）

[#681](https://github.com/kou42/Raven/pull/681) の未マージの状態で継続調査。詳細、追加24ソース一覧、既存Warning、性能、実行コマンド、残課題は [PHS00 Baseline §9](Raven_Physics_Standalone_PHS00_Baseline.md#9-同一prでの追加調査再現ハーネス2027-01-01-jst) に記録。

- 最小33 cpp に追加24 cpp（Conservation7 / Continuum12 / Numerical5）を含む拡張57 cpp（Physics49 + Core/Graph8）が Linux最適化なし・Release相当でコンパイル、archive、全objectリンク成功。拡張の実依存202ファイルはPhysics/Math/Core/Graphのみ。
- 拡張23件の既存回帰が両構成で46/46成功（19テスト＋4保存則self-tests、最小3を含む）。Checkout外の試験用mainで最小/拡張を両構成実行、CPU 4mode、ContinuumWorldの登録・破棄・固定step・復元契約を確認。
- ASan/UBSanで拡張57 cppを再コンパイルし、3回帰・4保存則self-tests・拡張外部mainを実行成功。LeakSanitizerは環境制約で無効。既存warningの分類と後続対応を記録（拡張ConservationResidualの48件、GMRESテスト1件等）。
- 基準 master ee55b92e の既存Windows Build Actions（Debug/Release x64）successを確認。Windows独立archiveや実行回帰、GPUの実機検証とは区別する。
- JobGraph既存回帰とbenchmarkを実行し、Serial/Jobs/JobGraph/compiled reuse、profile有無のp50/p95/割当を参考記録。CPUProfiler全体・正式性能閾値は未確定。
- [Linux再現ハーネス](../../scripts/test-linux-physics-standalone-baseline.py) を追加。製品C++、MSBuild、CMakeは変更せず、公式ターゲット化の前の調査用。

初期候補33 cppは変更せず、57 cppは PHS01の追加採用を承認する際の実証済み候補にする。ThermalWorldのcpp→ThermalExchange→FluidRigidBodyExchange→Scene/Entity の間接依存、CpuDotProductのJobs同期再入制約を後続PHS06A/PHS02に反映する。PHS00は追加調査をレビューに提出できる状態、全体検証はpartial。

### 2.5 PHS01 独立CPUターゲット実装（2027-01-01 JST）

[#681](https://github.com/kou42/Raven/pull/681) マージ後の [master cd602ad7](https://github.com/kou42/Raven/commit/cd602ad7f8aef83029480a49c2497acf0c954b8e) を基準とし、ユーザーのPHS01開始依頼に基づき実装。詳細は [PHS01 Implementation](Raven_Physics_Standalone_PHS01_Implementation.md) を参照。

- `Raven::PhysicsCPU`（static library、明示33 cpp）をopt-in CMakeで追加。既存製品C++・Root.sln・MSBuild Itemsの変更なし。
- Linux GCC 14.2 / CMake 4.5.2 Debug/Release: 各4 CTest、別CMake Consumer各1件、単独ヘッダー18件ずつ成功。実依存129ファイル・ELF/所有監査合格。
- CPU専用Windows/Linux CIを追加。当初の確認待ちは、#682マージ後のPHS01実装記録§5で独立CIとPR Windows Build成功へ更新した。57 cpp拡張は未承認。

### 2.6 PHS02 実行・メモリ・計測任意化（2027-01-01 JST）

[#682](https://github.com/kou42/Raven/pull/682) マージ後にPHS02開始承認。詳細: [PHS02 Implementation](Raven_Physics_Standalone_PHS02_Implementation.md)。

- PHS01の33 cppを維持しつつ、Jobs/Graphの7 cppとHeapAllocatorの1 cppを独立に除外可能。最小25 cppはJobs/Graph・HeapAllocator・Diagnostics実体なし。
- CpuDotProductのSerial/SIMD fallback、同一pool再入、SPHのSerial指定、Allocator寿命・失敗処理とSoftBodyのHeap/Frame切替、Profiler/Diagnostics adapterを実装。
- Linux Debug/Release×Jobs/Serialの各6+1 CTest、21 header×4、混合2構成whole-archive、独立Consumer/依存監査、既存JobGraph/JobSystem試験成功。SPH/SoftBodyを製品archiveへ追加せず、回帰用に構築。Windows CIと全体回帰、安定環境での性能基準は未確認。

### 2.7 PHS03 Field / Grid / SDFのCPU・GPU分離（2027-01-01 JST）

[#683](https://github.com/kou42/Raven/pull/683) マージ後の [master a4388cd1](https://github.com/kou42/Raven/commit/a4388cd1) を基準に、ユーザーのPHS03開始依頼を受けて実装。詳細: [PHS03 Implementation](Raven_Physics_Standalone_PHS03_Implementation.md)。

- CPU側を `DenseSDFGrid`、`DenseSDFSource`、`SparseSDFSnapshot` の3ヘッダー/cppへ分離。従来の `DenseSDF.h` / `SparseSDF.h` はGPU生成・更新と互換includeを兼ねる。
- 格子寸法は `numerical::GridIndex`。`RHIComputeExtent` と同一型であることをGPU側で `static_assert` する。
- `Raven::PhysicsCPU` に7 cppを追加し、Jobs/Heap有効で40 cpp、両方無効で32 cpp。依存監査でScene/Renderer/RHIの混入なし。PHS01の追加候補24 cppは採用していない。

### 2.8 PHS04A / PHS04B 衝突形状・接触・衝突候補のScene分離（2027-01-01 JST）

[#684](https://github.com/kou42/Raven/pull/684) マージ後の [master cb7915d2](https://github.com/kou42/Raven/commit/cb7915d2) を基準に、ユーザーのPHS04A・PHS04B同時開始依頼を受けて実装。詳細: [PHS04 Implementation](Raven_Physics_Standalone_PHS04_Implementation.md)。

- PHS04A: 形状、接触、三角形Mesh、BVHを `Collision/Geometry` へ分離。従来の入口はComponentから形状値を作って委譲する。
- PHS04B: 世代付きIDで登録する `ProxyBroadPhase` を追加し、`BroadPhase` をEntityとの対応だけを持つAdapterにした。
- `Raven::PhysicsCPU` に11 cppを追加し、Jobs/Heap有効で51 cpp、両方無効で43 cpp。Capsule SweepはScene依存のまま残る。

### 2.9 PHS05A / PHS05B 剛体計算の分離と独立RigidBodyWorld（2027-01-01 JST）

[#685](https://github.com/kou42/Raven/pull/685) マージ後の [master c4151338](https://github.com/kou42/Raven/commit/c4151338) を基準に、ユーザーのPHS05A・PHS05B同時開始依頼を受けて実装。詳細: [PHS05 Implementation](Raven_Physics_Standalone_PHS05_Implementation.md)。

- PHS05A: 剛体の積分・慣性・Sleep・力積、接触、関節の計算を `Physics/RigidBody` へ分離。SceneのComponentと `PhysicsWorld` は同じ計算を呼ぶ。
- PHS05B: 世代とWorld番号付きのIDで剛体・関節を所有する `RigidBodyWorld` を追加。既存の `PhysicsWorld` はComponentを正本としたまま残す。
- `Raven::PhysicsCPU` に9 cppを追加し、Jobs/Heap有効で60 cpp、両方無効で52 cpp。SDF衝突、Capsule Sweep、接地Query、保存と復元は独立Worldでは未対応。

### 2.10 PHS06A / PHS06B 各DomainのCPU入口（2027-01-01 JST）

ユーザーの依頼を受け、反発係数とSleepの修正（[#687](https://github.com/kou42/Raven/pull/687)）の後に実装。詳細: [PHS06 Implementation](Raven_Physics_Standalone_PHS06_Implementation.md)。

- PHS06A: 電磁気を `ElectromagneticWorld`、重力を `AstroGravityWorld` へ分離。Scene側の `ElectromagneticSystem` と `AstroWorld` は収集と力の加算だけを行う。`ThermalWorld` はSceneを読み込まなくなった。
- PHS06B: 既存の `SPHSolver`、`SoftBodySolver`、`ContinuumWorld` を入口とし、流体の参加口からSceneとRHIへの依存を除いた。GPUの経路は変更していない。
- `Raven::PhysicsCPU` に63 cppを追加し、Jobs/Heap有効で124 cpp、両方無効で116 cpp。Domain間の連成はPHS07で扱う。

### 2.11 PHS07 連成・固定step・保存診断の独立統合（2027-01-01 JST）

#688マージ後のユーザーの依頼を受けて実装。詳細: [PHS07 Implementation](Raven_Physics_Standalone_PHS07_Implementation.md)。

- 採用した連成は、流体と剛体（Static / Dynamicの球と箱）、剛体の接触による熱伝導の2つ。計算をScene側と共有し、独立した `SimulationWorld` が固定Stepで1回ずつ進める。
- 保存量は、剛体の観測 `ObserveRigidBody` と交換の記録をSceneから分け、既存の台帳で収支を確認できるようにした。
- 柔体と剛体、格子の流体と熱、SDFの境界は採用していない。Scene側の `PhysicsSimulationWorld` の順序と数値は変えていない。
- `Raven::PhysicsCPU` に7 cppを追加し、Jobs/Heap有効で131 cpp、両方無効で123 cpp。

### 2.12 PHS08 GPU計算の任意ターゲット（2027-01-02 JST）

#689マージ後のユーザーの依頼を受けて実装。詳細: [PHS08 Implementation](Raven_Physics_Standalone_PHS08_Implementation.md)。

- GPUの計算13 cppを `Raven::PhysicsGPU`、OpenGLの実行環境3 cppを `Raven::PhysicsGPUOpenGL` として、既定で無効のターゲットに分けた。`Raven::PhysicsCPU` の範囲は変えていない。
- Shaderは、利用側が渡すフォルダから読む。カレントフォルダに依存しない。
- 自動でCPUへ切り替わるのは、固定刻みのSPHだけである。
- Vulkan / DirectX 12の独立したBackendは採用していない。続きは [Raven Physics GPU Backend](Raven_Physics_GPU_Backend_Roadmap.md)で進めている。実機のGPUでは確認していない。

### 2.13 PHS09 インストールと外部からの利用（2027-01-02 JST）

#696マージ後のユーザーの依頼を受けて実装。詳細: [PHS09 Implementation](Raven_Physics_Standalone_PHS09_Implementation.md)。

- `cmake --install` と `find_package(RavenPhysics)` に対応した。CPUとGPUの構成要素を選べる。
- 公開API、所有と失敗の扱い、版と互換、対応していないものを[利用ガイド](../../docs/Physics/PhysicsStandaloneGuide.md)にまとめた。
- `Raven::PhysicsCPU` に1 cppを追加し、Jobs/Heap有効で132 cpp、両方無効で123 cpp。
- リポジトリにライセンスがないため、外部への配布は停止している。

### 2.14 PHS10 外部実験での利用実証（2027-01-02 JST）

#697マージ後のユーザーの依頼を受けて実装。詳細: [PHS10 Implementation](Raven_Physics_Standalone_PHS10_Implementation.md)。

- インストールした剛体のWorldを、既存の実験の契約（Runner、記録、再生、一括実行）から描画なしで使う例を加えた。
- Sceneの経路と3場面でビット単位で一致し、1 Stepの時間とメモリは小さかった。描画なしの剛体の実験に採用する。
- 任意の環境を一括実行する `RunEnvironmentBatch` を加えた。物理ライブラリの計算と公開APIは変えていない。

## 3. 目標アーキテクチャ・依存規約

物理フォルダ名とターゲット名を1:1対応させる必要はない。名前は提案。CMake側の論理TargetとMSBuild側の静的ライブラリはPHS00で対応表を確定する。

```mermaid
flowchart TD
  EX[外部C++ / Headless consumer] --> CPU[Raven::PhysicsCPU]
  LAB[RavenLab / Experiment] --> CPU
  RUNTIME[Raven.Runtime / Scene] --> INT[Raven Physics Integration]
  INT --> CPU
  INT -. optional .-> GPU[Raven::PhysicsGPU]
  EX -. optional .-> GPU
  DBG[Physics Debug / Demo] --> INT
  CPU --> CORE[Raven::PhysicsCore]
  GPU --> CORE
  GPU --> RHI[RHI Compute / Graphics]
  CORE --> MF[Math / 必要最小のFoundation]
  CPU --> EXEC[CPU Execution / Memory]
  EXEC --> MF
  EXEC -. optional .-> JOB[Core Jobs / JobGraph]
```

| ターゲット案 | 役割と公開範囲 | 許容/禁止 |
| --- | --- | --- |
| PhysicsCore | Conservationの共通量・質量、Numerical契約/CPU格子、Field基本型。完全なCPU AlgorithmはCPU側でも可 | Math、必要最小Core/Graph、標準ライブラリ。Scene、Renderer/RHI、Editor、Audio、Diagnostics実体、OSウィンドウ禁止 |
| PhysicsCPU | 独立CPU Solver/Domain、必要選択で連成とWorld | Core、CPU実行/メモリ。GPU/Scene/Runtime/Animation逆依存禁止 |
| PhysicsGPU | GPU Solver、GPU Grid/SDFリソース・Shader・GPU実行計画 | Core、RHI/Compute。CPUだけの構成ではビルド対象外 |
| Integration | Scene/ECS/Animation/Muninn、従来World API、デバッグ・計測橋渡し | Scene/CPU/GPU（任意）、Runtime内の実装。逆方向禁止 |
| Debug / Tests | Viewer、Demo、回帰/独立Consumer | 任意の上位層。製品CPUの公開ヘッダー/リンクから除外 |

Raven.Foundation自体を全面的に再分割しない。Core/Graph/Mathの必要ソース集合がFoundationターゲットとして独立ビルドできるかをPHS00で監査し、必要最小の下位ターゲットを選ぶ。CMakeのPhysicsCPUとMSBuildのRuntimeに同一.cppを二重リンクすることを禁止。移行中の別実行ファイルごとの別ビルドは許容する。計算Hot Loopでは既存Concept/Policyを維持し、Backend選択やObserver注入は外側で行う。CPUとGPUは数値契約を共有するが、同期・リソース・精度の契約を同じインターフェースに無理に押し込まない。

### 3.1 外部API契約（候補、未実装）

- 外部入力は値型/明示的なspan/view。借用viewは同期呼出し中または契約した期間だけ有効。非同期GPUでCPU借用ポインタを保存しない。所有/非所有、再確保、ハンドルの世代・破棄・World間混用を明示。
- `RigidBodyState` は既存Scene Componentの正本を二重所有しない。純計算は一時view/値で受け、外部用Worldには専用の所有状態を与える。Scene経路はSceneを正本とし、Adapterが必要な入出力を明示的に同期する。ID変換はWorld内部のgeneration付きhandle等を候補とし、EntityIDをそのまま公開しない。
- データは既存の math::Vec3/DVec3/Quat/Tensor 等を利用し、既存単位系・座標系・Collider offset・重心基準・慣性・行列規約を明記。SI対応の保存則を保持し、単位変換を暗黙に実行しない。float/doubleは各Domainの既存対応を維持、計算科学で必要な精度を境界ごとに検証する。
- Stepは正の有限dt、入出力長、shape/material、ID、時刻、有限性を検証する。エラー型は既存Result/Statusを優先、必要最小の追加。未開始/入力拒否/完了/部分更新/実行失敗を区別する。ロールバックを仕様化する場合は実際に保証できる範囲のみ。voidの既存APIは互換入口として意味契約を維持。
- World/solver/workspace単位の排他・再入可否、同一JobSystem workerからの待機制約、GPU encoder/context寿命、observer callbackの再入と失敗処理を明文化。初期は1 WorldのStepを同時に呼ばない。別Worldの並行実行はグローバル状態/計測/乱数と切り離した検証後に保証する。
- Seed/RNGやExecution設定、tick/time、初期状態・readback世代を記録。CPU/GPU差や並列縮約順の差は妥当な許容誤差で判断し、異なるBackend間のbitwise一致を保証しない。
- 公開API（安定と宣言したヘッダー）と内部詳細ヘッダーを区別。初期はsource/API互換、静的ライブラリ同一ツールチェーンでのビルド。C++標準・標準ライブラリ/CRT・ABIを超える互換を保証しない。

構想例（既存APIではなく未コンパイル。命名・戻り値はPHS00/PHS05で設計承認する）:

```cpp
Raven::ph::standalone::RigidBodyWorld world;
auto body = world.CreateBody(description); // 成功/失敗とHandleの契約を確定
if (body.HasValue() == false)
{
    return;
}

world.AddForce(body.GetValue(), force);
const auto result = world.Step(deltaTime);
if (result.IsComplete() == false)
{
    return;
}

const auto state = world.GetBodyState(body.GetValue());
```

外部入力のCMake構想（未実装）:

```cmake
find_package(RavenPhysics CONFIG REQUIRED COMPONENTS CPU)
target_link_libraries(MySimulation PRIVATE Raven::PhysicsCPU)
```

## 4. 既存ロードマップとの責務・重複回避

本書の正本はPhysics外部利用の境界・ビルド・公開契約のみ。数値算法の採用条件・既存検証結果・旧IDは各正本を優先。

| 既存正本 | 本計画との接続（新規に重複実装しない） |
| --- | --- |
| [Physics設計・数値基盤](../../docs/Physics/README.md)、[PhysicsArchitecture](../../docs/Physics/Architecture/PhysicsArchitecture.md)、[NumericalArchitecture](../../docs/Physics/Architecture/NumericalArchitecture.md)、[ExecutionBackend](../../docs/Physics/Architecture/ExecutionBackend.md) | 6層設計・静的Policy・格子/実行分離、数値Phase 0〜10の採用範囲を維持。変更が必要な場合は該当ADRを改訂。 |
| [PhysicsSubsystemIntegration](../../docs/Physics/Architecture/PhysicsSubsystemIntegration.md)、[PSI Roadmap](../../docs/Physics/Roadmap/PhysicsSubsystemIntegrationRoadmap.md) | 保存観測、結果/時刻/外部交換、有効性と独立診断、FEM統合を再利用。外部Worldの接続のみ追加。 |
| [数値物理基盤](Raven_NumericalPhysicsCore_Roadmap.md) | 格子、Poisson、AMR、連成の既存実装・検証を尊重。 |
| [Continuum](../computational_science/Raven_Continuum_Roadmap.md)、[Advanced Numerical](../computational_science/Raven_Advanced_Numerical_Roadmap.md)、[Engine Integration](../computational_science/Raven_Engine_Integration_Roadmap.md) | 既存FEM・求解・比較・Scene回帰を再利用。採用外/追加診断未達は維持。 |
| [Project Organization](../infrastructure/project_organization/RAVEN_PROJECT_ORGANIZATION_ROADMAP.md) | 既存のFoundation/Runtime/Graphics分割を前提とする。新規Physicsターゲットのソース所有・プロジェクト参照・.filtersの整合をPHS00で確定。 |
| [JobSystem](../core/JobSystem_Roadmap.md)、[JobGraph](../core/Raven_JobGraph_Refactoring_Roadmap.md) | 既存JobGraph/worker poolを実行Adapterとして使用。Scheduler自体の再設計ではない。 |
| [GPU Compute](../rhi/Raven_GPU_Compute_Foundation_Roadmap.md)、[RHI統合](../rhi/RAVEN_RHI_UNIFICATION_ROADMAP.md)、[SDF](../rhi/RHI_COMPUTE_SDF_ROADMAP.md) | RHI資源・同期・シェーダー契約を維持し、GPUを任意コンポーネントにする。 |
| [GPU Physics](Raven_GPU_Physics_Optimization_Roadmap.md)、[SPH](Raven_SPH_Optimization_Roadmap.md)、[Field Visualization](Raven_PhysicsField_Visualization_Roadmap.md)、[Astro](ASTRO_WORLD_ROADMAP.md) | Solverの最適化・可視化・天体アルゴリズムはそれぞれの正本。 |
| [RavenAI/RavenLab統合](../raven_ai_lab/RavenAI_RavenLab_Integrated_Roadmap.md)、[RavenLab](../raven_ai_lab/RavenLab_Implementation_Roadmap.md) | 外部実験Consumerに限る。RC/RA/RLの記録・Replay・実行機構・Muninnを置換しない。 |

## 5. 実装マイルストーンと開始条件

PHS00〜PHS10はマージ済み。各IDを1つの承認単位とし、個別にPRを作成する（PHS04A・PHS04B、PHS05A・PHS05B、PHS06A・PHS06Bは、ユーザーの依頼によりそれぞれ1つのPRにまとめた）。PHS00の結果で候補名/スコープ/検証閾値を確定。表の依存は技術的な前提であり自動着手許可ではない。

| ID | 目的 | 依存 | 優先 | ゲート |
| --- | --- | --- | --- | --- |
| PHS00 | 依存・公開API・ビルド・検証基準の固定 | なし | P0 | 基準監査と対象確定 |
| PHS01 | 独立CPU Coreターゲットの最小成立 | PHS00 | P0 | L1最小外部実行 |
| PHS02 | CPU Execution/Jobs/Allocator/診断の任意化 | PHS01 | P0 | CPUのみ/Jobs有効の比較 |
| PHS03 | Field/Grid/SDFのCPU型・GPU資源分離 | PHS01 | P0 | CPUヘッダー閉包にRHIなし |
| PHS04A | 衝突Primitive/NarrowPhase/Mesh入力の独立化 | PHS03 | P1 | 幾何衝突単独 |
| PHS04B | BroadPhase/Contact ID・Treeの境界 | PHS04A | P1 | Sceneなしの候補pair |
| PHS05A | 剛体積分・質量・拘束カーネル分離 | PHS02,PHS04B | P1 | 既存Scene経路数値同等 |
| PHS05B | 独立RigidBodyWorldとScene Adapter | PHS05A | P1 | 独立World + Scene回帰 |
| PHS06A | Thermal/EM/AstroのCPU入口 | PHS02,PHS03 | P1 | 独立Domainテスト |
| PHS06B | Fluid/SoftBody/ContinuumのCPU入口 | PHS02,PHS03 | P1 | 独立Domainテスト |
| PHS07 | 連成・固定tick・保存診断統合 | PHS05B,PHS06A,PHS06B | P2 | L3の限定採用範囲 |
| PHS08 | GPUオプションターゲット・RHI接続 | PHS03,PHS06B | P2/任意 | GPU実機とCPU分離 |
| PHS09 | 配布・Windows/Linux CI・公開API棚卸し | PHS01〜PHS07（採用分） | P2 | L5外部Consumer |
| PHS10 | RavenLab/外部実験の統合検証 | PHS09 | P3 | 実験Consumer採用判定 |

依存グラフのうちPHS02/03等は技術的には順不同の箇所もあるが、個別の承認を必ず得る。GPUはPHS09のCPU配布の前提にしない。Phase間で不具合や構成差が確認されたらPHS00基準記録に追記し、範囲変更の承認を得る。

### PHS00 — 依存・公開API・ビルド境界の基準確定（文書/監査）

**目的:** 抽出可能なソース集合、禁止依存、既存動作と性能の基準を固定する。大規模ファイル移動なし。

- 調査対象: Physics全製品/Tests/Debug、Math/Core/Graphの推移的依存、Scene/Components/Entity/SceneRewind、Renderer/RHI/Compute/Mesh、Diagnostics、全 `Raven.*.Items.props`、.vcxproj/.filters、Root.sln、既存CIとscripts。 `structure.txt` を開始時に確認。
- 実装指示: include行の分類に加え、各公開候補.hの単独syntax-only、プリプロセッサで実際に有効なヘッダー閉包、object未解決記号/リンク依存（MSVC dumpbin、GNU nm/readelf等）、呼び出し元/状態所有/初期化・破棄/Shader・資産アクセスの監査を行う。Debug/Release、CPU/GPU選択、Profiler on/off、JobGraph on/offを識別。使用可能なビルド構成だけで再現できる範囲を記録。
- 対象成果候補: 本書進捗節、`roadmap/physics/Raven_Physics_Standalone_PHS00_Baseline.md`（メタデータ document_type: baseline / parent_id: raven-physics-standalone）、`scripts/audit-physics-standalone-includes.py`（監査スクリプトは着手承認範囲内）、ソース→唯一の所有Target対応表、公開/内部ヘッダー一覧、外部依存例外一覧と除去予定。
- テスト: 前回3本のLinux再実行、既存Windows Debug/Release x64の利用可能な回帰、既存独立Continuum/Advanced Numerical・Physics自己テスト、GPUは利用可能なら既存結果を独立に記録。物理挙動、誤差、メモリ、p50/p95、使用環境を固定。閾値を計測後に都合よく緩和しない。
- 完了条件: 承認対象・非対象、開始時SHA、全経路の現状、ターゲット所有権と依存DAG、ライフタイム、Windows/Linux構成、基準テストのコマンド/結果/未検証、次Phase受入条件が明文化されレビュー済み。測れない項目を合格にしない。
- リスク: マクロ/条件付きincludeや間接依存見落とし、既存の未検証状態。禁止依存例外を隠さず、期間と解消IDを記録。

### PHS01 — まず動く最小CPU Coreライブラリ

**目的:** 既存の独立実行実績を正式なライブラリターゲットで再現し、外部mainからリンク可能にする。既存Runtimeの挙動は変更しない。

- 対象: `Physics/Conservation/{Core,MassProperties,Diagnostics,Observation,Balance}` の必要集合、`Continuum/{ContinuumTypes,LinearElasticMaterial,LinearTetElement,...}`、`Numerical/{Core,Grid,Boundary,Operators,Interpolation,Linear,...}` のCPU集合。[PHS00 Baseline §4.2](Raven_Physics_Standalone_PHS00_Baseline.md#42-phs01-の最小候補33翻訳単位実証済み) の Linux で実際にリンク・実行できた33 cppを初期manifestの候補とする。Baseline §9の追加24 cppを含む57 cpp構成も両構成で実証済みだが、初期の最小33件を正式化した後、追加採用範囲を承認してから扱う。NumericalConservationと既存Jobs/Graphの実依存8 cppを漏らさない。全Domainの一括登録や安定公開API化はまだ行わない。
- 追加候補: リポジトリroot `CMakeLists.txt`（Standalone opt-in）、`cmake/RavenPhysicsSources.cmake` または機械生成/検証された明示ソース一覧、`Root/Tests/PhysicsStandalone/ExternalConsumerSmoke.cpp`、`scripts/test-physics-standalone.*`。既存vs構成を変える場合のみ `Raven.Physics.Core.vcxproj/.filters`、Root.sln、Runtime Items/参照の同時更新を承認対象にする。
- 実装指示: C++23をtarget-scopedに設定、CPUのみの構成でGraphics/Vulkan/GLFW/DirectX/Editorを探索しない。まず既存Runtimeとは別の実行ファイルを対象にする。公開ヘッダーのinclude rootと必要な下位ライブラリを明示し、テスト・Debug・ShaderをCPUライブラリへ入れない。JobGraphが既存Solverのリンクに必要な場合は限定的なCore/Graphソースを含む正確なターゲットとして成立させ、PHS02で任意化する。既存Visual Studioとのソース所有重複を監査する。
- テスト: MSVC x64 Debug/Release、Linux GCC Debug/Release（可能ならClangも）。前回3本をライブラリに対するConsumerとして実行、外部mainで質量特性・格子view・材料/線形系を試す。CPUのみでSDKなし。public headers self-contained、CTest/既存スクリプトに統合。Root.sln回帰の利用可能な範囲。
- 完了: 別プロジェクトがリンクしテスト成功。Core/CPUの許容依存と実リンクが一致し、Scene/Graphics/Windowの製品記号なし。ソース一覧同期、Debug/Tests除外確認、既存Runtimeで符号/結果変化なし。未検証構成を記録。
- リスク: Build sourceの二重登録、MSVC/GCC差、Foundation全体の不要リンク。CMakeとMSBuildの同時移行を強制せず、明示した一覧の差分をチェック。

### PHS02 — CPU Execution / メモリ / Diagnostics の任意化

**目的:** CPUのみの利用者がRaven Jobsや計測サービスを強制的に初期化せずに計算できるようにする。既存高速経路は残す。

- 対象: `Numerical/Execution/CPU/CpuDotProduct.{h,cpp}`、`Numerical/Linear/LinearSolver.{h,inl}`、`Fluid/SPHSolver.{h,cpp}`、`Fluid/FluidSpatialHashGrid.cpp`、`SoftBody/SoftBodySolver.*`、`SoftBody/SoftBodyIntegratedStep.cpp`、`Solver/SolverTemporaryAllocationCounter.h`、FrameAllocator/HeapAllocator、Core Jobs/Graph、CPUProfiler、DiagnosticMeasurement/API。
- 指示: 既存 `CpuExecution` の Serial/SIMD/Jobs/JobGraph と `SPHSolver::ExecutionBackend` を優先。必要な範囲のForEach/Reduce、範囲分割、完了/エラーの契約を定義。SerialとJobs側の実装・リンクを分離、対応する既存Policyまたは関数入口を使う。SIMDのCPU feature/compiler macro、非対応時Serial、tail/alignmentを守る。Allocatorは既存Frame/Heapを利用し、借用/リセットの時点を固定。既存計測はAdapterで動かし、独立CPUは明示的なNo-op実装でlinkできるようにする（同じシンボルの重複NG、グローバル切替をWorldごとに誤認しない）。仮想呼出し・std::functionを粒子/セルごとに新規導入しない。
- テスト: Windows/LinuxでJobsなしのCPUビルド、Jobs有効構成で既存JobGraph/worker試験と結果比較、Profiler enabled/disabledの状態一致、非有限/空/overlap等、Allocator寿命・例外・失敗、同一pool worker再入拒否、異なるWorldの並列試験（保証する範囲のみ）。性能は固定入力で比較。
- 完了: SerialライブラリがJobs実装・Diagnostics実体なしでリンク成功（依存の許容範囲をPHS00で固定）、Raven既存Jobs/計測経路回帰成功。数値誤差と処理時間/割当数の基準内。未対応SIMD/並列構成明記。
- リスク: 縮約順差、起動/停止デッドロック、Observerのreentrancy、計測無効時のコストとODR違反。

### PHS03 — Field / Grid / SDFのCPU型・GPU資源分離

**目的:** CPU格子・熱・電磁気・SDF評価がRendererヘッダーを要求しないようにする。

- 対象: `Field/DenseSDF.{h,cpp}`、`Field/SparseSDF.{h,cpp}`、`Field/PhysicsField.h`、`Numerical/Grid/GridGeometry.h`、`GridLayout.h`、`Thermal/GridTemperatureField.*`、`Electromagnetism/GridElectromagnetism.*`、`Coupling/ConservativeGridTransfer.*`、`Collision/StaticSDFCollider.*`、GPUGridFluid、RHICompute.
- 指示: DenseSDFGrid.SizeのRHIComputeExtentは実体がstd::array<uint32_t,3>なので、既存GridIndex/中立型を再利用できるか検証。Grid情報、CPU評価・sampling・法線・距離viewはCPU用ヘッダー/翻訳単位、Generator/Sparse GPU資源・Record/ReadbackはGPU用に分離。古いDenseSDF.h等は必要な互換include入口とし、新CPU公開ヘッダーはそれを経由しない。格子extent/spacingの型・寸法・インデックス順・overflow判定・境界符号を維持。ClosedMesh/UnsignedMesh、法線、疎Tile世代、GPUの寿命を混同しない。
- テスト: CPU球SDF解析値/閉メッシュ/法線/invalid入力、GridTemperature/EM/Transfer conservation、GPUなしのheader closure/link、既存GPU SDF統合テストは利用可能な各RHIで回帰（未実機なら別記）、旧APIのコンパイル。
- 完了: CPU Field/Gridの到達ヘッダーとリンクにRenderer/RHIがない。既存公開使用箇所の動作・レイアウトを維持し、新CPU入口から外部入力でSDFを評価可能。CPU/GPUの数値契約差と未検証を記録。
- リスク: 型エイリアス変更でもinclude利用側が依存している場合、inline/ODR、GPU memory layout・Shaderとの不一致。

### PHS04A — Primitive / NarrowPhase / Triangle BVH の独立入口

**目的:** Shape同士の接触・距離・Ray/Sweep幾何をScene/Entityとは独立させる。

- 対象: `Collision/AABB.{h,cpp}`、`OBB.h`、`Capsule.h`、`CollisionDetection.*`、Sphere/Box/Plane/CapsuleCollision.cpp、`CapsuleStaticMeshBVHCollision.cpp`、`StaticMeshTriangleBVH.*`、`StaticMeshTriangleBVHQuery.*`、`Scene/Components.h`、`Renderer/Mesh/MeshGeometry.h`、`Contact.h`。
- 指示: AABB基本型/演算とComponentからの構築関数を分離。中立な形状記述（既存型再利用優先）、Pose/Transform値、ContactGeometry（点、法線、深さ、feature ID、幾何情報）を分離。Scene EntityやSolver状態は幾何カーネルに不要。MeshGeometryを受ける既存入口から頂点spanと三角形index spanの独立入口へ委譲。入力のコピー/borrow、寿命、index範囲、degenerate/非有限/emptyを検証し、既存Meshキャッシュのidentityと更新規則を保持。
- テスト: sphere-sphere/plane/box、box/OBB、capsule、tangent/overlap/degenerate、法線の向き(A→B等)と順序交換、BVH vs 総当たり、静的メッシュRay/Query、既存CapsuleCollision/PhysicsCollision/StaticMeshTriangleBVH/Character queryテスト。
- 完了: Scene/RHI/MeshGeometryなしの外部幾何Consumerが成功。旧入口が同じ接触幾何を返す。BVHの負のケース・所有権・性能・既存回帰確認。
- リスク: Offset/回転/scaleの旧仕様、法線・接触点の意味、BVH index/culling、距離0/eps。仕様変更は独立化と分離。

### PHS04B — BroadPhase / Contact ID / Dynamic Tree

- 対象: `Collision/BroadPhase.{h,cpp,inl}`、`DynamicAABBTree.*`、`DynamicAABBTreeNode.h`、`DynamicAABBTreeValidation.*`、`Contact.h`、PhysicsWorldの候補収集、Scene Entityとpair ignore/filter。
- 指示: World内の物理proxy IDとgeneration、AABB/動的・静的分類、layer/filter/trigger/ignore、更新・削除・再利用を中立なデータ契約にする。Treeの中身・pair生成は既存アルゴリズム優先。Scene AdapterはEntity↔proxyの対応を明示し、失効/削除/Scene再生成時に古いpairを消す。ContactGeometryにbody pairとsolver cacheを付加する上位のContactManifold契約を整理。
- テスト: insert/update/remove、同一Index世代違い、重複・ignore、diagonal/empty、参照総当たり候補、Ray/Query filter、既存BroadPhase/Tree/Collision/Character回帰。再配置やキャッシュ破棄時の破損検査。
- 完了: CPU単独で候補pair生成し、既存Sceneの候補集合・フィルタ結果と許容契約内で一致。IDの失効、寿命、順序、メモリ・計算量基準を維持。
- リスク: Entity順序変更によるWarmStart/ソルバー結果差、ID衝突、削除漏れ。旧IDはAdapterで維持し同時に型変更を強制しない。

### PHS05A — 剛体の純計算・拘束カーネル分離

- 対象: `RigidBodyDynamics.h`、`RigidBodyMassProperties.*`、`CenterOfMassIntegration.*`、`Solver/ContactSolver.*`、`Solver/JointVelocitySolver.*`、`PhysicsWorld.cpp`（ApplyForces、IntegrateVelocities/Positions、DetectCollisions等）、`PhysicsWorldControl.cpp`、`Scene/Components.h`。
- 指示: 状態/質量/shape/速度/力・トルク/姿勢から計算できる処理を明示的なview/値に抽出し、現在のComponent経路はこれを呼ぶ。慣性テンソル、質量→逆質量、静的/運動学的/動的条件、Pose基準、拘束Jacobian、WarmStart/反復/摩擦の既存定義を維持。LegacyOrigin既定、Capsule LegacyCylinder既定、ShapeCenter/Exactのopt-inを維持する。Sceneに毎回戻る制約内アクセスはPHS04のbody ID/viewへ段階的に変更（所有権はまだScene）。診断ログを独立観測に接続。
- テスト: 既存MassProperties/CenterOfMass/RigidBodyConservation、一定力・力積・トルク、角運動量/姿勢正規化、重心offset、sleep/wake、接触、joint/衝突安定・WarmStart、Character/ragdoll回帰。旧新の同一入力・同一固定dtで軌道/力/接触/収支比較。
- 完了: Scene Adapter経由で既存数値挙動と回帰成功。計算カーネルのpublic入口がScene非依存、負入力/無効状態の失敗時契約明記。
- リスク: 位置基準と慣性基準の変更による保存誤差、forceの二重適用、接触順/丸めの差。既存診断・許容値固定。

### PHS05B — 独立剛体WorldとScene Adapter

- 対象: `PhysicsWorld.{h,cpp}`、`PhysicsWorld{Control,CapsuleCast,GroundQuery,State}.*`、`Scene/Scene.*`、`Scene/Components.h`、RayCast/Query/Teleport/Impulse/Joint API呼出元、Rewind/Conservation/Ragdoll Bridge。新規候補 `Physics/RigidBody/RigidBodyWorld.*`、`RigidBodyState.h`、`PhysicsBodyHandle.h`、Scene側Adapter。
- 指示: 独立Worldはbody・shape・proxy・warm-start・joint・scratchの所有者とし、Create/Destroy/Step/force/impulse/query・state viewの契約を提供。generation付きhandle検証、World越しID拒否、clear/reuse、release順、step再入禁止を明記。既存SceneはComponentを状態の正本とした互換経路で新カーネルを呼ぶ。将来同期式へ切替する場合は別承認と実測。Scene Transform階層・Kinematic同期、Muninn snapshotと観測対象を維持。Stepでの候補状態と公開結果、tick/timeの更新・失敗時保証を記録。
- テスト: 外部mainのworld生成→body作成→重力/接触/拘束/Query→破棄、invalid handle世代・重複解放・invalid dt・複数World、sleep/kinematic/trigger/filter、既存PhysicsWorldControl/Ground/Character/Ragdoll/SceneRewind関係の回帰。固定dt比較、メモリと速度の基準比較。
- 完了: Sceneなしの剛体Worldが独立リンク・実行。Raven既存PhysicsWorld APIとScene所有・Rewind経路が破壊されていない。対応形状・拘束・Queryの採用範囲と未対応を記載。
- リスク: Sceneと独立Worldを二重正本化、state復元不備、参照寿命、プロキシ/接触cacheの同期。旧入口を早期削除しない。

### PHS06A — Thermal / EM / Astro CPUの独立入口

- 対象: `Thermal/ThermalWorld.*`、`ThermalSystem.*`、TemperatureField/Registry/Body、GridTemperatureField、`Electromagnetism/{CoulombForce,BarnesHutCoulombSolver,ElectricField,MagneticField,GridElectromagnetism,YeeFDTD,ElectromagneticSystem}.*`、`Astro/{AstroWorld,AstroConservation,OrbitalDiagnostics}.*`、`Astro/Gravity/GravitySolver.h`、Direct/BarnesHut、Scene側Components/World。
- 指示: ThermalWorldの既存非所有登録・解除と温度場取得を外部例で検証。ECS同期ThermalSystemはAdapter。EMは電荷位置/速度/質量/場入力から力またはBoris更新候補を算出し、Sceneへの適用を分離。AstroBodyStateのEntityHandleへの依存は共通の物理識別子またはDomain IDへ限定的に移行（キャッシュの世代/SI/double・near/far/solver選択・エネルギー計測を保持）。既存WorldのScene APIはAdapterを経由。統合連成の成果物はPHS07で扱う。
- テスト: 熱伝導/対流/放射/相変化、場の解析値・等符号/反符号/特異点・Lorentz/Boris・Yee安定限界、2体軌道・Direct/BarnesHut比較、最小距離/世代/キャッシュ、温度/力/保存性と失敗結果。既存ThermalWorld/Electromagnetism/AstroWorld/Conservationテストを再利用しScene版も維持。
- 完了: CPU外部入力で各採用Domainが計算・Step可能。公開ヘッダー/リンクからScene/RHIを排除。旧World統合・既存診断が回帰しない。サポートする単位、精度、境界条件を文書化。
- リスク: 力の作用反作用と時間順、Energyの重複計上、登録先の寿命、天体ID変更によるキャッシュ誤再利用。

### PHS06B — Fluid / SoftBody / Continuum CPUの独立入口

- 対象: `Fluid/SPHSolver.*`、`SPHSettings.h`、`FluidParticle.h`、`FluidSpatialHashGrid.*`、`SPHExecution.*`、`FluidSimulationParticipant.h`、`FluidCouplingBinding.h`、`SceneFluidSimulation.*`、`MacFluidReference.*`、SoftBody/XPBD/Cloth/Jelly/Participant/Collider、`Continuum/ContinuumWorld.*`、`ContinuumDynamicsParticipant.*`、SceneRewindParticipant。
- 指示: 既存SPHSolver/SoftBodySolver/Continuum入口を優先。CPU ParticipantとSceneRewind/流体Scene連成binding/GPU所有の境界を分離し、必要なら既存Scene型を互換Adapterへ。CPUでSPHExecution.hのGPU型を引き込まない単独入口を提供し、既存CPU/GPU/Auto・readbackのconfirmed state・fallbackの意味は変更しない。固定/適応dt・CFL・ParticleLayout、SolverSettings、Colliderの反力記録、XPBD workspace、Continuumの失敗契約を維持。既存FrameAllocatorの容量とreset寿命を明記。
- テスト: SPH密度・圧力・粒子運動・境界/CFL、Cloth/Jellyの拘束・体積・自己衝突、FEM要素/静的/動的診断、CPU Serial/Jobs選択、empty/invalid dt/NaN、複数独立インスタンス、データ再確保。旧FluidWorld/SoftBody/ContinuumRuntime、SPH最適化回帰、SceneRewindを利用可能範囲で実行。
- 完了: Scene/RHI不要のCPU Domain Consumerを各1個以上、既存参照結果との比較成功。CPU/GPU切替やデバッグ経路を改変した場合は既存実機への影響を別途検証。既存公開APIの互換維持。
- リスク: CPU/GPU状態の混同、粒子の順序・ID・近傍差、Allocator/viewの寿命、Rewindの断絶。同じ入力と刻みで比較する。

### PHS07 — 連成・固定step・保存診断の独立統合

- 対象: `PhysicsSimulationWorld.*`、`Coupling/{FluidColliderContact,FluidRigidBodyCoupling,FluidRigidBodyExchange,FluidStaticColliderCoupling,SoftRigidBodyExchange,GridThermalCoupling,ThermalExchange,ConservativeGridTransfer}.*`、`RigidSoftCouplingComponent.h`、`PhysicsConservationMonitor.*`、`ConservationObservationController.*`、各Domain保有World/Participant、Sceneの固定step/replay。
- 指示: PSI00〜PSI12の観測と収支契約、既存Participant/Compositionを利用。Sceneからの幾何/状態抽出、力積や熱の実適用、交換ログ、tick/time/stage/epoch、GPU完了結果の公開順を分離する。最初はCPU・限定した連成（例: 実採用済みFluid↔Rigid、熱接触、Grid↔ThermalからPHS00で選んだ1組）と独立固定step。更新順序は現行Worldの外力→Rigid→Fluid→Soft→Continuum→熱等の明示的な規約を比較し、採用順序をレビューする。外部Worldに万能virtualや自動連成を強制しない。同一tick二重適用禁止、欠落・未計測・既知ゼロの区別、途中失敗時に虚偽の完了を公開しない。
- 追加候補: `Physics/Standalone/SimulationWorld.*` 等。ただし既存PhysicsSimulationWorldの分割と用途別Compositionで成立するなら新Worldを作らない。対象選択・API・失敗契約は承認時に確定。
- テスト: 非連成基準との比較、Action-Reactionと保存budget、実適用ログ、固定step/time、登録解除/世代、GPU readback未完了は採用時だけ、無効入力・部分失敗、既存World/Conservation/Coupling/SceneRewind。GPUの診断をCPU結果と混同しない。
- 完了: 採用した連成を外部入力のみで動作・観測でき、Scene統合経路で既存数値結果と順序が保たれる。連成ごとに対応形状・力/熱・解法・時刻の制約を記録。未採用の全Domain連成を完成扱いしない。
- リスク: 連成の二重適用、非所有参照破棄、蓄積力/熱と等時刻の食い違い、部分更新。数値解の収束と物理量収支を独立に判定。

### PHS08 — GPU Computeの任意ターゲット（採用時のみ）

- 対象: `Fluid/GPUSPH.*`、`GPUGridFluid.*`、`SPHExecution.*`、`GPUSPHFallback.*`、Field GPU生成/資源、`Numerical/Execution/GPUGridPoisson.*`、GPUAMR*/GPUSparseGrid*、`Renderer/RHI/RHICompute.h` と各Backend、`Renderer/Compute`、`SceneFluidSimulation.*`、Shader Assets、既存 GPU scripts/CI。
- 指示: 既存RHI Computeターゲットを利用し、CPUターゲットから参照しない。RHIのFrame/Queue/Encoder/Barrier/Readback ticket/generation、capability、明示的な資源解放順、backend/precision制約、GPU→CPU fallbackの確認済み状態を維持。Shaderは利用者の実行時cwdに固定せず、既存の提供機構があれば再利用し、明示されたShaderパス/バイナリ/ソース供給を検討。CPU配布時はShader compiler/Vulkan SDKなどを探索せず、GPU配布の条件だけで必要SDKを要求。headless computeは各RHIが対応する構成を個別に証明し、Window/Surfaceの完全不要を先に保証しない。
- テスト: CPU GPU-offでconfigure/build/run、Backend未対応/失敗/容量超過、既存Poisson/SPH/GridFluid/SDF/Reduction/AMRテスト、OpenGL/Vulkan/DX12対応実機の各採用範囲、資源解放/異なるEncoder/再初期化、Readback世代一致、バリア検証、精度と性能（同等誤差で比較）、CPU fallback。GUI不要かは実測。
- 完了: CPU-onlyの閉包にRHIなし。GPUターゲットを必要時だけ選択/リンクできる。選択した実機Backendで既存回帰と独立Consumerの実行が成功。未検証Backend/SDK/Display/Shader条件を明示。失敗時にCPUへ安全に戻れる条件と不可能条件を区別。
- リスク: RHI APIの進行中改修、Shader binding・FP32/FP64、GPU lifetimeと同期、ハード依存。GPU基盤既存ロードマップで解決すべき変更は別承認。

### PHS09 — 配布・公開API・外部Consumer・CI

- 対象: CMake target/manifest、必要なMSBuild .vcxproj/.props/.filters/Root.sln、既存build scripts、`.github/workflows`、`Root/Tests/PhysicsStandalone`、`docs/Physics`（外部利用ガイド候補）、本書。
- 指示: `Raven::PhysicsCore`、`Raven::PhysicsCPU`、必要ならGPUをexport/installし、Config/Version、PUBLIC/PRIVATE include/dependencies、C++23、Threads等、CRT/ABI/Debug-Releaseの組合せを明示。依存ヘッダー・ライセンス/NOTICEは実リポジトリのライセンスと第三者依存をPHS00/PHS09で確認し、権利不明なら外部配布を停止（本書は配布許諾を与えない）。インストール済みprefixだけを使う最小CMake Consumer、異なる作業ディレクトリでも成功、build treeや絶対パス/GPU SDKに依存しない。公開ヘッダーの独立include、api version/source互換方針を文書化。Windows/LinuxのCIを既存Windowsワークフローと分離可能なCPU matrixとして導入、GPU実機とは別ジョブ。MSBuild既存Runtimeとのソース登録一致監査と回帰を維持。
- テスト: クリーン環境でCPU-only configure/build/install、別ディレクトリのConsumer configure/build/run、Debug/Release、Windows MSVC/Linux GCC（Clang採用なら別）、unsupported optionエラー、インストール先移動、ヘッダー・symbol/link監査、既存packaging/Root.sln回帰。ASan/UBSan（対応構成）・thread/lifetime診断、ライセンス確認。GPUはPHS08採用済み条件のみ。
- 完了: 採用Domainすべての外部サンプル実行、ビルド/導入手順再現、依存DAG・禁止include・リンク監査成功、公開型/エラー/寿命/対応環境と非対応機能一覧が明文化。API安定性・ABIの保証範囲は過大にしない。
- リスク: exportした下位依存/Threads不足、インストール前の絶対パス混入、MSVC runtime mismatch、Linux compiler差、第三者ライセンス。問題時は配布対象を限定し未承認のライセンスやDLL変更を行わない。

### PHS10 — RavenLab / 外部実験の利用実証（後続）

- 対象: RavenLab/Experimentの既存コードとRC/RA/RL文書、`Root/Tests/Experiment*Tests.cpp`、`scripts/test-linux-experiment.sh`、Standaloneサンプル/実験設定。本計画はAI学習アルゴリズムの実装を行わない。
- 指示: 採用済みCPU Domainの一つ以上をheadless実験Consumerとして接続し、既存Experimentのrun ID、入力、固定dt、観測、結果、Replay/Muninnの責務分離を維持。複数Worldを個別所有し、Seed/Job/メモリ/時刻を明示。描画なしのバッチ実行で外部依存と性能を評価。RavenAI/RavenLab統合ロードマップのゲートに従う。
- テスト: 既存Experiment contract/runner/batch/replay、同一入力とseedで再現（対応Backend内）、World間相互汚染なし、失敗/途中停止の公開結果、データ記録量/メモリ/スループット。Scene ReplayとStandalone状態保存を同一視しない。
- 完了: 外部実験から採用物理を利用でき、既存RavenLab/Sceneに逆依存しない。利用メリットを計測して採否判断し、追加するDomain/API・Python/C#・GPUバッチ等は次の別計画へ。
- リスク: 状態正本と保存/復元の二重化、未採用のRL学習機能を拡張、計測上の同期・乱数・並列差。

## 6. 共通検証・品質ゲート

PHS00で条件を固定する。下表は計画段階の最小構成で、現時点で実行成功を主張しない。

| 軸 | 必須の候補 | 証拠 |
| --- | --- | --- |
| CPU Build | Windows MSVC x64 Debug/Release、Linux GCC x86-64 Debug/Release、Clangは採用時 | コンパイラ/stdlib/CRT、全コマンド、ログ、exit code |
| No-GPU / No-Scene | SDK・表示・Graphics/Runtime無しのCPU独立Consumer | configure/link/run、依存閉包とsymbol一覧 |
| Header | 公開ヘッダー単体includeの全組合せは必要範囲、CPUにRenderer/Scene/Editor等禁止 | syntax-only、include監査。推移的依存と条件分岐を区別 |
| API/Ownership | handle/世代、invalid/NaN/empty、span/lifetime、clear/reinit、World分離 | 正常・異常・境界ケース、ASan/UBSan等 |
| Numerical Accuracy | 解析解/既存参照・残差・保存収支・非負性・安定性を別々に評価 | 同一入力・dt・精度・許容値と根拠。過去の判定値の変更は理由と承認 |
| Runtime Regression | 既存Root.sln/Scene/Character/Animation/Ragdoll/Physics/Muninn等の当該変更関連 | 旧 API のコンパイル、実行、Scene機能、Rewind、未検証 |
| GPU Optional | RHI別実機、capability/失敗/同期/資源、CPU fallback、CPU-only config | 実GPU名、driver/SDK、専用ログ。GPU結果をCPU合格へ混ぜない |
| Performance | 基準と同じworkload、Release、ウォームアップ/反復/固定seed、p50/p95、割当/peak | PHS00で許容回帰を承認。暫定目安は正常時p95 +5%以内、計測無効時の新規仮想/確保なし。実測前の保証ではない |
| Packaging | install先だけ参照した外部main、移動可能なprefix、No absolute path | CMake config/export/installとConsumer再現。依存・ライセンス確認 |
| Repo | .props/.filters/Root.sln、ソース所有の重複なし、structure.txt、roadmap metadata/index | 既存監査＋追加監査、git diff、変更範囲一致 |

PHS01で実装済みのCPU-only CMake/CTest（詳細は [PHS01 Implementation](Raven_Physics_Standalone_PHS01_Implementation.md)）:

```bash
cmake -S . -B build/physics -DCMAKE_BUILD_TYPE=Release \
  -DRAVEN_BUILD_PHYSICS_STANDALONE=ON -DRAVEN_PHYSICS_BUILD_TESTS=ON
cmake --build build/physics --parallel
ctest --test-dir build/physics --output-on-failure
# checkout外からの別CMake Consumerも含めた一括検証
python scripts/test-physics-standalone.py --configuration both --output /tmp/raven-physics-check
```

WindowsではVisual Studio generator/構成指定と `--config Release`（CTestは `-C Release`）を使う。一括検証ではVS2022 x64を選択。既存MSBuild/PowerShell回帰は既存スクリプトで行い、同じソース集合を二重リンクしない。`find_package` とインストールの手順は、[利用ガイド](../../docs/Physics/PhysicsStandaloneGuide.md)を参照。

## 7. 移行・運用ルールとリスク

1. 現行Math/Physics/SceneのAPI・動作・ライフタイム・基準のテストを維持。Adapterを作る際は機能追加と数値改変を分離する。
2. 新規コードはAGENTS.md（1行1処理/宣言、m_/p、生ポインタ寿命、`std::pair`より名前付き型、テンプレートh+inl、詳細日本語コメント）に従う。公開APIの破壊変更は別承認。
3. 既存資料のPhase番号・基準コミットを保持。Physics設計変更は `docs/Physics/Architecture` と該当ADRを更新し、進捗と検証の証拠は本計画と必要な付随資料に残す。新規.mdはschema 1。ロードマップ一覧は自動生成し検証する。
4. `Root/Root/Raven` 以下の追加/移動/削除時は `structure.txt`、対応Visual Studio設定/.filters/ソース所有一覧を同一PRで更新する。ファイルを不用意に一括移動しない。既存legacy分類/既知リンク例外を新規分で増やさない。
5. 各PHS開始前に目的、対象ファイル、既存APIへの影響、実施予定テスト・完了条件・リスクを提示して個別承認。実装は承認した範囲のみ。変更が増える場合は作業を止め再承認。マイルストーン終了時は作業ブランチでPR作成、変更理由、結果、未検証、残課題、URLを報告し停止する。master直接commit/push/mergeは個別承認が必要。
6. 既存のテスト閾値・性能基準・失敗記録を修正で隠さない。GPU/Windows/外部Consumer等を未実行なら明記し、正式対応を約束しない。共同メモリの一般情報はNotion、リポジトリ固有の正本は本書。

## 8. 進捗・承認記録

| ID | 承認 | 実装 | 検証 | 証拠 |
| --- | --- | --- | --- | --- |
| PHS00 | #681マージ・PHS01開始依頼 | 基準調査承認済み | PARTIAL | [PHS00 Baseline](Raven_Physics_Standalone_PHS00_Baseline.md) |
| PHS01 | #682マージ・PHS02開始依頼（2027-01-01） | MERGED | 独立CPU・PR Windows Build PASS、全体実行回帰は別途 | [PHS01 Implementation](Raven_Physics_Standalone_PHS01_Implementation.md) |
| PHS02 | #682マージ後に開始依頼（2027-01-01） | MERGED（#683） | PARTIAL（Linux・Windows独立CPU CI PASS、全体実行回帰は別途） | [PHS02 Implementation](Raven_Physics_Standalone_PHS02_Implementation.md) |
| PHS03 | #683マージ後に開始依頼（2027-01-01） | MERGED（#684） | PARTIAL（Linux・Windows独立CPU CIとWindows Build PASS、GPU実機・全体実行回帰は未確認） | [PHS03 Implementation](Raven_Physics_Standalone_PHS03_Implementation.md) |
| PHS04A | #684マージ後にPHS04A・PHS04Bをまとめて開始依頼（2027-01-01 20:24 JST） | MERGED（#685） | PARTIAL（Linux・Windows独立CPU CIとWindows Build PASS、全体実行回帰は未確認） | [PHS04 Implementation](Raven_Physics_Standalone_PHS04_Implementation.md) |
| PHS04B | #684マージ後にPHS04A・PHS04Bをまとめて開始依頼（2027-01-01 20:24 JST） | MERGED（#685） | PARTIAL（Linux・Windows独立CPU CIとWindows Build PASS、全体実行回帰は未確認） | [PHS04 Implementation](Raven_Physics_Standalone_PHS04_Implementation.md) |
| PHS05A | #685マージ後にPHS05A・PHS05Bをまとめて開始依頼（2027-01-01 21:06 JST） | MERGED（#686） | PARTIAL（Linux・Windows独立CPU CIとWindows Build PASS、全体実行回帰は未確認） | [PHS05 Implementation](Raven_Physics_Standalone_PHS05_Implementation.md) |
| PHS05B | #685マージ後にPHS05A・PHS05Bをまとめて開始依頼（2027-01-01 21:06 JST） | MERGED（#686） | PARTIAL（Linux・Windows独立CPU CIとWindows Build PASS、全体実行回帰は未確認） | [PHS05 Implementation](Raven_Physics_Standalone_PHS05_Implementation.md) |
| PHS06A | 反発係数とSleepの修正後にPHS06A・PHS06Bを対応する依頼（2027-01-01 21:51 JST） | MERGED（#688） | PARTIAL（Linux・Windows独立CPU CIとWindows Build PASS、全体実行回帰は未確認） | [PHS06 Implementation](Raven_Physics_Standalone_PHS06_Implementation.md) |
| PHS06B | 反発係数とSleepの修正後にPHS06A・PHS06Bを対応する依頼（2027-01-01 21:51 JST） | MERGED（#688） | PARTIAL（Linux・Windows独立CPU CIとWindows Build PASS、全体実行回帰は未確認） | [PHS06 Implementation](Raven_Physics_Standalone_PHS06_Implementation.md) |
| PHS07 | #688マージ後に開始依頼（2027-01-01 23:02 JST） | MERGED（#689） | PARTIAL（Linux・Windows独立CPU CIとWindows Build PASS、全体実行回帰は未確認） | [PHS07 Implementation](Raven_Physics_Standalone_PHS07_Implementation.md) |
| PHS08 | #689マージ後に開始依頼（2027-01-01 23:52 JST） | MERGED（#690） | PARTIAL（Linux PASS、Shaderはソフトウェア描画のみ。GPU実機・Windowsは未確認） | [PHS08 Implementation](Raven_Physics_Standalone_PHS08_Implementation.md) |
| PHS09 | #696マージ後に開始依頼（2027-01-02 14:29 JST） | MERGED（#697） | PARTIAL（Linux・Windowsで外部からの利用を確認、CI PASS。GPU実機・全体実行回帰は未確認、外部への配布は停止） | [PHS09 Implementation](Raven_Physics_Standalone_PHS09_Implementation.md) |
| PHS10 | #697マージ後に開始依頼（2027-01-02 15:44 JST） | MERGED（#698） | PARTIAL（WindowsとLinuxのCI PASS。Linuxで実験、再生、並列実行、Sceneとのビット一致を確認。Windowsの処理量・全体実行回帰は未確認） | [PHS10 Implementation](Raven_Physics_Standalone_PHS10_Implementation.md) |

2027-01-01: 初版計画作成。前回のコード調査・Linux独立テスト3件は§2に参考記録（本計画の実装・検証完了ではない）。本計画は新規C++変更を伴わない。

2027-01-01: #679 マージ後のPHS00継続調査を実施。依存・所有監査とLinux CPU部分検証を基準資料へ追加。製品C++やビルド設定は変更していない。Windows/GPU、既存全体回帰、正式性能基準、完了レビューは未達。

2027-01-01: #681 へPHS00追加調査を集約。33/57 cpp Debug/Release archive・23回帰・外部main・ASan/UBSan部分検証、既存Windows build CI確認、JobGraph計測、再現ハーネスを追加。PHS01は未実装。

2027-01-01: #681マージ後にPHS01開始依頼。CMake 33 cpp static target、別consumer、3既存回帰＋whole-archive＋18ヘッダー、独立CPU CIを実装。Linux Debug/Releaseのroot CTest 8/8・外部CTest 2/2・ヘッダー36/36、依存/所有監査成功。Windows独立CI・新PR既存Windows Build結果は未確認。製品アルゴリズム変更なし。

2027-01-01: #682マージ、PHS01独立CPU CI成功を確認。PHS02開始依頼後、Jobs/Heap任意化、SPH/SoftBodyの計測境界、Serial fallback、Allocator寿命、Linux4構成の回帰を実装・検証。

2027-01-01: #683マージ、PHS02独立CPU CI（master a4388cd1）成功を確認。PHS03開始依頼後、Field/Grid/SDFのCPU型をRHIから分離し、CPUライブラリへ7 cppを追加。Linux4構成・既存数値/熱回帰・分割前後のビット一致を確認。

2027-01-01: #684マージ、master cb7915d2の独立CPU CI 8件とWindows Build（Debug/Release）の成功を確認。PHS04A・PHS04Bの同時開始依頼後、衝突形状・接触・三角形BVH・衝突候補をSceneから分離し、CPUライブラリへ11 cppを追加。Linux4構成・既存自己テスト・変更前後のビット一致を確認。

2027-01-01: #685マージ、master c4151338の独立CPU CIとWindows Build（Debug/Release）の成功を確認。PHS05A・PHS05Bの同時開始依頼後、剛体・接触・関節の計算をSceneから分離し、独立したRigidBodyWorldを加えて、CPUライブラリへ9 cppを追加。Linux4構成・既存自己テスト・変更前後と新旧Worldのビット一致を確認。

2027-01-01: #686マージ、独立CPU CIとWindows Build（Debug/Release）の成功を確認。ユーザーの依頼（21:51 JST）により、反発係数が速度の反復2回以上で働かない動作と、接触中の剛体がSleepした次のStepで起きる動作を修正した。CPUライブラリへ `RigidBodySleep.cpp` を加え、Jobs/Heap有効で61 cpp、両方無効で53 cpp。詳細: [PHS05 Implementation §5](Raven_Physics_Standalone_PHS05_Implementation.md#5-変更前からあった動作の修正686マージ後)。

2027-01-01: #687マージ、独立CPU CIとWindows Build（Debug/Release）の成功を確認。同じ依頼により、PHS06A・PHS06Bを実装。熱・電磁気・天体の計算をSceneから分け、流体・柔体・連続体とともにCPUライブラリへ63 cppを追加。Linuxの各構成・既存自己テスト・Scene経路の変更前後のビット一致を確認。

2027-01-01: #688マージ、独立CPU CIとWindows Build（Debug/Release）の成功を確認。ユーザーの依頼（23:02 JST）により、PHS07を実装。流体と剛体の連成と、剛体の接触による熱伝導の計算をSceneから分け、独立した `SimulationWorld` と剛体の観測を加えて、CPUライブラリへ7 cppを追加。Linuxの各構成・既存自己テスト・Scene経路の変更前後のビット一致を確認。

2027-01-02: #689マージ、独立CPU CIとWindows Build（Debug/Release）の成功を確認。ユーザーの依頼（2027-01-01 23:52 JST）により、PHS08を実装。GPU計算とOpenGLの実行環境を、既定で無効の2つのターゲットに分けた。失敗時のCPU切り替え、ソフトウェア描画でのCPU計算との一致、既存のOpenGL統合テストの変更前後の一致を確認。GPU実機では未実行。

2027-01-02: #690マージ。ユーザーの依頼（00:27 JST）により、Vulkan / DirectX 12の独立実行環境の計画を [Raven Physics GPU Backend](Raven_Physics_GPU_Backend_Roadmap.md) に分けた。

2027-01-02: ユーザーの依頼（14:29 JST）により、PHS09を実装。インストールと `find_package` への対応、利用ガイド、外部からの利用の確認を加えた。外部のプログラムから `JobSystem::ParallelFor` を呼べない不具合を直し、CPUライブラリへ1 cppを追加した。

2027-01-02: #697マージ、CI 16件の成功を確認。ユーザーの依頼（15:44 JST）により、PHS10を実装。描画なしの剛体の実験を、インストールしたライブラリで実行し、Sceneの経路と比べて採用と判断した。

### 次の確認

- GPU実機での `PhysicsStandalonePHS08OpenGL` と既存のGPU統合テストは、RTX 3080で成功した（[PGB07の記録](Raven_Physics_GPU_Backend_PGB07_PGB08_Implementation.md)）。AMDとIntelは未確認。
- 外部へ配布する場合は、先にRavenのライセンスを決める。
- 剛体以外の分野を使う実験、Python / C#、GPUの一括実行、RavenLabの画面からの利用は、別の計画と承認を得てから始める。
