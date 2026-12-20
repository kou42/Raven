# Raven Control Roadmap — Phase 6

2026-12-20 / CT00 設計。ユーザーが CT00（文書のみ）の開始を承認済み。CT01 以降はマイルストーンごとに開始承認を得る。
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

個別承認後に需要・既存コード・検証方式を再評価する。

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
