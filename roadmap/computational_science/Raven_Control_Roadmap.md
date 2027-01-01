# Raven Control Roadmap — Phase 6

2026-12-20 / CT00〜CT05 実施。ユーザーが CT00 の着手と CT01〜CT05 の一括実施を承認した。Advanced Candidates CTA00〜CTA07 の実施は §11〜12 を参照。
根拠は [Master Roadmap](Raven_Computational_Science_Roadmap.md) Phase 6、CS-S01・S02・S06、および [CS0 Baseline](Raven_Computational_Science_CS0_Baseline.md)。
数値契約と判定条件は [CT00 Baseline](Raven_Control_CT00_Baseline.md) を優先する。

## 0. 開始条件

| 依存 | 基準と扱い |
|---|---|
| CS0 | Master に CSV07 完了と記載 |
| Math の行列・積分 | 既存 Math/Numerical/ODE、DenseVector を独立参照実験で利用可能。最初のスカラー PID は行列求解を必要としない |
| Phase 3 | 拘束付き最適制御を採用する場合の依存。CT00〜05 は PID と速度追従に限定するため必須条件なし |
| Phase 5 | Master の順序はドメインの検証系が揃った順。Character の独立検証が可能なため Continuum の発展候補の完了を待たずに進める |

調査基準 master は `255d2950c54e4bce312e54672fdcc7c31f0dd0a1`。GitHub 上の公開ヘッダー・実装と構成表を確認した。ローカル checkout は基準より古いため、最新の実装結果の保証には使用しない。

## 1. Existing Assets

以下は Root/Root/Raven/ からの相対パス。

| 既存資産 | 確認内容 | 利用 |
|---|---|---|
| Math/MathInterpolation.h/.inl | `MoveTowards`、`Damp`、`SmoothDamp`。最大変化量、指数追従、臨界減衰を既に提供 | 応答比較。補間関数の API を維持 |
| Math/Numerical/ODE/ExplicitODE.h | `ExplicitEulerStep`、Heun 法等の固定次元積分 | テスト用の独立した連続時間モデルの積分候補 |
| Character/CharacterController.h/.cpp | Config の Walk/Run/Sprint = 1.8/5.5/8、Acceleration/Deceleration = 14/18。UpdateInternal L554〜627 は目標速度の組立と成分単位 MoveTowards、L629以降は向き・鉛直・衝突処理 | 最初の製品 Application。既存モードを既定とする |
| Animation/CharacterTrajectoryPredictor.cpp | L90〜176 で Config と現在速度を取得し、予測内で同型の加減速と更新後速度による位置積分を行う | 新モードの計算核と状態スナップショットを共有 |
| Character/CharacterControllerMovingPlatform.cpp | 移動床対応の更新入口 | CT03 で速度の基準と二重加算の有無を回帰検証 |
| Editor/EditorCamera.cpp | 入力許可と右ドラッグで直接位置を積分。回転・投影は Camera 固有 | 発展候補 |
| Physics/Ragdoll、Animation の遷移 | 既存拘束・状態遷移は Master に記載 | 発展候補、別途用途と安定性を調査 |

現状の水平速度追従は Kinematic Controller 内の速度更新であり、力・質量を用いる Rigid Body Solver とは契約が異なる。現在は加減速処理が Runtime と Predictor の双方に存在するため、新モードでは一つの計算核を利用する。性能や操作感の改善は比較結果を得てから判断する。

## 2. Foundation / 層と責務

- `Math/Control/PIDController.h + .inl`、namespace `Raven::math::control` にスカラーのテンプレート実装を置く。float/double に対応。Raven.Foundation 所属。状態・設定・結果を値型で定義。動的確保を行わず、呼出側が状態を所有する。
- Character の World XZ 速度、入力閾値、Dash、衝突、停止条件は Runtime の責務。計算核候補は `Character/CharacterHorizontalVelocityControl.h/.cpp`。Foundation は Character、Animation、Scene、Physics に依存しない。
- CharacterController は状態を保持し、Predictor は値コピーを取得して予測を進める。予測で Runtime の状態を変更しない。水平制御の結果は従来の向き・Capsule Cast・Step・Wall Slide・床処理へ流す。
- 既定の Character は従来の MoveTowards。CT03 で明示選択の P 速度追従を導入する。Foundation の PI/PD/PID の検証は独立した制御対象で行い、Kinematic Character に積分・微分を導入する判断は需要と結果に基づく。
- Application の対象は一つ（Character 水平速度）。Camera、Ragdoll、MPC は Advanced Candidates。

データフロー

```mermaid
flowchart LR
    I[入力とGameplay設定] --> R[目標World XZ速度]
    R --> C[水平速度制御核]
    V[現在の水平速度] --> C
    C --> U[更新後速度]
    U --> M[既存位置・衝突処理]
    M --> V
    S[現在速度・設定の値コピー] --> P[Trajectory Predictor]
    P --> C
```

