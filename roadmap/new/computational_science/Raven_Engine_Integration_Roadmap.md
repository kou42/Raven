# Raven Engine Integration — Phase 9 (CS-S09)

状態: EI00 設計承認済み。EI01〜EI10 は開始承認待ち。
基準 master: 616ed935db16b13d64d876b1dd759915624f10ca（PR #579 マージ後）。
固定検証条件は [EI00 Baseline](Raven_Engine_Integration_EI00_Baseline.md) を参照。

## 1. 目的と採用範囲

Phase 1〜8 の採用済み Foundation と Application を、同一基準で再検証し、実際の呼出元、所有権、数値契約、性能、構成の整合を確認する。製品の通常入口と独立数値実験は、それぞれの実際の利用経路を検証する。既存 Master の CS-S01、02、06、09 を適用する。

| Phase | 既存 Application・成果 | 統合対象 | 実績資料 |
|---|---|---|---|
| 1 Graph | glTF NodeHierarchy を非所有 view で走査 | 入力階層、Scene の既存階層回帰 | [GT §13](Raven_Graph_Theory_Roadmap.md) |
| 2 Numerical | Physics 閉領域陰的輸送・GMRES、AC01〜07 | operator、前処理、停止、既存陽的輸送 | [AN §11〜13](Raven_Advanced_Numerical_Roadmap.md) |
| 3 Optimization | CVT、Newton-CG、LA01〜04 | Geometry CVT、Continuum の非線形最適化 | [LO §12〜17](Raven_Large_Scale_Optimization_Roadmap.md) |
| 4 DEC | 表面 Dirichlet Poisson、DA01〜07 体積・1-form | Geometry topology・TetMesh、PDE の参照問題 | [DE §11〜20](Raven_DEC_Roadmap.md) |
| 5 Continuum | 線形自重 FEM、CA01〜06 | VolumeRestData からの独立 FEM、静的・動的・有限変形 | [CM §12〜19](Raven_Continuum_Roadmap.md) |
| 6 Control | Character 水平速度、CTA05 motor opt-in、CTA01〜07 | Character、Animation/Ragdoll、制御器参照問題 | [CT §9〜12](Raven_Control_Roadmap.md) |
| 7 Stochastic | 独立 Langevin 粒子、STA08 GPU OU ensemble | RNG、CPU 参照実験、3 backend GPU | [ST §8〜10](Raven_Stochastic_Roadmap.md) |
| 8 Signal | SG 2ch 計測信号、SGA08 Position bake、GPU FFT | Streaming DSP、Clip/Curve/Scene 再生、3 backend GPU | [SG §7〜9](Raven_Advanced_Signal_Roadmap.md) |

Scene/Job/Render の新規 Graph adapter、Solver 共通抽象化、一般 PhysicsWorld FEM/SDE、実 Audio PCM、Ocean、MPM、Fracture は需要判明時の候補。EI01〜10 の統合判定対象は上表の採用範囲。性能上の問題が見つかった場合は測定・原因特定・既存契約を保つ必要最小限の修正を行う。新規アルゴリズムや既存公開契約の変更が必要な場合は範囲を提示して再承認を得る。

## 2. 既存構造と責務

- Foundation Graph/Math は数値・位相・演算契約を提供する。Runtime glTF・Character・Animation・Physics、Graphics Compute は各々の資源、時間、失敗処理を所有する。Math から Physics/Renderer への依存を追加しない。
- Gltf/NodeHierarchy は検証済み forest の所有元、NodeHierarchyGraphView は借用。SceneGraph は RelationshipComponent を正規データとする別経路であり、既存 handle・snapshot の寿命を尊重する。
- Physics/Numerical/Transport/ImplicitGridTransportOperator は Math の線形解法へ作用を供給する。既存陽的 GridTransport のモデルと閉境界を参照し、解の採用は収束と真残差により決める。
- Geometry/DEC は向き付き複体、Hodge star、境界条件を構成する。FEM は Physics/Continuum が材料・組立・時間積分を所有し、Geometry/Volumetric の静止データと Math の solver/optimization を利用する。物理モデルや符号・単位の差を明示する。
- CharacterHorizontalVelocityControl と motor の opt-in は既存設定を通る。AnimationClip/AnimationCurve は key/sample、Animator/Scene は再生時刻・所有・Loop を管理する。制御器の履歴を asset と共有しない。
- GPUStochasticEnsemble/GPUFourierTransform/GPUFFTConvolution は Graphics の RHI、buffer、barrier、fence 契約を使う。CPU 数値基準は独立に保持し、資源公開と GPU 実行完了を区別する。
- scripts/test-windows-* は既存テスト・benchmark を所有する。横断 runner はこれらの呼出しと結果集約を担当し、計算実装を複製しない。

