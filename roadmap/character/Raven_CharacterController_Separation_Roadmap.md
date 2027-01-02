---
schema_version: 1
id: character-controller-separation
title: "Raven CharacterController Scene依存分離ロードマップ"
category: character
document_type: roadmap
status: in-progress
verification: partial
reviewed_at: "2027-01-03"
scope: "CCS00〜CCS06: CharacterControllerのScene/ECS・PhysicsWorld・入力デバイス・glTF依存分離、既存挙動維持、SceneなしのCPU実行検証"
status_evidence: "本文 §1（承認範囲）、§7（各マイルストーン）、§10（完了判定）"
tags:
  - character
  - scene
  - physics
  - architecture
  - standalone
  - rewind
---

# Raven CharacterController Scene依存分離ロードマップ

| 項目 | 内容 |
| --- | --- |
| 作成日 | 2027-01-02 JST |
| 調査基準 | 先行調査の master 27406d02777af9ea017263d96ccabf95daa41cbf および計画作成時の master の関連ファイル再確認（CharacterController.h の blob eb6594c37795455f96c1c27d4eebfc79cc15cf2a は一致） |
| 対象 | Raven Character、Scene連携、Physics問い合わせ、Input・Animation接続、既存テスト |
| 正本配置 | roadmap/character/Raven_CharacterController_Separation_Roadmap.md |
| 状態 | CCS00は調査・記録済みでレビュー待ち（[CCS00基準](CCS00_Baseline.md)）。CCS01以降の開始は未承認 |
| 検証 | CCS00でLinuxの既存テスト、固定入力ログ、処理時間を採取。Windowsのテスト実行は未実施 |

## 1. 目的・承認範囲・非目標

### 1.1 目的

- CharacterControllerの公開API、実装、永続状態からScene/ECS型とSceneへの生存期間依存を排除する。
- Scene上の既存キャラクター動作を維持したまま、独立のCPU環境でキャラクター制御を実行可能にする。
- Character固有の加減速、向き、Jump、Dash、接地、段差、Move and Slide、動く床、Dynamic Push、Crushの運動ロジックはCharacter側で維持する。
- Sceneからの物理問い合わせ、剛体情報取得、力積適用、階層Transform評価を接続層へ移管する。
- Keyboard/Gamepad読み取りとglTF Animation連携をCharacterController本体から除去する。
- Muninn/Rewind、Ragdoll復帰、Motion Matching、既存デモ、将来のRavenAI/RavenLabとの整合性を確保する。

### 1.2 承認範囲

2027-01-02、ユーザーはCharacterControllerのScene依存分離を希望し、先行設計案を受けて実装計画の作成を依頼した。続いて、ユーザーは roadmap/character/ への計画書登録および master への直接コミットを明示的に承認した。承認範囲は本計画書とそれに伴うロードマップ一覧・分類設定の登録のみ。2027-01-03、ユーザーはCCS00の開始を依頼した。CCS01以降の開始、実装コミット・PR・マージは未承認・未実施。

AGENTS.md §1.1に従い、CCS00〜CCS06は個別の開始承認を得る。開始前に目的、正確な対象、予定テスト、完了条件、リスクを示す。仕様または変更範囲の拡大が必要なら停止して再承認を得る。各工程の結果をPR・検証記録にまとめ、次工程に自動着手しない。

### 1.3 非目標

- PhysicsWorld全体のScene依存解消、RigidBodyWorldの完全な機能同等化、GPU演算導入。
- Character全体、Ragdoll、Animation、ECS、Input Mappingの全面再設計。
- 新規物理モデル、Slope/Step/Crush判定改善、下降Sweep追加、Platform回転追従、Root Motion導入、固定tick化、並列化。
- 速度・質量・重力・Collider設定、座標系、閾値、演算順序や既定値の変更。
- 既存の不具合を分離作業と同時に修正すること。発見時は独立課題として記録し、必要なら追加承認。
- 配布可能な独立SDK、ABI安定化、ライセンス確定、実GPU性能の保証。

## 2. 調査結果と依存関係

### 2.1 現行の主要ソース

以下の Character/、Scene/、Animation/、Physics/ は Root/Root/Raven/ 起点。