## 3. Application

独立した1自由度の速度モデルで P/PI/PD/PID をまず評価する。Character に対しては既存の加減速制限を成分単位で維持し、P 制御を選択できる形でステップ、解放、方向変更、同じ時間刻みでの予測を比較する。既定設定・既存 UI・既存保存形式に依存する呼出元を CT03 開始時に全検索する。新設定の公開境界は Baseline §5 を参照。

## 4. 実装順序と作業範囲

| ID | 目的と対象ファイル（予定） | ビルド・テスト | 完了・リスク |
|---|---|---|---|
| CT00 | 本書、CT00 Baseline | 文書照合、リンク・差分確認 | API、式、閾値、Application のレビュー。現時点の数値結果は未検証 |
| CT01 | Math/Control/PIDController.h/.inl、Root/Tests/ControlPIDTests.cpp、scripts/test-windows-control.ps1、Raven.Foundation.Items.props/.vcxproj.filters、structure.txt | MSVC x64 Debug/Release の単体試験、既存 MathInterpolation 関連回帰 | P/PI/PD/PID、入力・リセット・原子的更新。差分微分の過渡応答 |
| CT02 | 同 Controller・Tests・script に飽和、conditional integration、無効入力・刻み・外乱の試験を追加 | CT01 の再実行と Baseline §6 の閉ループ実験 | 飽和解除、欠測時維持、収束、有限性。離散安定性の適用範囲 |
| CT03 | CharacterHorizontalVelocityControl.h/.cpp、CharacterController.h/.cpp、Animation/CharacterTrajectoryPredictor.cpp、Root/Tests/CharacterVelocityControlTests.cpp、必要な既存 Character/Animation テスト、Raven.Runtime.Items.props/.vcxproj.filters、structure.txt、control script | x64 Debug/Release、既存 Character/Animation 回帰、自由空間の予測一致 | 既定挙動、P モード、Override/Dash、床・衝突、予測。設定の保存・実行順を要調査 |
| CT04 | Root/Tests/ControlBenchmarks.cpp（必要性がある場合）、control script、計測記録 | 固定入力・構成の計測、関連回帰と Editor/Runtime 実機確認 | 追従・飽和・速度予測の記録、割当と時間。操作感は未測定の場合に明記 |
| CT05 | 本書の実施記録、Master の進捗、必要な計測文書 | x64 Debug/Release の変更対象と依存先、関連回帰、include 解析、プロジェクト登録照合 | CS-S06 の記録、採用範囲の完了判定、残課題・未検証事項 |

ファイル候補の最終確定は各開始承認前に行う。新規 Raven 配下ファイルは Items.props・filters・structure.txt に同じ変更で登録し、実際の配置と照合する。既存構成を使ったインクリメンタルビルドを優先する。

## 5. Verification

Baseline §6 の固定条件で実験する。P の解析的な離散応答、PI/PID の独立スカラー recurrence、外乱応答、不変量、30/60/120 Hz の比較、実際の飽和値を照合する。独立した連続時間参照の誤差と離散 recurrence の実装精度を別々に報告する。Character は旧モードを基準 SHA の入力・状態列に照合し、新モードは同一刻みの自由空間における予測を実測する。衝突の予測精度は対象環境の制約を記録する。

計測は固定 SHA、compiler、構成、コマンド、入力、サンプル数・時間単位、誤差・出力飽和量、時間、動的確保を記録する。失敗時は閾値を変更する前に原因を特定し、変更が必要なら理由と再承認を得る。

## 6. Advanced Candidates

CTA00 の詳細計画は §11、[CTA00 Baseline](Raven_Control_CTA00_Baseline.md) を参照。CTA01〜CTA07 は個別承認後に実施する。

| ID | 候補 | 実施の根拠 |
|---|---|---|
| CTA01 | 状態空間、離散化と安定性 | 多状態モデルの実需要。Math の行列分解・指数計算の再利用可否を確認 |
| CTA02 | LQR | 可制御性、コスト、Riccati 方程式の参照・検証条件 |
| CTA03 | Kalman Filter | 欠測・観測ノイズが実際にある対象、可観測性、共分散の PSD |
| CTA04 | SO(3)/Quaternion 制御 | 回転対象、短い方の回転、座標系、角速度の単位と特異点 |
| CTA05 | Joint/Ragdoll | 慣性、Physics の実時間積分・拘束との整合、トルク飽和 |
| CTA06 | iLQR/DDP | 非線形モデルと目的関数、Phase 3 の最適化、負曲率対応 |
| CTA07 | MPC | 具体的な拘束、horizon、実時間予算、Phase 3 の求解結果と失敗時契約 |

