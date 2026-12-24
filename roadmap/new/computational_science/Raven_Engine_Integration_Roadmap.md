# Raven Engine Integration — Phase 9 (CS-S09)

状態: Phase 9 の採用範囲は完了。追加診断の未達と環境制約は §8 に記録。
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

## 7. EI01〜EI10 実施記録

PR #580 merge SHA b07ecef41f8a35b45af1ffd005c1216067e28b15 を起点とした一括承認作業。Phase 1〜8 の既存採用APIへ追加の統合fixtureを接続し、独立参照と通常Runtime入口を検証した。製品アルゴリズム本体の変更は無く、追加テストは既存runnerを再利用した。EI09 の集約runnerは PowerShell 7 を使用し、独立プロセス・終了コード・marker・timeout・構成・ログ・GPU backend・測定CSV・固定SHA監査を集約する。選択的な起動と全体起動はsummaryのFullSelectionで判別する。

### 7.1 追加検証と計算結果

| ID | 検証内容 |
|---|---|
| EI01 | EI101の7node forest、EI102の重複/範囲外/複数親/自己loop/3-cycle、EI103のchain/balanced 1/1024/16384、2回走査と頂点一意性。既存Graph/glTFとScene回帰。Release EI103 16384頂点の2回走査1295.3/738.1 μs |
| EI02 | EI201 GMRES/BiCGSTABの既知非対称3×3、EI202 MINRES対称不定値、EI203 LSQR/LSMR長方形と転置内積、EI204 Lanczos/Arnoldiの対角固有値8。既存transport、solver/前処理・破綻・性能suite |
| EI03 | EI301解析2変数二次関数のNewton-CG、既存CVT/LBFGS/trust region/scaling、ContinuumHyperelasticの既存有限差分 |
| EI04 | 既存DE/DA suiteの位相・境界・Hodge・表面/体積PDE。circumcentric 4/8/16/32のL2 1.1154e-2→1.9670e-4（既存ログを参照）、barycentric 9.6819e-3→1.4773e-4 |
| EI05 | EI501単位tetの静止データ、集中質量1000/24 kg/節点、総質量1000/6 kg。既存材料・組立・自重・動的・非線形・matrix-free・locking。自重m1質量40kg、重力392.4N、反力相対差1.28e-13、残差8.62e-13。m2/4の既存PCG反復上限は引き続き記録対象 |
| EI06 | CT/CTA既存suiteとEI604全27 active-set独立求解、MPC費用差≤1e-6。Character/Ragdoll motorのheadless明示試験、DebugのAnimation/Character Animation。MPC終端位置2.22455e-8、速度1.09919e-8 |
| EI07 | ST/STA既存CPU/GPU、GPUの独立prepare/readback再初期化3回（129 paths、同一seed/backend）、3backendの統計参照と測定 |
| EI08 | SG/SGA既存CPU/GPU。EI803の通常/分割dispatchをCPU参照に加えて直接比較し、全3backend・両構成でrelative差0、bitwise一致。EI804 test-only encoderのallocation/途中dispatch失敗、再prepare/公開結果契約。EI805 AnimatorのLoop、終端、所有解除、Scene AnimationSystemでのTransform反映、Entity削除後のclip期限切れ。Animation 241→61、RMS 8.52324e-5、最大 .000163158、gain1.00016、alias7.73753e-6、位相3.22e-16 |
| EI09 | 統合runner、build/CPU/GPU/Scene/Math/依存の再検証。既存suiteと追加fixtureを別の実行単位で実施した |
| EI10 | [利用ガイド](Raven_Engine_Integration_Usage.md) と本実績、Masterへの進捗反映。下記の残課題を含めてレビューへ提出 |

### 7.2 GPU性能

Windows x64、RTX 3080、driver 32.0.16.1060。fixed commit e799e88bcb6ebfd7b1a8de89a2a20ca9f3128c05、clean tree、Release実行ファイルSHA256 BFA2FB7C879272F5D68D71DC2D78088AAA52208FE81B382A7253AE99E854E946。各3外部run、30内部試行/条件（warmup5）、確率過程36行、Signal54行。下表は外部3runのGPU median、p95、完了込み時間それぞれの中央値（μs）。readback列の0はresident、1は全readback。