| ファイル | 確認した責務・依存 |
| --- | --- |
| Character/CharacterController.h | Scene&/Scene*、TransformComponent、Entity、PhysicsCapsuleCastHit、Gltf::SkinnedBlendTreeRuntimeを公開・内部APIに使用。移動床Entityを保存 |
| Character/CharacterController.cpp | ValidateConfig、Keyboard読み取り、Update、GroundQuery、CapsuleCast、剛体情報取得・点力積、Step/Slide、天井、Ragdoll復帰、Animation helper、RestoreRuntimeState |
| Character/CharacterControllerMovingPlatform.cpp | EvaluateWorldTransforms、Entity生存・Kinematic確認、Transform差分、Dynamic Body全走査、相対Sweep、再検証、Crush、床再捕捉 |
| Character/CharacterControllerInput.cpp | GamepadState、Dead Zone、Keyboard/Gamepad統合、GLFW/Core Input |
| Scene/Components.h | TransformComponent（World互換 Position/Rotation/Scale）、RigidBodyComponent |
| Scene/Entity.h | EntityHandleはIndex+Generation。EntityラッパーはScene*を保持し、比較に所属Sceneを含む |
| Physics/PhysicsWorld.h | GroundQuery、CapsuleCast、GetLinearVelocity、AddImpulseAtPointにSceneを要求。Hit結果がEntityを保持 |
| Physics/RigidBody/RigidBodyWorld.h | Scene非依存の剛体状態・Handle、RayCast、QueryAABB、点力積。Capsule SweepとGround Queryは未対応と明記 |
| Character/Debug/CharacterControllerDemoLayer.cpp | ReadDefaultPlayerInput、Camera-relative変換、UpdateWithMovingPlatforms、Animation helper、RewindStateにControllerとRootTransformを保存 |
| Character/CharacterRagdollRecoveryRuntime.cpp/.h | Scene側で復帰位置・速度を求め、RestoreAfterRagdollを呼び、成功後にRagdoll Bodyを破棄 |
| Character/CharacterCrushReaction.cpp/.h | Controllerの状態を参照し、Gameplay/Ragdoll反応を決定 |
| Animation/CharacterLocomotionRuntime.cpp/.h | Controllerの状態と入力、Transformを利用 |
| Animation/CharacterTrajectoryPredictor.cpp/.h | Controller設定、入力、Transformを使い軌道予測。水平速度制御核を共有 |
| Animation/CharacterMotionMatchingAdapter.cpp/.h、CharacterMotionMatchingRuntimeDriver.cpp/.h | Controller状態・入力・TransformからQuery構築 |
| Character/Debug/CharacterControllerDemoLocomotionRuntime.cpp/.h | 上記Animation Runtimeとの接続 |
| Scene/Tests/SceneTransformSelfTests.cpp | MovingPlatform、RagdollRecovery、CharacterCapsule、CharacterLocomotion等の既存テストを登録 |
| Root/Root/Raven.Runtime.Items.props・Raven.Runtime.vcxproj.filters | Runtimeソース・ヘッダー登録 |
| Root/Root/Raven.Root.Items.props・Root.vcxproj.filters・main.cpp | RootのSelfTests登録と実行入口 |
| structure.txt | Raven配下構成の正本・更新対象 |

調査はGitHubコネクタによる対象ファイル閲覧・検索による。検索に出ない呼び出し、条件付きビルド、Debug UI、テスト構成はCCS00でローカルのgit grep等を用いて全数確定する。古い履歴文書を現行API移行のために一括書換えしない。

### 2.2 依存除去対象と残すべき責務

| 現行処理 | Characterに残す | 接続層に移す |
| --- | --- | --- |
| Update/UpdateInternal | 入力、速度、向き、重力、移動の順序 | Scene変換、問い合わせ準備 |
| TrySnapToPhysicsGround | 接地判定採用、Y補正、速度・法線 | GroundQuery呼出しとHit変換 |
| TryStepUp | 段差許容、再Sweep、着地点評価 | Capsule/Ground問い合わせ |
| ResolvePhysicsMovement | Slide反復、変位・速度投影、Impulse要求 | CapsuleCast実行 |
| TryPushDynamicBody | 接近速度・Reduced Mass・Impulse上限・Dynamic判別結果 | 生存・Body情報確認、速度取得、点力積 |
| UpdateWithMovingPlatforms | Platform変位・速度・Jump継承、Crush集計、最終床捕捉 | 階層評価、Platform位置取得、Body列挙 |
| ReadDefault*Input | 入力値の使用のみ | キーボード・ゲームパッド取得、既存Dead Zone/合成 |
| UpdateLocomotionAnimation | GetHorizontalSpeed等の状態提供 | glTF/BlendTreeへの値適用 |
| RestoreAfterRagdoll | 姿勢・速度・状態復帰 | Scene側で位置、接地情報、Ragdoll破棄 |

## 3. 目標アーキテクチャ

```mermaid
flowchart TD
    Player[Player / AI / Network] --> Input[CharacterControllerInput]
    Input --> CC[CharacterController]
    Game[Scene Gameplay / Demo / Rewind] --> SA[SceneCharacterEnvironment]
    Game --> CC
    CC --> Env[CharacterEnvironment contract]
    SA --> Env
    SA --> Scene[Scene / ECS / PhysicsWorld]
    Test[TestCharacterEnvironment] --> Env
    Future[Future PhysicsCharacterEnvironment] -.-> Env
    Future -.-> RB[RigidBodyWorld]
    Motion[CharacterLocomotionRuntime / MotionMatching] --> CC
    CC --> Math[Math / Dash / HorizontalVelocityControl]
```

矢印は主として依存・利用方向。具象接続層は共通契約を満たし、CharacterControllerはScene、PhysicsWorld、Scene Components、Entity、Core/Input、GLFW、Gltfのいずれにも依存しない。Scene上の所有と適用は従来のGameplay/Layerが担当する。SceneCharacterEnvironmentをSceneの毎フレーム全Entity走査Systemへ変更する必要はない。

### 3.1 ファイル配置（候補）

```text
Root/Root/Raven/
  Character/
    CharacterController.h / .cpp                  既存
    CharacterControllerMovingPlatform.cpp        既存
    CharacterControllerTypes.h                    新規
    CharacterEnvironmentTypes.h                   新規
    CharacterEnvironment.h / .cpp                 新規（契約・非所有参照）
    CharacterDashAction.h                         既存
    CharacterHorizontalVelocityControl.h / .cpp   既存
    Input/
      CharacterInputReader.h / .cpp               新規・既存入力処理移管
    Tests/
      CharacterStandaloneSelfTests.h / .cpp       新規
  Scene/
    SceneCharacterEnvironment.h / .cpp            新規
  Animation/
    CharacterLocomotionRuntime.h / .cpp           既存活用
```

新しい型名・配置はCCS00で既存型との重複確認後に確定する。既存CharacterCrushReaction、CharacterRagdollRecoveryRuntime、Debug群は既存配置を維持する。互換ラッパーが必要ならScene連携層に置き、本体のScene overloadを最終形に残さない。

## 4. 共通データ・API契約

以下は実装指示の基準案であり、実際の型名・ABIはCCS00の承認で確定する。