## 3. マイルストーンと変更対象

パスは Root/Root/Raven からの相対（Root/Tests、scripts、roadmap は repo 基準）。既存製品ファイルは調査・回帰の対象であり、失敗が再現された場合のみ修正する。新規テスト名は予定。各 milestone で対象差分、実行コマンド、リスク、PR を記録する。

| ID | 対象と作業順序 | 完了条件・リスク |
|---|---|---|
| EI00 | 本書、EI00 Baseline、Master。merge SHA → API/runner/契約調査 → 固定 fixture/性能/完了条件 → 文書PR | 文書照合・固定SHA静的監査。製品build・実行は未実施 |
| EI01 | Gltf/NodeHierarchy(.h/.cpp)、NodeHierarchyGraphView、Graph/Core、Root/Tests/GraphGltfIntegrationTests.cpp、GraphFoundation/Traversal/Connectivity/Dependency、scripts/test-windows-graph.ps1、test-windows-scene.ps1。所有→valid/invalid forest→探索一致→Scene lifecycle→計測 | Baseline §3。借用破棄後アクセス、順序、巨大階層。Scene adapter 新設は別候補 |
| EI02 | Physics/Numerical/Transport/ImplicitGridTransportOperator、既存 GridTransport、Math の疎行列・solver、AdvancedNumericalTransport/GmresTests、AdvancedCandidates*Tests、scripts/test-windows-advanced-numerical.ps1、test-windows-math.ps1。独立残差→明示/陰的輸送→前処理・全solver回帰→計測 | §4。非対称性、SPD前提、途中解、停滞 |
| EI03 | Geometry/Sampling の OptimizeCvt2D 利用点、Math Optimization、Physics/Continuum/HyperelasticStatic、LargeScaleOptimization*Cvt*Tests、TrustRegion/Scaling/Lbfgs/NewtonCg、ContinuumHyperelasticTests、scripts/test-windows-large-scale-optimization.ps1。勾配→CVT→FEM目的値/HVP→前処理/scaling | §5。局所解、負曲率、正則化、評価回数 |
| EI04 | Geometry/DEC/DecComplex(.cpp/.h)、DecComplex3D、DecHodgeStar/3D、DecWhitneyMass、DecHodgeLaplacian、DecHodgeDecomposition、DecPoisson、全 Root/Tests/Dec*Tests、scripts/test-windows-dec.ps1。位相→Hodge→表面/体積PDE→逆向き/退化→計測 | §6。orientation、零空間、不適切メッシュ条件、float対応範囲 |
| EI05 | Physics/Continuum/LinearElasticMaterial/LinearTetElement/LinearElasticAssembly/LinearElasticStatic/LinearElasticDynamics/LinearElasticMatrixFree、NeoHookeanMaterial、HyperelasticTetElement/HyperelasticStatic、AveragedNodalPressure、Root/Tests/Continuum*Tests、scripts/test-windows-continuum.ps1。材料→要素→VolumeRestData→静的/動的/非線形→locking→計測 | §7。単位m/kg/Pa、微小/有限回転、detF、時間刻み、PCG停滞 |
| EI06 | Character/CharacterHorizontalVelocityControl、既存 SkinnedRagdollRuntime/Animation/Joints、ControlPID/AdvancedTests、CharacterVelocityControlTests、main.cpp headless入口、scripts/test-windows-control.ps1。固定制御例→Character→motor opt-in→Scene/Animation→実Asset確認 | §8。接触条件、ゲイン、固定dt、状態reset、GUI操作可能性 |
| EI07 | Physics/Numerical/Stochastic/LangevinParticle、Math/Stochastic、Renderer/Compute/GPUStochasticEnsemble、Root/Tests/Stochastic*Tests、GPUStochasticIntegrationTests、scripts/test-windows-stochastic.ps1、test-windows-gpu.ps1、measure-windows-gpu-compute.ps1。seed→理論分布→CPU/GPU→資源→計測 | §9。統計ばらつき、stream独立性、同期、driver |
| EI08 | Math/Signal の FIR/IIR/resampler/spectral/DWT/convolution/BatchedFft、Renderer/Compute/GPUFourierTransform/GPUFFTConvolution、Animation/AnimationSignalBake、AdvancedSignal*Tests、GPUSignalIntegrationTests、AnimationSignalBakeIntegrationTests、GPU runner、関連 scripts。CPU→分割/障害→Animation Scene Sample→計測 | §10。容量、境界/時刻、GPU partial record、barrier/fence、Asset寿命 |
| EI09 | scripts/test-windows-engine-integration.ps1（新規）、既存 build/test/measure/audit script、集約結果。本体両構成→8 Phase suite→Math/Scene/GPU→同条件性能比較→固定SHA監査→差分照合 | §11〜12。実行漏れ、ログ上書き、非同条件比較、既存warning・driver差 |
| EI10 | 本書、Baseline、Master、利用ガイド Raven_Engine_Integration_Usage.md（予定）、結果要約。全 gate→利用例を既存入口で検証→既知制限と候補→完了判定 | §13。実験と製品利用の混同、保留事項の成功扱い |

