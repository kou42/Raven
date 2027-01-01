---
schema_version: 1
id: raven-ai-lab-integrated
title: "RavenAI / RavenLab — 統合実装ロードマップ・共通実験基盤"
category: raven_ai_lab
document_type: roadmap
status: in-progress
verification: partial
reviewed_at: "2027-01-01"
scope: "RC共通実験基盤。今回の更新はRC03の記録・Replay・バッチ実行。"
status_evidence: "本文のRC03実装・検証記録と進捗チェックリスト。"
---

# RavenAI / RavenLab — 統合実装ロードマップ・共通実験基盤

- 作成日: 2026-12-30 (JST)
- 版: 1.0 / 承認前設計案
- 対象: kou42/Raven / master / [35c86b54d302e6fd35d0f46a6b4eb81c55628196](https://github.com/kou42/Raven/commit/35c86b54d302e6fd35d0f46a6b4eb81c55628196)（PR #662、MN06）
- 正本配置: `roadmap/raven_ai_lab/`（本書と両詳細計画の3ファイルを同じディレクトリに配置。2026-12-30のユーザー指定）
- 関連文書: [RavenAI_Implementation_Roadmap.md](RavenAI_Implementation_Roadmap.md) / [RavenLab_Implementation_Roadmap.md](RavenLab_Implementation_Roadmap.md)
- 調査: 前回基準17ced70…（MN05B）との差分は4 commits・29変更ファイル。最新treeは2,625 entries（2,400 blobs、truncated=false）。前版の130ファイル調査を継承し、今回81ファイルを取得して主要契約・呼出し順・テストを確認した。全ファイル逐行評価ではない。
- Notion: Agent Operating Guide 0.0.7、raven-development、raven-technical-research、technical-documentation、document-reviewおよびテンプレート・関連メモリ検索を参照。リポジトリ固有計画はGit正本。調査・設計時はGit/Notionへの書き込みなし。文書配置のみ別途ユーザー指定により実施。コネクタでバージョン引数を受け付けない操作には制約がある。
- 本書のRC、RA、RL番号は提案。MNは既存Muninn番号。Phase開始の承認は個別に得る（AGENTS.md）。実装・Windows/MSBuild・Linuxテスト・実測は今回未実施。

## 1. 目的・境界

RavenLabは人間が数学・物理・幾何・制御・信号を操作・解析するアプリケーション層。RavenAIは観測→方策→行動、データ収集、機械学習、探索・評価を担当する。どちらも既存の数値計算・シミュレーション・並列基盤を利用し、相互依存しない。共通のExperiment層で再現性、観測、行動、時刻、ログ、実験実行、復元状態を扱う。

最初の実用成果を確立する。
1. Geometry Lab：2D点群、Delaunay/Voronoi、サッカー配置、CSV/SVG/JSON。既存実装が豊富で画面の価値を早期確認できる。
2. RavenAI 行動模倣：Raven内の1キャラクターの意味的な操作を記録し、未知の初期配置・目標でも本人の操作傾向に近づける。単なる入力リプレイとの差を評価する。
3. 共通の成果：簡単なCPUばね/追従環境をGUI有無で同じstep・actionから実行し、seed、指標、実験データを比較する。MuninnのPreview/Resume/Cancelは同じScene内で短時間の調査に利用。

非目標: 独自LLMの大規模学習、無断のOS操作収集、汎用ロボット実機制御、安全認証を要する設計計算、完全なGPU巻き戻し、任意Scene clone、全状態の永続checkpoint、既存ゲーム機能の一括改修。商用利用はライセンス・データ権利・性能・妥当性の別レビュー後。

## 2. 現在の基盤と採用理由（確認）

| 領域 | 確認した機能 | RC/RA/RLで利用する理由・注意 |
|---|---|---|
| Math | DenseVector/DenseMatrixRect（std::array固定次元）、逆モードTape/Variable/ReverseGradient、GradientDescent、MinimizeLBFGS（動的次元）、NelderMead、回帰 | 小規模MLPの検証、最適化と数値解析。固定次元APIを動的バッチtensorと同一視しない |
| Math Random | SplitMix64、Pcg32、Xoshiro256StarStar。GetState/SetState、Pcg32のIncrement | run/episode/worker別seed。乱数の再現性と浮動小数・並列計算の決定性は別 |
| Math Control | PID、Discrete LQR、LinearMPC、Kalman、TrajectoryOptimization（ILQR/DDP） | baseline方策とモデルベース実験。状態・Workspaceはrunごとに分離 |
| Math Statistics | LinearRegression、PolynomialRegression、PCAの3D点群用API | 評価、3D可視化、小規模回帰。PCAは任意特徴次元のML向け実装ではない |
| Geometry | Delaunay、Bounded Voronoi、Spatial/BVH、SDF、mesh/DEC | Labと環境の幾何観測。空間探索は既存APIを利用 |
| Physics | PhysicsSimulationWorld::Step/StepSimulation/SynchronizeOutputs、各world、既存demo | 物理の更新順と同期を再利用。Sceneで二重stepしない |
| Scene | OnUpdateでRewind要求→game→Animation→Transform→Physics→Scene Layer→destroy/Transform→Capture。OnBeforePhysicsStep/OnAfterPhysicsStepあり | 物理hookと意思決定tickの境界。描画frame≠決定tick≠physics tick |
| Character | CharacterControllerInput（Move, Run, Sprint, Jump, Dash等）、ReadDefaultPlayerInput、DemoLayer::ApplyCameraRelativeMovement、UpdateWithMovingPlatforms | OS入力ではなくCharacterに渡す行動を記録・差替えできる接合点がある |
| Animation | CharacterMotionMatchingRuntimeDriver、DemoLocomotionRuntimeのBlendTree/MotionMatching状態・復元 | 操作AIとアニメーション検索を分離。既存Motion Matchingを学習器と称さない |
| Jobs | JobGraphBuilder::AddJob/AddDependency/Compile、JobGraphExecutor::Execute、RunHandle::Wait/GetSummary/GetProfile | 依存ありのバッチ処理に有効。実行中Graph再実行不可、RunHandle破棄は待機/取消をしない |
| Graph | AdjacencySnapshot、BFS/DFS、TopologicalSort、ConnectedComponents | job/実験依存の可視化。未確認アルゴリズムは追加設計 |
| Data | Data/Formats/Json/JsonParser/JsonWriter、既存JSONとCSVの利用例 | 共通manifest・schema・export。任意オブジェクトを生メモリ保存しない |
| Editor | EditorLayer、Dock、Retained UI、RewindRavenPanel、Statistics系 | Lab UIを独立モードとして構成。既存Rewind UI再利用 |
| Headless | docs/UI_MODERNIZATION_M6_HEADLESS.mdはUI描画コマンドのGolden test。scripts/test-linux-scene-rewind.shは選択ソースをリンクし未解決symbolsを許容 | 「全SceneをGLFW/Renderer不要で実行可能」とは証明されていない。CPU環境の最小リンク・シーン接合を段階的に確立 |
| Build | Foundation、Runtime、Editor、Graphics、Data、Diagnostics、Audio、Network静的lib。Root.exeで統合。main.cppに既存テスト入口 | 新規大規模ライブラリ分割を急がず、所有責務と依存閉包を先に検証 |
| MLの空白 | 最新treeの専用AI/ML/NeuralNetwork/Trainer/Dataset/Inference等の名称を対象に検索。独立した訓練フレームワークは確認できず | 学習tensor、Layer、Loss、optimizer state、dataset、trainer、model schema、policy bridgeの新設が必要。名称検索で不在を完全証明はできない |

## 3. 最新Muninn MN06の評価

### 3.1 MN05Bからの差分

PR #662のマージで、以下が追加・更新された。

- Scene::RequestRewindPreview(framesAgo)、ResumeFromRewindPreview()、CancelRewindPreview()、IsRewindPreviewing()。
- SceneRewindHistoryのPendingRequest種別にRewind/Preview/Resume/Cancel、GetPreviewedFramesAgo()。
- Editor/Panels/RewindRavenPanel.h/.cpp、EditorDockLayout/EditorLayerへの組込み、履歴量・拒否理由の表示。
- Scene::OnUpdate先頭で復元要求を適用。確認モード中はGame Logic/Animation/Physics/Scene所有Layer更新/Captureを停止し、DestroyQueueとWorld Transformの評価は継続。描画・Editor編集可能。
- ApplicationのSceneへのキー/マウス配送をPreview中に遮断。FluidBuoyancy/CharacterPositionのApplication Layer側入力抑止、SceneRewound通知、Mesh再表示対応。
- SceneRewindHistorySelfTests・SceneGameRewindSelfTests・RewindRavenPanelSelfTests、既存script/props更新。ロードマップ上MN06実装済み、MN07容量削減とMN08 GPU流体は条件付き。今回そのテストは再実行していない。

### 3.2 実験基盤の重要な契約

| 操作 | 現行Muninn | 共通実験層の扱い |
|---|---|---|
| Enable | 新しいSceneRewindHistoryを作成、無効設定はfalse | run開始時のみ。既存履歴の上書きを注意表示 |
| Stop/Preview(0) | 最新保存状態を確認モード。実際のrestoreを省略し得る | 公式ログを停止。停止時tick index・元branchを保持 |
| Preview(N) | 過去へ移動、履歴を捨てない | 過去ログをread-only表示。照合に成功してからUI更新 |
| 同じ表示フレーム | Restore不要のケース、編集値が残る | 標準Preview中は実験パラメータ・Actionをロック |
| Resume | 選択した時点から再開、未来のScene履歴をspareに移す | 既存runを変更せず新branchへ追記。復元を伴わないモード遷移も処理 |
| Cancel | 最新へ戻る、未来を破棄しない。最新表示の場合は復元されないことがある | 編集なしなら元branchへ復帰。編集時は明示reset/replayか検証済みrestoreが必要 |
| Request成功 | 要求を予約するだけ | 直ちに復元成功扱いしない。安全境界で別途結果取得 |
| Restore拒否 | Scene/履歴/確認modeを変更しない（要求を消費） | UI理由表示、旧branch/状態を保持、学習データにしない |
| Capture拒否 | 連続性を保証するため既存履歴をClear | frame mappingも無効化し、ログは外部RunStoreに保持 |
| 容量上限 | 既定60 frames・128 MiBの概算。spare/workspace含み、全動的確保や共有資源を網羅しない | frame番号を永続IDにしない。総メモリbudget/eviction、失敗時replay |
| 破棄復元 | Scene lifetime限定、登録変更・unsupportedで拒否、Component/View無効 | raw pointerを持ち越さず再取得、Scene交換/資産・設定変更時は新run |

注意: ApplyRequest()はSceneを実際に復元した場合のみtrue。実際にrestore不要でもResume/Cancelは成立することがある。GetSnapshotRestoreCountの変化だけでモード遷移を判断しない。Scene::ApplyRewindRequestはrestore時にMesh RefreshとLayer OnSceneRewoundを呼ぶため、通知だけでは全てのPreview遷移を観測できない。明確なresult/eventが必要ならRC04で限定改修する。

### 3.3 対応範囲と復元できない値

- SceneSnapshotはEntity表/Components/Transform/Physics/Animator/登録Participant状態、Physics accumulator等を保存する。一般shared_ptrの参照先・未登録派生Scene/Layer・Solver設定・Scene外Systemは自動復元しない。
- SceneRewindParticipant: CreateRewindState、CaptureRewindState、CanRestoreRewindState、RestoreRewindState noexcept。CloneとGetAllocatedBytesを実装したSceneRewindState。RAII SceneRewindRegistrationを所有し、登録構成を固定する。Restoreのpreflight拒否は全Sceneに波及する。登録/解除、外部resource変更は安全境界で実施。
- PhysicsWorldState::FindUnsupportedFeature: Scene外登録SoftBody、custom Astro gravity solver、GPU fluidと連成したthermal grid、ConservationObservation/monitorが拒否理由となる。SceneSnapshot::IsFluidSupportedは各参加者とcouplingの登録整合を検証。SceneFluidSimulation::GetRewindParticipantはCPUだけ。停止GPUのstep generation一致に限った復元条件を一般GPU対応としない。
- CharacterControllerDemoLayerはController、RootTransform、ResolvedInput、Locomotion Runtime、Camera yaw/pitch 等を記録。Motion Matching/BlendTreeのmode切替後は過去runtimeを復元できないことがある。raw mouse drag/prev positionは意図的に保存しない。新しいAI側RNG・行動履歴・方策内部状態は自動保存されない。
- Model weights、optimizer moment、learning rate schedule、normalizer、dataset cursor、global RNG、Job状態、外部GPU/外部ログはMuninn対象外。訓練再開用checkpointはRavenAIの永続仕様として別管理。稼働中のTrainerに巻き戻したSceneを直接接続しない。

### 3.4 3種類の復元を明確に分ける

| 方式 | 目的 | 実装・信頼性 |
|---|---|---|
| Reset + action replay | 別run/別プロセスで実験再現 | 確定config/seed/action列、モデルhash、backend、tick、比較hash/許容。再生結果の検証が必要 |
| Local Snapshot / Muninn | 同一Scene内の短時間確認・再開 | 対応CPU状態のみ。履歴退避されるまで有効。Scene寿命・構成・policy state整合を確認 |
| Training checkpoint | AI学習の停止・再開 | Model/trainer state、dataset version、sampler cursor、RNG、optimizer state等をepoch/batch境界で保存。Environment checkpointとは別 |

Snapshotのシリアライズ・Scene clone・別Sceneへの復元を既存機能としない。必要なら将来別承認。すべての状態を一つの巨大checkpointへ押し込まない。

## 4. アーキテクチャと依存方向（提案）

~~~mermaid
flowchart TD
    Root["Root.exe --lab / --ai-demo / CPU test runner"] --> Composition["Composition / application adapters"]
    Composition --> Lab["RavenLab：UI / scientific tool adapters"]
    Composition --> AI["RavenAI：Policy / Model / Trainer / Evaluator"]
    Lab --> Contract["Experiment Contracts / Run manifest / RunStore"]
    AI --> Contract
    AI --> Runner["Experiment Runner / Environment"]
    Lab --> Runner
    Runner --> Contract
    Runner --> Runtime["Raven.Runtime：Scene / Physics / Character / Animation"]
    Runner --> Foundation["Raven.Foundation：Math / Geometry / Graph / Jobs"]
    AI --> Foundation
    Runtime --> Foundation
    Runtime --> Muninn["既存 SceneSnapshot / SceneRewindHistory"]
    Composition --> Graphics["Raven.Graphics / Editor / UI"]
    Composition --> Data["Raven.Data / Diagnostics"]
    Runner --> Data
~~~

矢印は概念的な呼出し/依存。既存実ライブラリの参照を無断で変更しない。FoundationはRuntime/Graphics/AI/Labへ依存しない。Experiment/Contractsは値・schema・statusのみ、Scene参照やUIを含まない。Environment/SceneAdapterはRuntimeを利用。TrainerはEnvironment契約のみ。Labは学習UIをAIの具体Layerに依存させず、上位Compositionで登録されたread-only評価/ジョブサービスを介する。MathとGeometryにUI・Dataset・Trainerを混入しない。

### 4.1 追加ファイル候補（RC00で最終確定）

~~~text
Root/Root/Raven/
  Experiment/
    Contracts/ ExperimentId.h, ExperimentStatus.h, ExperimentSchema.h
               Observation.h, Action.h, StepResult.h, RunManifest.h
    Core/      ExperimentRunner.h/.cpp, ExperimentClock.h/.cpp
               Environment.h, SeedSequence.h/.cpp, RunBudget.h
    Environments/ OscillatorEnvironment.h/.cpp, SceneEnvironmentAdapter.h/.cpp
    Recording/ EpisodeRecord.h, RunStore.h/.cpp, EpisodeWriter.h/.cpp
               EpisodeReader.h/.cpp, ReplayVerifier.h/.cpp
    Rewind/    ExperimentRewindAdapter.h/.cpp, ExperimentRewindParticipant.h/.cpp
               TimelineIndex.h/.cpp, RewindCapability.h
    Batch/     ExperimentBatchRunner.h/.cpp, RunMetrics.h/.cpp
  AI/          （RA計画の新設候補）
  Lab/         （RL計画の新設候補）
Root/Tests/
  ExperimentContractTests.cpp, ExperimentRunnerTests.cpp
  ExperimentReplayTests.cpp, ExperimentRewindTests.cpp, ExperimentBatchTests.cpp
scripts/
  test-linux-experiment.sh  # CPU単独の回帰テスト
roadmap/raven_ai_lab/
  RavenAI_RavenLab_Integrated_Roadmap.md
  RavenAI_Implementation_Roadmap.md
  RavenLab_Implementation_Roadmap.md
~~~

当初は値契約とCPU-only環境を直接コンパイルするテスト構成、実Scene AdapterをRuntimeまたはRootの独立翻訳単位、UIはEditor側に配置。実プロジェクト所属はRC00でinclude/link closureを測定。RavenAI用static library増設や独立exeは公開境界が安定してから。既存Items.props、.vcxproj.filters、structure.txtを同じPRで更新。Raven.Editor→Foundation/Runtimeの既存参照を活用し、Runtime→Editor参照は禁止。AI推論をゲームRuntimeへ入れる段階ではTrainer/IO/GUIを排除できる別接続を設ける。

### 4.2 実験API（擬似C++23、既存APIではない・未コンパイル）

~~~cpp
namespace Raven::experiment
{
struct StepInput
{
    std::uint64_t m_ExpectedDecisionTick = 0;
    Action m_Action;
};
struct StepOutput
{
    Observation m_NextObservation;
    ExperimentStatus m_Status;
    std::uint64_t m_DecisionTick = 0;
    std::uint64_t m_PhysicsTick = 0;
    double m_SimTime = 0.0;
    double m_Reward = 0.0;
    bool m_IsTerminated = false;
    bool m_IsTruncated = false;
};
// 概念。実装は値契約 + concept、必要な動的選択だけtype erasure。
template<class T>
concept Environment = requires(T& env, const ResetRequest& reset, const StepInput& step)
{
    { env.Reset(reset) } -> std::same_as<ResetOutput>;
    { env.Step(step) } -> std::same_as<StepOutput>;
    { env.GetCapabilities() } -> std::same_as<EnvironmentCapabilities>;
};
}
~~~

Action/Observationは型付きschema（連続値/離散値、次元、dtype、各featureの名前・単位・座標基準・範囲・欠測方針・version）。初期はfloat/doubleの所有vector/固定長表示、離散actionは明示型。不要な3D Tensor abstractionを一気に持ち込まない。観測はStep開始前s_t、実行a_t、終了後s_{t+1}を対応させる。結果はStatusを持ち、NaN/shape違い/非対応などを理由付きで返す。Terminated（環境固有終端）とTruncated（時間制限等）を別扱い。数値エラーは正常終端と混ぜない。

### 4.3 時間・実行順序

- physicsDt（例1/60 s、現行Scene default）、decisionDt（初期は固定1tick、将来k physics steps）、render frame（可変表示時間）を独立。Scene::OnUpdateのPhysics loopはdefault max4 steps、0 stepsの場合があり、過負荷時の余剰時間は破棄する。同じOnUpdateの回数が同じ物理時間を意味しない。
- 実験Runnerは自前でPhysicsSimulationWorld::Stepを追加呼出ししない。CPU最小環境は独立した数値モデル、Scene adapterは既存OnBeforePhysicsStep/OnAfterPhysicsStep/同期後の境界を利用。CharacterのDemoLayerはScene Layerで物理後に更新するため、サンプル取得位置をその実際の順序に合わせる。意思決定は描画周期でなく制御tickへ固定する改修を別承認で段階化。
- レンダリングの速度変更はsimDtを変更しない。0 tick、catch-up、Pause、Resume/Reset、Replayの遷移は単一writerのみ。データは更新境界で値コピー、UI/workerへ渡す。GPU/Animation出力は同期済みか明示。
- Sceneの所有thread以外でrestore/capture/ComponentView走査を行わない。キャンセルはrequest→安全停止→join→破棄。JobGraph RunHandleを破棄してもキャンセル・joinされない。Worker待ちによるdeadlock回避。

### 4.4 永続実験データ契約

~~~text
runs/<run-id>/
  manifest.json      schemaVersion, engineCommit, scenarioId, configHash,
                     modelHash/normalizerHash, seed, RNG algorithm+state,
                     solver/backend/precision, dt, action schema, obs schema,
                     compiler/CPU/GPU, parentRunId, parentBranchId, parentTick,
                     validity/replayCapability, limits, inputSource, time
  episodes/<episode-id>.jsonl
                     stepIndex, decisionTick, physicsTick, simTime,
                     branch/epoch, observation, requestedAction, appliedAction,
                     reward, nextObservation, terminated, truncated, status
  metrics.csv         runId, episodeId, branchId, tick, metric, value, unit, status
  summary.json        aggregate metrics, episode counts, fail reasons, provenance
  optional artifacts  SVG, plot, trajectory, policy model reference
~~~

初期はUTF-8 JSON/JSONL + CSVを利用。非有限数値はJSON null+status/理由、正常0と区別。巨大データはbyte/row/shape上限、途中ファイルはtempへ書きclose/atomic rename、欠落フラグ、旧versionは明示migrate/拒否。生ポインタ/任意型メモリdumpは禁止。用途ごと（config/model/asset/record payload）にcanonical serializationとhashを定義する。内容hashは同一性検査用で認証とは異なる。データはローカルかユーザー指定領域のみ、無断外部アップロードしない。

RunIdは不変、EpisodeIdはrun内一意、BranchIdは分岐結果、epochはScene状態の世代。過去Previewは正式ログへ行動サンプルを書かない。Resumeだけ新branchを発行し、親runへの参照により元軌跡を保全。Tickは再現用識別子で、MuninnのframesAgoは移動値なので永続tickではない。FrameIndexの対応はcapture結果とevictionを受けて管理。ログの分岐済み部分を勝手に上書き・削除しない。

## 5. 共通マイルストーン（RC）

各節は次の承認ゲートの仕様。1つのRCを一括PR、さらに分割が必要な場合はユーザーへ提示する。

### RC00 — 基準・依存閉包・機能割当の確定（次の承認候補）

**目的:** 実装対象の最小範囲を確定し、重複・循環・未検証の基盤を作らない。

**対象:** AGENTS.md、structure.txt、Root/Root.sln、Raven.*.vcxproj/Items.props/filters、main.cpp、Core/Application、Scene/Scene・Rewind関連、CharacterController/DemoLayer、Math/Reverse/Tape、RandomEngine、Control/Optimization、JobGraph、Data/Formats/Json、Root/Tests、scripts、CI。成果候補 roadmap/raven_ai_lab/RC00_Baseline.md。

**実施:**
1. 承認時のmaster SHA再取得。treeとの差分と既存RavenAI/Lab/Experiment用モジュールの有無を確認。新規API名/namespace/conflictを調べる。
2. Foundation/Runtime/Editor/Data/Graphicsのinclude・link・Lifetime・test対応表。最小CPU targetの具体ソースリストと、既存Scene/CharacterのRenderer/Window/asset依存を分離して記録。
3. Sceneの固定physics loop、Characterの実際の更新順・入力注入点、Muninn MN06 mode遷移、capture失敗、participant登録変更の境界を確認。既存テストのbaselineを保存。
4. 実験schema v1とshared ID/Status、RNG状態、RunStoreのデータ所有者、各project所属の設計ADRを確定。アプリモード/ライブラリ配置案比較を記録。
5. MVP環境は純CPUの減衰振動/目標追従＋小さなNavigation/Character。AI初期観測の次元、target action、入力の座標系、終端、rewardの初期案をRA00へ引き渡す。LabはGeometryの最大100点を基準にする。
6. 実施可能なWindows scripts/MSBuild versionと既存Linux test制約を確認し、Debug/Releaseの基準結果・環境を記録。ビルドできない場合は阻害条件と検証手順を明記。

**テスト候補:** test-windows-math.ps1、test-windows-control.ps1、test-windows-jobs.ps1、test-windows-scene-rewind.ps1、test-linux-scene-rewind.sh、main.cpp既存 --test-scene-game-rewind、--test-character-velocity-control。MSBuildは既存bootstrapとCI条件に従う。今回は未実行。

**完了条件:** 基準SHA・リンク閉包・API契約表・phase依存・対象ファイル・検証負担の明文化。既存の失敗/未検証を分離。最小CPU試験の手順と許容基準を確定し、RC01開始仕様を提示して停止する。原則本番コード変更なし。**リスク:** Linux側の未解決symbol許容を本番headlessと混同、Visual Studio toolset差、過去のテスト結果を当前の実績と混同。

### RC01 — Experiment値契約・Run manifest・基本I/O

**依存:** RC00。**対象:** Experiment/Contracts/*、Recording/{EpisodeRecord,EpisodeWriter,EpisodeReader,RunStore}、Data JSON利用箇所、ExperimentContractTests、関連props/filters/structure。GUI・AI・Scene依存なし。

- Schema: FeatureSpec, ActionSpec, Observation, Action, StepResult, RunManifest。versionとdimension、単位、dtype、座標frame、bounds。契約に違反する入力を拒否。
- Status: Success、InvalidInput、Unsupported、LimitReached、Cancelled、StaleResult、NumericalFailure、IOFailure等（名称候補）。Partialの使用条件を明記し、観測のmissingや非有限と正常を区別。
- RunStore: immutable manifest/episode record、active writer1つ、ファイル上限、atomic finalize、読み取り権限。Episode整合（連続idx、terminal後step拒否、branch親の解決）を検査。
- JSONL readerは行・次元・整数overflow・invalid UTF-8・巨大入力へ上限。CSVはquoting、改行、固定locale、改変されない識別子、表計算での文字列解釈を考慮。
- テスト: round trip、v1 schema、unknown version、empty/NaN/over-limit、broken file、cannot write、mixed run/branch、action/observation shape mismatch、部分書込と復旧。
**完了条件:** CPU-only fixtureから書込→再読込、元値との一致、破損検出、同期的APIのlifetime検証、元ラベルと単位維持。RL01/RA01がschemaを利用できる。新規データ保存はrun dirへ限定。

### RC02 — 環境・固定tick・決定的なCPU Runner

**依存:** RC01。**対象:** Experiment/Core/{Environment,ExperimentRunner,ExperimentClock,SeedSequence,RunBudget}、Environments/{OscillatorEnvironment,SceneEnvironmentAdapter候補}、ExperimentRunnerTests、必要最小限のScene接合。新規Stepperは純CPUでは既存Math/Physicsを呼び、Scene統合ループを複製しない。

- RC02A: 純CPUばね/ダンパー制御環境。x,v,target等の観測、clampされた制御力a、reset、dt、step、done/truncated、seed、計算量・maxStep。解析解/高精度参照と比較。Renderer、Window、GPU、asset不要の小さなtest binaryを実際にリンクし、未解決symbol許容を使わない。
- RC02B: SceneEnvironmentAdapter。既存OnBeforePhysicsStep/OnAfterPhysicsStep、GetFixedPhysicsDeltaTime、PhysicsWorld出力同期、Scene-owned Layer更新。各step実行数の観測を追加する場合は局所変更。固定decision clock、0/catch-up、停止、GameLogic、input samplingに対して同じactionを重複消費しない。
- RNG: SplitMix64でrun→episode→worker seed派生。Xoshiroのstateを小規模Environment checkpointに採用候補。Pcg32はstateだけではstream完全復元できないためincrementも必要、現行APIで復元できるか検証。分布内部状態も必要なら保存。worker間の同RNG共有禁止。
- RunBudget: maxSteps/episodes、メモリ、timeout、キャンセル時のcommit境界、invalid actionを拒否または設定したclamp（requested/applied両方記録）。
- テスト: seed固定で同じstep結果、異なるseed、毎decision stepのtick+1、horizon/truncated、terminal、NaN、budget、同じaction replay、UI frame rateの違い、pause、0〜4 fixedstep、errorでstepを確定しない。
**完了条件:** CPU-onlyで同一fixtureをDebug/Release実行、x/vの参照誤差、step/seed再現、RunnerでScene特有の二重stepなし。Scene adapterはA終了後に承認・検証し、headless CPUとHeadless rendererを混同しない。

#### RC02A 実装・検証記録

- 開始承認: ユーザーがこの作業でRC02Aを承認。基準は [master 5cd5b4f9](https://github.com/kou42/Raven/commit/5cd5b4f97e5bc76cb8871914c79eaaf34bf02027)。
- 純CPU環境は既存の固定刻みRK4を使い、位置・速度・目標位置を返す。初期位置のばらつきはエピソードseedから再現する。Runnerは成功したstepのみdecision/physics tickとrun予算を進める。キャンセルと時間上限は処理境界で判定する。メモリ上限は環境の作業領域見積もりに適用し、呼び出し側の履歴保持は含めない。
- Linux/GCCのデバッグ相当（`-O0 -g`）と最適化（`-O2 -DNDEBUG`）で各3,333件成功。解析解との最大絶対誤差は位置 `7.10e-10 m`、速度 `1.81e-9 m/s` 未満（許容値は各 `1e-8`）。同一seed・1,000 actionの再実行、tick、予算、終端・打ち切り、数値エラー時の状態維持を確認。
- Windows/MSBuildは実行環境がなく未検証。Sceneのpause、フレームレート差、0〜4 fixedstepでのaction消費はRC02Bの検証項目。

```bash
g++ -std=c++20 -Wall -Wextra -Werror -O0 -g -I Root/Root \
  Root/Tests/ExperimentRunnerTests.cpp \
  Root/Root/Raven/Experiment/{Contracts/ExperimentSchema,Core/ExperimentRunner,Core/SeedSequence,Environments/OscillatorEnvironment}.cpp \
  -o /tmp/raven-experiment-runner-tests
/tmp/raven-experiment-runner-tests
```

#### RC02B 実装・検証記録

- 開始・同一PRへの集約をユーザーが承認。基準はRC02Aと同じmaster。
- Sceneが既存の仮想更新入口、GameLogic、Animation、物理前後フック、物理出力同期、Scene-owned Layer更新を担当する。アダプターは1 decisionにつき1固定物理ステップ分のactionを供給し、物理前に適用し、物理後に観測する。観測は描画同期前のシミュレーション状態を読む。
- 停止中・0ステップではactionを消費しない。catch-upは入力順に消費し、action欠乏・終端・エラーで停止する。実行されなかった整数ステップの時間はSceneの既存方針に従い破棄する。適用後の観測失敗は消費件数を返し、Episodeの再初期化を求める。巻き戻しやアダプター外の物理更新を検出した場合も再初期化が必要。
- Linux/GCC 14.2のデバッグ構成で `SceneRewindTests --experiment-only` を実行し、31件成功。0〜4固定ステップ、pause、フレーム分割の違い、GameLogic/Layer更新、エラー、終端、巻き戻し後の失効を検証した。既存Linux Sceneテストと同じ描画側の未解決シンボル許容リンクを使用した。RC02AのCPU単独リンクは別に実行済み。
- Windows/MSBuildの実測は未実施。Characterの通常入力経路への接続と巻き戻し時の方策状態復元は後続フェーズの対象。

### RC03 — 記録・検証付きReplay・バッチRunner

**依存:** RC01/RC02A。**対象:** EpisodeRecord/EpisodeWriter/EpisodeReaderの拡張、ReplayVerifier、Batch/ExperimentBatchRunner、RunMetrics、ExperimentReplayTests、ExperimentBatchTests。Jobs/Graph利用は独立環境/値計算のみ。

- pre/post観測、実行action、decision/physics ticks、状態要約hash、seed、statusを保存。初期resetと全actionが揃うcaseのみ replayable。
- 再生は新runを作り、actionを正しいtickで取り出し、expected/applied statusを比較。数値比較はabs+rel+scale、hashは同条件のbitwise対応だけ。浮動小数の順序差、CPU/GPU、asset version、threads/optimizer差を明示。Mismatch時点・feature/最大誤差を報告。
- baseline環境の複数パラメータrunを逐次→独立CPU workerへ。JobGraph Compile() && のbuilder消費、実行中AlreadyRunning、RunHandle Wait/GetSummary/RethrowIfFailedを尊重。result順は入力runId順に並べ、乱数派生はworker完了順非依存。cancel/例外でもworker完了までborrowed dataを生かす。
- 長期記録はデータ上限、ファイル・run単位flush、欠測/エラーを保持。時系列描画間引きは表示に限定。外部データはバージョン付きimport/validate。
- テスト: exact/approx/replay mismatch、asset/model変更、missing step、out-of-order、budget、worker失敗/skip、cancel、独立seed、1/2/4 workerで同一run評価。JobGraphテスト回帰。
**完了条件:** 1,000 decision stepsの小規模CPU runを再生して比較結果をmanifestに保存、意図的差異を検出。逐次/並列で同じ論理結果（許容誤差以内）。JobGraphが使えない場合は逐次が機能。

#### RC03 実装・検証記録

- 開始承認: ユーザーがRC03の実装とPR作成を承認。基準は [master bd2c6b99](https://github.com/kou42/Raven/commit/bd2c6b996138cfd9dc89e188bde9967b22f1f87b)（RC02のPR #676 取り込み後）。
- 既存のv1 JSONLは読み取り可能。拡張項目の読み取りにはRC03対応Readerが必要。Replay用の行には版付きの追加項目としてstep直前観測、要求action、episode seed、観測状態要約、statusを保存し、既存のaction列は適用値として扱う。失敗した記録では確定済みstepまでの接頭辞を一時ファイルに保持し、失敗理由と次のindexを別ファイルに公開する。
- Replayはsourceと別のrunに結果を保存する。bitwise比較は同じ実行識別子の場合に限定し、許容誤差比較では絶対・相対許容値とスケールをmanifestに保存する。実装・資産・モデルの識別子は呼び出し側が設定する。分岐の復元とScene/GPUの実行比較は後続フェーズの対象。
- バッチは独立した振動環境を入力順に割り当て、入力位置からseedを派生する。JobGraphの受付後は全jobの終了を待つ。JobGraphを使えない場合は逐次実行する。
- Linux/GCC 14.2でDebug・Releaseともに契約148件、Runner 3,333件、Replay 54件、Batch 37件、JobGraphのDG01–DG09・OPT01–OPT02が成功。1,000 decision stepsを記録・再生し、比較結果の再読込と意図的な差異の検出を確認した。逐次と1・2・4 workerの結果は完全一致した。
- 検証コマンド: `scripts/test-linux-experiment.sh Debug` と `scripts/test-linux-experiment.sh Release`。Windows/MSBuild、異なる実機CPU/GPU間の比較は未実施。

### RC04 — Muninn MN06・実験分岐・方策状態の接続

**依存:** RC02B、RC03、MN06。**対象:** Experiment/Rewind/{ExperimentRewindAdapter,ExperimentRewindParticipant,TimelineIndex,RewindCapability}、Environment/SceneAdapter、Scene/SceneRewindHistory関連の最小接合、Editor/RewindRavenPanel、ExperimentRewindTests。

**RC04A: 操作受理と適用の分離**
- SceneProviderから現在のScene/履歴を取得（非所有refを長期保存しない）。Enable/Stop/Preview/Resume/Cancelを既存入口へ発行。更新境界でGetLastCapture/RestoreStatus、PreviewedFramesAgo、HasRequest、restoreCounter、履歴数・容量を観測。曖昧な状態遷移に必要なら request serial/outcome の値通知のみMuninnへ追加（別承認）。新しいsnapshotバッファを作らない。
- 状態: Running → PreviewPending → Previewing → ResumePending または CancelPending → Running。拒否は直前状態、Scene破棄はInvalidated。pending中は追加要求の上書き規約を定義し、UIは最後に適用された対象を示す。
- Application所有Lab/AI側の更新、Trainer進行、ネットワーク出力、log writerの通常appendを確認中に停止。外部入力や直接書込みを禁止。既存Editor編集許容はデバッグとして明示。cancelが完全undoにならないケースを防ぐため標準はread-only。

**RC04B: 実験状態参加と復元ポイント照合**
- Participant state: decisionTick, physicsTick, action latch/edge, last observation, episode counters/clock/reward累計, environment RNG state, policy state（版固定の小さなstateのみ）, local event sequence。値を所有するSceneRewindStateをCloneし、GetAllocatedBytesで概算。モデル重みやDataset全体は毎frame複製せずimmutable model hash/handle。workspace copyとmemory budget。
- CanRestoreRewindStateでschema/modelVersion/configVersion/lifetime環境整合を検査。Restoreはnoexcept swap/値代入、会計・ファイルI/O・外部callback・失敗する確保を実施しない。事前準備が必要な時はpreflight以前に実行環境を再構成。
- MuninnのCaptureがOnUpdate 1回なので、TimelineIndexはframe captureに対応する最終tickを記録し、物理tick単位checkpointではないことを表示。Capture拒否/eviction/新規Enable/Scene破棄でmapping invalidate。
- Restore成功で旧EntityHandle/View/Component pointer/cache invalidation（復元により世代も戻る）。Feature builderはSceneを読み直す。Resumeの際に選択tick・parentRunから新branchを確定し、その後のstepをappend。Model差替え/RNG/solver設定/資産登録を伴う分岐はResetReplayにフォールバック。Previewは学習サンプルを生成しない。
- Monitor/rewind排他をUIとRunnerで有効化前検査。勝手なGPU→CPU暗黙切替はしない。MN07/08は性能/ユーザー要求による独立判断。

**テスト:** 既存MN06復元history/panel/game、SceneRewindPhysicsSelfTests。新規 Stop/中間/最古/最新、往復、Cancel/Resume、同フレーム選択（実restoreなし）、拒否/無効履歴、capture failure clear、state edit、モデル/schema版不一致、RNG保持、edge二重消費なし、handle無効化、branch idとimmutableログ、previewで0 tick・0正式サンプル・0更新、restore後の同じaction列比較、memory budget。

**完了条件:** 同じSceneの対応CPU caseで過去状態確認→最新へ取消→別過去点から分岐→再計算が成功。元runは保持、失敗理由とreplayを表示。上記が実測されるまではCapability表示をVerifiedにしない。

### RC05 — 共通評価接続・CLI/再現性・実験配布

**依存:** RC01〜RC04の必要範囲、RL02B、RA02（最低限policy評価）、公開CLIは安定APIのみ。

**対象:** Experiment/Batches、Composition/ExperimentServices登録（配置はRC00で確定）、data schema validator、README、サンプルconfig、CI testターゲット、CLI入口、RavenLab/RavenAIアダプター。新exeは実測・必要性確認後。

- Headless CPU runnerは描画初期化前のmain起動分岐または独立console。既存Root.exeのリンク済みGraphics依存とWindow非生成は別問題。依存なしの配布は専用link targetで検証。Linux testのignore-all linker optionを本番に使わない。
- 同じRunManifestからGUI/Lab/CLIの結果を比較。AIのPolicyEndpointは型付きObservationを受けAction+statusを返す。Trainer jobは構成された環境のみ許可。AIモデルの学習結果はread-only評価、LabがDatasetを書換えない。
- C++から利用可能な最小SDK候補→任意外部推論backend/ONNX/Python等はライセンス・ABI・binary distribution・exception/ownership/shape契約設計後別承認。HTTP/外部LLM連携を必須にしない。
- CI/fixture: clean run, dataset/manifest version、CLI exit code、CPU-only link、Windows Debug/Release、GUI backend実機、cancellation/failure、model missing、model version mismatch、replay golden。
**完了条件:** UIとCLIで同一入力・条件の数値結果、ログ、終端一致（宣言済み許容内）。1回の実験から再現操作を文書化。純CPU targetのリンク検証、通常ゲーム起動の回帰なし。

## 6. RA / RL共通依存と実装順序

| 順 | 共通基盤 | RavenLab | RavenAI | 判定 |
|---|---|---|---|---|
| 0 | RC00 | RL00 | RA00 | 現状・リンク・API表、全て未着手 |
| 1 | RC01 | RL01 | RA01 | 共通schema、GUI、ML数値契約 |
| 2 | RC02A | RL02A→RL02B | RA02 | Geometry MVP、純CPU環境、policy/model最小テスト |
| 3 | RC03 | RL03/04 | RA02B→RA03/RA04 | 人間記録/模倣学習、モデル保存・評価 |
| 4 | RC02B→RC04 | RL05→RL06 | RA04のCharacter連携→RA07（復元連携） | Sceneの正規更新とMuninnによる観察・分岐 |
| 5 | RC05（適宜） | RL07/08/09/10 | RA05/RA06 | 制御、信号、科学計算、RL、最適化 |
| 6 | RC05の配布確定 | RL11/12/13/14 | RA08/09/10/11 | 運用、応用AI、バッチ、追加backend |

厳密な依存:
- RC00→RC01→RC02A→RC03→RC04（RC02Bも必要）→RC05（初期接続はRC01/02だけでも許容、正式統合はRC04後）
- RL00とRA00はRC00開始の分析を再利用し、個別機能設計を追記。RL01はRC01後、RL02BはRL02A後。RL03/04/07/08/09はMVP後に選択できる。
- RA01→RA02→RA02B→RA03→RA04。RA02Bは共通のExperimentSchemaに範囲のない観測（版2）を追加した。範囲がある場合の記録は版1のまま変わらず、RavenLabはこの型を使っていない。RA03の収録はRC03、Characterの実利用はRC02B。純CPU行動模倣の開始にRL05/RL06は不要。
- RA05（RL）とRA06（探索/逆問題）はRC02A/RC03で独立環境から開始し、RA07はRC04とRA04の後。RA07は全AI (RL含む)を必須にしない。
- RL05はRC02B、RL06はRC04、RL13はRA06、RL14はRA03/04・RC04＋表示対象のAIフェーズ完了が必要。
- 1 milestoneごと承認、ブランチ作成・build/test・PR、停止。表は依存関係であり自動実行スケジュールではない。

## 7. 検証・性能・制約

| 指標 | MVP目標/測定条件 |
|---|---|
| 再現性 | 固定seedの小型CPU環境1,000 stepsを同一構成で再生。bitwiseは保証を確認した個所のみ。float等はabs+rel（例1e-6と1e-5、scale付き）をfixture別確定 |
| 時刻 | decisionTickは1遷移1増加、physicsTickは実step通知数、Preview中は0。dropped timeをログ化 |
| 記録 | 成功/失敗両方、runごとschema/hash/seed; 重複/欠損/不正branchを検出 |
| メモリ | Muninn既定128 MiB概算/Scene、実験記録とモデルのbudget別。最大64 MiB dataset test fixtureなど初期暫定値、RSSも測る |
| UI | 相互操作60 fps目標はRelease・基準PC・指定サイズ。solver/描画/IO別p50/p95、非同期jobはcancel/generationチェック |
| 性能 | 逐次CPU基準後にJobs/SIMD/GPU。batch throughput・latency・copy/queue・精度を同条件測定。GPU導入が常に有利とは仮定しない |
| エラー | 例外・非有限・未収束・unsupported・無効入力→status、正常0やsuccessと混同しない |
| Regression | 通常のRaven起動、既存Math/Geometry/Physics/Job/Scene/Muninn、Editorパネルが回帰しない |

### 7.1 実行コマンド候補

既存scriptは実行時に引数を再確認する。Windows (PowerShell、repository root):
~~~powershell
./scripts/test-windows-scene-rewind.ps1 -Configuration Debug
./scripts/test-windows-scene-rewind.ps1 -Configuration Release
./scripts/test-windows-math.ps1
./scripts/test-windows-control.ps1
./scripts/test-windows-jobs.ps1
./scripts/test-windows-graph.ps1
./scripts/test-windows-continuum.ps1
./scripts/test-windows-advanced-signal.ps1
~~~
Linux補助:
~~~bash
bash scripts/test-linux-scene-rewind.sh Debug
bash scripts/test-linux-scene-rewind.sh Release
~~~
新設後（未実装）: test-windows-experiment.ps1、test-windows-raven-ai.ps1、test-windows-lab.ps1、純CPU headless test without unresolved symbols。既存Windows build workflowを基準にし、toolset/version差異やGPU環境は別実機で記録。合格の定義は exit code、ケース数、失敗理由、数値誤差、実行環境が記録されること。

### 7.2 リスク・代替

| リスク | 対策 |
|---|---|
| AIとLabが依存し合う | Experiment値契約/上位Composition、共通IO/Runner/Replayを一箇所に |
| Headlessの誤認 | pure CPU oscillatorを最初に。Scene link closureを別調査、描画不要とGPU依存なしを区別 |
| Preview中に学習が進む | trainer・policy・外部Layer明示停止、read-only、公式dataset appendなし |
| 長期分岐をMuninnだけで実現 | RunStore + ResetReplay、同Sceneのlocal rewind限定 |
| Restoreで古いEntity参照が生き残る | 世代/epoch + restoreCount、無効化・再取得。外部worker drain |
| 監視・GPUとの非対応 | capability matrix、排他、理由、明示reset。改善は既存MNロードマップ別承認 |
| RNG/浮動小数再現不一致 | seed/state/algorithm/version、動作比較誤差、serial baseline。最適化と決定性を別評価 |
| 学習器の巨大化 | 行動模倣の小モデル→簡単環境のRL、独自汎用NN runtime・GPU/LLMは後 |
| モデル誤動作 | 行動制約、confidence評価、baseline fallback、version/schema check、production default off |
| 構造最適化や物理の過信 | 数値精度・モデル妥当性・収束・専門家用途認証は別ゲート |
| 操作・データの権利 | Raven内許可された操作のみ、学習/評価同意、保存範囲/削除/export、外部送信default off |

## 8. ソース参照（調査時SHA固定）

- [前版からのcompare](https://github.com/kou42/Raven/compare/17ced70f6edfca5da913ea1a108eaae8c80ecb1f...35c86b54d302e6fd35d0f46a6b4eb81c55628196)
- [PR #662](https://github.com/kou42/Raven/pull/662)
- [AGENTS.md](https://github.com/kou42/Raven/blob/35c86b54d302e6fd35d0f46a6b4eb81c55628196/AGENTS.md)
- [structure.txt](https://github.com/kou42/Raven/blob/35c86b54d302e6fd35d0f46a6b4eb81c55628196/structure.txt)
- [Muninn roadmap](https://github.com/kou42/Raven/blob/35c86b54d302e6fd35d0f46a6b4eb81c55628196/roadmap/new/Raven_Muninn_Scene_Rewind_Roadmap.md)（4.7 MN06、3章上限）
- [Scene.cpp](https://github.com/kou42/Raven/blob/35c86b54d302e6fd35d0f46a6b4eb81c55628196/Root/Root/Raven/Scene/Scene.cpp#L339-L543)
- [SceneRewindHistory.h](https://github.com/kou42/Raven/blob/35c86b54d302e6fd35d0f46a6b4eb81c55628196/Root/Root/Raven/Scene/SceneRewindHistory.h#L14-L72)
- [SceneRewindHistory.cpp](https://github.com/kou42/Raven/blob/35c86b54d302e6fd35d0f46a6b4eb81c55628196/Root/Root/Raven/Scene/SceneRewindHistory.cpp#L119-L213)
- [SceneSnapshot.h](https://github.com/kou42/Raven/blob/35c86b54d302e6fd35d0f46a6b4eb81c55628196/Root/Root/Raven/Scene/SceneSnapshot.h)
- [SceneRewindParticipant.h](https://github.com/kou42/Raven/blob/35c86b54d302e6fd35d0f46a6b4eb81c55628196/Root/Root/Raven/Scene/SceneRewindParticipant.h)
- [RewindRavenPanel.cpp](https://github.com/kou42/Raven/blob/35c86b54d302e6fd35d0f46a6b4eb81c55628196/Root/Root/Raven/Editor/Panels/RewindRavenPanel.cpp)
- [PhysicsWorldState.cpp](https://github.com/kou42/Raven/blob/35c86b54d302e6fd35d0f46a6b4eb81c55628196/Root/Root/Raven/Physics/PhysicsWorldState.cpp#L130-L154)
- [SceneFluidSimulation.cpp](https://github.com/kou42/Raven/blob/35c86b54d302e6fd35d0f46a6b4eb81c55628196/Root/Root/Raven/Physics/Fluid/SceneFluidSimulation.cpp#L149-L199)
- [CharacterController.h](https://github.com/kou42/Raven/blob/35c86b54d302e6fd35d0f46a6b4eb81c55628196/Root/Root/Raven/Character/CharacterController.h)
- [CharacterControllerDemoLayer.cpp](https://github.com/kou42/Raven/blob/35c86b54d302e6fd35d0f46a6b4eb81c55628196/Root/Root/Raven/Character/Debug/CharacterControllerDemoLayer.cpp#L460-L590)
- [JobGraphExecutor.h](https://github.com/kou42/Raven/blob/35c86b54d302e6fd35d0f46a6b4eb81c55628196/Root/Root/Raven/Core/Jobs/Graph/JobGraphExecutor.h)
- [RandomEngine.h](https://github.com/kou42/Raven/blob/35c86b54d302e6fd35d0f46a6b4eb81c55628196/Root/Root/Raven/Math/Random/RandomEngine.h)
- [Tape.h](https://github.com/kou42/Raven/blob/35c86b54d302e6fd35d0f46a6b4eb81c55628196/Root/Root/Raven/Math/AutomaticDifferentiation/Reverse/Tape.h)
- [Headless UI test](https://github.com/kou42/Raven/blob/35c86b54d302e6fd35d0f46a6b4eb81c55628196/docs/UI_MODERNIZATION_M6_HEADLESS.md)
- [Linux Scene rewind script](https://github.com/kou42/Raven/blob/35c86b54d302e6fd35d0f46a6b4eb81c55628196/scripts/test-linux-scene-rewind.sh)
- [Windows build workflow](https://github.com/kou42/Raven/blob/35c86b54d302e6fd35d0f46a6b4eb81c55628196/.github/workflows/windows-build.yml)

## 9. 次の対応と完了報告

- [ ] RC00 基準確定（まず開始承認）
- [ ] RC01 値契約・IO
- [x] RC02A 純CPU runner（Linuxの2構成で検証済み、Windowsは未検証）
- [x] RC02B Scene adapter（RC02Aと同一PR、Linuxで検証済み、Windowsは未検証）
- [x] RC03 記録・replay・batch（Linuxの2構成で検証済み）
- [ ] RC04A MN06 preview操作
- [ ] RC04B 実験状態・分岐（別承認）
- [ ] RC05 評価接続・CLI
- [ ] RL/RA 個別の詳細計画

各段階で、開始目的、差分対象、ビルド・検証、完了条件、既知リスクを提示。AGENTS.mdに従い承認後に日本語コミット/featureブランチ/PR、報告して停止。master直接コミット・マージは別承認。未検証の事実や途中過程を合格と扱わない。

今回の計画は静的調査と前版に基づく。独立CPUリンク、Scene runnerの具体フック、Headless Renderer、レイアウト、実性能、GPU・学習精度は未検証。配置・名称・feature schema・バッチ予算・学習方式は提案。ユーザーが目的別アプリを別exeで管理したい場合も、共通の計算・実験責務は維持できる。