### 4.1 Poseと座標系

```cpp
struct CharacterPose
{
    math::Vec3 Position{};
    math::Vec3 Rotation{};
};
```

- PositionはWorld空間・m単位のCapsule最下端（足元Root）。Capsule中心は足元 + WorldUp * (HalfLength + Radius)。
- Rotationは現行TransformのEuler radと同じ軸規約。+Yが上、+Zが前、Yawはatan2(vx, vz)。通常移動はX/Z回転を変更せず、Ragdoll復帰のみ既存どおりX/Zを0化。
- SceneのTransformComponentはScene接続側でPoseへ明示変換し、結果を必要な成分だけ反映する。Scale、所有/親子情報を上書きしない。
- LocalTransformを直接Worldとして扱わない。既存EvaluateWorldTransformsの呼出位置・失敗・権威に従う。階層評価の追加や順序変更を無断で行わない。
- ControllerがPoseの永続コピーを新設して二重所有しない。Poseは呼出側が保持し更新時だけ参照を渡す。Ragdoll復帰も同じ契約を使用。

### 4.2 BodyHandleとWorld識別

```cpp
struct CharacterBodyHandle
{
    uint64_t WorldId = 0;
    uint64_t Value = 0;
};
```

- WorldId=0/Value=0等の無効表現はCCS00で定義。Plane等、Bodyの取得不能だが有効なHitを表現できること。
- Scene側ではEntityHandleのIndex+Generationを損失なくValueへ変換する。Generationを捨てない。Entityの非所有Scene*を保存対象へ移さない。
- WorldIdは接続元Worldの一意性・寿命を持つ値。毎Frame作る一時AdapterのアドレスやSceneアドレスそのものをIDにしない。Scene切替/破棄・再生成、複数World、Rewindの同一Worldでの安定性を設計・テスト。
- 生存確認は接続層で所属WorldとGenerationを検査してから行う。Handleの値が有効でもBodyの存在を保証しない。
- GetMovingPlatformEntity()はGetMovingPlatformHandle()へ移行し、Entityが必要な利用側のみScene接続層で再解決する。
- 既存ResetMovingPlatformTrackingとResetCrushTrackingの独立性を維持。Scene切替/Teleport/Ragdoll等のリセット境界を明示する。

### 4.3 問い合わせと結果型

すべて名前付き値型としstd::pairの曖昧な使用を避ける。PhysicsWorldの設定を安全に写像し、Scene/ECSを含まない型に限定する。

| 契約 | 主な入力 | 主な出力・副作用 |
| --- | --- | --- |
| PrepareMovingPlatformFrame | なし（更新前） | 現行同様の階層World評価成功/失敗。基本Updateには追加しない |
| GroundQuery | Origin、MaxDistance、MaxSlopeRadians、Static/Kinematic/Dynamic/Plane filter | Point、Normal、Distance、BodyHandle、Hit有無 |
| CapsuleCast | 足元Start、Displacement、Radius、HalfLength、SkinWidth、MaxSubsteps、BinarySearchIterations、各filter | Hit時足元、接触Point、Normal、Fraction [0,1]、BodyHandle、Hit有無 |
| TryGetBodyState | BodyHandle | Body種別、InverseMass、LinearVelocity、COM関連適格性。失効と非対応を区別 |
| TryGetPlatformPosition | BodyHandle | Kinematicかつ有効なWorld位置（値コピー） |
| EnumerateDynamicBodies | 呼出側の一時列挙バッファまたは非所有Visitor | 現行Scene.Viewと同じ順序・適格性・鮮度を担保 |
| ApplyImpulseAtPoint | BodyHandle、WorldImpulse、WorldPoint | PhysicsWorld既存の点力積経路で即時適用。既存の無効/拒否条件を維持 |

通常のNoHitと問い合わせ不能を混同しない設計とする。現行bool APIで区別不能な条件は現行と同じ解釈をまず記録し、新契約では不足Capability・無効環境が明示できるようにする（Hit/Miss/Error等）。有効なScene経路の分岐を変えない。利用不能を「障害物なし」として進行させない。途中失敗時の既存部分更新・外部副作用をCCS00で調べ、暗黙のトランザクション/ロールバック追加は行わない。

### 4.4 抽象化方式の採用案

CCS01の推奨は、型安全な非所有操作テーブル（contextと型付き関数ポインタ）を用いたCharacterEnvironment。非テンプレートのCharacterController.cppを維持し、仮想関数の新設と全運動ロジックのテンプレート複製を避ける。具体型への薄い生成関数にC++20 Conceptを用いる余地はあるが、必須ではない。

| 方式 | 判断 |
| --- | --- |
| 仮想インターフェース | 実装が明快だが既存の静的ポリモーフィズム志向との調整が必要。比較候補 |
| 非所有操作テーブル | 推奨。実行時切替、非テンプレート本体、Sceneなしリンクが可能。間接呼び出し費用を計測 |
| Concept＋テンプレート | インライン化の余地があるが既存.cpp実装の.h/.inl移管、コード増量、ビルド時間への影響。計測・必要性があれば再検討 |

- 所有権なし。Update内だけ借用し、Controller、Rewind、長寿命状態に保存しない。contextの生存期間は呼出側が保証する。
- 必須操作をUpdate前に検証する。nullptrの呼び出し、非対応環境での静かなfallbackを禁止。
- 新規のstd::function動的確保、Scene内部Componentポインタの持ち出し、RTTI依存、グローバル環境を導入しない。
- 並列実行・共有環境への同時書き込みを保証しない。Scene問い合わせ・力積は従来の実行スレッド/Phaseに従う。
- テンプレートを採用する場合はAGENTS.mdの.h/.inl分離に従う。