EI01/06/08 の Scene 回帰は既存 SceneGraph・Scene lifecycle の通常入口を使う。EI05/07 の独立実験を PhysicsWorld へ新規自動登録する変更は別途計画する。GUI検証が利用可能な場合は既存Demo/Assetのみ用い、対象・操作と結果を記録する。

## 4. 依存順

EI00 → EI01、EI02、EI07、EI08。EI02 → EI03、EI04。EI01 → EI04。EI03 → EI05、EI06。EI01〜08 → EI09 → EI10。EI06 の Scene 検証は EI01、EI08 の Scene 連携は EI01/06 の結果を参照する。承認された範囲に従って進める。

## 5. 共通検証と完了

各 EI01〜08 で該当CPU専用suite Debug/Release、変更対象と依存先の Application incremental build、関連回帰、必要なGPU/Runtimeを実行。EI09 は全採用構成を同一固定SHAで再実行し性能を比較する。EI10 は回答可能な利用例を既存テストや実行入口に結びつける。

新規 Raven ファイルは structure.txt と該当 Items.props/vcxproj.filters を同期する。Root/Tests の追加は既存 standalone script または該当 Visual Studio runner に登録。C++テンプレートは .h/.inl、通常クラスは .h/.cpp、既存AGENTS規約を維持する。

必須数値・機能回帰の敗因が未解決の場合は Phase 9 を完了と判定できない。実行環境不足は未検証として記録し、完了判定への影響を明示する。追加候補と既存制限は再評価条件を記録する。PRを作成し、承認範囲の完了時に停止する。

## 6. EI00 実施記録

PR #579 の merge SHA 616ed935db16b13d64d876b1dd759915624f10ca を取得。structure.txt、8 Phase の詳細ロードマップ・既存 Baseline、既存 test/measure/audit script、主要 Application のファイル・Runtime CLI を照合した。固定SHA include audit は1646ファイル、7333 include（97 conditional）、未登録・欠落0、Math→Physics 0、Foundation→Runtime 0、ProjectReference循環0、既存非同名ファイル循環1。詳細は Baseline §12。今回の成果は文書と静的確認であり、正式 build・test・性能測定は EI01〜10 で実施する。