| backend | OU paths | readback | GPU median | p95 | complete |
|---|---:|---:|---:|---:|---:|
| opengl | 65536 | 0 | 28.672 | 29.696 | 31078.1 |
| opengl | 65536 | 1 | 82.944 | 92.160 | 30740.8 |
| opengl | 1048576 | 0 | 1966.080 | 3687.420 | 31129.3 |
| opengl | 1048576 | 1 | 1368.060 | 3654.660 | 30684.5 |
| vulkan | 65536 | 0 | 31.552 | 35.744 | 8759.8 |
| vulkan | 65536 | 1 | 32.160 | 36.320 | 8369.5 |
| vulkan | 1048576 | 0 | 913.280 | 914.368 | 8315.5 |
| vulkan | 1048576 | 1 | 1032.610 | 1066.080 | 22576.3 |
| dx12 | 65536 | 0 | 27.616 | 27.648 | 16478.4 |
| dx12 | 65536 | 1 | 27.488 | 27.648 | 16313.9 |
| dx12 | 1048576 | 0 | 809.984 | 835.584 | 16416.1 |
| dx12 | 1048576 | 1 | 912.384 | 947.200 | 16245.0 |

N256 FFT forward+inverse pair。

| backend | batch | readback | GPU median | p95 | complete |
|---|---:|---:|---:|---:|---:|
| opengl | 256 | 0 | 16.384 | 16.384 | 31045.1 |
| opengl | 256 | 1 | 17.408 | 47.104 | 15655.9 |
| opengl | 4096 | 0 | 193.536 | 209.920 | 31122.6 |
| opengl | 4096 | 1 | 236.544 | 770.048 | 30576.0 |
| opengl | 65536 | 0 | 1514.500 | 15709.200 | 31110.7 |
| opengl | 65536 | 1 | 1507.330 | 4006.910 | 75234.8 |
| vulkan | 256 | 0 | 135.872 | 147.520 | 9031.1 |
| vulkan | 256 | 1 | 135.744 | 144.864 | 8249.3 |
| vulkan | 4096 | 0 | 4913.890 | 5698.460 | 11782.1 |
| vulkan | 4096 | 1 | 4912.960 | 6073.470 | 37588.1 |
| vulkan | 65536 | 0 | 86220.300 | 95537.400 | 93888.2 |
| vulkan | 65536 | 1 | 86065.800 | 92369.100 | 516320.0 |
| dx12 | 256 | 0 | 17.408 | 18.432 | 16662.1 |
| dx12 | 256 | 1 | 17.408 | 18.432 | 16572.9 |
| dx12 | 4096 | 0 | 88.064 | 89.088 | 16674.9 |
| dx12 | 4096 | 1 | 181.248 | 184.320 | 16319.9 |
| dx12 | 65536 | 0 | 1998.850 | 2171.900 | 16676.2 |
| dx12 | 65536 | 1 | 2157.570 | 3880.960 | 73092.8 |

### 7.3 CPU性能（Release）

同一i9-10900Kで既存各Phaseベンチを再実行した。SGAの5回中央値/最大、prepared処理確保数は次の通り（μs）。

| workload | median | max | allocations |
|---|---:|---:|---:|
| Kaiser | 4030.9 | 4105 | 25 |
| Remez | 721.8 | 734.7 | 490 |
| Elliptic | 19.9 | 20.3 | 30 |
| Lanczos 1/3 N48000 | 1495.5 | 1512.1 | 0 |
| Welch N256 | 1360.5 | 1373.7 | 40 |
| Welch N1024 | 1627.9 | 1650.9 | 40 |
| DWT db4 N4096 | 183.7 | 184.7 | 0 |
| DWT db4 N65536 | 2987.2 | 3009.6 | 0 |
| Partitioned M4095 | 3687.8 | 3750.9 | 0 |
| Partitioned M16384 | 8202 | 8426.5 | 0 |
| Partitioned M65536 | 42049.1 | 44535 | 0 |
| Batch N256×4096 scalar | 11156 | 11666.1 | 0 |
| Batch N256×4096 SIMD | 9361.6 | 9472.4 | 0 |
| Batch N1024×4096 scalar | 50593.1 | 52096.5 | 0 |
| Batch N1024×4096 SIMD | 40412.9 | 43027.2 | 0 |