Anti-windup の conditional integration は CT02 の Foundation に含める。代替法（back-calculation、tracking、微分フィルタ）の採用は実験結果と用途から判断する。

## 7. Completion Criteria

CT00〜CT05 の承認済み Foundation と Character Application を完了し、Baseline の必須試験、関連既存回帰、MSVC x64 Debug/Release、依存解析、記録を揃える。未実行構成と実機確認の有無を明示する。Advanced Candidates の全実装は Phase 6 の条件に含めない。

## 8. CT00 Record

2026-12-20 CT00 の着手をユーザーが承認。設計文書のみ。対象・API・検証閾値を PR レビューで確認する。製品コード、プロジェクト構成、Runtime 挙動のビルド・テストは本マイルストーンでは未実施。CT01 の開始には個別承認が必要。


## 9. CT01〜CT04 実施記録（2026-12-20）

CT00 は PR #568 でレビュー後、master `39b23da82cde9168f000f96a3c7fcc5ea04c3a60` にマージした。ユーザーは CT01〜CT05 を一括承認し、今回の個別開始承認を省略するよう指示した。実装コミットは `a0b257088903a4c1821e5c3b62579813678e67c1`、最終検証コードは `b9ea20d41b69121bd1a5c06bd09c37194a570702`。

### CT01 / CT02 — PID 制御器

- Math/Control/PIDController.h/.inl に Config、State、Status、StepResult、StepPID、ResetPID を追加。float/double の値型、観測微分、積分寄与、有限値検証、成功時のみ状態 commit、conditional integration、明示的な欠測入力を実装した。
- Ki=0 の場合に積分値を0にし、未使用ゲインの中間演算を省略する。欠測と h=0 は数値出力0、状態保持を返す。
- ControlPIDTests は P・PI・PD・PID の recurrence、独立状態コピー、設定・状態・入力不正、overflow、上下飽和、解除、外乱応答、可変刻みを float/double で検証した。
- CT01 と CT02 は最終契約を一つの実装コミットで収録した（承認済み範囲）。

### CT03 — Character

- CharacterHorizontalVelocityControl は World XZ の成分単位の更新を担当し、Proportional モードで Foundation の P 制御を使用する。上限に達した加速度を積分した結果は目標速度を越えない区間に制限する。
- CharacterControllerConfig の末尾に VelocityMode（既定 LegacyMoveTowards）と HorizontalVelocityGain（既定 8/s）を追加。利用側は Config を渡す既存コンストラクタまたは SetConfig で選択できる。公開名は Baseline の候補から VelocityMode に確定した。
- Runtime の従来の MoveTowards 式は共通核内へ移動した。既存 Predictor の Legacy 計算は演算順による丸め差を避けるため維持した。Proportional では同一の核を使用する。
- Dash の更新を値コピー上で行い、速度制御が失敗したときに Dash の時間・入力履歴だけが進まないようにした。Override は従来の優先順で適用する。
- Config の型名と呼出元を Root 全体で検索した。CharacterControllerConfig を直接保存する Data/Scene/Editor の経路は確認できなかった。Demo の既存 Config 参照、値コピー、設定呼出元は既定値で互換性を維持する。GUI の設定項目は追加していない。
- CharacterVelocityControlTests と Root.exe の CharacterVelocityControlSelfTests を追加した。後者は既定・P モードの自由空間の予測、即時 Override、Dash、Ragdoll 復帰、P モードの壁と移動床の経路を通る。構成登録は Foundation、Runtime、Root の既存所有先に合わせた。

### CT04 — 検証・計測

実行コマンド（MSVC x64、/fp:precise、Release /O2、Debug /Od）

```powershell
& scripts/test-windows-control.ps1 -Configuration Debug
& scripts/test-windows-control.ps1 -Configuration Release
```

| 試験 | Debug | Release |
|---|---|---|
| ControlPIDTests（float/double） | failures=0 | failures=0 |
| CharacterVelocityControlTests | failures=0 | failures=0 |
| MathStage2Tests（既存、assert 有効） | 通過 | 通過 |
| ControlBenchmarks | 通過 | 通過 |

MSVC 14.44.35207、Intel Core i9-10900K 3.70GHz。ウォームアップ1万 step、10万 step を5回、中央値。固定の30 step ごとの目標 ±5.5 m/s、h=1/60、rate=14。P と Legacy の Character 経路は2軸を更新する。最終計測は全体ビルド終了後、Debug と Release を順に実行した。同一マシンでの今回の計測値として扱う。

| 経路 | Debug ns/step | Release ns/step | 通常の operator new 呼出数 |
|---|---:|---:|---:|
| PID P（1軸） | 133.484 | 22.094 | 0 |
| Character P（2軸） | 375.881 | 56.646 | 0 |
| Legacy（2軸） | 64.775 | 8.947 | 0 |

