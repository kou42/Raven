---
schema_version: 1
id: character-controller-separation-ccs00-baseline
title: "Raven CharacterController Scene依存分離 — CCS00 現状基準と設計確定"
category: character
document_type: baseline
parent_id: character-controller-separation
verification: partial
reviewed_at: "2027-01-03"
scope: "CharacterControllerの全呼出・依存・ビルド登録、物理問い合わせと失敗時の契約、固定入力ログ、処理時間、CCS01以降の設計と差異判定基準。"
status_evidence: "本文§1〜§9。Linux clang++のDebug/Releaseで既存試験8群、Scene巻き戻し試験751件、固定入力ログを確認。Windowsの試験実行、描画、実機Gamepadは未実施。"
tags: [character, scene, physics, baseline, standalone]
---

# CCS00 — CharacterControllerの現状基準と設計確定

親計画: [Raven CharacterController Scene依存分離ロードマップ](Raven_CharacterController_Separation_Roadmap.md)

## 1. 対象・承認・基準

| 項目 | 内容 |
| --- | --- |
| 開始依頼 | 2027-01-03 01:31 JST、ユーザーの「CCS00の対応開始お願いします。」 |
| 承認範囲 | CCS00のみ。製品コード・既存試験・ビルド構成は変更しない。CCS01以降は未承認 |
| 基準 | [master a2e3e61c476e46e3b1d8f3fd54499d533b07c641](https://github.com/kou42/raven/commit/a2e3e61c476e46e3b1d8f3fd54499d533b07c641) |
| 環境 | Linux VM（Intel Xeon 2.10 GHz、4論理CPU）、clang++ 18.1.3、C++23。Debugは`-O0 -g`、Releaseは`-O2 -DNDEBUG` |

本文のパスは、断りがない限り `Root/Root/Raven/` を起点とする。行番号は上記SHAのもの。

## 2. 呼出・依存・登録の全数表

調査は `git grep` を `Root`、`cmake`、`scripts`、`.github`、`CMakeLists.txt`、`structure.txt` に対して行った。

### 2.1 公開APIの呼出

| API | 製品・Debugの呼出 | 試験の呼出 |
| --- | --- | --- |
| `Update`（Sceneなし） | なし | CeilingCollision、VelocityControl、SceneRewindParticipant |
| `Update`（Sceneあり） | なし | CapsuleCollision、CeilingCollision、PhysicsGroundQuery、VelocityControl |
| `UpdateWithMovingPlatforms` | `CharacterControllerDemoLayer.cpp:483` のみ | MovingPlatform、CrushReaction、VelocityControl |
| `RestoreAfterRagdoll` | `CharacterRagdollRecoveryRuntime.cpp:270` | RagdollRecovery、VelocityControl |
| `RestoreRuntimeState` | `CharacterControllerDemoLayer.cpp:577` | SceneRewindParticipant |
| `GetMovingPlatformEntity` | なし | `CharacterMovingPlatformSelfTests.cpp:119` のみ |
| `ReadDefaultPlayerInput` | `CharacterControllerDemoLayer.cpp:474` | なし |
| `ReadDefaultKeyboardInput` / `ReadDefaultGamepadInput` | `ReadDefaultPlayerInput` の内部のみ | なし |
| `UpdateLocomotionAnimation` | `CharacterControllerDemoLayer.cpp:878`、`:926`、`Animation/CharacterLocomotionRuntime.cpp:137` | SceneRewindParticipant |
| `ResetMovingPlatformTracking` / `ResetCrushTracking` | `CharacterControllerDemoLayer.cpp:435-436`、`CharacterCrushReaction.cpp:131-132` | MovingPlatform（`ResetCrushTracking`） |
| `GetConfig` / `GetVelocity` / `IsDashing` | `CharacterTrajectoryPredictor.cpp:90,137,141,157`、`CharacterMotionMatchingAdapter.cpp:39`、DemoLayer、RagdollRecoveryRuntime | 各試験 |

- `CharacterRagdollRecoveryRuntime::Begin`、`EvaluateCharacterCrushReaction`、`EnterCharacterRagdollFromCrush` には製品コードからの呼出がない。`Begin` と `EnterCharacterRagdollFromCrush` は試験からも呼ばれていない。したがって「復帰成功後にRagdoll Bodyを破棄する」順序（T11）を確認する既存試験はない。
- DemoLayerの生成は `Root/Root/main.cpp:1331`。親計画§2.1に記載のない利用側は `Character/Debug/CharacterLocomotionDebugOverlayLayer.h`、`Character/Debug/CharacterPositionDebugOverlayLayer.h`（DemoLayer経由）、`Scene/Tests/SceneRewindParticipantSelfTests.cpp`（Controllerを直接使用）。
- 予定する型名 `CharacterPose`、`CharacterBodyHandle`、`CharacterBodyState`、`CharacterEnvironment`、`SceneCharacterEnvironment`、`CharacterInputReader` は `Root` に存在しない。`experiment::SceneEnvironmentAdapter` は強化学習・実験用の別の型。

### 2.2 推移的include

`#include` を文字列として再帰的にたどった数。条件分岐は区別していない。

| 起点 | リポジトリ内の到達数 | 主な内訳 |
| --- | ---: | --- |
| `CharacterController.h` | 38 | Math 29、Scene 3、Physics 3、Character 3（自身を含む）、Renderer 1 |
| `CharacterController.cpp` | 164 | Physics 84、Math 44、Animation 10、Scene 9、Core 7、Renderer 3、Gltf 3、GLFW 1 |
| `CharacterControllerMovingPlatform.cpp` | 148 | Physics 84、Math 44、Scene 9、Core 5、Renderer 3 |
| `CharacterControllerInput.cpp` | 41 | Math 29、Scene 3、Physics 3、Core 1、GLFW 1 |
| `CharacterHorizontalVelocityControl.cpp` | 25 | Math 24、Character 2（自身を含む） |
| `CharacterDashAction.h` | 22 | Math 22 |

次のファイルは `Scene/Components.h` を直接includeせず、`CharacterController.h` に依存して取得する。`CharacterController.h` からScene型を外す工程で、明示的なincludeか前方宣言の確認が必要。

- `Animation/CharacterMotionMatchingAdapter.h/.cpp`、`Animation/CharacterTrajectoryPredictor.h/.cpp`、`Animation/CharacterMotionMatchingRuntimeDriver.cpp`
- `Character/CharacterRagdollRecoveryRuntime.h`

### 2.3 永続状態

`CharacterController` は232 byteでtrivially copyable（実測）。環境への参照になり得るメンバーは `m_MovingPlatformEntity` だけで、`Entity` が `Scene*` を保持する。その他のメンバーは設定、Dash、速度、床法線、接地、Crush 4値、床の位置・速度・追跡有無の値である。

### 2.4 ビルド登録

| 対象 | 登録先 |
| --- | --- |
| Character本体・Debug | `Root/Root/Raven.Runtime.Items.props`、`Raven.Runtime.vcxproj.filters` |
| Character/Tests | `Root/Root/Raven.Root.Items.props`、`Root.vcxproj.filters`、実行入口は `Root/Root/main.cpp` |
| Linux | `scripts/test-linux-scene-rewind.sh` が `Character/*.cpp` と `Debug/CharacterControllerDemo*.cpp` をコンパイル。**Character/Testsは含まない** |
| CMake | `CMakeLists.txt` と `cmake/` にCharacterの登録はない |
| 単独試験 | `Root/Tests/CharacterVelocityControlTests.cpp`、`ControlBenchmarks.cpp`（`scripts/test-windows-control.ps1`） |
| 監査 | `scripts/audit-animation-includes.py:33-34` がCharacter連携4組を「連携側」に分類 |
| `structure.txt` | Character配下の実ファイルと一致 |

## 3. 既存試験と実行入口

| 実行入口 | 実行するCharacter試験 |
| --- | --- |
| `--test-scene-simulation [MovingPlatform / RagdollRecovery / CharacterCapsule / CharacterLocomotion]` | 左の名前に対応する4群。引数なしなら全群 |
| `--test-character-velocity-control` | VelocityControl。`_DEBUG` ではCeilingCollision、PhysicsGroundQuery、CrushReactionも実行 |
| `--test-character-animation` | SprintLocomotion（`_DEBUG` のみ） |
| `--test-scene-rewind-participants` | DemoLayerとControllerの巻き戻し |
| Debug版の通常起動 | CeilingCollision、SprintLocomotion |
| `--test-scene-transforms` | **Character試験は含まない。** Scene TransformとAnimation連携のみ |

- 親計画§8.2は `--test-scene-transforms` がMovingPlatform等を実行すると記載していたが、実際は `--test-scene-simulation` である（`Scene/Tests/SceneTransformSelfTests.cpp:45-76`、`:755`）。本PRで親計画を訂正した。
- VelocityControl以外のCharacter試験は `assert` で判定する。Releaseは `NDEBUG` を定義するため（`Root.vcxproj:117,143`）、Releaseの成功終了は合格の根拠にならない。
- CIのWindows Buildはビルドだけを行い、Character試験を実行しない（`.github/workflows/windows-build.yml`）。

## 4. 物理問い合わせの現行仕様

| 項目 | 現行の仕様 | 根拠 |
| --- | --- | --- |
| GroundQuery | 真下へのRayCast。最短Hitの面が急斜面なら、その奥は探さずfalse。Distanceはm | `Physics/PhysicsWorldGroundQuery.cpp:50-82` |
| CapsuleCast | 足元基準。初期重なりはFraction 0。以後は `max(Radius * 0.5, 0.02)` m刻みで重なりを調べ、10回二分探索 | `Physics/PhysicsWorldCapsuleCast.cpp:315-419` |
| 同時接触 | 変位と法線の内積が最小の面を採用。同値なら先に列挙されたCollider | 同 `:266-281` |
| Hitの法線 | 障害物からCapsuleへ向く単位ベクトル。移動を妨げない面はHitにしない | 同 `:261-270` |
| falseの意味 | 「Hitなし」「引数が不正」「階層Transformの評価失敗」を区別しない | 同 `:299-319`、`PhysicsWorld.cpp:597-604` |
| Plane | Colliderを持つ通常のEntity。Scene経路のHitは必ずEntityを持ち、BodyのないHitは生じない | `PhysicsWorld.cpp:661-693` |
| 剛体なしのCollider | Staticとして扱う | `PhysicsWorldCapsuleCast.cpp:35-39`、`PhysicsWorld.cpp:142-146` |
| Trigger | CapsuleCastは除外する。**GroundQueryは除外しない** | `PhysicsWorldCapsuleCast.cpp:25-28`、`PhysicsWorld.cpp:131-159` |
| 問い合わせの副作用 | どちらも階層Transformを評価する。GroundQueryはBroadPhaseの同期も行う | `PhysicsWorld.cpp:597`、`Collision/BroadPhase.cpp:140-145` |
| Dynamic判定（押す側） | 生存、Dynamic、逆質量 > 0。**重心方式は見ない** | `CharacterController.cpp:323-334` |
| Dynamic判定（押される側） | Dynamic、逆質量 > 0に加え、ShapeCenter方式と重心計算が停止中のBodyを除外 | `CharacterControllerMovingPlatform.cpp:237-242,258-264` |
| 列挙順 | `RigidBodyComponent` のStorage順 | 同 `:235` |
| 点力積 | 生存・Transform・Collider・Dynamic・逆質量 > 0を満たさなければ無視。戻り値なし | `Physics/PhysicsWorldControl.cpp:100-119` |

GroundQueryの追加・削除・順序変更はBroadPhaseの同期時点を変えるため、分離後も呼出の順序と回数を変えない。

## 5. 失敗時の状態と副作用

20フレーム挟まれ、動く床を追跡中の状態へ、異常な1フレームだけを与えて実測した。床はその直前に+Zへ0.05 m動かした。

| 入力 | 戻り値 | 位置への床移動 | Crush | 備考 |
| --- | --- | --- | --- | --- |
| `dt` が負・NaN | false | 適用しない | 変更しない | 何も変更しない |
| `dt = 0` | true | 適用する | 0へ戻る | 床速度は0 |
| `CapsuleRadius = 0`（動く床版） | false | **適用する** | **0へ戻る** | Config検証より先に床移動とCrush判定を行う。半径0ではCapsuleCastが成立せず、Crushも0になる |
| `CapsuleRadius = 0`（`Update`） | false | — | 変更しない | 何も変更しない |
| Overrideが非有限（動く床版） | false | **適用する** | **加算する** | 同上 |
| MoveがNaN・無限大（既定の速度制御） | true | 適用する | 加算する | 入力なしと同じ |
| MoveがNaN（Proportional、動く床版） | false | **適用する** | **加算する** | 同上 |
| `Crush*` の設定がNaN | true | 適用する | 0へ戻る | `ValidateConfig` の対象外 |
| 位置がNaN | true | 適用する | 0へ戻る | 非接地になり追跡も解除 |
| YawがNaN | true | 適用する | 加算する | YawはNaNのまま |

- 途中で失敗しても、それまでの位置・状態・点力積は取り消されない。床移動は `ResolvePhysicsMovement` を通るため、失敗を返すフレームでもDynamic Bodyへ点力積を与え得る（`CharacterControllerMovingPlatform.cpp:154`、`CharacterController.cpp:465`）。
- `TrySnapToPhysicsGround` などのfalseは失敗ではなく「成立しなかった」を示し、エラー文は設定しない。`ResolvePhysicsMovement` は常にtrueを返す。

### 5.1 記録する既存の課題

CCS01〜CCS06では修正しない。修正には別の承認を要する。

| ID | 実測・確認した事実 |
| --- | --- |
| D1 | 階層Transformの評価に失敗すると、`Update`（Sceneあり）は成功を返したまま壁と床を通り抜ける。前進30フレームで、正常時はz=0.030 m、失敗時はz=2.5 m、y=-1.267 m。`UpdateWithMovingPlatforms` は更新前に拒否し、位置は変わらない。製品コードは後者だけを使う |
| D2 | TriggerのColliderを床として採用する。上面0.2 mのTriggerの上でy=0.2、接地となった |
| D3 | 動く床版は、ConfigやOverrideが不正で失敗を返すフレームでも位置とCrushを変更する（上表の太字） |
| D4 | `CrushMinIncomingSpeed`、`CrushBlockedMovementRatio`、`CrushOpposingVelocityRatio` を検証していない |
| D5 | 動いているDynamic Bodyごとに全ColliderへのCapsuleCastを行う。無関係な64体を追加すると1フレームの中央値は約21 μsから約1.25 msになった（§7） |

## 6. 設計の確定案

CCS01の開始承認時に、あわせて確定する。

| 論点 | 決定 | 理由 |
| --- | --- | --- |
| 環境の方式 | 非所有の操作テーブル（`void*` のcontextと型付き関数ポインタ） | `CharacterController.cpp` を非テンプレートに保ち、Sceneなしでリンクできる。間接呼出の費用は未計測で、CCS01以降に§7の基準と比較する |
| WorldIdの発行元 | 既存の `Scene::m_SnapshotLifetimeId` を読み取り専用の公開関数で返す | プロセス内で1から始まる一意の番号で、アドレスに依存しない。`OnDestroy` で更新され（`Scene.cpp:331`）、巻き戻しでは変わらない（`SceneSnapshot.cpp` は比較と保存だけを行う）。Sceneはコピーも移動もできない（実測） |
| Handleの値 | `EntityHandle::Value()`（上位32 bitがGeneration、下位32 bitがIndex） | 情報を失わず `FromValue` で戻せる |
| 無効なHandle | `WorldId == 0` または `Value == 0` | Sceneの番号は1から始まり、Index 0のEntityは作られない |
| BodyのないHit | Hitの成否とHandleの有効性を別に持つ | Sceneでは生じないが、他の環境で必要になり得る |
| 生存確認 | 接続層が、WorldIdの一致、`IsEntityAlive`、必要なComponentの順に確認 | 別Sceneの同じ値のHandleを区別する |
| 問い合わせ結果 | `Miss` / `Hit` / `Error` の3値 | 環境を使えない状態を「障害物なし」と扱わないため |
| `Error` の範囲 | 操作の欠落、無効な環境だけ。Sceneの階層評価失敗は、CCSの間は現行どおり `Miss` とする | 既存の分岐を変えない。D1の修正は別の承認で扱う |
| `Error` 時のController | falseとエラー文を返す。それまでの変更は取り消さない | §5の現行契約と同じ |
| Dynamic Bodyの列挙 | 環境が訪問関数を順に呼ぶ。Storage順、値渡し | 現行の順序を保ち、全件の一時配列を作らない |
| Body状態 | 種別、逆質量、線速度、押される側の適格性（重心方式による除外を含む） | §4のとおり、押す側と押される側で条件が異なるため |
| Poseの書き戻し | 戻り値によらず、PositionとRotationだけを毎回書き戻す | 現行は失敗時も `TransformComponent` を直接変更している。Scaleは変更しない |
| 巻き戻し | Controllerの値コピーを維持。別WorldのHandleは接続層で失効となり、既存の `ResetMovingPlatformTracking` 経路へ入る | 別Sceneへ渡したときの現行結果（床移動を引き継がない、実測）と同じ |
| 入力・Animation | CCS04で移す。CCS03までは現在の場所に残す | 親計画§7のとおり |

親計画への追加が必要な点:

- CCS01の対象に `Scene/Scene.h`・`Scene.cpp` を加える（WorldIdを返す公開関数1つ）。
- CCS01で§7の採取プログラムを `Root/Tests` と `scripts` へ登録するか決める。現在はリポジトリに含まれない。
- CCS02で `CharacterRagdollRecoveryRuntime::Begin` の成功順序と失敗時の非破棄を確認する試験を追加する（§2.1のとおり既存試験がない）。

## 7. 実測

採取プログラムは製品コードを変更せず、リンカの `--wrap` で `PhysicsWorld` の呼出を観測する。プロジェクトの共有フォルダ `ccs00/` に置いた（`CharacterBaseline.cpp`、`SelfTestsMain.cpp`、`run.sh`、`log-Release.txt.gz`、`contract-Release.txt`、`bench.txt`）。

```bash
scripts/test-linux-scene-rewind.sh Debug
scripts/test-linux-scene-rewind.sh Release
<共有フォルダ>/ccs00/run.sh <リポジトリ> <出力先>
```

### 7.1 試験結果

| 試験 | 結果 |
| --- | --- |
| Character試験8群（CapsuleCollision、CeilingCollision、CrushReaction、MovingPlatform、PhysicsGroundQuery、RagdollRecovery、SprintLocomotion、VelocityControl）、Debug、`assert` 有効 | 全群成功 |
| `scripts/test-linux-scene-rewind.sh` Debug / Release | 各751件成功 |

### 7.2 固定入力ログ

- 13場面、5,660フレーム。位置、向き、速度、法線、接地、Dash、床、Crushをfloatのビット列で記録する。問い合わせと力積は順序、引数、結果を記録する。
- 呼出数はGroundQuery 9,483回、CapsuleCast 7,512回、点力積33回。
- DebugとReleaseは全byte一致。Releaseの再実行も一致。

| ファイル | SHA-256 |
| --- | --- |
| `log-Release.txt`（展開後） | `bcbcf39e23849ae0befc3defd7e15fd08aee178c2ac1084f74f0fa4cb2c6a33e` |
| `contract-Release.txt` | `d6ab3a9c255eb6377f7cfdb02583f5e8c499d9cfa0cf59582e032ad0aa65e764` |
| `CharacterBaseline.cpp` | `409c131f7a1c72d14b253e61d4fa2cdd6b0b7bc93b03b4baa56a883839a913e3` |

| 場面 | フレーム | 確認できた経路 |
| --- | ---: | --- |
| legacy / plane（速度制御2種） | 各720 | 歩行、Run、Sprint、Jump、Dash、Override、`dt = 0`、落下 |
| wall / step / high / slope / ceiling / push | 各150 | 壁Slide、0.2 mの段差、乗れない高さ、約20度の坂、天井、Dynamic Push |
| platform | 200 | 階層の親による水平・上下移動、壁、Jump継承、床の破棄とIndex再利用 |
| pushed / crushwall / crushpair | 各40 | 単独押し、壁との挟み込み、左右からの挟み込み、解除 |
| mixed（seed `0x12345678`） | 3,000 | 上記の混合 |

### 7.3 処理時間

`UpdateWithMovingPlatforms` 1回の時間。Release、mixedと同じ場面、物理Stepは行わない。1回の実行は15反復で、表は4回の実行それぞれの中央値の範囲。

| 無関係なDynamic Body | 中央値 | GroundQuery / CapsuleCast（回/フレーム） | 動的確保（回/フレーム） |
| --- | ---: | ---: | ---: |
| 0体（2,000フレーム） | 20.9〜22.3 μs | 1.873 / 4.759 | 39.505 |
| 64体（300フレーム） | 1,249〜1,265 μs | 1.560 / 67.373 | 260.823 |

## 8. 差異判定基準

| 対象 | 合格条件 |
| --- | --- |
| bool、列挙値、Body識別、問い合わせと力積の順序・引数・結果・回数 | 完全一致 |
| float | 同じコンパイラ・同じ構成でビット一致。Linuxでは§7.2のSHA-256と一致 |
| floatが一致しない場合 | 原因を特定して作業を止め、再承認を得る。その場合に限り、全フレームで位置1e-5 m、速度1e-4 m/s、角度1e-5 rad、時間1e-6 s以内を許容差の上限とする |
| 失敗時の状態 | `contract-Release.txt` と一致（D1〜D4を含む） |
| 処理時間 | 同じ環境で新旧を交互に各3回以上実行し、中央値の増加が0体で10%以内、64体で5%以内 |
| 動的確保 | 1フレームあたりの回数が§7.3を超えない |

- 許容差の上限は、場面の座標が最大約19 mで、その範囲のfloatの刻みが約2e-6 mであることから定めた。
- 0体の10%は、同じ実行ファイルの中央値が4回で約7%ばらついたことによる。

## 9. 未検証事項と残るリスク

- Windowsでの試験実行と固定入力ログの採取は行っていない。`--wrap` はGNU系リンカの機能で、MSVCではそのまま使えない。
- 描画、デモの目視、実機のKeyboard・Gamepad、実際のHumanoid資産は未確認。入力の合成とDead Zoneを確認する既存試験はない（§2.1）。
- `CharacterRagdollRecoveryRuntime::Begin` と `EnterCharacterRagdollFromCrush` は実行していない。
- 固定入力ログに別Worldへの復元と剛体の重心方式ShapeCenterは含まない。CCS03で追加する。

## 10. 判定

呼出・状態・登録の一覧、契約案、回帰試験、許容差、性能の比較条件、未検証事項を記録した。CCS01は、§6の設計と対象追加についてユーザーの承認を得てから開始する。
