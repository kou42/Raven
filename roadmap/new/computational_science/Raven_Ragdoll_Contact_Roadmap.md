# 人型 Ragdoll の接触安定性

PR #582 の EI605 自由重力診断を対象とする。[RC00 Baseline](Raven_Ragdoll_Contact_RC00_Baseline.md)
に再現条件と計測結果を記録した。RC01〜RC06 は個別承認後に順番に実施し、各段階を PR にまとめる。
対象パスは Runtime が Root/Root/Raven 以下、試験が Root/Tests 以下。
各段階で変更対象を増分ビルドし、Debug / Release の RavenUIGPUTests で
--integration-asset-contact と --integration-asset-gravity を実行する。
失敗が残る段階では初回失敗 step と原因を前段と比較する。新規 C++ ファイルは structure.txt と
該当する Visual Studio の filters も確認する。

## RC01 接触と投影の寄与を分離する

EngineIntegrationAssetContactTests.cpp に単体カプセル、親子2体、実 Asset 7体の順で再現例を追加する。
重力と初期姿勢を固定し、投影の有無、motor の有無を独立に切り替える。
Box 上面を固定して厚さを 0.2 / 1 m に変え、Plane とも比較する。
Physics/Collision/CapsuleCollision.cpp の面選択、Physics/Solver/ContactSolver.cpp の補正量、
Physics/PhysicsWorld.cpp の候補ペアと接触点を調査用コピーで記録する。
step 10〜22 の姿勢を再入力し、接触候補の欠落、法線反転、投影による再貫入を別々に判定する。
床の側面・下面からの正当な接触も対照にする。完了条件は各現象の最小再現条件と反例を自動試験で固定し、
初回速度超過と接触後の加速を区別できること。形状変更時は床上面の高さを揃える。

## RC02 関節の位置補正を質量に応じて配分する

Physics/Ragdoll の RagdollPhysicsBridge と RagdollConstraintSolver を対象にする。
Scene の実際の BodyType と逆質量を同期時に取得し、関節のアンカー誤差を動的な親子に逆質量比で配分する。
静的・運動学的な側は補正対象外とし、両側固定なら除算を省く。回転補正にも固定条件を適用する。
登録解除・再生成後は古い参照を破棄する。既存の単独 Solver 呼び出しの既定値を検証する。
等質量、1対10、親固定、子固定、両側固定を試験し、固定側の姿勢不変、動的ペアの重心移動
1e−5 m 以下、アンカー誤差 0.05 m 以下を確認する。骨盤の手動復元が誤差を隠す可能性があるため、
復元前も測る。支持試験と自由重力の両方で最大補正量を比較する。

## RC03 関節アンカーの相対速度を解く

RagdollConstraintSolver、RagdollPhysicsBridge、Gltf/SkinnedRagdollRuntime を対象にする。
世界座標で各アンカーの速度 v + ω × r を求め、親子の差に対して逆質量と世界逆慣性を使い
等大逆向きのインパルスを適用する。固定軸と特異な有効質量は除外する。
motor と接触解決の結果を保持し、関節による速度差分だけを一度反映する。
位置補正量の dt 除算は深い貫入で過大な速度を生むため、速度拘束と位置拘束を別に測定する。
無重力・無接触・motor 無効の2体で相対速度の減少、線運動量の相対誤差 1e−5 以下、
静止時の速度増加なしを確認する。回転のみの初期条件と同一フレームの二重同期も試す。
既存の --test-ragdoll-joint-motor を実行し、角度制限と飽和の回帰を確認する。

## RC04 投影後に床接触を再評価する

PhysicsWorld、CapsuleCollision、ContactSolver、RagdollPhysicsBridge、SkinnedRagdollRuntime と
実 Asset 試験の処理順を揃える。RC01 の結果に応じて積分前後と投影前後のカプセル姿勢から
上面を横断する補正を検出する。回転を含む両端の移動を評価し、必要なら移動を分割する。
接触側に戻す補正を適用し、変更された剛体の候補を再取得する。関節と接触を有限回交互に解き、
許容誤差に達したら終了する。再解決で重力、motor、イベントを重複適用しない。
接触履歴はペアの消滅・再登録時に無効化する。側面、下面、床端、離脱後の再接触を試す。
完了条件は両 motor 条件で全1800 step の完全通過ゼロ、上面からの接触の逆向き補正ゼロ、
同期後の最大貫入 0.01 m 以下、アンカー誤差 0.05 m 以下。反復上限到達数と残差を記録し、
接触と関節の競合による振動を確認する。

## RC05 長時間回帰と性能測定

EngineIntegrationAssetContactTests.cpp と scripts/test-windows-engine-integration.ps1 を対象にする。
Debug / Release × 30 / 60 / 120 Hz × motor 有無 × 支持 / 自由重力の24条件を各30秒実行する。
目標切替は10秒単位。床接触の連続欠落、最大貫入、距離、速度、角速度、アンカー誤差、
非有限値、初回接触以降の最大速度と最終5秒の速度を記録する。60 Hz は既存判定も併記する。
全条件で RC04 の基準、有限値、距離 2 m 以下、最終5秒の速度 2 m/s 以下を確認する。
全期間の速度 2 m/s は初期落下だけで超えるため、判定変更は別途承認を得る。
Release で同一機器・同一入力を使い、計測出力を停止して各構成を1回予熱後に旧版と新版を交互に5回測る。
物理 Step と関節・同期を含む総時間の中央値と p95、接触数、反復数を記録する。
総時間の中央値が 10% を超えて増加した場合は内訳を調べる。旧版は床抜け後の接触が減るため、
初回接触から第20フレームまでの共通区間と全期間を別に比較する。

## RC06 採用判定

本計画、Baseline、Raven_Engine_Integration_Roadmap.md の §8.5 に最終結果と実装 SHA を記録する。
Debug / Release で scripts/test-windows-engine-integration.ps1 の EI06、test-windows-scene.ps1、
test-windows-gpu.ps1 を実行し、依存監査と差分確認を行う。実機で Idle / Walk 切替、
落下、接触、再生成を確認し、表示と物理姿勢を照合する。未実行の機器・条件を明記する。
RC05 の全条件と既存判定の合格、または承認済みの判定変更に基づく合格を採用条件とする。
未達の項目は再現手順とともに保留し、自由重力の採用可否を明示して PR を提出する。