P モードは 5.5 m/s へのステップ入力、初期速度0、gain=8、rate=14、3秒。10–90%立上り、±2%整定時間、終端偏差の実測。

| Hz | 立上り s | 整定 s | 最大超過 m/s | 終端偏差 m/s | 飽和 step |
|---:|---:|---:|---:|---:|---:|
| 30 | 0.333333 | 0.566667 | 0 | 4.76837e-7 | 9 |
| 60 | 0.366667 | 0.600000 | 0 | 1.43051e-6 | 17 |
| 120 | 0.366667 | 0.608333 | 0 | 3.33786e-6 | 33 |

ログは artifacts/control/{Debug,Release}/build.log、tests.log に出力した。MathStage2Tests の Release 実行では /DNDEBUG を除いたうえで /UNDEBUG を指定し、既存 assert を有効とした。最終の単体・計測ビルドに警告はなかった。

## 10. CT05 依存確認

```powershell
python scripts/audit-cs0-includes.py --commit b9ea20d41b69121bd1a5c06bd09c37194a570702 --report artifacts/control/ct05-include-audit.md --json artifacts/control/ct05-include-audit.json
```

対象1549ファイル・include 7166件。登録なし0、対応ファイルのない登録0、Math→Physics 0、Foundation→Runtime include/ProjectReference 0、ProjectReference 循環0。Raven 配下の追加6ファイルを structure.txt と各 Items.props / filters に登録した。


### CT05 ビルド・実行

MSVC x64 Debug/Release の Root.sln（Foundation、Runtime、依存先と Root）をインクリメンタルで再ビルドし、終了コード0を確認した。初回 Debug ログには既存 AstroWorldSelfTests.cpp の C4244 と既存リンク構成の LNK4098（ログ重複を含め20件）が出た。変更ファイルからの警告はなかった。最終インクリメンタルビルドは両構成とも警告0件。既存警告の修正は対象外とする。

```powershell
& scripts/build-windows.ps1 -Configuration Debug -SkipBootstrap
& scripts/build-windows.ps1 -Configuration Release -SkipBootstrap
& Root/x64/Debug/Root.exe --test-character-velocity-control
& Root/x64/Release/Root.exe --test-character-velocity-control
& Root/x64/Debug/Root.exe --test-scene-simulation CharacterCapsule
& Root/x64/Debug/Root.exe --test-scene-simulation MovingPlatform
& Root/x64/Debug/Root.exe --test-scene-simulation RagdollRecovery
& Root/x64/Debug/Root.exe --test-scene-simulation CharacterLocomotion
& Root/x64/Debug/Root.exe --test-scene-simulation BlendTree
```

| 検証 | 結果 |
|---|---|
| Debug Character velocity control self-tests | 通過。既定/P の自由空間・軌道予測、Override、Dash、回復、壁、移動床、P の非有限入力を検査。追加で既存の Ceiling、GroundQuery、CrushReaction を実行 |
| Release 同 SelfTests | 通過。新規試験は明示的な失敗判定を用いる |
| Debug 既存回帰（CharacterCapsule、MovingPlatform、RagdollRecovery、CharacterLocomotion、BlendTree） | 5 グループすべて終了コード0 |
| include 依存・構成登録 | 通過。既存 HandlePool/WeakHandle のファイル循環1件は今回の対象外 |

Debug の既存 assert ベース回帰は Debug で実行した。GUI Demo の操作感・GPU 実機は未検証。P モードはプログラムによる Config 選択で検証した。Predictor は一定入力・自由空間の一致を検証し、衝突や移動床の未来予測はモデルの対象外。Foundation の PI/PID を Character へ導入する場合は壁との接触時の積分対策・状態リセットを別途設計する。現時点で CTA01〜CTA07 は未着手。

### 完了判定

CT00〜CT05 の Foundation と Character Application の採用範囲を実施した。各構成の数値検証、全体ビルド、実行可能な関連回帰、構成登録・依存解析を確認した。上記の未検証事項と発展項目を明記し、Phase 6 の作業ブランチをレビューに提出する。


## 11. CTA00 — Advanced Control 詳細実装計画

2026-12-20、ユーザーが CTA00（文書作成・PR）を承認。調査基準は master `7d670df23089111e5d05f23e2f7818f75aa6a667`（PR #569 マージ後）。CT00〜CT05 の検証結果は §9〜10。新規 API・数値契約・固定 fixture・合格閾値の確定設計は [CTA00 Baseline](Raven_Control_CTA00_Baseline.md) を優先する。

### 11.1 実施の根拠と依存