### 4.5 公開Update案

```cpp
bool Update(
    const CharacterControllerInput& input,
    float deltaTime,
    CharacterPose& pose,
    std::string* pErrorMessage = nullptr);

bool Update(
    const CharacterControllerInput& input,
    float deltaTime,
    CharacterEnvironment& environment,
    CharacterPose& pose,
    std::string* pErrorMessage = nullptr);

bool UpdateWithMovingPlatforms(
    const CharacterControllerInput& input,
    float deltaTime,
    CharacterEnvironment& environment,
    CharacterPose& pose,
    float jumpPlatformHorizontalVelocityScale = 1.0f,
    std::string* pErrorMessage = nullptr);
```

第一のoverloadは既存GroundHeight経路を明示的に選択する。環境付きUpdateの失敗時に第一のoverloadへ自動退避しない。内部の共通運動核はSceneではなく環境への一時的な非所有参照（ポインタを使用するならpEnvironment）とPoseを使用する。

### 4.6 Scene利用例（概念コード）

```cpp
CharacterPose pose = ReadCharacterPose(transform);
SceneCharacterEnvironment sceneEnvironment(scene);
CharacterEnvironment environment = sceneEnvironment.GetEnvironment();

const bool isUpdated = controller.UpdateWithMovingPlatforms(
    input,
    deltaTime,
    environment,
    pose,
    1.0f,
    &errorMessage);

// 書き戻しは従来の成功・失敗時の状態契約を維持する。
// 失敗時を含む部分更新の扱いはCCS00で基準化してから確定する。
```

実際のAPI、変換関数名、WorldIdの発行元はCCS00で確定する。SceneAdapterはCharacterを所有しない。

## 5. 既存挙動の保存契約

### 5.1 基本移動

- 入力の正規化、Sprint > Run > Walkの選択、HorizontalVelocityOverride > Dash > 通常入力の優先度を維持。
- LegacyMoveTowards / Proportional、StepHorizontalVelocity、Yaw、dt検証・Config検証・Dash一時状態を維持。
- 初回接地→Jump/Gravity→水平Sweep/Push/Step/Slide→鉛直移動/上昇Sweep→最終GroundSnapの順序を維持。
- Ground filterはStatic/Kinematic/Plane許可、Dynamic不許可。Step/天井のfilter、MaxSubsteps、10回二分探索、SkinWidth、safeFractionの1e-4等を現行と一致させる。
- 動的接触で押さない条件（尺度0、離れる方向等）でも現行のDynamic判定が成立する場合はStep Upしない。接近速度、水平法線、仮想質量、逆質量、力積上限、接触点を同一にする。
- 物理queryがないLegacy GroundHeight経路の挙動をそのまま残す。地面突抜け等の既存アルゴリズム上の課題とは分離する。

### 5.2 Moving Platform・Crush

- UpdateWithMovingPlatformsの冒頭で現行どおりWorld Transform評価し、その失敗を伝播。
- 前回KinematicのPosition差分を入力移動前に適用。水平Carryは同じMove/Slide、上昇はCapsule Cast、下降は現行経路。
- Kinematicでなくなった/破棄された/Generationが変わった/別Worldの床を誤追跡しない。
- Dynamic Bodyの候補列挙順、逆質量、COMモードShapeCenter/blocked除外、相対Sweep、hitが別sourceならhit自身の速度で再Sweep、同一Hit重複排除を維持。
- 速度・変位の平均、最大速度、反対方向相殺、移動可能割合、CrushStrength/Duration/Exposureの更新を維持。0秒・押していないFrame・連続/解除も確認。
- クエリ・Body読み取りと即時Impulseの観測順を維持。全面スナップショットや候補ソートで挙動を変えない。列挙中に構造変更しない既存前提を明記。
- Jump水平速度継承、同一Frameの追加変位と最終床捕捉を維持。既存処理にない鉛直継承・床回転は導入しない。

### 5.3 Muninn/Rewind・Ragdoll

現状はDemoLayerのRewindStateがCharacterControllerとRootTransformを値として保持し、RestoreRuntimeState(saved)はControllerを復元しつつ現行ConfigとDash Configを維持する。

- 保存対象：速度、接地、床法線、Dash実行状態、Crush瞬間値/継続時間/Exposure、Platform Handle/位置/速度/追跡状態。Poseは呼出側の既存保存と同期。
- 非保存対象：外部環境への参照、関数テーブル、Scene*、Component*、設定値の巻戻し、入力グローバル状態。
- 初回分離では既存Controllerの値コピー方式を維持し、明示状態型への変更が必要なら別途採用判断。スナップショットの寿命とWorld識別は維持する。
- 同一Worldで復元する場合はGenerationも含め整合。Scene切替や別Worldの復元を黙って許可しない。既存Rewindの事前判定・復元順序でWorld/Body状態との競合を防止。失効時は明示的に拒否または既存リセット方針を適用する（CCS00で確定）。
- RestoreAfterRagdollの位置、Yaw正規化、Pitch/Roll=0、継承速度、接地時の下降速度停止、Dash Resetを維持。Ragdoll Body破棄はController復帰成功後。Moving Platform/CrushのResetは既存の呼出境界を確認し、無断で状態を消さない。
- Animation側の速度は入力値でなく衝突解決後GetHorizontalSpeed。3/4 child Sprint-aware BlendTree、Dashトリガー、Mode切替での既存Rewind制限を維持。

## 6. 工程・依存関係