SGA07の旧測定よりN256×4096 scalar/SIMDの中央値が約12%/21%増加した。今回の初回測定は他のCPU suite・ビルドが並行しており、独立の同条件基準再ビルドとの対比較は未実施。製品ソース・既存benchmarkソースは基準masterと同一であり、処理中確保0の契約は維持した。GPU timestampについても前Phaseの単一runと今回の3run、測定中の負荷条件が異なるため、旧値との単純比較は参考とする。特にOpenGLの大batchのp95はばらつきがある。両CPU/GPUの回帰閾値はBaseline §11の再計測条件を適用し、条件差が残る場合は判定保留として記録する。


並行検証終了後、同一ReleaseのAdvancedSignalAdvancedBenchmarks.exeを3回追加実行（全exit0、各workload内部5回）。N256×4096 scalarの中央値は9966.1/10201.5/9766.0 μs、SIMDは7887.5/7658.7/7518.1 μs。旧SGA値9960.6/7728.1 μsとの差は全再測定で10%以内、prepared確保0。N1024×256 scalarは2805.8/2793.1/2743.6 μs、SIMDは2161.5/2157.5/2115.6 μs。初回の負荷交錯時の時間増加は追加測定で再現しなかった。全測定は artifacts/engine-integration/signal-cpu-repeat-{1,2,3}.log に保存した。基準用の別checkout・GPUの全条件3組の同条件対比較は未実施であり、性能回帰の厳格判定保留を維持する。

### 7.4 ビルド・機能回帰

| suite | Debug | Release |
|---|---|---|
| Application | exit0 / warning0 | exit0 / warning0 |
| Graph | exit0 | exit0 |
| Advanced Numerical | exit0 | exit0 |
| Large Scale Optimization | exit0 | exit0 |
| DEC | exit0 | exit0 |
| Continuum | exit0 | exit0 |
| Control | exit0 | exit0 |
| Stochastic | exit0 | exit0 |
| Advanced Signal（force scalar含む） | exit0 | exit0 |
| GPU scripts（OpenGL/Vulkan/DX12、既存UI） | exit0 | exit0 |
| GPU stochastic追加再初期化3backend | 3/3 | 3/3 |
| GPU runnerのScene/Animation追加試験 | exit0 | exit0 |
| Headless motor・Character velocity | 2/2 | 2/2 |
| Headless Animation/Character Animation | 2/2 | Debug専用 |
| Scene regression | exit0（11 Runtime checks＋2 standalone） | 既存Debug script |
| LinearSolverBenchmark / AllocationBenchmark | 2/2 | 2/2 |
| Math通常script | 39/39数値テスト exit0、旧Voronoi以降のDebug性能は中止 | exit0（全benchmark含む） |

追加fixtureは該当の既存テスト翻訳単位を両構成で再ビルドし、数値検証（GMRES、BiCGSTAB、MINRES、LS、Eigen、NewtonCG、Graph、Control）を全てexit0で確認。GPU runnerの追加変更後はAnimation/Scene両構成、さらにGPU stochastic全6実行を完了。Applicationの初回並行ビルドでMSBuild tlog/ログ競合warning/失敗が発生したため、個別の最終ビルドで両構成exit0・warning0を確認した。GPUのアダプター取得にsandbox制限が発生し、実環境で再試験した。Windows PowerShell 5.1では一部の正常なstderr診断がNativeCommandErrorを生じたため、PowerShell 7でScene・GPUを再実行した。