Phase 6 の結果では Character の P モードは30/60/120 Hz で規定の追従と予測一致を確認した。多状態モデル・推定・回転の制御・目標関節追従・非線形軌道・入力拘束を次の個別 Application で扱う。既存の状態空間/LQR/Kalman/iLQR/DDP/MPC の製品実装は基準 checkout の名前検索で確認できなかった。Math には固定密行列、LU/Cholesky/SVD、AD、ODE、SO(3) Exp/Log がある。Phase 3 の無制約最適化も利用できる。新しい制御分野の契約だけを追加する。

| ID | 必須依存 | Foundation | Application |
|---|---|---|---|
| CTA01 | Math dense、SVD、ODE | 連続/離散モデル、ZOH、可制御/可観測ランク、離散安定証明 | 二重積分・decay・回転の解析モデル |
| CTA02 | CTA01 | 有限/無限時間 Discrete LQR、Riccati 残差 | 二重積分の位置速度追従、PDとの費用比較 |
| CTA03 | CTA01 | Linear Kalman、Joseph 共分散、欠測 | 雑音下での位置・速度推定 |
| CTA04 | Math Lie/Quaternion | SO(3) 姿勢誤差、World torque PD、ノルム飽和 | 単一軸の慣性モデルと姿勢追従 |
| CTA05 | CTA04、Physics/Ragdoll | Joint motor、親子の相対姿勢・トルク、固定 step 接続 | 1Body、2Body1Joint、3Body2Joint、Animation 目標 |
| CTA06 | CTA01/CTA02、既存 AD・Phase 3 | iLQR と DDP backward pass、globalization、workspace | 線形二次参照、非線形 Pendulum・Swing-up |
| CTA07 | CTA01/CTA02、Phase 3 | 入力箱制約の Linear MPC、projected gradient、warm start | 入力制限付き二重積分・receding horizon |

```mermaid
flowchart TD
    CT[CT00〜CT05] --> A[CTA01 State Space]
    A --> B[CTA02 LQR]
    A --> C[CTA03 Kalman]
    CT --> D[CTA04 SO3 PD]
    D --> E[CTA05 Joint Motor]
    B --> F[CTA06 iLQR / DDP]
    B --> G[CTA07 Linear MPC]
```

CTA03 と CTA04 は他の必須依存が揃えば独立に進められる。CTA06/CTA07 は Phase 3 の設計を再利用する。CTA07 の MVP に CTA06 の非線形 dynamics や CTA03 の推定器統合は要求しない。各 milestone の開始時に承認を得る。

### 11.2 対象ファイル・ビルド・完了ゲート

パスは特記を除き Root/Root/Raven/ 配下。以下は承認に向けた候補ファイルであり、各開始時に対象・既存 API の依存先と test command を再照合する。

| ID | 対象ファイル（予定） | 検証・完了条件 | 既知リスク |
|---|---|---|---|
| CTA00 | 本書、Raven_Control_CTA00_Baseline.md | 文書・仕様・数値 fixture・PR 差分 | 実装、ビルド、数値精度、性能は未検証 |
| CTA01 | Math/Control/StateSpace.h/.inl、StateSpaceDiscretization.h/.inl、StateSpaceAnalysis.h/.inl、Root/Tests/ControlStateSpaceTests.cpp | Baseline §2、ZOH 解析・分割整合、SVD rank、Lyapunov 残差と SPD、不正入力 | Matrix exponential の大入力・非正規性、N² Lyapunov solve、境界安定性の判定不能 |
| CTA02 | Math/Control/DiscreteLQR.h/.inl、Root/Tests/ControlLQRTests.cpp | §3、スカラー DARE、有限 LQR 独立凝縮解、閉ループ安定確認、PD 比較 | Riccati の非収束、PSD/SPD、悪条件、rank と安定化可能性の区別 |
| CTA03 | Math/Control/KalmanFilter.h/.inl、Root/Tests/ControlKalmanTests.cpp | §4、スカラー更新、固定 seed 雑音、欠測、共分散の対称/PSD、評価失敗 | Q/R tuning、innovation の特異・観測時刻、浮動小数点差 |
| CTA04 | Math/Control/OrientationController.h/.inl、Root/Tests/ControlOrientationTests.cpp | §5、Quaternion 符号/半回転/frame、飽和、単一軸応答 | πの枝、World/Body 変換、ゲインと実慣性 |
| CTA05 | Physics/Ragdoll/RagdollJointMotor.h/.cpp、RagdollPhysicsBridge.h/.cpp、Gltf/SkinnedRagdollRuntime.h/.cpp と実 Step 呼出元（調査後確定）、Character/Animation 既存呼出確認、Root/Root/Raven/Physics/Ragdoll/Tests/RagdollJointMotorSelfTests.h/.cpp、Root/Root/main.cpp の headless test 入口 | §6、1/2/3 Body、反作用、限界、固定 step、Animation 目標、既定回帰 | Physics Step の同期箇所、投影によるエネルギー/角運動量変化、Entity Lifetime、資産固有 frame |
| CTA06 | Math/Control/TrajectoryOptimizationTypes.h/.inl、ILQR.h/.inl、DDP.h/.inl（後退 pass の共通計算は最小範囲で共有）、Root/Tests/ControlTrajectoryOptimizationTests.cpp | §7、有限 LQR 一致、AD/差分、iLQR/DDP pendulum、正則化、目的減少、失敗時の有限軌道、計測 | Swing-up の局所解、悪条件、非凸 Q_uu、導関数失敗、horizon メモリ |
| CTA07 | Math/Control/LinearMPC.h/.inl、Root/Tests/ControlMPCTests.cpp、Root/Tests/ControlAdvancedBenchmarks.cpp | §8、無拘束 LQR・小 active-set 参照、箱制約/KKT、warm/fallback、閉ループ・時間計測 | 反復上限、scaling、終端コスト、モデル誤差、入力制約と状態安全性の区別 |