| ID | 内容 | 先行 | 主要成果 |
| --- | --- | --- | --- |
| CCS00 | 現状基準・設計確定 | なし | 呼出全数表、契約、テストベースライン、承認 |
| CCS01 | 値型・環境契約・SceneAdapter | CCS00 | 変換・Handle・問い合わせ同等性 |
| CCS02 | 基本運動ロジックの移行 | CCS01 | Scene非依存の運動核、既存互換境界 |
| CCS03 | Moving Platform・Crush・Handleの分離 | CCS02 | Sceneポインタ非保持、Rewind整合 |
| CCS04 | Input・Animation接続分離 | CCS02/CCS03 | GLFW・Core Input・glTF依存除去 |
| CCS05 | 呼出移行完了・互換経路整理・全回帰 | CCS01〜04 | 本体APIと実装のScene依存除去 |
| CCS06 | SceneなしCPU実行検証 | CCS05 | 独立利用例・テスト・依存監査 |

各工程でビルド可能な状態を維持する。CCS02/03で変更するAPIの既存利用箇所は同じPRで移行するか、承認された一時ラッパーで繋ぐ。CCS05まで未コンパイルの利用側を残さない。

## 7. マイルストーン実装指示

### CCS00 — 基準確定

**目的:** 差分評価可能な基準を作成し、APIと実装方式を確定する。コード改変は行わない（基準記録の作成・登録は承認範囲内）。

**対象:** §2.1の全ファイル、Character/Tests、Scene/Tests、関連Root/Tests、CMake/VS構成、scripts、CI、既存Physics独立・AnimationSystem分離・Muninn・RavenAI/Lab計画。

**作業:**
1. 最新masterのcommit SHAと調査日を固定し、全関数・型・依存include・呼出・保存・テスト登録をgit grepで全数調査。GetMovingPlatformEntity、ReadDefault*、UpdateLocomotionAnimation、RestoreRuntimeState、RestoreAfterRagdoll、UpdateWithMovingPlatforms、全Update overloadを検索。
2. Scene Queryの実装を確認し、Hit/Miss/失敗、Planeの識別、Body存在確認、filter、COM適格性と列挙順、成分の単位・位相を記録。
3. 正常/異常dt、Pose、Config、Legacy/Dash/Jump等の失敗時状態変化・Impulse副作用を記録。既存仕様と不具合を区別。
4. WorldId生成元、Handle有効条件、Rewind・階層Transformとの整合、非所有操作テーブル/仮想/Conceptの選択を設計確定。
5. 既存構成のビルド、§8の既存テスト、固定入力列・dt・World初期状態による基準ログと問い合わせ回数/処理時間を採取。ビルド不能なら理由・静的調査を明示。
6. docs/ではなくロードマップ付随資料 CCS00_Baseline.md に対象・承認・基準SHA・テスト結果・差異判定基準を記載。

**完了条件:** 全呼出・状態・ビルド登録表、契約、回帰テスト、許容差・性能比較条件、未検証項目が確定し、次工程の承認を求められる。
**リスク:** コネクタの検索漏れ、テストのassert無効化、Windows依存、並行ロードマップによるAPI変動。基準不明のまま実装に進まない。

### CCS01 — 値型・Environment・SceneAdapter

**目的:** 既存Scene機能を失わずに抽象化境界を追加。運動ロジックはまだ変えない。

**対象:** 新規Character/CharacterControllerTypes.h、CharacterEnvironmentTypes.h、CharacterEnvironment.h/.cpp、Scene/SceneCharacterEnvironment.h/.cpp、既存テスト登録、structure.txt、Runtime/Root Items.props・filters。

**作業:**
1. Input/Config等を互換includeで共有するかCCS00の決定に従い値型へ整理。全既定値と集成体初期化への影響を確認。
2. CharacterPose、Handle、Body種別・状態、Ground/Capsule設定・結果、列挙契約を追加。Scene型を含まない。
3. 環境の完全性、借用寿命、WorldIdを設計通り実装。
4. Scene Adapterに既存PhysicsWorld呼出・Entity変換・Transform値取得・Dynamic列挙を追加。新アルゴリズムを実装せず既存機能へ転送。
5. Hit/Miss/無効Handle、Plane、filter、点力積と速度取得、階層Kinematicの同等性を直接比較。

**テスト:** Header単体include、Environment必須操作欠落、別World/再利用Generation、Ground/Capsule直接/Adapter比較、既存Sceneテスト。
**完了条件:** 新規境界が既存問い合わせの情報を損失なく変換し、既存挙動・ビルドを壊さず、無効環境をMiss扱いしない。
**リスク:** EntityのGeneration損失、Plane扱い、Hit法線・Fractionの変換、Scene寿命、Body列挙順の違い。

### CCS02 — 基本運動のScene非依存化

**対象:** CharacterController.h/.cpp、Environment、SceneAdapter、必要なScene側互換関数と呼出箇所、CharacterPhysicsGroundQuery/Capsule/Ceiling/VelocityControl tests。

**作業:**
1. Poseと環境を受けるUpdate/UpdateInternalを導入。Legacy GroundHeightは環境なしの明示経路。
2. TrySnapToPhysicsGround、TryStepUp、ResolvePhysicsMovement、TryPushDynamicBody、上昇Sweepを環境APIへ置換。計算式・filter・順序・判定値は変更しない。
3. 既存TransformComponent/Scene overloadは、移行期間のみScene側ラッパーへ委譲（必要ならCCS03まで暫定の互換定義を別translation unitへ隔離）。CCS05で除去。
4. Ragdoll RestoreAfterRagdollのPose版と必要な変換・呼出移行。書き戻しのタイミングは既存契約に従う。
5. 既存と新規経路の固定入力ログを比較し、回帰差分を特定。未対応の既存MovePlatform入口はCCS03で移行するまでコンパイル可能に保つ。

