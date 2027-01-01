---
schema_version: 1
id: raven-ai-implementation
title: "RavenAI — 機械学習・模倣学習・自律制御の実装計画書"
category: raven_ai_lab
document_type: roadmap
status: in-progress
verification: partial
reviewed_at: "2027-01-01"
scope: "RA00〜RA12。RA00〜RA02Bは実装済み。今回の更新はRA02Bの3択以上の操作と範囲のない観測。"
status_evidence: "RA00_Baseline.mdの検証結果、本文RA02B節の実装結果、10節の進捗チェックリスト。"
---

# RavenAI — 機械学習・模倣学習・自律制御の実装計画書

- 作成日: 2026-12-30 JST
- 版: 1.1（2027-01-01 JST改訂）。RA00〜RA02Bは実装済み、RA03以降は承認前提案
- 1.1の変更: 外部環境での評価（2.4節）、自作学習と外部利用の方針（4.4節）、RA02B・RA04C・RA12の追加、RA10の分割。ユーザーが2027-01-01に計画書への反映を承認。各マイルストーンの実装は別に承認を得る
- 対象: kou42/Raven / master [35c86b54d302e6fd35d0f46a6b4eb81c55628196](https://github.com/kou42/Raven/commit/35c86b54d302e6fd35d0f46a6b4eb81c55628196)（PR #662、Muninn MN06）
- 正本配置: `roadmap/raven_ai_lab/`（統合文書・Lab計画と同じフォルダ。2026-12-30のユーザー指定）
- 依存する計画: [RavenAI_RavenLab_Integrated_Roadmap.md](RavenAI_RavenLab_Integrated_Roadmap.md)（RC00〜05）、[RavenLab_Implementation_Roadmap.md](RavenLab_Implementation_Roadmap.md)（RL00〜14）
- 調査範囲: 最新tree 2,625 entries / 2,400 blobs、前版差分4 commits・29 files。今回81ファイル取得（関連箇所・代表実装・テスト関係を確認、全逐行レビューではない）、前版Labの静的調査も参照。
- 既存コード・APIは確認事項、新規ファイル/API/数値目標は提案。調査・設計時のビルド・学習・性能計測・コード変更・コミット・Notion書き込みなし。文書配置のみ別途ユーザー指定により実施。Notion Agent Operating Guide 0.0.7、関連スキルを参照。実装はAGENTS.mdの各マイルストーン承認ゲートに従う。

## 1. 目標

RavenAIは「Ravenの観測・行動・シミュレーション・数学基盤を使って、学習・推論・最適化・意思決定を行う機能群」と位置づける。

初期に目標とするのは、以前検討された **自分の操作を学習し、自分に似た操作を行うAI**。Raven内のゲームキャラクターを対象とし、位置/速度/目標相対位置/接地等の観測から、移動方向・走行・ジャンプ等の操作を予測する。ランダムな入力リプレイだけではなく、未学習の初期配置・目標に対する挙動を評価する。人のスタイルを再現することと、ゲームの勝利・最短軌道を追うことは別の目的とする。

| 用途 | 初期 | 発展 |
|---|---|---|
| 操作模倣 | RecordedAction、規則ベース、Behavior Cloning | 履歴特徴、DAgger、時系列方策、スタイル条件付き |
| ゲームAI | 制御tickで行動、Navigation/Character | 障害物回避、戦術、群制御、モデルベース計画 |
| 機械学習 | 小型MLP、回帰、分類、学習・評価・checkpoint | 汎用テンソル/層、並列化・推論backend |
| 強化学習 | 小さい離散タスクのQ-learning | Policy gradient/PPO、連続制御 |
| 物理・工学 | seed固定のsweep、Nelder-Mead/既存最適化 | 逆問題・system identification、制御最適化 |
| データ解析 | 3D PCA、回帰、特徴量統計、モデル比較 | 多次元PCA/クラスタリング等の追加 |
| AI・外部連携 | ローカルC++ policy/model schema、ONNXへの書き出し | C言語の窓口と単独ビルド、任意で外部モデルの推論 |
| 画像入力 | 対象外 | 小さい画像を扱う自作CNN（RA12） |

非目標: 巨大言語モデルをゼロから学習、汎用機械学習フレームワークの全部を再実装、OS全体の入力監視、無断で第三者の操作収集、強化学習による実機安全制御、商用推論性能・精度の保証。AVX/GPU/DirectML等の採用を先に決めない。

## 2. 現行実装と不足点

### 2.1 Math / 数値基盤

| 既存パス（Root/Root/Raven/相対） | 確認済みAPI/契約 | AIでの利用・追加 |
|---|---|---|
| Math/Numerical/LinearAlgebra/DenseMatrix.h | DenseVector、DenseMatrixRectはコンパイル時固定次元、DenseMultiply/Transpose、LU/LDLT | 小モデルの参照テスト・基準。dynamic shape、連続storage、batch GEMMは新規候補 |
| Math/AutomaticDifferentiation/Reverse/Tape.h | Tape<T>、CreateVariable、Record、Backward、GetGradient、Clear/ClearGradients、Reserve。Variableは非所有handleでClear後無効、Tapeはcopy/move不可 | 局所微分・MLP手動勾配の小fixture検証。Tapeを複数workerで共有しない。全batch学習をscalar tapeで実行し性能保証しない |
| Math/AutomaticDifferentiation/Reverse/ReverseGradient.h | ReverseGradient<T,N>の固定次元結果、value/gradient/node count/valid flag | 損失の基準勾配、勾配検算。次元可変モデルはTape直接利用またはmanual backward |
| Math/AutomaticDifferentiation/Reverse/ReverseOperators.h | +,-,*,/,Exp,Log,Sin,Abs等、異Tapeは無効、非微分点契約 | loss/activationの微分実装検証。安定softmax/logsumexpなどのML数値契約を別追加 |
| Math/AutomaticDifferentiation/AutoDifferentiation.h | AutoGradient、AutoJacobian、AutoHessianなど（前版調査継承） | 最適化・感度の検証。既存Physicsの分岐・衝突を自動で微分可能にするものではない |
| Math/Numerical/Optimization/GradientOptimizer.h | GradientDescent、ProjectedGradient等の固定次元目的関数 | 参照最適化。mini-batch学習のoptimizerとは異なる |
| Math/Numerical/Optimization/DynamicLbfgs.h | MinimizeLBFGS、LbfgsWorkspace、DynamicObjective。Workspaceは同時使用不可、最後に受理した点を返す | 低次元・滑らかな全データ目的関数、逆問題/回帰に活用。確率的Adam等は追加 |
| Math/Numerical/Optimization/NelderMead.h | NelderMead(f, initial, initialStep, tolerance, limit)、非勾配・固定次元、収束保証なし | 衝突やswitchを含むblack-box探索の候補。探索上限と停止理由、評価コスト |
| Math/Statistics/PCA.h | CovarianceMatrix、PrincipalComponentAnalysisはVector<T,3>点群用、共分散・重複固有値制約 | 3D軌跡/姿勢特徴と可視化。任意次元PCAは別マイルストーン |
| Math/Statistics/Regression.h | LinearRegression(span x,span y)、PolynomialRegression | 1D回帰ベースライン。多特徴回帰は既存線形代数と契約に合わせて追加 |
| Math/Statistics/RunningStatistics.h | 増分統計の既存実装 | dataset feature統計の候補。train splitでのみnormalizerをfit |
| Math/Random/RandomEngine.h | SplitMix64、Pcg32、Xoshiro256StarStar、GetState等 | seed管理、shuffle/sampling、policy探索。Algorithm/stream/stateを保存、並列独立 |
| Math/Control | StepPID、DiscreteLQR、Kalman、LinearMPC、OptimizeTrajectory (ILQR/DDP) | 学習なしの基準方策、観測推定、制御・軌道最適化。model前提/固定次元・solver status |
| Math/Tensor | TensorInvariants、TensorDecomposition、TensorContraction等（前版調査継承） | 幾何・応力等の特徴抽出数式を既存実装で計算。ML用dynamic NDArrayとは責務が異なる |

AIの学習について、既存の数学で必要な原始演算・自動微分・最適化の一部を再利用できる一方、以下は新規設計が必要（最新treeの名称と取得ソース範囲で確認できなかったため。RA00で最終検索する）。

- 動的形状のbatchデータ表現、stride/layout、所有/参照、shape検査、ベクトル化したforward/backward kernels。
- Model/Layer/Parameter/Gradient、Loss、optimizer state（SGD/Momentum、必要後Adam）、初期化。
- Dataset・split・normalization・batch sampler、record manifest・モデル永続化、Trainer/Evaluator、PolicyRuntime。
- Reinforcement Learningのtrajectory/return/advantage、policy sampling、value function、環境実行制御。
- ローカル学習と外部推論backend（任意）の契約・ライセンス・配布・検証。MLライブラリはまだ必須依存にしない。

### 2.2 Scene・Character・Animation・Input

1. Core/Input.hはKey/Mouse/Gamepadのglobal polling。Inputのstatic instanceはWindow寿命と結び付く。ゲーム操作の学習をGLFWのwindow pollingやOSキャプチャへ依存させず、Raven内の意味的Actionを保存する。
2. CharacterController.hのCharacterControllerInputはMove Vec2（Right/Left, Forward/Backward）、Run/Sprint/Jump/Dash、HorizontalVelocityOverrideを保持。CharacterController::Update/UpdateWithMovingPlatformsへ入力を渡す。実際の衝突・制約を通すためAIはTransformを直接書き換えない。VelocityOverrideを初期方策の通常出力にしない。
3. CharacterControllerDemoLayer.cppはReadDefaultPlayerInput→ApplyCameraRelativeMovementでWorld XZへ変換→UpdateWithMovingPlatforms→Locomotion/Visual/Camera更新。ここが記録・外部方策注入の候補。入力のローカル座標と変換後world座標の両方を記録し、モデルが出力する座標系と二重変換を区別する。
4. 現行更新順はScene::OnUpdate内で物理の後にScene Layerを呼ぶ。DemoLayerのsafeDeltaTimeと物理fixed tickは同一ではない。AIのdecision samplingを直接Render tickへ固定せず、RC02Bで既存frame更新を維持した対照試験→明示的制御tick接続を段階化。既存ゲームの正常入力を壊さない。
5. MotionMatching Runtimeは入力・Controller状態をMotionSearchQueryへ変換しアニメーションを選ぶ。AIは行動・意思決定を担当し、既存Motion Matching/IK/Ragdollのポーズ解決を活用する。MLPが全ポーズを生成する必要はない。既存demoのDebug Runtime static pointerは1体向けであり並列環境/複数agentの所有に流用しない。
6. CharacterのSceneRewindParticipant stateはController、RootTransform、ResolvedInput、Locomotion Runtime、CameraYaw/Pitch等を保存。マウスdragと前回座標は意図的に戻さない。Animator等の復元範囲は既存契約を尊重し、AIの内部状態・時計・RNG・action edgeはRA07で別途登録する。

### 2.3 Jobs / Compute / Headless

JobGraphBuilderは単一threadで構築、CompileはBuilderを消費する。JobGraphExecutorはmove graph（一回限り）またはreusable graphを受付、実行中の再実行を拒否。RunHandle破棄だけでは待機も取消もしない。Batchの依存をForward→Loss→Backward→Reduce→Updateなどで表現できるが、最初は逐次CPUで正しさを確認してから独立sample/環境に並列化。同じ学習parameterやoptimizer stateを複数jobから書かない。結果の集約順を固定し、各jobのworkspace/seedを分離する。

RavenはGPU Computeと各RHIを持つが、学習用matmul/elementwise/reduction/optimizer kernelsや混合精度学習の完成は今回確認していない。GPUはRA09で小さいテストと測定に限定。Headless UI testやLinuxのSceneテストは、任意のSceneでGPU/Window依存なしにAI学習できることの保証ではない（統合計画RC02）。

### 2.4 外部環境での評価（2027-01-01）

対象はmaster [7985916](https://github.com/kou42/Raven/commit/7985916)。Ravenのリポジトリの外へ必要なファイルだけをコピーし、Linuxで実測した。Windowsでの単独ビルド、UnityとUnreal Engineへの組み込み、人間の操作の模倣精度は未検証。

| 項目 | 結果 |
|---|---|
| 依存 | AIの全ファイルのほかに必要なのは、Experiment/ContractsとMathの15ファイル。Scene、Window、Rendererは不要 |
| C++の版 | g++とclang++のC++20、C++23でコンパイル成功。C++17は失敗。例外を無効にした設定では、BatchMatrix.inlのtryとcatchが原因で失敗 |
| CartPole-v1（ON/OFF操作） | 手書きルールを模倣。未使用の初期状態50件の平均得点は、お手本500、模倣500、ランダム21.3。観測の範囲は手で有限に指定 |
| Pendulum-v1（連続操作） | お手本-160.6、ランダム-1250。速度を1/8に縮小すると-159〜-161（重みのseed 3通り）、縮小なしでは-162〜-596（重みのseed 4通り、150 epoch）。縮小なしの600 epochは-163〜-168（seed 3通り） |
| ONNX | CartPoleの重みを手動で変換し、ONNX Runtimeのfloat32と比較。出力の最大差6.9e-6、ON/OFFの不一致は2,000件中0件 |

課題は[Gymnasium](https://gymnasium.farama.org/)の標準環境。確認した不足と対応先は次のとおり。

| 不足 | 確認した事実 | 対応先 |
|---|---|---|
| 3択以上の操作 | ActionKindはContinuous、UnitVector、Binaryだけ。MountainCar-v0の3択をBinary 3個で代用すると、5,499回中234回で選択が1つに定まらない | RA02B（実装済み） |
| 範囲のない観測 | ExperimentSchema::Validateは無限の上下限を拒否する。CartPole-v1の本来の定義は使えない | RA02B（実装済み） |
| 正規化 | 未実装 | RA03 |
| 外部の操作記録 | 取り込む形式と手順が未定義 | RA03 |
| モデルの保存 | 未実装 | RA04A |
| ONNX | 書き出しと読み込みは未実装 | RA04C、RA10B |
| 他の言語からの利用 | C言語の窓口とCLIは未実装 | RA10A |
| 画像 | 観測の上限は合計1,024次元。層は全結合だけで、行列は2次元 | RA12 |
| ライセンス | リポジトリは公開だが、LICENSEファイルがない | RA10Aの前にユーザーが決定 |

## 3. アーキテクチャとモジュール

~~~mermaid
flowchart TD
    Dataset["Dataset：本人許可のRaven操作 / synthetic expert"] --> Trainer
    Trainer["Trainer：Loss / Backward / Optimizer"] --> Model["Model / Checkpoint"]
    Model --> Policy["Policy Runtime：推論のみ"]
    Policy --> Action["Action validation / controller adapter"]
    Env["Environment / Experiment Runner"] --> Obs["Observation builder"]
    Obs --> Policy
    Action --> Env
    Env --> Record["RunStore / Episode log / Replay"]
    Record --> Dataset
    Record --> Metrics["Evaluator / Metrics / RavenLab"]
    Model --> Metrics
    Env --> Muninn["Muninn local preview / restore（対応Sceneのみ）"]
~~~

重要: Datasetの取り込みと評価データは分離、policyの実行結果を勝手に教師ラベルへ追加しない。RavenAIはRavenLabのUIをincludeせず、RavenLabはTrainer内部を直接編集しない。既存MathにはAI用具象Modelを混ぜず、一般性が確認された数値primitiveだけMathに昇格する。

### 3.1 パス候補

~~~text
Root/Root/Raven/
  AI/
    Core/        AiStatus.h, PolicySchema.h, ObservationFeatures.h/.cpp
                 Policy.h, PolicyResult.h, PolicyRegistry.h/.cpp
    Numerics/    TensorShape.h, BatchMatrix.h/.cpp, MatrixView.h
                 AiKernels.h/.inl, StableMath.h/.inl
    Model/       Parameter.h, DenseLayer.h/.cpp, Activation.h/.cpp
                 MlpModel.h/.cpp, Loss.h/.cpp
    Learning/    SgdOptimizer.h/.cpp, AdamOptimizer.h/.cpp
                 Trainer.h/.cpp, TrainConfig.h, TrainMetrics.h
    Data/        DemonstrationDataset.h/.cpp, DatasetSplit.h/.cpp
                 Normalizer.h/.cpp, BatchSampler.h/.cpp
    Policy/      ReplayPolicy.h/.cpp, RulePolicy.h/.cpp, MlpPolicy.h/.cpp
                 InputActionSource.h, ActionValidator.h/.cpp
    Imitation/   BehaviorCloningTrainer.h/.cpp, DemonstrationRecorder.h/.cpp
    Runtime/     CharacterPolicyAdapter.h/.cpp, ObservationBuilder.h/.cpp
                 ActionArbiter.h/.cpp, PolicySession.h/.cpp
    RL/          QTable.h/.cpp, QLearning.h/.cpp, RolloutBuffer.h/.cpp
                 Returns.h/.cpp, PolicyGradientTrainer.h/.cpp, PpoTrainer.h/.cpp
    Optimization/ ParameterSearch.h/.cpp, ObjectiveAdapter.h/.cpp
    IO/          ModelManifest.h, ModelSerializer.h/.cpp, TrainingCheckpoint.h/.cpp
    Evaluation/  PolicyEvaluator.h/.cpp, StyleMetrics.h/.cpp
    Backend/     CpuBackend.h/.cpp, ComputeBackend.h/.cpp（後期）
    Debug/       AiDemoScene.h/.cpp, AiDebugSnapshot.h/.cpp
Root/Tests/
  AiNumericsTests.cpp, AiModelTests.cpp, AiDatasetTests.cpp
  AiBehaviorCloningTests.cpp, AiPolicyTests.cpp, AiRlTests.cpp
  AiOptimizationTests.cpp, AiRewindTests.cpp, AiBackendTests.cpp
scripts/test-windows-raven-ai.ps1
~~~

非テンプレートは .h/.cpp、テンプレートは .h/.inl。名前は提案。既存のTensor/Matrix/Graph等の責務を再調査し、二重実装を防ぐ。初期は固定小型行列と2D連続storageに限定。Raven.Foundationへの一般数値kernel追加はRA01で必要性を評価、AIの具象学習器をFoundationに持ち込まない。最初のCPUテストは必要ソースで別target。Character adapterはRuntimeまたはRootのComposition、任意UIはEditor側。AI専用static lib/exeはRA10までに実リンク依存と利用状況で判断。

### 3.2 観測・行動・評価契約

RavenAIが必要とするStepは共通RC01/RC02の環境契約。

~~~text
Reset(config, seed) -> observation_0, status
Observe(t)         -> observation_t (pre-action)
Policy(obs_t)      -> proposed_action_t
Validate(action_t) -> applied_action_t, reason
Env.Step(action)   -> observation_(t+1), reward, terminated, truncated, status
Record             -> same run + episode + branch + decisionTick + physicsTick
~~~

AIの方策は観測を受けてActionを返し、SceneやRendererを直接所有しない。Action sourceはHuman / Replay / Rule / Modelの切替式。1agent1tickで1つの最終Actionを確定、Human takeoverは明示手順で行う（同時に2ソースから移動やJumpを注入しない）。UIの入力focus、Pause/Preview、Scene transition等はArbiterが優先し、Neutral/fallbackにするかrunを停止。モデル失敗を成功扱いしない。

初期FeatureSet案（最終次元はRA00で決定）:
- 自己位置（worldではなく局所目標相対）、水平速度、向き(sin yaw, cos yaw)、接地/壁/ジャンプ状態、目標方向・距離、前回Action（必要時）の正規化済み値。
- Camera-relativeモデルを選ぶならcamera yawと座標変換を含める。World XZモデルならDemoLayerで再変換しない。
- 障害物は数本の固定長RayCast距離を後段で追加。欠測はmaskと理由。観測できないfuture情報・他agentのhidden stateを教師と混ぜない。
- Action: MoveX/MoveY∈[-1,1]、ベクトル長1以内、Run/Sprint/Jump/Dashは個別のboolまたは確率logit。Jump/Dashは押下edge/保持/consume規約をController側で再確認しtickごとに二重発火させない。初期はMove+Runだけでも可。
- Rewardとimitation labelを分離する。模倣の教師は本人の実際に確定した操作、RL rewardはタスク達成/衝突/時間など。モデルが出した行動を人間ラベルと偽装しない。

例（すべて提案・未実装、RA00にてschemaを確定）:

~~~cpp
namespace Raven::ai
{
struct PolicyOutput
{
    experiment::Action m_Action;
    experiment::ExperimentStatus m_Status;
    // 予測分布に由来する指標。校正されていなければ確率の保証ではない。
    float m_Confidence = 0.0f;
};
template<class T>
concept Policy = requires(T& policy, const experiment::Observation& observation)
{
    { policy.Evaluate(observation) } -> std::same_as<PolicyOutput>;
};
}
~~~

Stateful policyはhidden stateをPolicySessionとして分離。Model weights/architecture/normalizerはimmutable bank、推論scratchはagent/worker別。推論は更新中modelを読まずbatch/epoch境界でimmutable versionをpublishする。

## 4. 学習方法と数値契約

### 4.1 初期モデル

- ベースライン: Neutral / 巡航・追従のルール / 既存PID等 / RecordedAction（同じ初期条件のreplay） / train split由来平均action。
- Behavior Cloning: 例として入力d→Dense(32)→ReLU/Tanh→Dense(32)→Move回帰（Tanh/clamp）と各離散actionのlogit。小規模fixtureから開始し、dやhidden数・batchをconfigに持つ。
- 連続損失: L_move = (1/B) Σ ||predict_move - target_move||²。行動logitはstable binary cross entropy（概念式 log(1+exp(z)) - y*z を安定化、実装はmax/log1p等）。複数headは重みを明示し、クラス不均衡時はtrain由来の重み付けを検証。metricはlossで代替しない。
- Dense forward: Y = X W^T + b（X[B,Din], W[Dout,Din], Y[B,Dout]）。dW = dY^T X, db = batch sum dY, dX = dY W。平均化の箇所を1か所に固定。zero-batch/shape/overflow/NaN MUST reject.
- SGD: θ ← θ − η ∇L。Adam等を追加する場合はm/v、β1/β2、step count、bias correction、epsilon、weight decay規約を定義。optimizer stateはmodel parameter IDとshapeで一致確認。gradient clippingは発散対策と診断であり精度保証ではない。
- Reference gradient: float64で小さなネットワークのmanual backward vs central finite differences vs 既存ReverseTape。非微分点を避け、h/許容誤差を記録（相対誤差だけでゼロ近傍判定しない）。scalar tapeを量産学習の唯一の実装にしない。

### 4.2 Dataset・テスト分離

- Raven内の本人許可したsessionを記録。開始/停止、記録中の表示、保存先、対象Feature、明示的削除/エクスポートを用意。第三者の操作を収集する場合は許可を別途取得。
- 同じepisodeに隣接するframeをtrain/testへランダム混在させるとリークが起きるため、episode/session単位でtrain/validation/test分割。例70/15/15（件数が十分な場合の暫定案）。同じseed/geometryの近重複と同一親branchは同じsplitへ。最終testはhyperparameter調整に使わない。
- Normalize: train subsetからmean/std、ゼロ分散は安全scaleとmask、val/test/inferenceは同じnormalizer。学習中のNormalizer更新を稼働モデルへ無断反映しない。
- 絶対時刻・dt・seed・scene/config/hash・schema・入力座標frame・action source・status・episode end reasonをmanifestへ。観測(t)とaction(t)と結果(t+1)を1:1、timestamp欠落・同tick重複・preview期間のサンプルは拒否。
- 実用評価はaction loss、Move方向の角度/絶対誤差、Run/Jump/DashのPrecision/Recall/F1（稀なactionはaccuracyだけで評価しない）、closed-loop成功率・ゴール誤差・衝突・経路差・速度/停止率・action transition分布。人間の再現性のばらつきを測り、同じ場面の2回の本人操作を参考上限として記録。
- 初期目標（暫定、RA00で確定）: synthetic expertの未見seedで rule/average baselineに対して改善、優勢な多数派クラスのみを予測して合格としない。本人収集量や精度は未実測のため、特定時間での学習成功を約束しない。学習データ量はcoverageを測って決定。

### 4.3 モデルとTraining Checkpoint

~~~text
model/
  manifest.json
    schemaVersion, modelId, modelHash, engineCommit, architecture,
    dtype, parameter shapes/layout, featureSpec+actionSpec,
    normalizer statistics/version, trainingDataId, loss/metrics,
    backend/precision
  weights.bin        # 型、endianness、shape、byte長、checksumを明示
checkpoint/
  model reference / weights
  optimizer moments and hyperparameters, global step,
  epoch/batch cursor, shuffled index order/data version,
  RNG state, schedule, normalization state, metrics
~~~

初期はサイズ小のJSON weightsも可、shape/finite/byte上限とversion checkは同じ。model重みだけの保存はinference export、optimizer/dataset/乱数を含むcheckpointはtraining resumeと区別する。逐次CPU、固定batch orderでは中断/継続比較。GPU cross-deviceのbitwise一致は約束しない。Scene復元はtraining checkpointを巻き戻さない。immutable modelのversionを復元契約へ登録。

### 4.4 自作学習と外部利用の方針

- 学習はRaven内の自作実装を本線とする。PyTorchやONNX Runtimeなどは、順伝播、勾配、学習結果を照合する比較相手として使い、RavenAIの必須依存にしない。
- 小型MLPの模倣（RA03、RA04）を先に完成させ、その後にAdam、CNN、GPUの順で広げる。CNNとGPUは、それぞれ別に承認を得る。
- モデルの種類が増えても保存形式を作り直さないよう、RA04Aのmanifestに、モデルの種類、層の種類と構成、数値の型、形式の版番号を含める。未知の種類や版は拒否する。
- TrainerとMlpPolicyは、現在MlpModelとSGDに固定されている。共通化は2種類目のモデルを追加するRA12で行い、使わない抽象化を先に作らない。
- 外部で使う部分は、Scene、Window、Rendererに依存させない。C++20でのコンパイルを維持し、C++23専用の機能を追加する場合は、外部利用への影響を記録する。

## 5. RavenAIマイルストーン（RA）

### RA00 — 現有基盤監査・MVPの仕様確定

**依存:** RC00。**対象:** AGENTS.md、structure.txt、Math/Numerical/LinearAlgebra、AutomaticDifferentiation/Reverse、Optimization、Random、Control、Statistics、Core/Jobs/Graph、CharacterController/Debug、Scene/SceneSnapshot等、既存テスト・vcxproj props/filters。成果候補 RA00_Baseline.md。

1. 最新HEADで型・API・global state・thread safety・コンパイル/link・数値テストを再確認。AI専用ライブラリ/型の重複を検索。Tensor数学系とML数値型を混同しない。
2. 2D小型環境でbaseline expert function（方向、速度、目標到達）と学習taskを決定。入力座標、action上限、dt、done/truncated、評価seed集合、成功/失敗の定義。初期FeatureSetは10〜32程度の候補、確定はfixture実査後。
3. Character DemoLayerのReadDefaultPlayerInput→camera transform→実Controller→Animation/Cameraを追跡。recording hook/agent source/decision tickの最小変更候補を設計し、Gameの既存inputとアニメが回帰しない境界を記録。
4. 学習数値はC++23・CPU・単純Denseから。Tape用gradient fixture、既存mathテスト・GEMM/BCE/SGDの要否を明確化。依存ライブラリ候補はユーザー承認後に比較し、初期は既存Math優先。
5. Eval gate: episode split、unknown seed/goal、baseline、行動指標、closed-loop指標、失敗ログ、model version、training stop/restoreの判定。
**テスト予定:** test-windows-math.ps1、test-windows-control.ps1、test-windows-jobs.ps1、existing Character velocity/SceneRewind tests。数値誤差・CPU基準の測定環境を定義。
**完了条件:** source-backed対応表、RA01/02の対象・数学契約・固定fixture、実装範囲/安全上限・検証手順を提示。未確認箇所をブロッカー/要追加調査に分類。原則コード変更なし。

### RA01 — 最小ML数値基盤・Policy値契約

**依存:** RA00、RC01。**新規候補:** AI/Core/{AiStatus,PolicySchema,PolicyResult,Policy}、AI/Numerics/{TensorShape,BatchMatrix,MatrixView,AiKernels,StableMath}、AI/Model/Parameter、Root/Tests/AiNumericsTests.cpp、script/props/filters/structure。

- まず contiguous row-major 2D float/double所有matrix（B×D）とnon-owning read/write Viewを必要最小限に。行列要素数・byteの積をoverflowチェック、確保上限、aliasing、stride、寿命。既存固定サイズDenseの結果をreferenceにする。
- MatMul, Transpose, AddBias, elementwise/reduction, dot/MSE, stable sigmoid/logsumexp等の必要kernel。h/inlテンプレートの型制約、zero-dimensional, empty, NaN, Inf, mismatched shapesをテスト。softmax/logit→非有限や全masked actionの明確なFailure。
- Parameter bufferは名前/ID/shape+weights/grad、optimizer stateは別。Forward scratchとBackward scratch、read only model snapshotを分ける。
- Policy契約はRCのObservation/Action/Statusから構成し、同じschema validationを共用。推論時の処理はScene/Window不要。ActionValidatorは環境制約・requested/applied分離、モデルのillegal shapeやboundsを検出。
- Tests: 手計算行列、固定次元Denseと照合、zero size/strided/alias/nonfinite/overflow、extreme logit、stable softmax sum、seed初期値、float32/64 tolerance。scalar fallback、境界コスト計測。
**完了条件:** CPU-only test targetで数値fixtureが合格、入力不正時にbufferを壊さない。開発者が学習に必要な形状契約を理解できる。GPU kernel/汎用ND-arrayはまだ不要。

### RA02 — 小型NN・損失・Optimizer・Model推論

**依存:** RA01、RC02A（環境テスト時）。**対象:** AI/Model/{DenseLayer,Activation,MlpModel,Loss}、Learning/{SgdOptimizer,TrainConfig,TrainMetrics,Trainer}、Policy/{RulePolicy,MlpPolicy,ReplayPolicy}、AiModelTests/AiPolicyTests。

- Dense batch forward/backward、ReLU/Tanh/linear、Move MSEと離散logit BCE。cacheはforward世代とbatch shapeの対応を確認。parameter更新中のpolicy読取り禁止。zeroGrad→forward→loss→backward→optimizer→metrics。
- 学習時state、推論scratch、ModelParamsを分離。初期SGD（必要時Momentum）を実装、学習率/step上限/非有限検出。AdamはRA04と切り分け可。初期weightは既存RNG/固定seed、学習/評価のseedを分離。
- 既存ReverseTape/ReverseGradientを小さなdouble fixtureのoracleとして使う。gradient checkは有限差分との独立比較、forward値、zero gradient、複数sampleのreduction係数。
- CPU toy: 線形回帰の既知解、単純な非線形分類（XOR等、小ネット・固定seed）、追従環境のrule action予測。過学習・未収束・学習率不正・cancelをステータスとして返す。
- PolicyEvaluatorの最低限: same observationsでrule/modelのaction比較、inference repeat、invalid schema/非有限/weights shape拒否。
**完了条件:** 数値gradient error（例doubleのrel 1e-5, abs 1e-7をfixture別事前確定）、学習損失低下、未知fixtureの指標、forward/backwardのサイズとlifetime、推論のみのCPUリンク、失敗の可視化。実機性能目標は測定してから決定。

### RA02B — 3択以上の操作と範囲のない観測

**依存:** RA02、RC03。保存形式が決まるRA04Aより後に変更すると、形式の移行が必要になるため、RA03より前に行う。**対象:** AI/Core/PolicySchema、AI/Model/Loss、AI/Learning/TrainConfig、AI/Policy/{MlpPolicy,ActionValidator}、AI/Evaluation/PolicyEvaluator、Experiment/Contracts/ExperimentSchema、Experiment/Recording（版の変更が必要な場合）、AiModelTests、AiPolicyTests、ExperimentContractTests、ExperimentReplayTests。

- ActionKindに、複数の選択肢から1つを選ぶ種類を追加する。選択肢の数、モデルの出力列の数、Actionへ記録する値の個数を区別する。現在のMlpPolicyは、出力の次元とActionの次元が同じことを前提にしている。
- 損失はsoftmaxの交差エントロピーとし、logsumexpで安定に計算する。StableMathのSoftmaxを再利用する。使えない選択肢のmaskと、全選択肢が使えない場合の失敗を定義する。
- 1つの方策で複数の選択（例: 移動方向と武器）を持てるようにする。同点の場合の選び方を固定し、再現性を保つ。
- 観測の上下限に「範囲なし」を明示できるようにする。無限大の値を黙って許可せず、範囲の有無を別の情報として持つ。観測値自体のNaNとInfは、これまでどおり拒否する。行動の範囲は有限のままとする。
- ExperimentSchemaは記録とRavenLabも使う。schemaの版を上げるか、以前の記録を読めるかを、着手前に調べて提示する。
**テスト:** 手計算の損失、中心差分とReverseTapeによる勾配、選択肢2個でのBinaryとの整合、mask、極端なlogit、選択肢の範囲外、範囲なしの観測、既存schemaの回帰、以前の記録の読み込み。
**完了条件:** 3択の課題で、方策が常に1つの選択を返す。範囲のない観測を持つ課題を、手で範囲を補わずに定義できる。既存の連続値、方向、ON/OFFの結果が変わらない。

**実装結果（2027-01-01 JST、基準master [dca532e](https://github.com/kou42/Raven/commit/dca532e)）**

| 項目 | 規則 |
|---|---|
| 選択の値 | ActionKind::Categorical。0から始まる番号を1つの値で記録し、範囲は[0, 選択肢の数 - 1]。Dimensionは独立した選択の数 |
| 出力の並び | 連続値、Binary、Categoricalの順。モデルの出力は選択ごとに選択肢の数だけlogitを持つ（GetModelOutputDimension） |
| 正解の行列 | 選択ごとに番号を入れた1列。one-hotは使わない |
| 同点、使えない選択肢 | 番号の小さい方を選ぶ。推論時にallowedで除外でき、選べるものがなければ失敗 |
| 不正な番号 | 範囲外と小数は近い番号へ直さず、失敗とする |
| 中立の行動 | PolicySchemaのm_NeutralCategoriesで選択ごとに指定する。省略はできない |
| 範囲なしの観測 | FeatureSpecのm_IsBoundedをfalseにし、上下限は0のままにする。行動では使えない。片側だけの範囲は表せない |
| schemaの版 | 範囲なしを含む場合だけ2、それ以外は1。一致しなければUnsupported |
| 記録 | 版2のmanifestは、範囲なしの上下限をnullで保存する。episodeの行は版1のまま |

| 環境 | 結果 |
|---|---|
| Linux、g++ -O2、clang++ -O2、g++のASanとUBSan | AIの3テスト、計4,804件で失敗0 |
| Linux、g++ Debug / Release | test-linux-experiment.shの全テスト成功 |
| Linux、clang++ Release | test-linux-scene-rewind.sh 751件で失敗0 |
| 変更前との互換 | 範囲がある場合のmanifestとepisodeは、変更前のコードの出力とバイト単位で一致。相互に読み取り成功 |
| 合成した3択と2択の課題（未使用の1,000件） | 正解率0.992と0.997。多数派だけの予測は0.376と0.594。全件で1つの選択を返した |
| 既存の追従の課題 | 平均二乗誤差0.00357、平均絶対誤差0.0467で、RA02の記録と同じ |

未検証: WindowsでのAIとExperimentのテスト実行（PCに接続できなかったため）。学習データごとに使えない選択肢を変える機能は、データ形式を決めるRA03で扱う。

### RA03 — Dataset・収録・Behavior Cloning（CPU MVP）

**依存:** RA02、RA02B、RC01/RC03。**対象:** AI/Data/{DemonstrationDataset,DatasetSplit,Normalizer,BatchSampler}、AI/Imitation/{DemonstrationRecorder,BehaviorCloningTrainer}、Evaluation/{PolicyEvaluator,StyleMetrics}、AiDatasetTests/AiBehaviorCloningTests。

- 共通EpisodeRecord/RunStoreを再利用し、教師datasetは参照manifest＋index。ファイルやschemaを二重保存しない。dataset provenanceはactor source、run/episode/branch、feature/action schema、time、config/hashとstatus。
- 外部の操作記録を取り込む形式を定める。候補は、RC03のepisode記録（JSONL）への変換。必須項目は、観測と行動のschema、episodeの区切り、時間刻み、終了の理由、操作者の種別、利用許可の有無。単位や座標系が不明な記録、欠測、非有限値、schemaとの不一致は、理由を付けて拒否する。外部の記録も、episode単位の分割と正規化の規則に従う。
- 初期はsynthetic rule expertと、純CPU Raven実験UIで本人が行動を入力できる範囲。本人のCharacter本格収録はRA04B。状態labelを録画映像だけから推定しない。
- train/val/testをepisode/parent branch単位で確定。Normalizerはtrainだけfit、batch samplingをseed固定、missing/NaN/mismatched schema/不正actionを理由付きで隔離。validationを訓練に混入しない。
- ルール、mean-action、NNを同じheld-out action setで比較し、環境上でclosed-loop rollout。Moveの方向/速度、Run等のprecision/recall/F1、成功率、衝突・歩数を記録。
- 初期MVPのconfig例: hidden [32,32]、batch size32〜64、固定epoch上限とearly stopはvalidationを使う。暫定でdataset max 64 MiB、別budget可。モデルがbaselineを超えなければデータ不足/特徴/学習率を見直す。正解ラベルと予測、action制約を可視化可能な出力。
**テスト:** 外部記録の取り込み（正常、項目の不足、schemaの不一致、上限超過）、合成教師、解析解、分割leak（同run/branch）、normalizer漏れ、順序再現、class imbalance、適用action clamp、teacher output mismatch、stop、評価seedの独立。
**完了条件:** 本人操作の学習と同じpipelineに合成teacherを投入でき、unknown seedでbaselineとの比較が再現可能。保留dataに対する指標と失敗理由を記録。人間模倣の精度は未評価なら明示。

### RA04 — Training Checkpoint・Character操作模倣（最初の実用AI）

**依存:** RA03、RC02B（Character利用）、RC03。

**RA04A モデル永続化**
対象: AI/IO/{ModelManifest,ModelSerializer,TrainingCheckpoint}、Learning/{AdamOptimizer（必要時）,Trainer}、AiModelTests/AiCheckpointTests。
- manifestに、モデルの種類、層の種類と構成、数値の型、形式の版番号を含める（4.4節）。初期の種類はMLPだけとし、未知の種類は拒否する。
- versioned model shape/dtype/normalizer/model hash、checked load、domain mapping、optimizer state/schedule/RNG/batch orderを保存。atomic publish、corrupt/truncated/oversizedを拒否。JSON/binaryは段階化。
- 逐次固定CPU batchで uninterrupted run vs N batchで保存→復元→残りを実行し、weight/loss/cursor/RNG一致または指定許容。checkpointを途中batchで生成しない。モデル重みだけのloadは推論用と表示。
- テスト: unknown version、shape mismatch、NaN、missing normalizer、hash mismatch、optimizer step、file IO error、reload inference同値、途中復旧。
**完了条件:** 訓練の停止・再開、別プロセスで推論、モデルとFeatureSpec/action schemaの厳密な互換、checkpoint metadata再現。

**RA04B Gameplay統合**
対象: AI/Runtime/{CharacterPolicyAdapter,ObservationBuilder,ActionArbiter,PolicySession}、AI/Debug/AiDemoScene、既存 Character/Debug/CharacterControllerDemoLayer、CharacterController.h/.cpp（必要最小限）、main.cpp、tests。
1. 現行human inputをラップして既存結果一致を先にテスト。ReadDefaultPlayerInputからworld XZ変換後のm_ResolvedInputをcopyし、観測pre action、適用action、post actionの1行を制御tickで記録。
2. InputActionSourceにHuman/Replay/Rule/Model。Humanをdefault、Model切替は明示、AI停止・手動takeover・入力focus・pauseを全て尊重。推論はControllerに渡す直前に1回だけ。transformを直接setしない。Jump/Dashのedgeを実Controller契約に合わせる。
3. 実験環境は単純な床、目標点、障害物の有無、固定seed。初期収録は移動方向/走行、Jump/Dashは別学習headを導入してから。アニメは既存BlendTree/Motion Matchingの実速度に追従。風変わりな手動操作を排除せず、学習対象のスタイルを定義。
4. 収録UI: record start/stop、episode/siteシナリオ、controller/human source、data size、保存場所を表示。録画にOS画面/他ソフトの入力は含めない。Train/Eval/Run切替。データ保存は利用者が選ぶ。
5. 未見スタート位置・goal・障害物構成の評価を実施。モデルとbaseline、本人の比較。ただし人間の再現性は確率的であり完全一致を期待しない。失敗はresetして別episode。
**テスト:** 既存input regression、Character tests、camera yaw transform/no-double conversion、UI focus/pause/Preview、model unavailable/schema mismatch、action saturation、jump edge/no duplicates、collision/cast維持、manual takeover、model reload/new epoch。本人収録同意と書き出し、評価seedリーク検査。
**完了条件:** 人間のRaven内操作を記録、モデル訓練・保存・load、未知配置での自律実行、RavenLab（RL14前はCSV）から定量比較。既存操作とMotion Matchingが回帰せず、人間にすぐ戻せる。

**RA04C ONNXへの書き出し**
依存: RA04A。RA04Bの完了を必要としない。対象: AI/IO/OnnxExporter（名前は提案）、AiModelTests、照合用のscript。
- 推論に使うMLPを、ONNXの標準演算（Gemm、Relu、Tanh）へ変換する。正規化もモデルに含め、利用側が同じ前処理を書き直さなくてよいようにする。
- 入力と出力の名前、形状、数値の型、操作の種類を記録する。範囲の制限やON/OFFの判定をモデルに含めるか、利用側で行うかを明記する。
- protobufを依存に追加するか、必要な部分だけを自作するかは、ライセンスと保守の負担を比べて着手前に決める。ONNX Runtimeは照合だけに使い、RavenAIの必須依存にしない。
- 対象は推論だけとし、Optimizerの状態などの学習用データは書き出さない。
**テスト:** ONNXの検査ツールでの検証、Ravenのdouble推論との差（許容誤差は事前に確定）、正規化あり・なし、batch 1件と複数件、未対応の層の拒否。
**完了条件:** 書き出したモデルをRavenの外で実行し、同じ入力に対する差が許容誤差内になる。

### RA05 — 強化学習の基礎・小規模Policy Gradient

**依存:** RA02、RA04A、RC02A、RC03（純CPUを優先。RA04Bの完了を必須にしない）。**対象:** AI/RL/{QTable,QLearning,RolloutBuffer,Returns,PolicyGradientTrainer,PpoTrainer候補}、Environment presets、AiRlTests。一般Actor-Criticと連続制御の本格実装は後段。

**RA05A 離散環境**
- 小さなgrid/goal environment、固定離散state/action、reward・terminal・time limitを宣言。Q-learning update: Q(s,a) ← Q(s,a)+α[r+γ max Q(s',a')−Q(s,a)]。true terminalでは次価値0。time limitはbootstrap契約を別定義し、terminalと同一扱いしない。
- seed固定ε-greedy、評価時探索off、無効action mask、episode outcome。既知optimal policyまたはBFSのrule baselineと比較。Q-tableの収束とpolicy性能を区別。
- テスト: 小例の1-step更新、terminal/truncated、reward符号、無効action、探索率、seed deterministic、known optimum、step budget/stop。合格例は固定seed群で事前閾値（簡単な到達タスクで90%以上など）を設定し、実測なしで成功を宣言しない。
**RA05B Policy Gradient/Actor-Critic**
- 既存MLPのdiscrete logitsとvalue head、したがってpolicy probabilityを安定化、sampled action/logProb/reward/value/doneをrolloutに保存。REINFORCEまたは小型actor-criticから開始。return・baselineの勾配停止、advantage normalization、entropy、value loss。
- PPOは別承認候補。old policy log probの固定、ratio/clipped objective、value loss、KL/max KL、GAE、truncation bootstrap、on-policy bufferのdiscard、同じbatchを越えた古policy data混入禁止。連続actionは分布変換/境界確率を適切に扱える時のみ。
- 訓練中のEnvironmentを並行previewしない。evalは別seed・別resetの環境のimmutable weights。SceneでのRLはRC02B、RA07の復元境界確認後に追加。
**完了条件:** 小型離散環境で既知baselineとの比較と、固定複数seedのsuccess/return曲線・分散・失敗を記録。PPOを導入する場合は1-step objective oracleと再現テスト、学習済みcheckpointから正常推論。自己対戦/マルチagentはRA08以降。

### RA06 — パラメータ探索・逆問題・モデルベース制御

**依存:** RC02A/RC03、RA02（学習モデル使う場合）、既存Math/Control。**対象:** AI/Optimization/{ObjectiveAdapter,ParameterSearch}、Evaluation/ExperimentScore、AI/Policy/ControlPolicyAdapter、AiOptimizationTests。RL13が利用するAPI。

- 第一段: grid/random search、物理環境ごとのconfig bounds、同じ初期seed群、探索budget、ログ、目的関数の失敗/未収束。観測とのRMSEや目標誤差、制約違反を分離。モデルやsolver設定変更は新run、Muninnだけでparameterを戻せると仮定しない。
- 第二段: 低次元NelderMead、滑らかでgradient検証済みの場合にMinimizeLBFGS/既存least squares。step数・評価数・停止理由・最後の受理点、solver status。NelderMeadはNに応じて評価が増え、global optimum保証なし。
- 逆問題fixture: 既知質量の減衰振動からばね定数/減衰をfit。測定noise、初期値、bounds、感度/非識別、目標と推定の誤差。例えば質量も未知なら比しか同定できない条件を検査。
- 第三段: PID/LQR/Kalman/MPC/TrajectoryOptimizationのbaseline adapters、同等のaction boundsと観測でlearned policyと比較。MPC/ILQRはmodelのstate/control/cost/horizon/derivatives/solver statusを定義し、非連続接触なら適用条件を制限。
- Independent batchはRC03、Jobs作業領域/乱数はrun別。並列評価が同じmodel stateを書かない。反復数より高いコスト（physics run count、wall time）を記録。
**テスト:** quadratic known optimum、noisy objective、nonidentifiability、invalid bounds、not converged、timeout、candidate fail、repeat seed、PID/LQR baseline、gradient-check。
**完了条件:** 既知synthetic parameter推定、非一意/未収束の識別、再現run、RavenLabからsweep・回帰・逆問題の評価データを分析可能。

### RA07 — Muninn MN06連携・行動分岐と比較

**依存:** RC04、RA04A/B。**対象:** AI/Runtime/PolicySession、AI/Runtime/CharacterPolicyAdapter、AI/Evaluation/PolicyEvaluator、Experiment/Rewind/ExperimentRewindParticipant、AiRewindTests。既存Muninnの修正はRC04で必要な変更に限定。

- 把握した状態: Scene::RequestRewindPreview、ResumeFromRewindPreview、CancelRewindPreview、RewindRavenPanel。Previewは履歴維持・Scene更新停止、Resumeで未来破棄、Cancelで最新へ。現在選択と同じFrameではrestoreしない可能性。履歴既定60/128 MiB概算、frameとphysics tick別、同一Scene lifetimeのみ。詳細は統合計画3章。
- 収録中のPreviewは新たな教師recordをappendしない。現在run/branch/episodeとlast committed tick、requested/applied actions、RNG、jump edge latch、observation normalizer version、policy hidden stateをRC04と連携。immutable model hashやfeature schemaが異なる場合はrestore拒否・reset+replay。
- モデルの全weight/optimizer/datasetをSceneRewindStateへcopyしない。Trainerは別checkpoint、Editorで復元を要求しても訓練更新は巻き戻さない。active Trainerをpause/stopしてから評価環境を操作。
- Example: 人間操作で障害物に接近→Previewで異なる過去tickを確認→Cancelで元run継続。別の試行はResumeから新branch、学習済みpolicy/Ruleで行動を変える（同じmodel versionでの行動切替許容範囲を明示）。model交換やsolver設定変更は別run/reset replay。元の観測・ラベルを破壊しない。
- Preview中はScene内Layerだけでなく外部AI job・global polling・Recorderも停止。restore完了後のentity参照/observation cache無効化、policy state version確認。復元なしResume/CancelでもRunStoreの遷移を確実に処理。
- 報酬再計算・counterfactual dataは別branchとsourceタグ。AI生成行動を本人の教師ラベルに混ぜない。評価時にfuture trajectoryをfeatureへ入力しない。
- 対応外: 保存量monitor/Observationと共存、稼働GPU fluid、custom gravity、Scene外SoftBody、構成変更。Capability表と拒否理由を返す。CPU/GPUを暗黙切替、履歴の全scope拡張はしない。
**テスト:** 固定model+seedでrestore/replay結果、同frame再選択、Preview<->Cancel、Resumeで新branch、failure/stale response、再構成拒否、checkpointの変更なし、Trainer tick停止、旧参照無効化、データの二重appendなし、RNG/edge一致。既存SceneRewindHistorySelfTests、RewindRavenPanelSelfTests、SceneGameRewindSelfTestsを回帰。
**完了条件:** 対応CPU環境で同一model+action/seedの再生一致を確認し、Muninnで操作を解説・比較。学習済み方策の切替は明示。実験分岐・合成データと実ユーザー記録を区別。復元の成否と失敗理由をRavenLabに提供。

### RA08 — 時系列・スタイル学習・ゲームAI計画

**依存:** RA04、RA06、RA07のうち時系列比較に必要な範囲。**対象:** AI/Policy/{HistoryFeatureBuffer,TemporalPolicy,StyleCondition}、AI/Imitation/InteractiveCorrection、AI/Planning/{ActionPlanner,GraphNavigationAdapter}、AiTemporalTests/AiPlannerTests。

- 初期は過去の観測/actionを固定長stack（例4〜16 decision ticks）にし、RNG/episode reset、padding/mask、memory budgetを明示。履歴がない最初のtickを未来値で埋めない。RNN/GRUは比較で必要性が確認できた場合に独立追加し、hidden stateとBPTTの検証。
- スタイルは本人のspeed、turn-rate、stopping distance、action transition、goal success等で定量化。利用者がrun/episodeを分類（慎重/急ぐ等）しstyle conditionの有効性を評価。人格・意図の推定を断定しない。
- Interactive correction/DAgger候補: Modelが訪れる観測で本人が手動補正、source teacher-correctionとして保存。学習model outputをhuman actionと明記しない。学習/評価splitをepisode/branch単位保持。
- GraphのTopologicalSort/BFS/DFS等を既存APIで使う。最短路・NavMesh・A*などは実装有無と性能を別調査、経路/障害物判定はGeometry/Collision。多数agentではpolicy instance/hidden stateを分離、Scene共有書込みは所有thread。
**テスト:** episode初期/終了、history mask、hidden state reset/restore、train/test leakage、plan invalidation、no path、collision、teacher takeover、style別baseline。
**完了条件:** 前段のMLPと同条件で改善/悪化を比較、履歴を用いた状態復元、予測・探索のfallback、学習用と実Runtimeの互換を記録。改善しなければ単純モデルを維持。

### RA09 — 性能・並列学習・GPU Compute

**依存:** RA02/04A、RC03。**対象:** AI/Backend/{CpuBackend,ComputeBackend}、AiKernels、Workspace/BatchSampler、Jobs Graph integration、必要ならCompute Shader/dispatch、AiBackendTests/Benchmarks。

1. CPU referenceで計算量、alloc回数、memory、p50/p95一回推論、batch throughput（B=1/16/64/256、指定model）、epoch時間を計測する。CPU/B=1の低latencyとGPU throughputを別評価。
2. contiguous storage、workspace reserve、cache locality、batch matmul、SIMD候補。CPU並列はsample/batch独立、各worker gradient→順序固定reduction→single writer optimizer。JobGraph reusable graphはRunHandle完了までcaptureが生存。例外/skip/取消は正式状態へ反映。
3. Compute backendは最初にDense forward/GEMM/elementwise/reduceのみ小fixtureでCPU referenceと比較。GPU copy/dispatch/fenceとreadbackを含めて計測。float/NaN、bounds、overflow、alignment、buffer lifetime、GPU loss、model version、device error、CPU fallbackを明示。
4. GPU backward/optimizer/mixed precisionは独立承認。loss scaling・accumulation・非有限チェック、同期を含むend-to-end改善を測定。CPU pathを維持する。計算のbackendとMuninn対応可否は別。
**テスト:** CPU reference vs SIMD/Jobs/GPU、odd size、empty、nonfinite、overlap、cancellation、repeat sequence、model publish、profiling budget、device unavailable。既存RHI/Compute tests、Windows GPU workflow実機（可能な環境のみ）。
**完了条件:** 正しさ回帰ゼロ、計測で有効なbackendを選択、float許容誤差とCPU/GPU環境明記、GPU非対応時CPUが機能。根拠なしに高速化・完全再現を主張しない。

### RA10 — 推論SDK・CLI・外部学習との接続

RA10Aは必須、RA10Bは任意とし、それぞれ別に承認を得る。

**依存:** RA10AはRA04AとRC05、RA10BはRA04CとRA10A。GPU利用時はRA09も必要。**対象:** AI/Runtime公開Policy契約、AI/Backend/ExternalInference候補、AI/IO/ModelSerializer、CLI entry/root、manifest validator、sample config、SDK project/props/filters。

**RA10A 単独ビルド・C言語の窓口・CLI（必須）**
- RavenのほかのモジュールをリンクせずにAIをビルドする構成を用意し、WindowsとLinuxで確認する。必要なファイルの一覧を検査し、Sceneなどへの依存が混ざったら失敗させる。
- C言語の窓口は、モデルの読み込み、推論、破棄、エラーの取得から始める。C++の型と例外を境界の外へ出さず、メモリの所有者、文字列の寿命、threadごとの使い方、版番号を定める。他の言語からの呼び出しを1つ以上テストする。
- 外部に配布する場合は、着手前にユーザーがLICENSEを決める。第三者のコードを含む場合は、その条件も確認する。
- CLI例（提案）: RavenAI.exe record / train --config train.json / evaluate --model model.json / replay --run ...。初期はRoot.exe --ai-demo / --ai-train 等または専用test/console target。Window/GPUなしを実測し、Rootの既存リンク依存と区別。
- 推論専用runtimeは学習器、UI、不要solverを含めない。ABI・メモリ所有・例外→status境界、shape check、version、thread-safety、model reload。C++ interfaceを先に安定化。
**RA10B 外部で学習したモデルの推論（任意）**
- 外部Python/PyTorch等で学習→ONNX等で推論する案はOption。自作の学習（4.4節）を置き換えるものではない。仕様・op対応・ライセンス・実行provider・モデル由来・大きさ/安全なfile loadを確認した後に具体採用。モデルが外部サービスに勝手に接続しない。既存Network/ControlMessageは任意bridgeの調査対象でありRemote trainer実装済みとは言わない。
- LLMをゲーム操作に用いる場合は高レベルtask/action schema→validator→通常のpolicy/controller、任意コード実行や無制限自律操作は禁止。局所ルール・小型モデルがデフォルト。
**テスト:** 単独ビルドとリンクの依存、C言語の窓口（不正な引数、二重の破棄、版の不一致）、CLI exit codes、schema version、missing/unsupported op, oversized model, backend compare、CPU inference regression、DLL ownership/shutdown, no window、network disabled、model corruption。
**完了条件:** C++の標準入口で学習モデルを再現可能に実行、外部backend採用時はCPU referenceに対し精度・速度・依存・ライセンスを記録。RavenLabなしでも動き、既存game起動は変えない。

### RA11 — 応用AI・実験連携

**依存:** RA04/RA05/RA06/RA07/RA08の必要範囲、RL14、RC05。**対象:** AI/Applications/{LocomotionPolicy,RobotSimulationPolicy,ParameterFitPolicy,DataAnalysisTools}（実需ごとに承認）。複数機能の一括実装はしない。

| 小段階 | 利用する基盤 | 検証 |
|---|---|---|
| RA11A 自律キャラクター | CharacterController、Motion Matching、Geometry/Graph、模倣+RL | unknown goal/obstacle、衝突、実速度、Action constraint、human controlへの移行 |
| RA11B ロボット/多脚（仮想のみ） | IK/Quaternion/RigidBody/Control、policy・trajectory optimization | 軌道誤差、関節範囲、安定、負荷条件、fallback。実機安全を保証しない |
| RA11C スポーツ・行動分析 | Voronoi/Graph、RL12A/B、時系列/模倣 | 時刻同期、軌道とstyle、幾何支配領域と実際の行動モデルの区別 |
| RA11D 異常検知・特徴分析 | 統計/回帰/3D PCA、追加の多次元特徴モデル | train/val/test、false-positive/negative、誤差、モデル説明、欠測 |
| RA11E 仮想センサー・推定 | RayCast/BVH/SDF、Kalman、ノイズ、追従 | ground truth、誤差・noise、time delay、計測条件。SLAMの不足は別設計 |

**完了条件:** 各用途独立の実験条件、比較baseline、評価指標、事前閾値、数値ログ、RavenLab結果表示。ゲーム内で利用するpolicyは失敗時に安全なneutral/ルールへ切替。商用・実機用途は別審査。

### RA12 — 自作学習の拡張（Adam・CNN）

**依存:** RA12AはRA04A、RA12BはRA12A。それぞれ別に承認を得る。GPUはRA09で扱う。

**RA12A Adamと学習処理の共通化**
- 対象: AI/Learning/{AdamOptimizer,TrainConfig,Trainer}、AI/IO/TrainingCheckpoint、AiModelTests。RA04AでAdamを実装済みの場合は、共通化だけを行う。
- TrainConfigでSGDとAdamを選べるようにする。Adamのm、v、更新回数をcheckpointに保存する。
- **テスト:** 手計算による1回と複数回の更新、外部実装との照合、中断と再開の一致、SGDの回帰。
- **完了条件:** 同じ課題で、SGDとAdamの損失、評価指標、時間を比較して記録する。SGDの結果は変わらない。

**RA12B 小さい画像のCNN（CPU）**
- 対象: AI/Numerics（高さ、幅、チャンネルを持つ形状）、AI/Model（畳み込み層、モデルの共通の窓口）、AI/Learning/Trainer、AI/Policy、Experiment/Contracts（観測の上限）、Experiment/Recording、AiModelTests、AiBackendTests。
- 現在の観測の上限は合計1,024次元で、記録の読み込みも同じ上限を使う。上限を上げるか、画像を別の型として持つかを、記録の大きさと読み込みの安全上限を含めて着手前に決める。
- 最初は小さい合成画像、畳み込み、ReLU、全結合だけとする。poolingなどは、必要性を確認してから追加する。
- TrainerとPolicyは、MLPとCNNの両方を扱える窓口へ変更する。モデルの保存とONNXの書き出しにも対応する。
- **テスト:** 手計算の畳み込み、中心差分による勾配、外部実装との照合、端の扱いと間隔、確保量の上限、MLPの回帰、以前のMLPモデルの読み込み。
- **完了条件:** 合成画像の分類または操作の課題で、学習に使っていないデータの指標が単純な基準を上回る。CPUの学習時間とメモリを記録し、GPUの必要性をRA09で判断できる。

## 6. マイルストーン依存・リリース目安

| ID | 目的 | 依存 | 成果 |
|---|---|---|---|
| RA00 | 実装基準 | RC00 | 対象API・fixture・評価仕様 |
| RA01 | ML数値 | RC01, RA00 | BatchMatrix/Policy契約 |
| RA02 | 小型学習器 | RA01, RC02A | CPU MLP + SGD + oracle test |
| RA02B | 操作と観測の拡張 | RA02, RC03 | 3択以上の操作、範囲のない観測 |
| RA03 | 模倣 | RA02B, RC03 | synthetic/許可入力のBC学習・評価 |
| RA04A | 保存 | RA03 | モデルとTraining Checkpoint |
| RA04C | ONNX書き出し | RA04A | Ravenの外で実行できるモデル |
| RA04B | Character MVP | RA04A, RC02B | 操作記録→学習→操作の実演 |
| RA05A/B | RL（離散→PG） | RA02, RA04A, RC03 | Q-learning、段階的actor/critic |
| RA06 | 探索・逆問題 | RC02A, RC03 | sweep/既存solver・制御比較 |
| RA07 | Muninn | RA04B, RC04 | Preview/Resume+branch評価 |
| RA08 | 時系列・Style | RA04, RA06, 必要なRA07 | 履歴特徴、補正、計画 |
| RA09 | 性能 | RA04A, RC03 | CPU profiling、Jobs、条件付きGPU |
| RA10A | SDK/CLI（必須） | RA04A, RC05 | 単独ビルド、C言語の窓口、CLI |
| RA10B | 外部モデル（任意） | RA04C, RA10A | 外部で学習したモデルの推論 |
| RA11 | 応用 | 該当RA/RL | 独立採用・有効性測定 |
| RA12A/B | 自作学習の拡張 | RA04A（BはRA12A） | Adam、小さい画像のCNN |

- 第一リリース: RA00〜04C（RA02Bを含む）。Raven内で人間操作を再現する機能を優先。
- 第二リリース: RA05A・RA06・RA07。共通環境、探索、再現・評価。RA05BのPPOは必要性から別承認。
- 第三以降: RA10Aは必須。RA08、RA09、RA10B、RA11、RA12は成果と利用頻度を見て選択。全機能完了を前提にMVPを遅らせない。GUI統合はRL14でread-only評価から始める。

## 7. 品質・テスト・運用

| 観点 | 検証条件（RA00で事前確定） |
|---|---|
| Shape/算術 | overflow/non-finite/empty/stride/aliasのテスト。float32/64比較、abs+rel。referenceは既存Math、小さな独立手計算 |
| Backprop | manual vs ReverseTape vs central difference、batch reduction、非微分点回避 |
| Dataset | schema/episode/branch leakage・true label・missing mask、Normalizer fit範囲、file parseのエラー・上限 |
| 学習 | fixed synthetic task、baseline/validation/held-out、学習停止・未収束、成功率と分散。本人の精度はデータ収集後判断 |
| 推論 | input schema、invalid model、非有限、action clamp、manual takeover、model publish |
| Replay | seed/state/model/scenario hash、tick、pre/post、Scene lifetime、MN06 Preview/Resume/Cancel・拒否 |
| Checkpoint | CPU uninterrupted vs resume、optimizer step/dataset cursor/shuffle/RNG、model loadとinference output |
| 性能 | 逐次CPU baseline、指定model/batch、p95・throughput・peak memory。例: 小型model 1 agent p95 1ms未満は暫定目標であり機材測定後確定 |
| Parallelism | 独立scratch、固定集約順、race、cancellation、RunHandle join、stale result、GPU upload/readback同期 |
| Regression | game input/Character/Motion Matching、Scene/Physics/Muninn、Editor、Math/JobGraph、既存Headless tests |

**コマンド候補（未実行）**
~~~powershell
./scripts/test-windows-math.ps1
./scripts/test-windows-control.ps1
./scripts/test-windows-jobs.ps1
./scripts/test-windows-scene-rewind.ps1 -Configuration Debug
./scripts/test-windows-scene-rewind.ps1 -Configuration Release
~~~

新設後: test-windows-raven-ai.ps1 / CPU-only AI test target / RavenAI inference fixture、Root.exe --test-character-velocity-control、--test-scene-game-rewind（既存入口）、新規 --ai-demo、--test-ai（提案）。Windows Debug/Release、必要なGPU実機検証。既存Linux scene rewind scriptは未解決symbolを許容する補助テストなので、CPU-only AIの配布要件には使用しない。変更に応じて最小build→関連tests→必要な全体build。MSBuild/VS toolset/C++23/CIの正確な条件はRC00で確認。

## 8. 主要リスクと設計上の判断

- NNを先に巨大化しない。小型モデルの数学的検証・dataset・環境が先。汎用NDArray/GPUの必要性は現場のshapeと測定から決める。
- 自動微分があっても物理が自動的に微分可能になるわけではない。衝突・接触・非滑らかな分岐はblack-box探索や手動導関数・学習済み近似を利用できるが、妥当性の検証が必要。
- 模倣が本質的に予測困難な観測欠落・行動の多様性を持つ場合は、目標/履歴/条件付きmodelを追加する。未知スタート位置の誤差増大をclosed-loopで判定する。
- Datasetの人間操作とモデル生成データを分離。学習データのリーク・feedback loop・プライバシー。Ravenの限定操作記録以外を収集しない。
- Muninnの状態は同一Scene短期復元であり、Training Checkpointや永続replayを兼ねない。Preview中に正式な学習データを追記しない。保存量monitor/GPUとの両立を約束しない。
- Thread・lifetime: Scene更新threadとmodel training threadは独立、model publishはimmutable、UIはsnapshotを読む。AI inference内にlong blocking IOを置かない。
- CPU vs GPUの精度/性能、外部SDKのライセンス/バージョン、VS toolsetの互換は未検証。初期はCPU fallback、optional backend、実機テスト。
- 実機ロボット・構造・交通・工学評価の専門用途は、物理モデルや現実データの妥当性・安全検証・認証を別に必要とする。

## 9. 参照ソース（固定SHA）

- [DenseMatrix.h](https://github.com/kou42/Raven/blob/35c86b54d302e6fd35d0f46a6b4eb81c55628196/Root/Root/Raven/Math/Numerical/LinearAlgebra/DenseMatrix.h)
- [Reverse/Tape.h](https://github.com/kou42/Raven/blob/35c86b54d302e6fd35d0f46a6b4eb81c55628196/Root/Root/Raven/Math/AutomaticDifferentiation/Reverse/Tape.h)
- [ReverseGradient.h](https://github.com/kou42/Raven/blob/35c86b54d302e6fd35d0f46a6b4eb81c55628196/Root/Root/Raven/Math/AutomaticDifferentiation/Reverse/ReverseGradient.h)
- [ReverseOperators.h](https://github.com/kou42/Raven/blob/35c86b54d302e6fd35d0f46a6b4eb81c55628196/Root/Root/Raven/Math/AutomaticDifferentiation/Reverse/ReverseOperators.h)
- [GradientOptimizer.h](https://github.com/kou42/Raven/blob/35c86b54d302e6fd35d0f46a6b4eb81c55628196/Root/Root/Raven/Math/Numerical/Optimization/GradientOptimizer.h)
- [DynamicLbfgs.h](https://github.com/kou42/Raven/blob/35c86b54d302e6fd35d0f46a6b4eb81c55628196/Root/Root/Raven/Math/Numerical/Optimization/DynamicLbfgs.h)
- [NelderMead.h](https://github.com/kou42/Raven/blob/35c86b54d302e6fd35d0f46a6b4eb81c55628196/Root/Root/Raven/Math/Numerical/Optimization/NelderMead.h)
- [PCA.h](https://github.com/kou42/Raven/blob/35c86b54d302e6fd35d0f46a6b4eb81c55628196/Root/Root/Raven/Math/Statistics/PCA.h)
- [Regression.h](https://github.com/kou42/Raven/blob/35c86b54d302e6fd35d0f46a6b4eb81c55628196/Root/Root/Raven/Math/Statistics/Regression.h)
- [RandomEngine.h](https://github.com/kou42/Raven/blob/35c86b54d302e6fd35d0f46a6b4eb81c55628196/Root/Root/Raven/Math/Random/RandomEngine.h)
- [TrajectoryOptimization.h](https://github.com/kou42/Raven/blob/35c86b54d302e6fd35d0f46a6b4eb81c55628196/Root/Root/Raven/Math/Control/TrajectoryOptimization.h)
- [JobGraphBuilder.h](https://github.com/kou42/Raven/blob/35c86b54d302e6fd35d0f46a6b4eb81c55628196/Root/Root/Raven/Core/Jobs/Graph/JobGraphBuilder.h)
- [JobGraphExecutor.h](https://github.com/kou42/Raven/blob/35c86b54d302e6fd35d0f46a6b4eb81c55628196/Root/Root/Raven/Core/Jobs/Graph/JobGraphExecutor.h)
- [Input.h](https://github.com/kou42/Raven/blob/35c86b54d302e6fd35d0f46a6b4eb81c55628196/Root/Root/Raven/Core/Input.h)
- [CharacterController.h](https://github.com/kou42/Raven/blob/35c86b54d302e6fd35d0f46a6b4eb81c55628196/Root/Root/Raven/Character/CharacterController.h#L34-L52)
- [CharacterControllerDemoLayer.cpp](https://github.com/kou42/Raven/blob/35c86b54d302e6fd35d0f46a6b4eb81c55628196/Root/Root/Raven/Character/Debug/CharacterControllerDemoLayer.cpp#L460-L590)
- [CharacterControllerDemoLocomotionRuntime.h](https://github.com/kou42/Raven/blob/35c86b54d302e6fd35d0f46a6b4eb81c55628196/Root/Root/Raven/Character/Debug/CharacterControllerDemoLocomotionRuntime.h)
- [CharacterMotionMatchingRuntimeDriver.h](https://github.com/kou42/Raven/blob/35c86b54d302e6fd35d0f46a6b4eb81c55628196/Root/Root/Raven/Animation/CharacterMotionMatchingRuntimeDriver.h)
- [Scene.cpp](https://github.com/kou42/Raven/blob/35c86b54d302e6fd35d0f46a6b4eb81c55628196/Root/Root/Raven/Scene/Scene.cpp#L339-L543)
- [SceneSnapshot.h](https://github.com/kou42/Raven/blob/35c86b54d302e6fd35d0f46a6b4eb81c55628196/Root/Root/Raven/Scene/SceneSnapshot.h)
- [SceneRewindParticipant.h](https://github.com/kou42/Raven/blob/35c86b54d302e6fd35d0f46a6b4eb81c55628196/Root/Root/Raven/Scene/SceneRewindParticipant.h)
- [SceneRewindHistory.cpp](https://github.com/kou42/Raven/blob/35c86b54d302e6fd35d0f46a6b4eb81c55628196/Root/Root/Raven/Scene/SceneRewindHistory.cpp)
- [RewindRavenPanel.cpp](https://github.com/kou42/Raven/blob/35c86b54d302e6fd35d0f46a6b4eb81c55628196/Root/Root/Raven/Editor/Panels/RewindRavenPanel.cpp)
- [Muninn roadmap](https://github.com/kou42/Raven/blob/35c86b54d302e6fd35d0f46a6b4eb81c55628196/roadmap/new/Raven_Muninn_Scene_Rewind_Roadmap.md)
- [JobGraph roadmap](https://github.com/kou42/Raven/blob/35c86b54d302e6fd35d0f46a6b4eb81c55628196/roadmap/new/Raven_JobGraph_Refactoring_Roadmap.md)

## 10. 次の行動

1. 共通RC00とRA00の基準確定を個別ゲートで進める。全実装の着手承認とは別。
2. RC01/RA01を実施後、RC02AとRA02で純CPU toyの学習/推論数値を確立。
3. RC03/RA03でrecorded demonstration→dataset→fit→評価を完成。
4. RA04A/Bでモデル保存とCharacterの操作模倣を実演。RA04CでONNXへ書き出す。
5. 自作学習は、RA12AのAdam、RA12BのCNN、RA09のGPUの順に、必要性を確認して進める。
6. RA07のMuninn連携とRL14の比較UIへ接続し、RA05/06以降は実験需要を見て選択。

- [x] RA00 / [x] RA01 / [x] RA02（閉ループの評価はRC02Aの後） / [x] RA02B / [ ] RA03 / [ ] RA04A / [ ] RA04B / [ ] RA04C
- [ ] RA05A / [ ] RA05B / [ ] RA06 / [ ] RA07 / [ ] RA08 / [ ] RA09 / [ ] RA10A / [ ] RA10B / [ ] RA11 / [ ] RA12A / [ ] RA12B

開始前に目的・差分対象・実行テスト・完了条件・既知リスク・既存APIとの依存を提示。承認後に最小差分で実装、structure.txt/filters更新、日本語commit・feature PR、テスト結果と未検証を報告し停止。

本書はRavenの既存コードを再利用する設計案であり、RA03以降が実装済み、人間の操作の学習性能が確認済み、任意のSceneがheadlessで動作可能という意味ではない。モデル構成、指標、メモリ予算、ファイル名/配置、学習方式は提案。独自実装と既存外部学習器の採用は段階ごとに再評価する。