Math milestone は既存 `scripts/test-windows-control.ps1` を延長し関連既存 Math/PID/Character 回帰を追加。CTA05 は既存の Root.exe SelfTest・Ragdoll/Physics/Animation 回帰を利用。全 milestone の変更対象 Foundation/Runtime と依存先は MSVC x64 Debug/Release incremental build、include audit、構成登録を照合する（Baseline §9）。製品コードの追加・移動を伴う場合のみ structure.txt を更新し、Raven 管理ファイルは対応する Items.props / vcxproj.filters に同コミットで登録。

### 11.3 層と API の境界

- Math/Control は固定次元 state・input・observation と reusable workspace を持つ制御アルゴリズムのみ。Physics/Character/Animation/Scene への依存は作らない。
- LQR と Kalman は CTA01 の離散モデルを共用する。求解・共分散計算では既存 LU/Cholesky/SVD を再利用し、明示逆行列を避ける。
- CTA05 は RagdollPhysicsBridge の Entity binding と既存 Solver の制限を利用し、固定 Step 前の torque、Step 後の projection と骨同期の順を維持。目標設定と幾何制限、体積・慣性、Animation の資産情報は Runtime 側が所有する。
- CTA06 は iLQR と DDP を独立に検証し、共通の rollout・費用・状態/Workspace と既存 AD を利用する。CTA07 は線形モデルの入力箱制約を扱い、既存 unconstrained optimizer を generic constrained QP として置き換えない。
- API・数値閾値、失敗時の状態更新、適用条件は Baseline 各節に記載する。新規の API を既存 PID の状態/結果型に強制統合しない。

### 11.4 今回の発展計画の完了条件

CTA01〜CTA07 の承認済み Foundation/Application が Baseline の合格条件を満たし、対象コード・テスト・計測・未検証事項・PR の記録が揃った時点で Advanced Control の採用範囲を完了と判定する。CTA00 は設計文書 PR の完了であり、実装・動作の成功を意味しない。各 milestone の完了時に実際の基準 SHA、回帰、数値誤差、性能、差分対象を §11 以降に追記する。

別の需要候補は、一般非対称固有値、連続時間 CARE、EKF/UKF、各種観測ノイズ外れ値処理、SO(3) 幾何学的最適制御、汎用 coupled articulation、状態/出力の硬い制約、nonlinear MPC、Kalman との統合である。これらは具体的な利用先・契約・試験を得てから別途判断する。


## 12. CTA01〜CTA07 実施記録

CTA00 の PR #570 をレビュー後に master `95880c0973d9d80100363c3eb6cdb9373e89e96d` へマージ。ユーザーは CTA01〜CTA07 を一括承認し、今回のマイルストーン開始承認を省略するよう指示した。製品コード・主要試験のコミットは `bb8a7f20d8b939ba4fdc18f9ad58455294753ad1`。最終の単体試験には float 小次元回帰も追加した。

### 12.1 実装範囲と設計の確定