**テスト:** §8のT01〜T07、T11、T13。SceneAdapter同等性、LegacyとPhysics、Dynamic Pushも含む。
**完了条件:** 基本運動経路はSceneの直接アクセスなし。正常系同一挙動、既存テスト合格、失敗時状態・副作用の変更なし。暫定依存を明記。
**リスク:** 二重更新、誤ったPose書戻し、Dynamic判別とImpulse成功の混同、Query誤差、Ragdoll破棄順。

### CCS03 — Moving Platform・Crush・状態分離

**対象:** CharacterControllerMovingPlatform.cpp、CharacterController.h/.cpp、Environment/SceneAdapter、DemoLayer/RewindState、Ragdoll連携、MovingPlatform/Crush/Rewind tests。

**作業:**
1. EvaluateWorldTransforms、IsTrackedKinematicGround、scene.View<RigidBodyComponent>()、TryGetComponent、全Physics問い合わせを環境操作へ移す。
2. m_MovingPlatformEntityをGeneration/World対応Handleへ置換。Reset、比較、最終床捕捉を移行。
3. Dynamic Bodyの候補・再Sweep・重複排除・Crush集計を値型で同じ順序のまま実装。現在のCOM除外条件を保存。
4. ControllerからSceneの永続参照をなくす。RestoreRuntimeStateのConfig保持とDash Config保持を再確認。
5. DemoのUpdateWithMovingPlatformsとRewindを同じPRで移行。Scene/Worldの一意性とリセット/復元境界をテスト。

**テスト:** T05、T08〜T12、T14、T15。階層床、上昇天井、Jump継承、失効、反対側Dynamicの相殺、長時間Crush、巻戻し後の再実行。
**完了条件:** Moving Platform/Crushの物理・状態結果が基準と同等。Controllerの状態にScene、Entity、環境参照を保持しない。
**リスク:** 追従差分二重適用、World識別誤り、列挙結果の鮮度、演算順違い、COM除外漏れ、保存復元の非同値。

### CCS04 — 入力・Animation連携分離

**対象:** CharacterController.h/.cpp、CharacterControllerInput.cpp、Character/Input/CharacterInputReader.h/.cpp（候補）、Animation/CharacterLocomotionRuntime等、DemoLayer及び関連テスト・プロジェクト登録。

**作業:**
1. ReadDefaultKeyboardInput、ReadDefaultGamepadInput、ReadDefaultPlayerInputをReaderへ移す。WASD/Shift/Ctrl/Space/Alt、A/B/RT/RB、Dead Zone、未接続、合成Clamp、Camera-relative変換時点を維持。
2. UpdateLocomotionAnimationを既存Locomotion/BlendTree接続側へ移す。SetMovementSpeedSprintAwareとエラー伝播を維持。新しいAnimationSystemに不要なScene依存を戻さない。
3. Input構造体はデバイス非依存の値のまま維持。AI/Network入力は既存Updateへ直接供給可能とする。Input Mapping・学習動作の追加はしない。
4. 旧メンバーの全利用を新接続APIに移行し、Core/Input.h、GLFW、Gltf/SkinnedBlendTreeRuntime依存をControllerのcoreから削除。

**テスト:** T01、T03、T12、T16。Keyboard/Gamepad手動テスト、BlendTree 3/4 Child、Sprint、Dash、Motion Matching、既存エラー処理。
**完了条件:** Controller本体を入力デバイス・glTFのヘッダー/リンクなしで構成でき、既存操作とAnimation状態が同等。
**リスク:** キー割当や軸の反転、Dashの二重読み/Edge変化、速度反映タイミング、Sprint-aware選択の変化。

### CCS05 — 利用側移行・全回帰・依存監査

**対象:** §2.1とCCS00で確定した利用箇所全体、関連テスト、Root/Runtimeプロジェクト登録、structure.txt、READMEと検証記録。

**作業:**
1. git grepでScene overload、Entity返却、ReadDefault*、旧Animation helper、TransformComponent API、暗黙include依存を再監査。
2. 一時ラッパーを削除またはScene側の明示的互換APIに限定（採用範囲を記録）。CharacterController公開型と.cpp/.inlからScene/ECS/PhysicsWorld/GLFW/glTFを完全に除去。
3. Demo/Rewind/Ragdoll/CrushReaction/Locomotion/MotionMatching/TrajectoryPredictor/Debug UIを移行し、既存状態値やWorld座標を維持。
4. 依存グラフを確認（直接includeだけでなく推移includeとリンク）。VSのビルド構成、Items.props、filters、structure.txtを整合。
5. 既存Sceneテストと固定入力再実行、Rewind後の分岐再現、Demo目視、性能比較を実施。

**テスト:** §8の全該当項目。MSBuild既存Debug/Release x64構成、関連CI、代表Sceneデモ。
**完了条件:** Scene側接続と全利用の移行完了、旧APIに無断の互換破壊なし（計画で承認した変更のみ）、既存テスト結果・性能差・未検証事項の記録。
**リスク:** 検索漏れ、ビルド構成の違い、推移依存、依存循環、履歴資料の誤更新。

### CCS06 — SceneなしのCPU動作・独立利用検証

**対象:** 新規Character/Tests/CharacterStandaloneSelfTests.h/.cpp、最小テストターゲット/利用例、既存CIまたは承認されたテスト構成、利用手順と依存監査記録。

**作業:**
1. TestCharacterEnvironment（平面・仮想Hit・単純なKinematic移動・テストBody状態）をテスト内で実装。実Physicsの同等実装と誤認しない。
2. Scene/Entity/Renderer/Window/GLFW/glTFを生成・リンクせず、Controller、HorizontalVelocityControl、Dash、必要なMath、共通Environmentのみで動作するCPUターゲットを構築。
3. 独立した二つのWorldで同一数値Handleを使用しても混同しないテストを実施。明示状態の保存/復元、同一入力列再実行、無効環境拒否を検証。
4. 直接/推移includeとリンク依存をビルド出力等で監査。必要に応じLinux/Windowsの既存ツールチェーンで確認。
5. 最小外部利用例、環境実装の要件、未対応機能、制約を記録。新規CMakeパッケージ/配布や本格独立Physics Adapterは別承認。