Debugの従来Math通常scriptは全数値テストを終了後、旧GeometryVoronoiの10万点性能測定が長時間継続した。Release通常scriptで全Math性能を取得済み、Phase別CPU性能は両構成の既存suiteで確認済みのため、Debug旧Geometry性能の残りは中止し、39件の数値テストの終了コードを個別に再取得し全件exit0。既存scriptに任意の -TestsOnly オプションを追加し、EI09の集約runnerはDebugでこれを使用する。通常呼出しの全ベンチ実行は維持。EI00 Baseline §2の実行条件に対する変更であり、数値fixture/精度は維持した。

### 7.5 依存・結果保存・残課題

固定実装SHA b3482cb569edec5329d6d17ba5796ded95f23b00の静的include監査は1646 C/C++、7333 include（97 conditional）、未登録0、対象欠落0、Math→Physics 0、Foundation→Runtime 0、ProjectReference循環0、既存HandlePool/WeakHandle循環1。基準masterとの差分はRoot/Testsとscript/roadmapのみ。Raven製品ファイル構成/Visual Studio登録の変更なし。従ってstructure.txtとfiltersの新規追加は不要。

生ログは artifacts/engine-integration/、各Phaseの artifacts/<phase>/{Debug,Release}/、artifacts/math/、artifacts/logs/ に保存。GPUの全明細は measure-stochastic/stochastic.csv、measure-signal/signal.csv、metadata.json、全backend log。集約runnerの選択実行（runner-smoke、runner-control、runner-release-geometry）と別プロセスで実施したPhase suite/追加fixtureを併用した。全対象を単一の集約runner起動で実行することは未検証。最終使用ガイドの入口を該当既存APIおよび実行ログと照合した。

既存人型AssetのGUI接触中の10秒操作試験（EI605）、別vendor GPU、人工的なGPU command途中失敗後の実GPUキューの破棄/再提出は未実施。EI804はtest-only encoderでallocation/partial recordの結果公開・再prepareを検証した。Scene/Animationは合成clipの通常AnimationSystem経路を実際に利用した。既存m2/m4 PCG上限、各Phaseの未採用アルゴリズム、長いGPU partitioned convolution、実音声/PhysicsWorldへの新規統合は各既存契約・発展候補として扱う。性能の厳密な同条件基準再ビルド比較は保留。従ってEI10文書・PR提出まで実施し、採用範囲の数値・機能回帰は上記結果を根拠とする。性能回帰の同条件比較とEI605の保留はPhase 9の厳格な全gate完了判定に残る。

## 8. PR #581 マージ後の完了確認

対象は master `01ab0c4b234a07e2b374a6087318d4c77ad27822`。Phase 1〜8 の採用済み利用経路を対象に、CS-S09 の統合検証と利用例を確認した。既存の製品アルゴリズムには手を加えず、実機復旧と人型Assetの検証を既存GPUテスト実行ファイルに追加した。

### 8.1 統合回帰と再開

`test-windows-engine-integration.ps1 -Configuration Debug,Release` の全選択実行は、Debugの全18項目とReleaseの11項目が成功し、ReleaseのMath実行中に中断した。単一実行の最終summaryは未生成。両構成のApplicationは警告0、Phase別CPU suiteは各8/8、線形solverの性能・確保監査は各2/2。DebugのScene、Character、Ragdoll、Animation、GPU、MathのTestsOnlyも合格。Releaseは再開後にCharacter・Ragdollのheadless試験を実行した。旧GeometryのDebug性能は§7.4の範囲まで。ReleaseのMath数値テストは既存の39実行ファイルを個別に再実行し全件exit 0。Release全Math性能は§7.4の既存実績を用いた。

### 8.2 EI804 実機での記録失敗と復旧