| ID | 実装・対象 | 設計・検証結果 |
|---|---|---|
| CTA01 | Math/Control/StateSpace.h/.inl | 連続/離散型、状態評価/観測、Euler、ZOH（拡大行列の指数）、SVD rank、離散 Lyapunov 証明。式・解析参照・非正規系・単位円境界・overflow の検証成功 |
| CTA02 | DiscreteLQR.h/.inl | 有限/無限 Riccati、Cholesky 求解、閉ループ証明、残差・反復数。黄金比のスカラー DARE、有限 horizon の独立凝縮線形系との入力一致、二重積分閉ループ、不可安定化・無効 R・上限を検証 |
| CTA03 | KalmanFilter.h/.inl | predict/correct、Joseph 共分散、Cholesky による innovation、NIS、欠測。Pcg32(20261220,42) の200サンプル固定雑音（51〜60欠測）で推定精度・共分散契約を確認 |
| CTA04 | OrientationController.h/.inl | Body→World の姿勢、World 角速度・トルク、SO3Log による最短回転誤差、ノルム飽和。符号、半回転、frame 変換、異常Quaternionと実剛体応答を検証 |
| CTA05 | Physics/Ragdoll/RagdollJointMotor.h/.cpp、PhysicsWorld::AddTorquePair、Gltf/SkinnedRagdollRuntime の ApplyJointMotorForStep | ReferenceRelativeRotation と Swing/Twist 制限、目標Animation Poseのローカル回転積、親子の反対向きトルク。両 Body の蓄積条件を先に検査し、片側だけにトルクが残ることを防ぐ。既定無効。固定 Step 前の opt-in 呼出を利用側が担い、既存 Step 後の Projection/同期順を利用 |
| CTA06 | TrajectoryOptimization.h/.inl | TrajectoryMethod::ILQR/DDP の共通 rollout、後退法、正則化、line search、真の adjoint 勾配、再利用Workspace。解析/AD/有限差分、有限 LQR 一致、Pendulum 局所・Swing-up を検証 |
| CTA07 | LinearMPC.h/.inl | 線形入力箱制約、projected gradient、backtracking、KKT 残差、warm start、feasible/iteration limit の区別・無効入力時に前回解保持。スカラー active-set 解、無拘束 LQR 一致、200ステップ追従、制約変更、性能と割当を検証 |

StateSpace の離散化・解析を同じヘッダーにまとめた。iLQR/DDP は計算の重複を避け TrajectoryOptimization の明示 enum で選択する。新規型は Raven.Foundation、RagdollJointMotor は Raven.Runtime、実行時SelfTestは Root プロジェクトに登録した。数値試験は ControlAdvancedTests.cpp に集約し、性能試験は ControlAdvancedBenchmarks.cpp として既存 control script に追加した。

CTA05 は既存 AddTorque が条件により黙って適用を見送ることを確認したため、PhysicsWorld に両側を事前検証する AddTorquePair を追加した。既存 AddTorque は維持し、Scene に Entity が生存する間だけ Component を借用する。SkinnedRagdollRuntime には Animation Pose/明示 JointMotorTarget の固定 Step 前入口を用意した。

### 12.2 ビルドと回帰

MSVC 14.44.35207 x64、/fp:precise、Debug /Od、Release /O2（Intel Core i9-10900K）。最終 Root.sln Debug/Release とも終了コード0、最終インクリメンタル警告0。作業途中の型・リンクエラーは修正済み。途中の Debug LNK4098 は既存リンク構成に由来し、最終確認では0件だった。

```powershell
& scripts/build-windows.ps1 -Configuration Debug -SkipBootstrap
& scripts/build-windows.ps1 -Configuration Release -SkipBootstrap
& scripts/test-windows-control.ps1 -Configuration Debug
& scripts/test-windows-control.ps1 -Configuration Release
& Root/x64/Debug/Root.exe --test-ragdoll-joint-motor
& Root/x64/Release/Root.exe --test-ragdoll-joint-motor
& Root/x64/Debug/Root.exe --test-character-velocity-control
& Root/x64/Release/Root.exe --test-character-velocity-control
& Root/x64/Debug/Root.exe --test-scene-simulation CharacterCapsule
& Root/x64/Debug/Root.exe --test-scene-simulation MovingPlatform
& Root/x64/Debug/Root.exe --test-scene-simulation RagdollRecovery
& Root/x64/Debug/Root.exe --test-scene-simulation CharacterLocomotion
& Root/x64/Debug/Root.exe --test-scene-simulation BlendTree
& Root/x64/Debug/Root.exe --test-rigid-body-mass-properties-regression
& Root/x64/Debug/Root.exe --test-physics-collision
```

| 検証 | Debug | Release |
|---|---|---|
| ControlPIDTests / CharacterVelocityControlTests | 通過 | 通過 |
| MathStage2Tests（assert 有効） | 通過 | 通過 |
| ControlAdvancedTests（double と float 小次元 smoke） | failures=0 | failures=0 |
| ControlAdvancedBenchmarks | 通過 | 通過 |
| RagdollJointMotorSelfTests / CharacterVelocityControlSelfTests | 通過 | 通過 |
| 既存 CharacterCapsule、MovingPlatform、RagdollRecovery、CharacterLocomotion、BlendTree | 5グループ通過 | assert ベースのため Debug を使用 |
| 既存 Ragdoll/Mass properties と Fluid coupling、Physics collision | 通過 | assert ベースのため Debug を使用 |

### 12.3 実測結果

CTA03 の雑音・欠測実験（Baseline §4）