**テスト:** T01〜T12のうち疑似環境で検証可能なもの、T15/T17/T18。実Scene物理の回帰試験とは別扱い。
**完了条件:** SceneなしCPU実行とテスト成功、Scene版との責務境界が実証され、独立実行可能な範囲と制約を文書化。
**リスク:** テスト環境の過剰簡略化、推移リンク依存残存、並列安全性の過大主張。

## 8. テスト・回帰確認

### 8.1 テストマトリクス

| ID | 対象 | 検証内容 |
| --- | --- | --- |
| T01 | 基本入力 | 無入力、歩行、Run/Sprint、斜めClamp、Override優先度、Dash Edge、0dt |
| T02 | 速度制御 | LegacyMoveTowards、Proportional、加減速・Yaw、軌道予測と共通核 |
| T03 | 異常入力 | 負/非有限dt、Config、入力、Override、不完全環境、既存エラーと状態変化 |
| T04 | Ground | Legacy床、Plane、Static/Kinematic、坂、Snap境界、Jump中Snap禁止 |
| T05 | Capsule | 正面/斜め壁、角、SkinWidth、Fraction、Step Up/Down、天井、既存反復上限 |
| T06 | Dynamic Push | 接近/離反、逆質量、水平法線、Scale=0、上限、点力積・角運動への既存影響 |
| T07 | Filter | Static/Kinematic/Dynamic/Plane/Triggerの各組合せ、NoHitとError、EntityなしHit |
| T08 | Platform | 水平/鉛直、階層親移動、Jump継承、床乗換、壁/天井、0dt |
| T09 | Handle | Body破棄、Index再利用、別World、Kinematic→Dynamic、無効Handle |
| T10 | Crush | 単独押し、壁との挟み、相反する複数Body、重複Hit、COM除外、継続/解除Exposure |
| T11 | Ragdoll | 復帰位置、Yaw、Pitch/Roll、接地時速度、Dash Reset、失敗時破棄なし |
| T12 | Rewind | 同一WorldのPose・全運動状態・Platform・Crush・Dash復元、Config保持、再実行、別World拒否/リセット |
| T13 | 外部副作用 | Query準備・呼出・Hit順序、Impulse対象/接触点/回数、失敗途中の旧状態契約 |
| T14 | Scene階層 | World/Local、Scale不変、親移動、既存評価の失敗・更新順 |
| T15 | 複数環境 | 環境切替、非所有寿命、World識別、異なるEnvironmentの独立状態 |
| T16 | Input/Animation | Keyboard/Gamepad合成・未接続、Sprint-aware 3/4 child、Dash、Motion Matching、デモ |
| T17 | 単独コンパイル | 公開ヘッダー単独、禁止依存の推移include/リンクなし、Windows/Linux予定 |
| T18 | 性能 | 同一入力列・dt・Build・初期World、Query/Impulse数、時間、割当回数、ベースライン比較 |

### 8.2 既存テスト・実行入口

確認済みの主なファイル（Root/Root/Raven/Character/Tests）:
- CharacterCapsuleCollisionSelfTests.cpp
- CharacterCeilingCollisionSelfTests.cpp/.h
- CharacterCrushReactionSelfTests.cpp
- CharacterMovingPlatformSelfTests.cpp
- CharacterPhysicsGroundQuerySelfTests.cpp
- CharacterRagdollRecoverySelfTests.cpp
- CharacterSprintLocomotionSelfTests.h
- CharacterVelocityControlSelfTests.cpp/.h

Root/Root/main.cppで確認した既存CLI:
- --test-character-velocity-control
- --test-scene-simulation
- --test-scene-transforms
- --test-character-animation
- --test-animation-runtime
- --test-scene-game-rewind
- --test-scene-rewind-history
- --test-scene-rewind-participants
- --test-scene-rewind-physics
- --test-physics-collision

MovingPlatform、RagdollRecovery、CharacterCapsule、CharacterLocomotionを実行するのは --test-scene-simulation である（CCS00で訂正。--test-scene-transformsはこれらを含まない）。すべての独立テストがどの引数/起動経路で実際に実行されるか、Debug限定条件・assert有効性・終了コードをCCS00で確認し、未実行のケースを別入口で補う。新規CLI候補は --test-character-standalone。未実装コマンドと既存コマンドを混同しない。

### 8.3 比較と完了判定

- 固定seed、固定入力列、同一dt、同一初期Scene/Physics設定・Buildで変更前後を比較。
- フレーム毎のPose、速度、法線、接地、Dash、Platform識別/位置/速度、Crush値、剛体速度・Impulse対象と点・回数・順序、Query結果と回数を記録。
- bool/enum/ID（対応する論理対象）・イベント順・回数は一致を要求。floatは同一演算・同一環境ではビット一致を優先。差異が出た場合は原因を示し、CCS00で事前承認した許容差（位置m・速度m/s・角度rad・時間s）を適用する。事後的に許容範囲を広げない。
- 性能は同条件・複数反復の中央値と分布、割当/Query数を記録。許容閾値は基準測定後CCS00で決定。改善を保証しない。間接呼出・列挙バッファの追加費用を評価。
- Windowsのゲーム/描画/GPU・実機Gamepad未検証は明記。テスト未実行を合格としない。コード分離と物理的正確さの新規保証は区別する。