RTX 3080（driver 32.0.16.1060）で、N=16の定数入力に対するFFTを記録した後、null bufferで次のRecordを拒否させた。VulkanとDX12は記録callbackを失敗で終了し、BeginFrameのFatalError、同じContextでの再投入拒否、Shutdown後の未提出処理とreadbackのFailed、空の出力を確認した。新規Contextで再提出し、完了とreadbackのReady、DC=16と他成分0を絶対誤差1e-5以内で照合した。OpenGLでは即時発行済みの処理が完了し、無効なRecordの拒否後に新しいbufferで再実行できた。GPU障害やdevice lostを模擬する試験ではない。

### 8.3 EI605 既存人型Assetと接触

`Human/UAL1_Standard.glb` の65骨・43クリップを既存Importerで読み込み、pelvisと左右の大腿・下腿・足の7剛体、6関節を既存Scene/PhysicsWorldに接続した。Idle_Loop、Walk_Loop、Idle_Loopの目標姿勢を各10秒、60 Hzで評価。終了時にAnimationへの復帰、速度履歴のreset、Bodyの破棄を検証した。既存CharacterControllerDemoLayerのGUIにはこの関節motorの切替入口が無いため、実Assetを使ったheadless試験を行った。歩行クリップの姿勢追従を対象とし、自律歩行や移動制御の評価は含めない。

| 条件 | motor | 床接触step/1800 | 最大速度 m/s | 原点からの最大距離 m | 最大anchor誤差 m |
|---|---|---:|---:|---:|---:|
| pelvis固定・重力なし | 無効 | 9 | 0 | 0.907209 | 0.0152644 |
| pelvis固定・重力なし | 有効 | 25 | 0.688247 | 0.907286 | 0.0088518 |
| 自由剛体・重力−9.81 m/s² | 無効 | 250 | 225.186 | 3047.72 | 0.0219731 |
| 自由剛体・重力−9.81 m/s² | 有効 | 343 | 212.614 | 2696.92 | 0.0178566 |

追加試験の診断上限は速度2 m/s、距離2 m、anchor誤差0.05 m。固定支持では合格し、有効時は10,800回のmotor適用、3,555回の飽和、最大角度誤差1.46614 radを記録した。自由重力の診断は両モードで上限超過によるexit 1。床を広げた試行でも大きな移動が生じ、固定支持で重力を有効にした試行でも速度増大を観測した。原因は未確定。通常重力下の自由Ragdollの接触安定性は未達であり、接触と位置投影後の速度整合を追跡する必要がある。診断は再現用の独立CLIとして残す。

追加試験の実装SHAは `c0b489cb6089a2651ded36420e40f903f7d3231b`。GPU scriptはDebug/Releaseともexit 0。Debugに既存のLNK4098があり、Releaseは警告0。自由重力診断の失敗を両構成で再現した。実機はNVIDIA RTX 3080のみ。別vendorは接続されていない。

### 8.4 基準との性能比較

EI00の基準 616ed935 と製品・テスト・scriptが同一のPR #580マージ時点 `b07ecef41f8a35b45af1ffd005c1216067e28b15` の独立worktree、現行はPR #581マージ時点の上記master。両者の製品コードとCPU benchmarkソースは同一。i9-10900K、MSVC x64 Releaseで既存のコンパイル条件を使い、基準と現行を交互に3組実行した。全48回exit 0。下表は各実行ファイルの経過時間の中央値（秒）。複数workloadを含み、起動と出力も含む。GPU測定と一部並行したため、個別処理の性能と区別する。

| 対象 | 基準 | 現行 |
|---|---:|---:|
| Graph | 8.0184 | 7.6169 |
| Advanced Numerical | 33.6806 | 33.5314 |
| Large Scale Optimization | 1.8565 | 1.7419 |
| DEC | 9.3607 | 9.4586 |
| Continuum | 50.5985 | 50.4927 |
| Control | 0.0504 | 0.0516 |
| Stochastic | 0.2170 | 0.2117 |
| Advanced Signal | 1.1028 | 1.1379 |

SGAの22条件では個別処理の中央値を比較し、10%超かつ10 μs超の増加は0件。N256×4096のforward FFTはScalar 10036.8→10364.4 μs、SIMD 8033.7→8211.6 μs。FFT batchとpartitioned convolutionの処理中確保は0。CPUの個別条件の対比較はSGAの22条件を対象とした。