| 項目 | RMSE |
|---|---:|
| 生の位置観測 | 0.224817 m |
| Kalman 推定位置 | 0.0911227 m |
| 推定速度（k≥50） | 0.0596278 m/s |

CTA04/CTA05 の Physics 把持なし、3秒の応答。単一球の慣性は0.1、capsule 関節の有効慣性0.005。単体 120/240 Hz と関節・チェーンの定めた閾値を満たした。

| ケース | 終端角度誤差 rad | 終端角速度 rad/s |
|---|---:|---:|
| 1Body 30 Hz | 0.000141260 | 0.000431684 |
| 1Body 60 Hz | 8.88363e-5 | 0.000288094 |
| 1Body 120 Hz | 6.47406e-5 | 0.000219845 |
| 1Body 240 Hz | 5.32634e-5 | 0.000186678 |
| 2Body Joint 120 Hz | 6.47447e-5 | 0.000219858 |
| 3Body 2Joint | 0.00299786（最大） | 計測対象外 |

3Body 最大 anchor 誤差0m、親子動的 Body の反作用トルク和は許容差内。限界外目標 .8 rad を既存の ±.5 rad に制限し、無効/未バインド入口からはトルクを追加しない。

CTA06 の120step Swing-up（初期費用2456.275807、Baseline の seed、h=.05）

| 手法 | 最終費用 | 反復 | 勾配∞ノルム | Rollout | Dynamics/Cost 導関数評価 |
|---|---:|---:|---:|---:|---:|
| iLQR | 594.517 | 9 | 1.97467e-9 | 10 | 1200 |
| DDP | 594.517 | 49 | 5.96122e-9 | 42 | 6000 |

両方式で有限 LQR の入力列一致、局所 Pendulum 収束と Swing-up 終端条件を通過。DDP の反復数は今回の fixture では iLQR より多い。

CTA07 の入力制限付き200step 閉ループは position=2.22455e-8 m、velocity=1.09919e-8 m/s、最大反復140、全 step 成功・箱制約違反なし。固定状態 [2,0] を再求解する warm 500回（100×5 相当、ウォームアップ3回）の Release 計測。

| Horizon | 中央値 ms | p95 ms | 最大 ms | 最大反復 | 最大 projected residual | 通常の new 回数 | 動的 workspace容量 B |
|---:|---:|---:|---:|---:|---:|---:|---:|
| 10 | 0.0078 | 0.0078 | 0.0170 | 16 | 9.28081e-7 | 0 | 672 |
| 20 | 0.0137 | 0.0138 | 0.0193 | 15 | 6.34545e-7 | 0 | 1312 |
| 40 | 0.4723 | 0.5588 | 0.5929 | 121 | 9.53536e-7 | 0 | 2592 |

同じ計測の Debug 中央値は 0.1672 / 0.3031 / 11.433 ms（H=10/20/40）、通常の new 回数0。最初の Debug 計測では std::vector の一時コンテナによる debug iterator proxy 割当が1 solveにつき2回あった。workspace の予約済みベクターをそのまま使うよう修正し、両構成で0を確認した。計測値はこの CPU、fixture、構成の結果。一般的な実時間制約保証や任意の拘束問題への適用性は意味しない。

### 12.4 構成・依存確認

```powershell
python scripts/audit-cs0-includes.py --commit bb8a7f20d8b939ba4fdc18f9ad58455294753ad1 --report artifacts/control/cta07-include-audit.md --json artifacts/control/cta07-include-audit.json
```

対象1565ファイル・include 7199件。登録なし0、対応するファイルのない登録0、Math→Physics 0、Foundation→Runtime include/ProjectReference 0、ProjectReference 循環0。既存 HandlePool/WeakHandle のファイル循環1件は今回の対象外。Raven 配下追加16ファイルは structure.txt と正しい Items.props・filters に登録した。

### 12.5 残る検証の境界

製品の7分野の実装、上記の数値・CPU Runtime 検証と両構成ビルドを実施した。CTA05 の GUI 人型 Asset の実機追従・接触中の安定性、実キャラクターにおけるゲイン調整、GPU は未検証。Animation の目標相対姿勢は合成 SkeletonPose と実 Scene Body で確認し、SkinnedRagdollRuntime の opt-in 入口は製品ビルドで確認。既存 Demo に自動有効化する処理は追加していない。CTA06 の全 callback 異常組合せ・非凸四次関数の専用試験や float の全 horizon 比較は未実施。CTA07 の H=3 の箱制約参照は独立した全 active-set 列挙の代わりに、全下限活性解の解析的勾配と厳密凸性から KKT 最適性を照合した。新規 Math は小規模固定次元の CPU 制御。一般の QP、状態拘束、nonlinear MPC、EKF/UKF、最適制御の製品ワークロードへの導入は別の発展候補とする。