## 9. 関連計画・ビルド・運用

### 9.1 関連計画との境界

| 関連 | 方針 |
| --- | --- |
| roadmap/animation/Raven_AnimationSystem_Separation_Roadmap.md | Scene連携は接続層へ。Animator側のアルゴリズムを変更しない |
| roadmap/physics/Raven_Physics_Standalone_Roadmap.md | 独立物理Worldを尊重。RigidBodyWorld現行のCapsule Sweep/Ground Query未対応を無視しない |
| roadmap/scene/Raven_Muninn_Scene_Rewind_Roadmap.md | Scene/Rewindの所有・復元契約、調整値保持と互換性 |
| roadmap/raven_ai_lab/RavenAI_Implementation_Roadmap.md | 環境・入力を外部から供給する土台。学習・固定判断tick・並列化は別工程 |
| roadmap/computational_science/Raven_Control_Roadmap.md | CharacterHorizontalVelocityControlとPredictorの共有計算核を維持 |

将来のPhysicsCharacterEnvironmentは別工程候補: RigidBodyWorldのGround QueryとCapsule Sweep、同等filter/Hit情報、Kinematic位置、Dynamic Body列挙、点力積・状態鮮度を実証してから接続する。現在のRayCastでSweepを近似して同等と主張しない。実装・期限・進捗は今回の完了条件に含めない。

### 9.2 リポジトリ管理

- まずstructure.txtで配置を確認。追加/移動/名称変更時は同一PRでstructure.txtと実構成を一致させる。
- Runtime新規ファイルはRaven.Runtime.Items.props、Raven.Runtime.vcxproj.filters。RootテストはRaven.Root.Items.props、Root.vcxproj.filters、main.cpp等の正しい所有ターゲットに登録する。必要な他のターゲット/CIはCCS00で確定。
- 1行1処理/宣言、ifの波括弧、m_/p_、意味付きstruct、既存コメント維持、.h/.cppとテンプレート.h/.inlの分離、日本語コメント・コミット/PR。
- 今回の承認に基づき、roadmap/character/を新設し、既存図書の分類を変更しない。本ファイルのcategory=characterを維持。scripts/roadmap_common.pyのcategory一致規約を満たし、分野説明の設定が必要なら既存manifestのdomainsへ最小追加する（当該管理ファイルを登録時に確認）。
- 同一変更で python scripts/generate-roadmap-index.py と python scripts/validate-roadmaps.py を実行し、README一覧・件数・ID・リンクを検証。新規文書をlegacy例外へ追加しない。
- 進捗・検証状態は証拠に基づいて更新し、未確認構成を明記。master直接登録/マージは別承認。各Milestoneは作業ブランチ・PRで完結させる。

## 10. 計画全体の完了判定

- [ ] CharacterControllerの全公開API・本体translation unit・保存状態からScene、ECS Components、Entity、PhysicsWorldへの依存を除去。
- [ ] CharacterControllerにCore/Input、GLFW、glTFアニメーション依存がない。
- [ ] Scene接続層のGround/Capsule・剛体・階層・点力積の変換・生存契約を確認。
- [ ] Legacy GroundHeightと物理環境付き運動の責務・エラーが区別されている。
- [ ] Moving Platform・Crush、Ragdoll復帰、Muninnの状態・既存動作を回帰検証。
- [ ] Animation/Motion Matching、Player入力、Demo等の既存呼出移行を完了し、意図しない変更がない。
- [ ] SceneなしのCPUテストで動作と依存分離を検証。
- [ ] ビルド・テスト・回帰・性能差・未検証事項、全工程承認/PR/基準SHAを記録。
- [ ] structure.txt、VS登録、ロードマップメタデータとREADMEを整合。

### 進捗表

| Milestone | 開始承認 | 実装 | 検証 | 記録/PR |
| --- | --- | --- | --- | --- |
| CCS00 | 2027-01-03 ユーザー依頼 | 記録済み・レビュー待ち | partial（Linux） | [CCS00基準](CCS00_Baseline.md) |
| CCS01 | 未承認 | 未着手 | not-run | — |
| CCS02 | 未承認 | 未着手 | not-run | — |
| CCS03 | 未承認 | 未着手 | not-run | — |
| CCS04 | 未承認 | 未着手 | not-run | — |
| CCS05 | 未承認 | 未着手 | not-run | — |
| CCS06 | 未承認 | 未着手 | not-run | — |

本文の構成・APIは提案。CCS00で確定する設計、エラー時の部分更新、World識別、全呼出・CI構成、実測基準を未確定として扱う。各マイルストーンの結果を反映し、定義済み範囲の完了条件を満たした段階でcompletedを判断する。

## 11. 参照（調査時点）

- AGENTS.md・structure.txt・roadmap/README.md（master、および先行調査基準）
- https://github.com/kou42/Raven/blob/27406d02777af9ea017263d96ccabf95daa41cbf/Root/Root/Raven/Character/CharacterController.h
- https://github.com/kou42/Raven/blob/27406d02777af9ea017263d96ccabf95daa41cbf/Root/Root/Raven/Character/CharacterController.cpp
- https://github.com/kou42/Raven/blob/27406d02777af9ea017263d96ccabf95daa41cbf/Root/Root/Raven/Character/CharacterControllerMovingPlatform.cpp
- https://github.com/kou42/Raven/blob/27406d02777af9ea017263d96ccabf95daa41cbf/Root/Root/Raven/Physics/RigidBody/RigidBodyWorld.h
- 2027-01-02 JST: Notion運用ガイド0.0.7・raven-development・cpp-implementation参照済み。文書はリポジトリ固有計画として管理予定。今回の登録物は登録時点で実装未着手。