GPUは両SHAの独立Releaseビルドで、OU 12条件とFFT 18条件をそれぞれ3組測定した。各条件はwarmup 5回と測定30回。両側各90件のCSVを確認。初回はDX12のN256×65536 batch、常駐のみが3組中2組で15%超かつ20 μs超の増加を示した。GPU timestampの3組中央値は2696.19→2693.12 μs。単一の中央値だけで判定せず、個々の組を照合した。

他の試験を終えてから、SHA256を照合した同一バイナリでDX12の6条件を交互に3組再測定した。全6実行が成功し、各条件の閾値超過は最大1組。常駐65536 batchのGPU時間は以下の通り（μs）。

| 組 | 基準 | 現行 | 基準の完了込み | 現行の完了込み |
|---|---:|---:|---:|---:|
| 1 | 3601.41 | 11314.2 | 16634.7 | 16985.6 |
| 2 | 11355.1 | 943.104 | 16469 | 16655 |
| 3 | 946.176 | 944.128 | 16682.4 | 16576.7 |

GPU timestampは両ビルドとも変動が大きい。完了込み時間は約16〜17 msで、再測定ではBaseline §11の反復条件を満たす増加を確認しなかった。原因の特定や別環境での性能保証は保留する。測定の明細はローカルの `artifacts/engine-integration/` 内の `completion-cpu-pairs/`、`completion-gpu-pairs/`、`dx12-recheck-*.log` に保存した。

### 8.5 完了判定

固定SHAの依存監査は1646ファイル、7333 include、未登録・欠落0、禁止依存0、ProjectReference循環0、既存HandlePool/WeakHandle循環1。追加テスト2件はRoot.vcxprojのRavenUIGPUTest条件とfiltersのTestsへ登録。Raven配下の構成に差分はない。

CS-S09の採用済みApplication、数値回帰、利用ガイド、性能記録、依存監査をもってPhase 9およびComputational Science Roadmapの採用範囲を完了とする。EI605のGUI操作、他vendor、全条件の独立性能対比較、集約runnerの単一完走は未確認。自由重力下の人型Ragdollは追加診断で明確に未達。採用済みのCharacter水平速度制御と関節motorの個別契約に対する検証結果は§7を参照。自由Ragdollの製品採用を判断する前に、通常重力下での床接触、関節投影、速度同期を個別に検証し、§8.3の診断を再実行する。これらを含む全条件の合格判定は保留する。

自由重力の追跡調査は [RC00 Baseline](Raven_Ragdoll_Contact_RC00_Baseline.md) と [RC01〜RC06 実装計画](Raven_Ragdoll_Contact_Roadmap.md) を参照。

RC06の判定は自由重力での採用保留。実装 `6860acefc4febca2c0653ac112929cf39998ac14` の
30 / 60 / 120 Hz試験で床の完全通過と法線反転はゼロ。速度、移動距離、反復コストの未達が残る。
[RC06の条件別結果と性能比較](Raven_Ragdoll_Contact_Roadmap.md#rc06-判定と残課題) に詳細を記録した。

RC12ではDebug / Releaseの全24条件で床の完全通過と法線反転がゼロとなり、60 Hzの総処理時間中央値を
PR #584比で52.3% / 80.7%削減した。自由重力の全期間速度と一部条件の移動距離は未達のため採用保留。
[RC12の条件別結果と性能比較](Raven_Ragdoll_Contact_Roadmap.md#rc12-測定結果と採用判定) を参照。

RC14〜RC18の実装と計測は [RC18の測定結果](Raven_Ragdoll_Contact_Roadmap.md#rc18-測定結果と採用判定) を参照。
自由重力の全期間の速度上限は承認を得て3.5 m/sへ変更した。Windowsの全24条件と60 Hzの性能基準を満たし、
自由重力での採用とした。実機での描画と姿勢の目視確認は未実施。
