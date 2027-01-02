---
schema_version: 1
id: animation-system-separation
title: "Raven AnimationSystem Scene依存分離ロードマップ"
category: animation
document_type: roadmap
status: validating
verification: partial
reviewed_at: "2027-01-02"
scope: "ANS01〜ANS07: Scene依存分離、CPU Animation境界、Batch/Job/Standalone Library計画"
status_evidence: "ANS01〜03 #699〜701統合、ANS03 CI成功。ANS04 #702統合。ANS05 #703、ANS06 #704統合、Windows Debug/Releaseビルド成功。ANS07 CMakeの独立ライブラリ、LinuxのDebug/Releaseでインストールと外部利用まで成功、PR確認待ち。Windows Scene回帰の実行は未検証（§11）"
tags:
  - animation
  - scene
  - architecture
  - standalone
---

# Raven AnimationSystem Scene依存分離ロードマップ

| 項目 | 内容 |
| --- | --- |
| 作成日 | 2027-01-02 JST |
| 調査基準 | [master 27406d02](https://github.com/kou42/Raven/commit/27406d02777af9ea017263d96ccabf95daa41cbf) |
| 対象 | Raven Animation / Scene / 既存ビルド・テスト |
| 正本の配置 | `roadmap/animation/Raven_AnimationSystem_Separation_Roadmap.md` |
| 現在の状態 | ANS01〜06 #699〜704統合済み。ANS07 独立ライブラリ（`Raven::AnimationCPU`）を実装・検証、PR確認待ち |
| 検証 | ANS03のCIは成功（Scene回帰の実行未確認）。ANS04 CPU全実cppのDebug/Release相当Build/Link/実行・推移include監査成功。ANS05 LinuxでScene回帰・SignalBake・Rewindの実行成功、Windows実行は未確認。ANS07 Linuxで外部からの利用まで成功（§11） |

## 1. 目的、承認範囲、非目標

### 1.1 目的

- `AnimationSystem` の公開API及び実装から Scene、ECS、Physics、Scene用診断への直接依存を排除する。
- Animationの再生・評価を、Sceneを生成しない呼び出し側でも利用可能にする。
- Scene固有の走査、適用可否判定、Transform反映を `SceneAnimationSystem` に移管する。
- 既存のアニメーション、階層Transform、Physics、Pause、Muninn/Rewindの動作を維持する。
- 将来の JobGraph、RavenAI、RavenLab、独立ライブラリ化への境界を作る。ただし実装範囲を不必要に拡大しない。

### 1.2 承認ゲート

2027-01-02、ユーザーはAnimationSystem / SceneAnimationSystemの2層構成と詳細実装計画の作成を承認し、続いて本計画書を roadmap/animation/ にmasterへ直接登録することを承認した。続いて2027-01-02、ANS01の開始を明示承認。ANS01はPR #699でmasterへ統合。2027-01-02、ユーザーはANS02の開始を明示承認。ANS02はPR #700でmasterへ統合。2027-01-02、ユーザーはANS03の開始を明示承認。ANS03はPR #701でmasterへ統合済み。2027-01-02、ANS04のみ開始明示承認。ANS04はPR #702でmasterへ統合済み。2027-01-02、API名・入出力構造・Scene適用可否の再提示を経て、ANS05（A〜D、Scene適用を含む）の開始を明示承認。ANS05はPR #703でmasterへ統合済み。2027-01-02、ユーザーがANS06の開始を指示し、これを§11のANS06計画に対する開始承認として記録。ANS06はPR #704でmasterへ統合済み。2027-01-02、配布形態（CMakeの静的ライブラリ、install、find_package）の提示を経て、ANS07の開始を明示承認。masterへの直接コミット・マージは未承認。

リポジトリの AGENTS.md §1.1 に従い、ANS01〜ANS07はそれぞれ開始前に対象・テスト・完了条件・リスクを提示し、個別に開始承認を得る。計画をmasterへ直接登録する場合も明示承認が必要。追加範囲が必要なら停止・再承認。各マイルストーンの終了後は結果を記録し、次工程開始の承認を待つ。

### 1.3 非目標

- Animation全体のStandaloneライブラリ化、CMake公開パッケージ化。
- Renderer、RHI、glTF、Skeletal Mesh、UI Animationなどの全面改修。
- ECS/View/ComponentStorageの置き換え、Animator永続登録、バッチ更新・並列化。
- Animator/StateMachineの再生アルゴリズム、データフォーマット、重心モード、座標系変更。
- Dynamic Bodyに対するRoot Motion/物理連携の新仕様。
- Sceneの更新順、固定時間Step、Pause/Rewindの動作変更。
- 新規プロファイラ、例外処理、dt正規化規則の導入。

## 2. 現状調査

### 2.1 対象ソースと依存関係

基準コミットの `Root/Root/Raven/Animation/AnimationSystem.h` は `static void Update(Scene& scene, float deltaTime)` を公開する。
実装の直接includeは Animator、AnimatorStateMachine、Scene/Components、Scene/Scene、Physics/RigidBodyDynamics、Core/CPUProfiler。

現行処理:

1. `scene.View<AnimatorComponent, TransformComponent>()` を走査。
2. Disabled/Invalid AnimatorComponentをスキップ。
3. RigidBodyComponentがあれば Dynamic、IsCenterOfMassBlocked()、非LegacyOriginモードをスキップ。
4. StateMachineがあればStateMachine::Update、なければAnimator::Updateを1回呼ぶ。
5. Component.InstanceのGetCurrentPoseを取得。
6. QuaternionをEulerへ変換し、Position/Scaleを含めTransformComponentを構築。
7. LocalTransformComponentがあればSetLocalTransform、失敗時は `Animation.Transform.RejectedInputs` カウンターを加算。なければWorld互換TransformComponentへ代入。

関連する既存API:
- `Animator::Update(float)`、`GetCurrentPose()`、`GetCurrentTime()`。
- `AnimatorStateMachine::Update(float)` は内部でAnimatorを更新する。
- `AnimatorStateMachine::GetAnimator()` は参照を返す。
- `TransformPose` は AnimationClip.h に定義される値型（Position/Rotation/Scale）。
- AnimatorComponentはInstanceと任意のStateMachineをshared_ptrで保持。StateMachine自体はAnimatorの非所有参照を持つ。
- SceneCameraSystem/SceneTransformSystemというScene固有Systemの既存先例がある。

### 2.2 呼び出し元・登録先

調査時のコード検索 `AnimationSystem repo:kou42/Raven` は17件。実行呼び出しとしてScene.cppとRoot/Tests/AnimationSignalBakeIntegrationTests.cpp（2箇所）を確認。SceneTransformSelfTests.cppには既存Systemのincludeがある。その他はコメント、進捗記録、構造・登録一覧。着手時に再検索し、検索結果の漏れをローカルgit grep等で補完する。

| ファイル | 確認内容 |
| --- | --- |
| Scene/Scene.cpp | OnUpdate内、Game Logic後、World Transform評価前に呼ぶ |
| Scene/SceneGame.cpp | Animation更新前にStateMachineパラメータを更新するコメント |
| Scene/SceneGameAnimation.cpp、Scene/SceneGame.h | デモ設定と連携経路に関するコメント |
| Scene/Components.h | AnimatorComponent所有・更新契約 |
| Animation/AnimationClip.h | Quaternion/Euler境界のコメント |
| Scene/Tests/SceneTransformSelfTests.cpp | 親付きKinematic/Static、Dynamic保護、回転規約などの既存検証 |
| Root/Tests/AnimationSignalBakeIntegrationTests.cpp | Bake済みClipをScene経由で更新、削除後のClip寿命を確認 |
| Root/Root/Raven.Runtime.Items.props / Raven.Runtime.vcxproj.filters | Runtimeのcpp/header登録 |
| Root/Root/Raven.Root.Items.props / Root.vcxproj.filters / main.cpp | 既存Animation/Scene self-testの登録と呼び出し |
| Root/Root/Root.vcxproj | AnimationSignalBakeIntegrationTests.cppをRavenUIGPUTestモードで登録 |
| structure.txt | Raven配下ファイル一覧 |

上表のScene/・Animation/で始まる相対パスは `Root/Root/Raven/` を起点とする。履歴ロードマップの記述は当時の記録であり、原則として一括置換しない。

## 3. 目標アーキテクチャ

```mermaid
flowchart TD
    S[Scene::OnUpdate] --> SA[SceneAnimationSystem]
    SA --> ECS[Scene / ECS / Transform]
    SA --> P[Physics ownership policy]
    SA --> A[AnimationSystem]
    A --> AN[Animator]
    A --> SM[AnimatorStateMachine]
    SM --> AN
    AN --> PO[TransformPose / SkeletonPose]
```

依存方向: Scene連携層 → Animation Runtime。AnimationSystemからSceneへの逆方向依存は禁止する。Scene連携のための抽象Scene、仮想インターフェース、コールバック注入、グローバル登録表は導入しない。

| 責務 | AnimationSystem | SceneAnimationSystem |
| --- | --- | --- |
| 時間の更新・State遷移 | 担当 | 呼び出しのみ |
| Pose取得 | 担当 | 値を消費 |
| 対象検索・Enabled/Valid | なし | 担当 |
| Physics所有権/CoM制約 | なし | 担当 |
| Euler変換・Local/World反映 | なし | 担当 |
| Scene用Profilerカウンター | なし | 担当 |
| Animator・Sceneの永続所有 | なし | なし（既存Component所有を維持） |

### 3.1 配置予定

```text
Root/Root/Raven/
  Animation/
    AnimationSystem.h
    AnimationSystem.cpp
    Tests/
      AnimationSystemSelfTests.h      [新規]
      AnimationSystemSelfTests.cpp    [新規]
  Scene/
    SceneAnimationSystem.h           [新規]
    SceneAnimationSystem.cpp         [新規]
    Scene.cpp
    Components.h
    Tests/SceneTransformSelfTests.cpp
Root/Tests/AnimationSignalBakeIntegrationTests.cpp
roadmap/animation/Raven_AnimationSystem_Separation_Roadmap.md
```

新規テストファイルの登録先は既存のBlendTreeRuntimeSelfTestsに合わせる。新規SceneSystemはRaven.Runtimeへ配置。RuntimeとRootのテスト登録を混同しない。

## 4. API仕様

### 4.1 AnimationSystem（最終形）

```cpp
#pragma once

#include "Raven/Animation/AnimationClip.h"

namespace Raven
{

class Animator;
class AnimatorStateMachine;

class AnimationSystem
{
public:
    // Animatorを1回更新し、評価されたTransformPoseを返します。
    static TransformPose Update(
        Animator& animator,
        float deltaTime);

    // StateMachineを1回更新し、紐づくAnimatorのPoseを返します。
    static TransformPose Update(
        AnimatorStateMachine& stateMachine,
        float deltaTime);
};

}
```

戻り値を値とし、呼び出し後のAnimator更新や破棄により参照が無効化されることを防ぐ。TransformPose型をAPI使用者が追加includeなしで扱えるようにAnimationClip.hを直接includeする（初期提案の前方宣言からの具体化）。型の独立ヘッダー分割は今回非対象。

```cpp
TransformPose AnimationSystem::Update(
    Animator& animator, float deltaTime)
{
    animator.Update(deltaTime);

    return animator.GetCurrentPose();
}

TransformPose AnimationSystem::Update(
    AnimatorStateMachine& stateMachine, float deltaTime)
{
    stateMachine.Update(deltaTime);

    return stateMachine.GetAnimator().GetCurrentPose();
}
```

- 引数は非nullの参照。所有権を移動しない。呼び出し中は対象及びStateMachineが保持するAnimatorが生存すること。
- StateMachine付きでは追加のAnimator::Updateを呼ばない。
- dtの単位・有効値・無効値の処理は既存Animator/StateMachineに委譲し、独自のclamp/skipを追加しない。
- 返す値はTransformPose。Skeletal Pose、Property Sample等は既存Animator APIで取得する。
- 新たなヒープ確保、仮想関数、共有グローバル状態、Scene識別子を追加しない。
- ANS01のみ旧Update(Scene&, float)を一時互換APIとして併存。ANS02で完全除去。

### 4.2 SceneAnimationSystem

```cpp
#pragma once

namespace Raven
{

class Scene;

class SceneAnimationSystem
{
public:
    // ECSに登録されたAnimatorの評価結果をScene Transformへ反映します。
    static void Update(Scene& scene, float deltaTime);
};

}
```

内部実装は既存ループと判定を移設し、更新部分だけ新APIへ切り替える。

Component.InstanceとStateMachine.GetAnimator()は通常同一インスタンスであることが契約。既存コードはStateMachineを更新した後にComponent.InstanceからPoseを取得するため、単純にStateMachine側の戻り値だけを採用すると不一致データの挙動が変わる。初回改修では旧挙動を維持する: StateMachine更新後はComponent.InstanceのPoseを読む（正常時、戻り値と同じ）。不一致の拒否・修復・診断は別途承認。新規の永続参照は作らない。

実装の概略:

```cpp
Animator& animator = *animatorComponent.Instance;

TransformPose pose;
if (animatorComponent.StateMachine != nullptr)
{
    AnimationSystem::Update(
        *animatorComponent.StateMachine, deltaTime);
    pose = animator.GetCurrentPose();
}
else
{
    pose = AnimationSystem::Update(animator, deltaTime);
}

// 既存のLocal/Legacy変換と適用処理をScene側で実行。
```

有効な参照で不一致が発生したケースを回帰対象にする。dangling参照の安全化までは保証しない。独立APIは値を返すが、Scene側で不要なコピーが実測上問題となる場合は、同じ意味を保って最適化案を提示する。

## 5. 不変条件（変更禁止事項）

| ID | 現行挙動 / 維持条件 |
| --- | --- |
| INV-01 | AnimatorComponentとTransformComponentを同時に持つ対象のみを更新。Enabled=false、Instance=nullは更新もTransform反映もしない。 |
| INV-02 | RigidBodyなしは更新可。Dynamic、CoM blocked、非LegacyOriginは判定が先に実行され、Animator/StateMachineとも時間更新しない。 |
| INV-03 | Static/KinematicのLegacyOriginかつ非blockedは従来どおり更新。 |
| INV-04 | StateMachineあり/なしで片方だけを1回更新。StateMachine自身はAnimatorを内部更新する。 |
| INV-05 | PoseのPosition/Scaleを変更せず利用。QuaternionはAnimation境界内で維持。Local経路はph::PhysicsEulerFromOrientation、Legacy経路はToEulerXYZを継続。 |
| INV-06 | Local有効時はScene::SetLocalTransform経由のみ。失敗時にAnimation.Transform.RejectedInputsを1増加、Worldへの直接代入で回避しない。失敗前に進んだAnimation時間を巻き戻さない。 |
| INV-07 | Legacy経路では既存TransformComponentへ代入する。 |
| INV-08 | Scene.OnUpdateのGame Logic → Pause判定 → Animation → EvaluateWorldTransforms → Physics → Layer → Destroy Queue → World評価 → Rewind記録の順序を維持。Rewind Preview/停止時の早期returnを変更しない。 |
| INV-09 | 既存ProfilerのScene.Animationスコープ、拒否Counter名・位置を維持。 |
| INV-10 | View中にComponent追加・削除などの構造変更を行わず、参照をフレームまたぎで保持しない。Scene跨ぎのAnimator登録を追加しない。 |
| INV-11 | shared_ptr/Clip/StateMachineの所有関係、生成・破棄・Snapshot・復元責務を変更しない。 |
| INV-12 | 現行の複数Entityが同一Animatorを共有する場合の走査単位の挙動を勝手に変更・重複排除しない。 |

## 6. 実装マイルストーン（依存関係）

```text
ANS01: Scene非依存API追加、既存API一時維持
   ↓
ANS02: Scene連携移行、旧API完全除去
   ↓
ANS03: 回帰・依存性・ビルド検証、結果記録
```

ANS01は移行準備であり、Scene依存除去の完了ではない。ANS02で構造的に分離し、ANS03で採用範囲の完了を判定する。

### ANS01 — Scene非依存更新API導入

**開始条件:** 本計画のうちANS01を明示承認。その時点のmaster、AGENTS.md、structure.txt、関連APIと未マージPRを確認。

**対象ファイル**
- Animation/AnimationSystem.h、.cpp
- Animation/Tests/AnimationSystemSelfTests.h、.cpp（新規）
- Root/Root/Raven.Root.Items.props、Root.vcxproj.filters、main.cpp（新規テストを登録）
- structure.txt
- 本ロードマップ又は実装記録（承認された登録範囲内）

**実装指示**
1. 現行実装の基準コミットと呼び出し結果、テスト結果を記録。
2. Animator&とAnimatorStateMachine&を受け取るUpdateオーバーロードを追加。
3. 旧Update(Scene&, float)はANS02まで保持し、Scene連携コードは移動しない。新APIはSceneデータを利用しない。
4. 新規テストはSceneをinclude/生成せず新APIを検証。既存 `--test-animation-runtime` に登録し、通常Debug self-test経路にも同じ入口を登録する（二重呼び出しがないことを確認）。
5. プロジェクト登録、structure.txt、関連コメントを更新。
6. 変更差分・インクリメンタルBuild・対象テスト確認後、結果を記録。

**検証:** A01〜A06、A08（§7）。Debug Runtimeのビルドと `--test-animation-runtime`。既存Scene回帰を可能な範囲で実行。完全なScene非依存リンクはANS03で検証する。

**完了条件:** 新旧APIが併存し、既存呼び出しが継続可能。新APIが正しいPose・時間を返し、1回だけ更新する。追加テストが実行経路に接続され、Build/実行ログがある。

**リスク:** StateMachine二重更新、戻り値の不完全型、テスト登録漏れ、旧APIの誤った恒久化。いずれも完了条件で確認。

#### ANS01 実装・検証記録（2027-01-02）

- 開始承認: 2027-01-02、ANS01のみ。
- 基準: master `c8d199b811c8839dec795b9086af4919cb3e6a09`（未マージPRなしを確認）。
- Animator& / AnimatorStateMachine&の値返却型Updateを追加。公開ヘッダーはAnimationClip.hを直接include。旧Sceneオーバーロードの関数本体は基準と完全一致。
- 新規AnimationSystemSelfTestsをRuntimeテストCLI（suites=2）とDebug Startupへ登録。Runtimeソース一覧ではなくRootのテスト一覧・filtersおよびstructure.txtを更新。
- A01〜A06: Linux GCC 14.2、C++23、-O0、-ffunction-sections / --gc-sections。新APIの2関数を実装ファイルからそのまま抽出した一時翻訳単位、既存Animator/StateMachine/Clip/BlendTree/Skeleton/Coreソース、新規テストをコンパイル・リンク・実行。5ケース成功（終了コード0）。A08: 公開ヘッダーを最初にincludeするScene非依存の一時入口と、新規テスト翻訳単位をコンパイル。直接更新との比較で時間・Pose・CrossFade・再生境界を確認した。
- これはANS01の限定検証であり、Sceneを含む元のAnimationSystem.cpp全体のコンパイル、Windows Debug/Release、--test-animation-runtimeの実行、既存Scene回帰、完全な独立ライブラリ検証ではない。Windows CIとANS03の検証を別途記録する。
- ANS01のPR #699はmasterへ統合済み（e3bf0873）。Roadmap validation / Physics Standalone CPU成功、Windows BuildはANS02記録時点で実行中。Windows実行検証の未達は隠さずANS02以降の検証へ引き継ぐ。ANS01では既存Scene側の動作・所有権判定・Euler変換を変更していない。

### ANS02 — SceneAnimationSystemへ移管

**依存:** ANS01完了と開始承認。基準masterへANS01が統合済みであること。

**対象ファイル**
- Animation/AnimationSystem.h、.cpp
- Scene/SceneAnimationSystem.h、.cpp（新規）
- Scene/Scene.cpp、Components.h、SceneGame.cpp、SceneGameAnimation.cpp、SceneGame.h（必要なコメントのみ）
- Animation/AnimationClip.h（境界コメントのみ）
- Scene/Tests/SceneTransformSelfTests.cpp
- Root/Tests/AnimationSignalBakeIntegrationTests.cpp
- Root/Root/Raven.Runtime.Items.props、Raven.Runtime.vcxproj.filters
- structure.txt、必要な現行文書のみ

**実装指示**
1. 旧UpdateのループをSceneAnimationSystem.cppへ移し、新APIによる更新に変更する。
2. 物理所有権ガード、Local/Legacy回転変換、拒否Counter、処理順をそのまま維持する。
3. Scene.cppのincludeとOnUpdate内呼び出しをSceneAnimationSystemへ変更。ProfiledTraceScopeや早期returnは維持。
4. SignalBakeIntegrationTestsの2呼び出しとincludeをSceneAnimationSystemへ移行。Clip寿命/Entity削除検証を維持。
5. SceneTransformSelfTestsの不要include整理、必要な追加回帰テスト。既存テストの期待値を分離のためだけに変更しない。
6. 旧SceneオーバーロードとAnimationSystemのScene/Physics/Profiler include・Scene前方宣言を完全除去。
7. コメントの責務説明を新境界に更新。歴史的ロードマップ・CSVは変更しない。
8. Runtime Items.props、filters、structure.txtへ新cpp/hを登録。Root側にRuntime cppを二重登録しない。
9. `git grep` 等で旧呼び出し・Scene依存を再調査。新旧APIが同じフレームに両方呼ばれていないことを確認。
10. A/B系回帰テストの実行、差分確認、結果記録。

**検証:** A01〜A08、B01〜B12（§7）。Debug Runtime、Sceneテスト、Animation Signal Bake integration、Rewind対象テスト。

**完了条件:** AnimationSystemのファイルにScene/ECS/Physics/Scene用Profiler参照がない。Scene連携はSceneAnimationSystemに一元化され、旧公開APIの利用箇所がない。新規ファイルのコンパイル・リンク・テストが成功し、挙動不変条件を満たす。

**リスク:** Local/Legacy Eulerの混同、CoMガード漏れ、失敗時Counter漏れ、Rewind/Pause挙動変化、登録漏れ。従来コードの移設を優先し、整理や最適化は混ぜない。

#### ANS02 実装・検証記録（2027-01-02）

- 開始承認: 2027-01-02、ANS02のみ。基準master `e3bf0873721cd5831c5c3929dd3c107249897e71`（PR #699統合済み、未マージPRなし）。
- SceneAnimationSystem.h/.cppをSceneへ追加。既存のECS View、Enabled/Valid・Physics所有権ガード、Local/Legacy Euler変換、SetLocalTransform拒否Counterを移設。更新だけをANS01のAnimationSystem APIへ委譲。
- 不一致StateMachine/Instanceの既存動作を維持（Machine側の時刻、Instance側の適用Pose）。旧Sceneオーバーロード・Scene/Physics/Profiler include・Scene前方宣言をAnimationSystemから除去。
- Scene::OnUpdate呼び出し、SignalBake Integrationの2箇所、現行コメント、Runtime Items.props/filters/structure.txtを更新。既存Scene更新順やPause/Rewind早期return、履歴ロードマップを変更していない。
- SceneTransformSelfTestsにLegacy TRS、無効/Disabled、StateMachine単一更新、参照不一致、非DynamicのShapeCenter/blocked、Local入力拒否とCounterの追加検証。既存Kinematic/Dynamic/Static階層テストに時間進行の検証を追加。TransformなしEntityは既存Scene APIがTransformの削除を拒否するため新規不正生成テストを設けない。
- A01〜A06/A08: Linux GCC 14.2 / C++23、-O0、-ffunction-sections / --gc-sections。今回は抽出でなく分離後のAnimationSystem.cpp実体、既存Animation/Coreソース、新規テスト入口でBuild/Link/実行（5ケース、終了コード0）。Scene/Physics/Rendererのオブジェクトをリンクしていない。
- GCC -MMでAnimationSystem.cppの推移includeを監査し、Scene/Physics/Renderer/CPUProfiler参照なし。SceneAnimationSystem.cpp、SceneTransformSelfTests.cpp、AnimationSignalBakeIntegrationTests.cppはLinuxでオブジェクトコンパイル成功。共通Components.hの既存Mesh/Material同名メンバにGCC -Wchanges-meaningが発生するため、その警告のみ -Wno-error=changes-meaning で非エラー化した（リポジトリ設定・既存クラスは変更なし）。
- B01〜B12の実行、A07既存Runtime回帰、Windows Debug/Release Build、Scene SignalBake/Rewind実行は未確認。オブジェクトコンパイルと実行を混同しない。ANS03にて全体比較を行う。ANS02の構造的分離差分を作成した段階であり、本計画全体は未完了。

### ANS03 — 回帰検証・依存監査・完了判定

**依存:** ANS02完了と開始承認。

**対象ファイル:** 既存/新規テスト、必要な検証用最小ハーネス、ロードマップと検証記録。仕様を変更する修正は追加承認対象。

**実装・検証指示**
1. 基準コミットと最終コミットの同一入力について、再生時刻・Pose・Local/World TRS・物理境界・Counterを比較。
2. AnimationSystem.h単独includeの翻訳単位及びScene非依存の最小Consumerをコンパイルする。必要なAnimation＋Math/Core等の依存を洗い出し、Scene/Physics/Rendererのオブジェクトをリンクしない検証を試みる。Core等の既存間接依存が障害になる場合は、原因と範囲を明記して再計画し、未達を成功扱いしない。
3. コンパイラ依存出力でAnimationSystem.cppの推移includeを監査（MSVC /showIncludes等）。直接依存検査と推移依存検査を分ける。Animation全域が独立しているとの主張は行わない。
4. Windows Debug及びReleaseの通常Build、Debugアサーション付き回帰（Releaseではアサーション無効化に注意）、必要なSignal Bake/Rewindテストを実行する。
5. 失敗、未実行、実機描画/GPU未検証などを切り分けて記録。性能比較を行う場合、Release同条件・複数回で計測し、未実測の速度向上を主張しない。
6. ロードマップの検証状態を証拠から更新。README生成と検証を実行。個別実装記録に基準/最終SHA、対象構成、コマンド、成功/失敗数、ログ位置、残課題を残す。

**完了条件:** §9の全必須ゲート合格。独立Consumerが必要な依存のみでBuild/Link/実行できたことを証明するか、未達を別途再承認した限定範囲として扱う（当初の完全完了条件を自動で緩和しない）。

**リスク:** Windows/VS環境不足、間接依存、Releaseテスト空洞化、既存CIの無関係な失敗。原因と未検証項目を記録し、合格を偽装しない。

#### ANS03 実装・検証記録（2027-01-02）

- 開始承認: 2027-01-02、ANS03のみ。作業基準 master [8acb27ba](https://github.com/kou42/Raven/commit/8acb27ba0ba72c772f030f82e6dc666b900de155)（#700統合済み）。挙動比較基準は分離前 [27406d02](https://github.com/kou42/Raven/commit/27406d02777af9ea017263d96ccabf95daa41cbf)。最終SHAとCIはANS03 PRで確認する。
- 本体の仕様、公開API、Sceneの更新順、Visual Studio設定は変更しない。既存AnimationSystemSelfTests.cppにSkeleton・BlendTree比較を追加。SceneTransformSelfTests.cppには分離前実装をテスト専用の比較オラクルとして固定し、同じ期待値テストを両経路で評価する。追加の2 Scene比較は同じClip・親子構成、Static/Kinematic/Dynamic、dt=0/0.25/0.125で時間・Pose・Local/World Matrixを照合する。TransformなしのEntityも追加。
- 独立Consumerの手順: リポジトリルートで `python scripts/test-animation-standalone.py`。Linux GCC 14.2、C++23、Debug相当 `-O0 -g`、Release相当 `-O2 -DNDEBUG`。15個の実cpp（Animation 10、テスト1、Core 4）とMathヘッダーを利用し、Scene/Physics/Renderer/RHIのcppはリンクしていない。公開ヘッダー単独翻訳単位も `-fsyntax-only` で確認。依存ログとバイナリの既定出力は `artifacts/animation-separation/`。ReleaseでもCheck/abortが有効。
- GCC `-MM` でヘッダー単独、Consumer、全15cppの17翻訳単位を監査し、Scene/Physics/Renderer/RHI/CPUProfilerの依存なし。標準/システムヘッダーを除いたプロジェクト依存の監査であり、Animation全域の独立化や正式ライブラリ化は未実施。
- A01〜A08: 両構成で全8 ID成功、失敗0（6テスト関数＋ヘッダー/Consumer検証）。A07は2つの等長Clip、BlendParameter=1、1 Boneの位置を6/7/8/9と期待値比較し、既存Animator直呼びとの骨Local/Global Poseも比較。
- B01〜B08・B11・B12: テスト追加/既存テスト利用、Scene比較テストのオブジェクトコンパイル成功。Scene全体のLink/実行は未実施。GCCでは既存Components.hのMesh/Material型名とメンバ名の衝突に起因する2警告を `-Wno-error=changes-meaning` で許容した（製品コード変更なし）。Counter=1・拒否時Transform不変は両経路同じ期待値に対して検証する設計であり、実測結果は未取得。
- B09（Scene Pause/Rewind/固定Stepゼロ）、B10（SignalBake寿命/Index再利用）: 既存テスト入口を維持。実行未確認。B01〜B12の実行済みIDは0、未実行12。基準Sceneとの差分実測や更新順の動的確認も未実施。
- D01〜D03: 直接/推移依存、単独include、実cppのLink/実行を確認。D04: 既存登録・確認済みの呼び出し元（Scene.cpp、AnimationSignalBakeIntegrationTests.cpp）の移管は維持。新規C++ファイルなし。コード検索索引に旧呼び出しが残って表示されたため、該当2ファイルを基準SHAの実内容で確認した。D05: Windows未実行。#700 CIはRoadmap validation・Physics Standalone CPU成功、Windows Build実行中（確認時点）。D06: 既存Raven内ファイル構成不変、README再生成/検証を実施。
- **判定: validating / partial。** §9の完全完了条件は未達。Windows Debug/Release通常BuildとDebugのScene/SignalBake/Rewind実行、B12全比較結果の確認、CI結果記録およびユーザーの終了判断が残る。ANS04以降および本番Standalone Library化、性能、GPUは今回対象外。

## 7. テスト仕様

全項目は計画時点で未実施。再現可能な小規模Clip、既存の数学・Transform扱いを利用する。数値比較は同一環境で既存テストの許容誤差を踏襲し、位置・時間の期待値、回転の行列/同値Quaternion比較を明示する。Quaternionのqと-qを異なる姿勢として誤判定しない。

### 7.1 Animation単体

| ID | ケース | 判定 |
| --- | --- | --- |
| A01 | duration 2秒、線形Position Clip、0.25秒更新 | 時間が0.25秒だけ進み、Sample(0.25)と一致 |
| A02 | StateMachineにClipを設定し0.25秒更新 | Animator時刻が0.5秒にならず、1回分のみ進む |
| A03 | StateMachineのパラメータ・遷移・CrossFade | 既存StateMachine直呼び結果と時間・Pose・遷移が一致 |
| A04 | Pose戻り値を保持したまま次回更新 | 取得済みPose値が変化しない |
| A05 | 0 dt、停止、非Loop終端、Loop境界 | 既存Animator直呼びと時間・Pose一致 |
| A06 | 複数Animatorが同一Clipを共有 | 更新していないAnimatorの時刻が変化しない |
| A07 | Skeleton/BlendTree付きAnimator | 既存RuntimeのPose評価を維持（回帰を利用） |
| A08 | Sceneなしのテスト翻訳単位 | Sceneをinclude/生成せず新APIを使用可能 |

### 7.2 Scene/Physics連携の回帰

| ID | ケース | 判定 |
| --- | --- | --- |
| B01 | Animatorなし、Transformなし、Disabled、null Instance | 更新・書込みなし |
| B02 | RigidBodyなし＋Legacy World | 時間、Position、Scale、Legacy Eulerが一致 |
| B03 | Static/Kinematic＋LegacyOrigin/非blocked | 既存通り更新し、Physics前に姿勢反映 |
| B04 | Dynamic Body | Animator時間とStateMachineが進まず、TransformはPhysics所有 |
| B05 | CoM blocked又は非LegacyOrigin | Dynamic以外でも旧条件通りスキップ（既存の有効なセットアップ使用） |
| B06 | 親付きLocal＋複数軸回転 | Local Pose、合成World Matrix、Physics入力が一致 |
| B07 | Local入力拒否 | Counterが1増加、世界姿勢の迂回上書きなし、時間は既存通り更新済み |
| B08 | StateMachineあり、正常なInstance対応 | 1Frameにつき1回評価、Pose適用一致 |
| B09 | Pause、Rewind Preview、再開、固定StepゼロのFrame | 更新停止・再開・階層同期の旧挙動を維持 |
| B10 | Entity破棄後のSignalBake Clip寿命、Index再利用 | 古い参照を保持せず、既存寿命/再生成テスト合格 |
| B11 | Component.InstanceとStateMachine.Animatorが異なるが両方生存 | 旧挙動: StateMachine側の時間更新、Instance側のPose適用。新規修復なし |
| B12 | 同一入力のScene統合比較 | 基準・改修後の時間/Pose/TRS/Counter/更新順が一致 |

### 7.3 依存性・ビルド

| ID | ケース | 判定 |
| --- | --- | --- |
| D01 | AnimationSystem.h/.cppソース監査 | Scene、Entity、Component、Physics、CPUProfilerを直接参照しない |
| D02 | コンパイラinclude監査 | AnimationSystemの推移依存にScene/Physics/Renderer/RHIが入らないことを確認。既存間接依存検出時は差分と原因を記録 |
| D03 | Scene非依存Consumer | Animator/StateMachine両方の更新がBuild、Link、実行できる |
| D04 | 全利用箇所とビルド登録 | 旧Update(Scene&,float)が消滅し、新規cpp/h/テストの登録漏れ・重複がない |
| D05 | Windows Debug/Release | 既存Runtime/RootがBuild成功。変更起因の未解消Warning/Errorなし |
| D06 | 文書・構造 | structure.txt、ロードマップFront MatterとREADME生成チェックが一致 |

## 8. 検証手順とコマンド（予定）

実際の環境・出力先・スクリプト引数は着手時の基準コミットで再確認する。現在の調査では下記の入口を確認した。VS Developer PowerShell等を利用し、既存ビルド手順に従う。ログ全文を無条件に表示せず、終了コード・失敗件数・警告・必要箇所を記録する。

```powershell
# リポジトリルートで依存・利用箇所を確認
git grep -n "AnimationSystem"
git grep -n -E "Raven/(Scene|Physics|Renderer)/|CPUProfiler" -- Root/Root/Raven/Animation/AnimationSystem.h Root/Root/Raven/Animation/AnimationSystem.cpp

# 通常アプリケーションのビルド
msbuild Root/Root.sln /m /p:Configuration=Debug /p:Platform=x64
msbuild Root/Root.sln /m /p:Configuration=Release /p:Platform=x64

# Animation単体・Scene経路（Debug）
& "./Root/x64/Debug/Root.exe" --test-animation-runtime
& "./Root/x64/Debug/Root.exe" --test-character-animation
& "./Root/x64/Debug/Root.exe" --test-scene-transforms
& "./scripts/test-windows-scene.ps1" -SkipBuild -SkipBootstrap

# Muninn/Rewind
& "./scripts/test-windows-scene-rewind.ps1"

# SignalBake経路専用のテスト実行ファイルをビルド
msbuild Root/Root.sln /m /p:Configuration=Debug /p:Platform=x64 /p:RavenUIGPUTest=true
& "./Root/x64/Debug/RavenUIGPUTests.exe" --animation-signal
```

- `--animation-signal` はRoot/Tests/UIFontTextureGPUIntegrationTests.cppに専用分岐があり、SignalBake Integrationを実行する。これはGPU名前付きテストモードから独立したケースを呼ぶもので、変更そのものにGPU実機検証を必須化する意図ではない。必要なアセット/作業Dirは既存スクリプトに従う。
- `scripts/test-windows-engine-integration.ps1` も既存のAnimation/Scene入口を呼ぶ。関連全体の比較が必要な場合に既存Phase選択で実行する。
- 失敗時は基準コミットでも同条件を再現し、今回差分起因か判定する。
- ANS03で確定した独立Consumer用ソース集合は `scripts/test-animation-standalone.py` を参照。PhysicsStandaloneとは別の最小検証であり、Animation全体のStandalone Libraryは未実装。
- 既存Windows CI（windows-build.yml）を利用可能な場合は結果を確認する。CIが成功しても未登録テストの実行を推定しない。

## 9. 終了判定

### 9.1 必須ゲート

- [x] ANS01〜ANS03の各開始承認と実施記録がある。
- [ ] A01〜A08、B01〜B12が合格、または既存テストとの対応が証拠付きで示される。
- [ ] D01〜D06が合格。SceneなしのConsumerのBuild/Link/実行を確認。
- [ ] Scene/Physics/Local/Legacy/Pause/Rewind/Countersの挙動変更がない。
- [ ] 旧Scene APIが完全に除去され、Runtime/Rootの登録漏れと不要な変更がない。
- [ ] Windows Debug/Releaseビルド結果と実行テストの記録がある。
- [ ] 残っているStandalone化・並列化・GPU実機検証などの非目標を明記した。
- [ ] ロードマップ・構造一覧・差分・PR検証が完了し、ユーザーの終了判断を受ける。

限定的な実行環境で検証不足の場合は status: validating / verification: partial 等を使い、completed / passed としない。

### 9.2 実装記録テンプレート

| 項目 | 記録内容 |
| --- | --- |
| Milestone | ANSxx |
| 開始承認 | 日時・範囲 |
| 基準 / 最終 | commit SHA |
| 変更ファイル | 追加・変更・削除 |
| Build | コマンド、構成、結果、Warning/Error |
| Tests | ID、コマンド、成功/失敗/未実施件数 |
| 依存監査 | 直接・推移、独立Link結果 |
| 基準比較 | 入力、期待値、実測値、差分 |
| PR | URLとCI結果 |
| 残課題 | 未検証、対象外、追加承認事項 |

## 10. ロードマップ登録・運用

リポジトリには現在animationカテゴリが存在しないため、主目的がAnimation基盤の分離である本計画は新規 `roadmap/animation/` に配置する（2027-01-02承認）。文書登録時の手順は以下のとおり。

1. 本ファイルを配置。
2. `scripts/roadmap-legacy.json` の既存domains辞書に `animation` の説明（Animation / Animator / Motion / Pose）を追加。新規文書をlegacyの分類項目へ追加しない。
3. `python scripts/generate-roadmap-index.py` でREADMEの生成領域を更新する。
4. `python -m unittest discover -s scripts -p test_roadmap_tools.py`、`python scripts/generate-roadmap-index.py --check`、`python scripts/validate-roadmaps.py` で確認（必要なPython依存はrequirements-roadmap.txt）。
5. 計画承認状況に応じてstatusを更新する。実装の検証結果は未実施のまま維持する。

§1〜9の非目標・終了判定はANS01〜ANS03の原初採用範囲を対象とし、ANS04以降の個別範囲は§11を参照する。

本計画はScene Graph SG3や既存Physics Standalone計画を置き換えない。既存仕様・履歴を保持し、必要に応じて参照する。今回の設計承認をもって将来工程を自動開始しない。

## 11. ANS04〜ANS07 — CPU Animation基盤の拡張（各工程別承認）

依存順: ANS03 → ANS04（CPU境界）→ ANS05（逐次Batch）→ ANS06（Job実行）→ ANS07（配布可能な独立Library）。ANS03のScene実行回帰は未解決ゲートとして維持する。ANS04の独立検証はこれを代替しない。ANS05〜ANS07は承認・実装済み。

### ANS04 — Animation全体の依存監査・CPU Skinning抽出

**開始条件:** ANS04の明示承認、ANS03統合・CI確認、現行の登録/呼び出し元/隣接ロードマップ調査。基準 master [e3e357b8](https://github.com/kou42/Raven/commit/e3e357b836b0aed6dacc012727ce2391c32f7775)。

| 区分 | 対象（Animation/相対） | 依存境界 |
| --- | --- | --- |
| CPU Runtime（20 cpp・25 h） | AnimationSystem、Animator、AnimatorStateMachine（BlendTree/Locomotion実装含む）、AnimationClip/Track/Keyframe、AnimatorParameter/State/Transition、BlendTree1D、Skeleton/Bone/SkeletonPose、Skinning/SkinWeight/SkinnedMeshData、PoseBlending/Inertializer、MotionDatabase/FeatureNormalization/Matcher/MatcherNormalization/QueryBuilder、AnimationSignalBake、HumanoidAnimationProfile/Serialization、AnimationRuntimeDebug | Mathおよび必要なCore Containers/Memory/JSONのみ。描画用オブジェクトを所有しない |
| Character integration（8） | CharacterLocomotionRuntime、CharacterMotionMatchingAdapter、CharacterMotionMatchingRuntimeDriver、CharacterTrajectoryPredictor のh/cpp | CharacterController/TransformComponent。外部依存を含むアダプタ。CharacterControllerの分離はCharacter側CCS04と調整 |
| Mesh integration（2） | SkeletalMeshDeformer.h/.cpp | MeshDeformer/Mesh/MeshGeometry。GPU転送・Geometry revisionは既存側 |
| Debug presentation（4） | Debug/AnimationDebugOverlayRenderer、Debug/AnimationStateMachineGraphLayout のh/cpp | Scene/Renderer/Physics Debug Fontを参照する描画側。GraphLayoutは表示用計算として分類、CPU Runtime APIに混ぜない |
| Tests（8） | Tests/AnimationSystemSelfTests、BlendTreeRuntimeSelfTests、PoseInertializerSelfTests、SkeletalDeformationSelfTests のh/cpp | 前3組はCPUテスト、最後はMesh adapterテスト |

全67ファイルを分類し、追加・削除時には明示リストを更新する。glTFのImport/Assets側がSkeleton/SkinnedMeshDataを生成し、CPU SkinningからglTFを逆参照しない。UI、Scene/Physicsの連携・描画の機能や位置は変更しない。

| Substage | 実装指示・対象 | 検証・完了条件 |
| --- | --- | --- |
| ANS04-A | scripts/audit-animation-includes.py。分類リスト、各公開hの単独include、実cppの推移includeをGCC -MMで検査 | 67分類、CPU側55翻訳単位を監査。未知ファイル・許可外Raven依存が失敗 |
| ANS04-B | Character/glTF/Scene/Meshの呼び出し・所有権・連携先を確認。Character側CCS04、Importer、MeshDeformerを別領域として調整 | CPUから統合側へのincludeなし。既存呼び出し元の変更を要求しない |
| ANS04-C | Skinning.h/.cppへBind Space補正とCPU位置評価を抽出。SkeletalMeshDeformer.cppは計算結果の適用に限定 | Bind恒等、外部Root補正、1/2 Bone計算、繰り返し評価、無効入力、Mesh既存4テスト |
| ANS04-D | AnimationRuntimeDebug（Snapshot計算）とDebug/（表示計算・レンダリング）を論理分類 | 既存Snapshot/Transition/Blendテスト成功。UI・描画挙動変更なし |
| ANS04-E | scripts/test-animation-standalone.py、AnimationSystemSelfTests.cppを拡張 | GCC Debug/Release相当でCPU全実cpp＋必要なCore実cppを直接Linkし、22テスト関数実行。VS登録・CI・残課題を記録 |

**API契約:** TryBuildBindSpaceCorrection は既存Bind Pose/Inverse Bindから補正を求める。EvaluateSkinnedPositions はSkeleton・SkinnedMeshData・Skinning Matrix列と呼び出し側所有の出力spanを受け、スキニング頂点位置のみ書く。頂点・骨数不整合/無効Weightなど既存Validateの失敗時はfalseで出力を変更しない。行列積の順序、Bind位置からの再計算、Weightの計算順、Color/UV、Dynamic Geometryのみの更新、SetVerticesのRevision更新を保持。既存の非有限値処理・データ規約は本工程で変更しない。

**非目標とリスク:** フォルダ/名前空間移動、CharacterController再設計、glTF変換仕様変更、法線/tangent/GPU Skinning、Batch/Job、静的Libraryは別工程。補正式を変えない。Mesh adapterには位置の一時vectorが追加されるため割当・性能影響は未計測。将来の最適化では再利用バッファ等を別途検討する。

#### ANS04 実装・検証記録（2027-01-02）

- 開始承認: 2027-01-02、ANS04のみ。基準SHAは上記。ANS03 #701統合済み、#701とmasterでWindows Build / Physics Standalone CPU / Roadmap validation成功。Windows CIはビルドのみでありScene/SignalBake/Rewind実行テストは未確認。
- 変更: Skinning.h/.cpp、SkeletalMeshDeformer.cpp、Tests/AnimationSystemSelfTests.cpp、監査/独立テストスクリプト、ロードマップと生成README。C++新規ファイルなし。Runtime Items/filtersで59ファイル、Root Items/filtersで8 Testsファイルの既存登録を照合し、漏れなし。structure.txt変更不要。
- ANS04-A: 67ファイルを分類、GCC 14.2 / C++23の公開25ヘッダー単独コンパイルと55翻訳単位（20 Runtime＋7 Core＋3テスト＋25公開h）の推移include監査が成功。監査はプロジェクト内Raven依存を対象とし、統合側の独立コンパイル保証ではない。
- ANS04-B/D: Character 4クラスとMesh、Debug 2クラスを統合側に維持。AnimationRuntimeDebugのCPU Snapshotは独立側。Character/Importer/Scene/Debug表示の製品コードは変更しない。
- ANS04-C: CPU位置評価・Bind Space補正の新APIをSkinningへ移管。既存SkeletalDeformationSelfTestsの4テストを実SkeletalMeshDeformer.cppとMeshGeometryで基準/変更後それぞれDebug相当でLink/実行、両方成功。GPU描画・Windows実機は未実行。
- ANS04-E: `python scripts/test-animation-standalone.py`、`python scripts/audit-animation-includes.py`。実20 Animation cpp・7 Core cppと3テストcpp＋ConsumerをDebug相当(-O0 -g)／Release相当(-O2 -DNDEBUG、テストのみ-UNDEBUG)で直接Link、双方22テスト関数成功、失敗0。追加3テストはSkinning、SignalBake、MotionMatching。既存Animator/StateMachine/BlendTree/HumanoidProfile/Debug Snapshot/PoseInertializer回帰を含む。ログ既定はartifacts/animation-separation/。
- 判定: CPU境界のローカル検証成功。全体は validating / partial。ANS04 PRのWindows Build、既存Scene/SignalBake/Rewind実行、描画/性能未測定が残る。最終SHA/CIはPRで確認する。ANS05は未着手。

### ANS05 — spanによる逐次Batch評価

**前提:** ANS04統合と開始承認。AnimationSystem.h/.cpp、Animator.h/.cpp、AnimatorStateMachine.h/.cpp、Scene/SceneAnimationSystem.h/.cpp、Tests/AnimationSystemSelfTests.cppとScene回帰を再調査。現行2個のUpdate単体API・TransformPoseを基準とする。

| Substage | 内容 | 受入条件 |
| --- | --- | --- |
| ANS05-A | 借用型の入力（AnimatorまたはStateMachineへの参照、dt）、入力順と対応したTransformPose結果spanを設計 | サイズ一致、空入力、null・同一評価対象重複の扱いを明文化。推奨は更新開始前に検証し無変更で拒否 |
| ANS05-B | CPU側に逐次評価APIを追加し、既存Updateへ委譲 | 各対象1回、入力順維持、既存単体APIの挙動と一致。出力サイズ不一致/重複等の契約検証 |
| ANS05-C | AnimatorとStateMachineが同じ内部Animatorを共有する場合も所有対象の重複として調査し排除 | 静的参照同一性と内部共有状態を検査。Clip共有（読み取り専用）は許可 |
| ANS05-D | Scene側で更新対象の収集→逐次CPU評価→従来順の適用を検討。所有権判定/Physics/Pause/Rewindを維持 | B01〜B12を実行し既存経路と比較。順序変更やData Raceを持ち込まない |

例外が評価途中で起こる場合の部分更新を「ロールバック保証」と混同しない。Batch中は借用オブジェクト・参照先・出力を生存させ、呼び出し側による変更を禁止。性能の向上は計測なしに主張しない。空、1、複数、混在、共有Clip、異なるdt、重複、無効サイズ、停止・遷移・Blend・Root Motion、Sceneへの適用拒否をテストする。承認前にAPI名・入出力構造・Scene適用可否を再提示する。

#### ANS05 実装・検証記録（2027-01-02）

- 開始承認: 2027-01-02、ANS05-A〜D（Scene適用を含む）。基準 master [866d229b](https://github.com/kou42/Raven/commit/866d229b)（#702統合済み）。
- 変更: AnimationSystem.h/.cpp、SceneAnimationSystem.cpp、AnimationSystemSelfTests.cpp、SceneTransformSelfTests.cpp、scripts/test-linux-scene-rewind.sh、本書と生成README。C++新規ファイルなし（structure.txt・Items/filters変更不要）。Animator/AnimatorStateMachineは変更なし。
- ANS05-A/B: `AnimationUpdateTarget`（pAnimatorまたはpStateMachineの一方、DeltaTime）、`AnimationBatchResult`（Status、TargetIndex）、`AnimationSystem::TryUpdateBatch(span<const AnimationUpdateTarget>, span<TransformPose>)` を追加。入力順に既存Updateへ1回ずつ委譲し、同じ番号の出力へ書く。空入力は成功。
- 拒否: サイズ不一致、両方null/両方設定、重複は更新前に検査し、対象・出力とも変更しない。評価途中の例外では更新済み分を元に戻さない。
- ANS05-C: 更新先Animatorのアドレスで重複を判定。StateMachineとAnimatorの直接指定、異なるStateMachineによる共有も検出する。Clip共有は許可。
- ANS05-D: Sceneは対象収集 → 一括評価 → 走査順の適用。Animator共有、またはInstanceとStateMachineのAnimator不一致がある場合は、INV-12/B11の結果を保つため、そのSceneの全対象を1件ずつ評価・適用する。一括経路では、評価途中の例外時にその回のTransformは1件も適用されない（従来は例外前の対象まで適用）。
- CPU独立検証: `python scripts/test-animation-standalone.py`。GCC 13.3、67分類・55翻訳単位の依存監査、Debug/Release相当の直接Linkと24テスト関数（追加2: 混在・共有Clip・異なるdt・停止・遷移・Blend、契約拒否）成功。
- Scene回帰: Linux / clang++ / Debug相当で `RunSceneTransformSelfTests` を実行し成功。分離前の実装との比較に、6 Entityの混在、Animator共有、StateMachine共有、相互参照の4構成を追加。1件ずつの処理へ戻す分岐を外した変異2種では、このテストが失敗することを確認した。Rendererなど未使用の外部参照は未解決のままリンクしている。
- SignalBake統合テスト（Debug相当）は失敗0。`scripts/test-linux-scene-rewind.sh` はRelease 751件、同等のDebug構成 503件の検査が成功。
- 対応関係: B01〜B08・B11・B12はSceneTransformSelfTests、B09は同テストの0 StepとRewindテストのPause/復元、B10はSignalBakeのClip寿命とSceneTransformSelfTestsのIndex再利用で実行した。いずれもLinuxでの結果である。
- 既存不具合の修正: `scripts/test-linux-scene-rewind.sh` はANS02で追加したSceneAnimationSystem.cppがソース一覧になく、基準masterで異常終了していた。一覧へ追加した。
- 更新時間（Linuxコンテナ、clang++ -O2、単一Clip・非Local、41回の中央値、旧 → 新）: 100件 8.7 → 10.0 µs、1000件 86 → 99 µs、5000件 459 → 657 µs。1件ずつの処理へ戻る場合は1000件 88 → 105 µs。逐次Batchは収集・重複検査・一時領域の確保が加わるため遅くなる。高速化は主張しない。
- Root Motion: Animation Runtimeに専用の評価APIがなく、対象はTransformPoseのPosition/Rotation/Scaleの比較に限る。
- 未検証: Windowsでのテスト実行、GPU描画。WindowsビルドはPRのCIで確認する。全体は validating / partial を維持し、ANS06は未着手。

### ANS06 — JobSystem / JobGraph対応

**前提:** ANS05統合、逐次Batchを比較基準にできること。Core/Jobs/JobSystem、Core/Jobs/Graph、roadmap/core/JobSystem_Roadmap.md とRaven_JobGraph_Refactoring_Roadmap.md、Animator内部の可変状態、Name等の共有資源を再調査。CPU RuntimeのJob非依存経路は維持する。

| Substage | 内容 | 受入条件 |
| --- | --- | --- |
| ANS06-A | Read/Write集合の整理（Animator/StateMachine/Pose/Debug履歴、Clip・Skeleton等共有読取り） | 独立対象だけを並列にでき、同一状態への複数書込みは拒否または逐次化 |
| ANS06-B | CPU BatchをJobに割当てる統合側Executor。対象ごと別出力index、必要ならchunk化 | 1/N worker、空Job、1/多数対象、投入拒否・例外・停止の挙動と全Job回収を検証 |
| ANS06-C | 評価Job→完了待機→Main ThreadのScene適用を依存順で構成。既存JobGraphの実行契約を利用 | 全Worker完了まで借用データを保持。Component/Scene/Physics/RendererへのWorkerアクセスなし |
| ANS06-D | 逐次比較、データ競合検査、性能測定 | 同一入力で時刻/Pose/Transition/Debug/適用順一致。利用可能ならTSan。Debug/Release、複数worker数、Release同条件測定 |

失敗時に残Jobが寿命切れ参照を読むこと、Worker内Waitのデッドロック、書込み競合、途中失敗後のScene部分適用をリスク管理する。既存JobGraphが要件を満たさない場合は独自schedulerを作らず境界と対応範囲を再承認する。閾値・chunk・速度目標は計測後に確定。

#### ANS06 実装・検証記録（2027-01-02）

- 開始承認: 2027-01-02、ANS06のみ。基準 master [73afd342](https://github.com/kou42/Raven/commit/73afd342)（#703統合済み、WindowsのDebug/Releaseビルド成功）。
- 変更: 新規 Animation/AnimationBatchExecutor.h/.cpp（統合側に分類、Runtime Items/filters・structure.txtへ登録）、Root/Tests/AnimationBatchExecutorTests.cpp、scripts/test-linux-animation-jobs.sh。AnimationSystem.h/.cpp（対象1件のUpdateとValidateBatchを公開）、SceneAnimationSystem.h/.cpp、Scene.h/.cpp、SceneTransformSelfTests.cpp、依存監査の分類。JobSystem/JobGraph・Animator/AnimatorStateMachineは変更なし。

ANS06-A: 評価中の読み書き

| 対象 | 評価中のアクセス | 並列実行での扱い |
| --- | --- | --- |
| Animator（再生状態、Transform/Skeleton Pose） | 読み書き | 更新先アドレスの重複を実行前に拒否し、1つのJobだけが扱う |
| AnimatorStateMachine（状態名、Parameter、Trigger、NameTable、HeapAllocator） | 読み書き（状態名・Trigger）、読み取り（定義・Name） | すべてStateMachineごとに所有。Animatorの重複拒否により1つのJobだけが扱う |
| 出力TransformPose | 書き込み | 対象と同じ番号の要素だけへ書く |
| AnimationClip、BlendTree1D、Skeleton | 読み取りのみ（mutableな内部状態なし） | 共有を許可。Batch中の変更は契約で禁止 |
| AnimationRuntimeDebug | 評価中は使用しない（呼び出し時に状態を読み取って作成） | Batch完了後に呼ぶ |

- ANS06-B: `AnimationBatchExecutor` は連続した区間をWorker数以下のJobへ分け、依存のないJobGraphとして一括で受け付ける。JobGraphの受付は全Jobの成否が一体なので、受付拒否・資源不足では1件も実行されず、安全に逐次評価へ切り替えられる。Workerが1つ、対象が少ない、同じPoolのWorkerから呼ばれた場合も逐次評価する。評価中の例外は全Jobの完了後に、入力順で先の区間を優先して再送出する。逐次と異なり、例外より後の対象も更新され得る。
- ANS06-C: `SceneAnimationSystem::Update(scene, dt, executor)` を追加。収集 → 評価Job → 完了待機 → 呼び出しスレッドで走査順に適用。Animator共有と参照不一致の扱いはANS05と同じ。`Scene::SetAnimationBatchExecutor` で指定した場合だけOnUpdateが使用し、既定は逐次のまま。製品コードからの設定は行っていない。例外時はどのTransformも適用しない。
- ANS06-D 試験: `scripts/test-linux-animation-jobs.sh Debug|Release|Tsan|Asan`（GCC 13.3）が4構成とも成功（各277,476検査）。1/2/4/8 Workerと0〜257対象で、時刻・Pose・Skeleton・遷移・Debug Snapshotが逐次と完全一致。拒否、停止済みPool、Workerからの呼び出し、Worker上の例外、準備中の全ての確保失敗も確認。ThreadSanitizerのデータ競合報告は0件。
- Scene回帰: `RunSceneTransformSelfTests` に、分離前の実装とJob経路の比較、OnUpdateの設定・解除を追加し、Linux / clang++ / Debug相当で成功。SignalBakeは失敗0、RewindはDebug/Release相当とも751件成功。CPU独立テストは両構成成功、依存監査は69分類・55翻訳単位成功（CPU側からJobへの依存なし）。

性能（Linuxコンテナ、4スレッド、GCC -O2、交互計測の中央値、最小対象数1で強制並列、逐次 → 並列µs）:

| 対象 | 件数 | 2 Worker | 4 Worker |
| --- | --- | --- | --- |
| Transformのみ | 128 | 18 → 52 | 20 → 76 |
| Transformのみ | 1024 | 150 → 153 | 144 → 159 |
| Transformのみ | 4096 | 713 → 573 | 711 → 534 |
| 50 Bone | 32 | 391 → 400 | 376 → 289 |
| 50 Bone | 256 | 3046 → 2127 | 3022 → 1630 |
| 50 Bone | 1024 | 12566 → 6977 | 12387 → 6008 |

- 閾値: `MinTargetsPerJob` の既定値は512（1024件未満は逐次）。軽い対象で大きく遅くならない側へ寄せた値であり、Skeleton中心では実機計測のうえで8〜16程度へ下げる必要がある。件数だけで判断するため、Bone数の違いは考慮しない。
- 未検証: Windowsでのテスト実行・性能測定、GPU描画。WindowsビルドはPRのCIで確認する。Linux VMの計測だけで製品の既定を決めない。全体は validating / partial を維持し、ANS07は未着手。

### ANS07 — Animation Standalone Library

**前提:** ANS04のCPU許可リストを確定し、ANS05/06のCPUと統合Executorの分離を確認。現行Foundation/Runtime/Root props、Physics Standaloneのビルド/外部Consumerを参考に実際のターゲットと依存を再調査。

| Substage | 内容 | 受入条件 |
| --- | --- | --- |
| ANS07-A | CPU 20 cpp＋必要Core/Mathと新規CPUコードの公開/非公開ヘッダー、依存・ライセンス・C++標準・ABIの方針設計 | Scene/Renderer/RHI/Physics/Character/Job実行環境なしで構築可能な依存リスト |
| ANS07-B | 独立Static Library用ターゲット、MSVC/GCC対応のビルド定義。既存Runtime側との重複コンパイル/ODRを防ぐ | Debug/Releaseで独立Libraryと通常Ravenがビルド。登録・filters・structure.txtを必要時更新 |
| ANS07-C | リポジトリ本体のinclude pathに依存しない外部Consumerとヘッダー配布/利用例 | 外部ディレクトリからClip/Skeleton/Animator/MotionMatching/Skinning/Bakeを実Link/実行。正負の依存監査 |
| ANS07-D | CI・利用文書、入出力/所有権/座標規約/スレッド安全性/互換性、Scene統合回帰 | Windows/Linuxのビルド記録、CPUテスト、外部Consumer、既存Scene回帰の証拠。未検証を別記 |

配布形態（CMake/VSプロジェクト、静的/動的、install対応）と既存Foundationをリンクするか必要Coreを分けるかはANS07開始前に決定する。GPU/Renderer向け機能のStandalone化、ABIの恒久互換保証、バイナリパッケージ公開は明示承認がない限り対象外。

#### ANS07 実装・検証記録（2027-01-02）

- 開始承認: 2027-01-02、ANS07のみ。配布形態は、提示した案から「CMakeで導入とfind_packageまで」が選ばれた。基準 master [36eb654c](https://github.com/kou42/Raven/commit/36eb654c)（#704統合済み。統合前のheadで、WindowsのDebug/Releaseビルドを含むCIが成功）。
- 利用手順、入出力、所有、座標、Thread、互換、ライセンスの状態: [アニメーションライブラリの利用ガイド](../../docs/Animation/AnimationStandaloneGuide.md)。

| 決定 | 内容 |
| --- | --- |
| 形 | 静的ライブラリ `Raven::AnimationCPU`（C++23）。CMakeの `RAVEN_BUILD_ANIMATION_STANDALONE`（既定OFF）で作る |
| ソース | ANS04の監査と同じAnimation 20件と、必要なCore 7件。Foundation全体はリンクしない |
| ヘッダー | 公開25件と、そのコンパイルに必要なCore / Mathの47件。一覧は `cmake/RavenAnimationSources.cmake` だけに置く |
| 含めないもの | Scene、Physics、描画、Character連携、Job実行（`AnimationBatchExecutor`） |
| 通常のRaven | `Root.sln` とVisual Studioのプロジェクトは変更しない。Raven本体はこのライブラリをリンクしないため、同じ定義が2つ入る構成を作らない |
| 互換 | 0.1の中でのソースの互換だけ。バイナリの互換は保証しない |
| 配布 | リポジトリにライセンスのファイルがないため、第三者への配布は対象外 |

- 検証: `python scripts/test-animation-standalone.py --package --with-physics --output <リポジトリ外の新しいフォルダ>`。Ubuntu 24.04、GCC 13.3、CMake 3.28のDebugとReleaseで成功した。
  - 既存のCPUテスト3組（assertはReleaseでも有効）、全オブジェクトのリンク、公開ヘッダー25件の単独コンパイル。
  - インストール後に別のフォルダへ移し、外部プロジェクトからClip、Skeleton、Animator、StateMachine、一括評価、Skinning、Bake、Motion Matchingをリンクして実行。リポジトリのファイルを読まないことを依存ファイルで確認。
  - ライブラリ本体の依存105ファイルはAnimation、Core、Mathだけで、Core/Jobsを含まない。0.2を要求した `find_package` は拒否される。
  - `Raven::PhysicsCPU` と同じ場所へインストールし、1つの実行ファイルで両方を実行。
- 検証自体の確認: 必要なヘッダーを一覧から除いた場合、不要なヘッダーを加えた場合、`Skinning.cpp` にSceneのincludeを加えた場合の3通りで、スクリプトが失敗した。
- 追加の確認: GCCで作ったReleaseのライブラリを、Clang 18の外部プロジェクトから利用できた。利用ガイドの例をそのままビルドして実行した。CMakeなしの既存の検証（55単位の依存監査、Debug/Release）も成功した。
- Scene回帰: ANS07は `Root/Root` のファイルを変更しない。ANS06で成功したLinuxのScene回帰と同じソースのため、再実行していない。
- CI: `.github/workflows/animation-standalone.yml` が、Ubuntu 24.04とWindows Server 2022（Visual Studio 2022、x64）のDebug/Releaseで同じ検証を行う。結果はPRを参照。
- 未検証: WindowsでのScene回帰の実行、GPU描画、上記以外のOSとCPU。全体は validating / partial を維持する。

## 12. 参照資料

- [現行AGENTS.md](https://github.com/kou42/Raven/blob/27406d02777af9ea017263d96ccabf95daa41cbf/AGENTS.md)
- [現行ロードマップ配置規約](https://github.com/kou42/Raven/blob/27406d02777af9ea017263d96ccabf95daa41cbf/roadmap/README.md)
- [AnimationSystem.cpp](https://github.com/kou42/Raven/blob/27406d02777af9ea017263d96ccabf95daa41cbf/Root/Root/Raven/Animation/AnimationSystem.cpp)
- [Animator.h](https://github.com/kou42/Raven/blob/27406d02777af9ea017263d96ccabf95daa41cbf/Root/Root/Raven/Animation/Animator.h)
- [AnimatorStateMachine.h](https://github.com/kou42/Raven/blob/27406d02777af9ea017263d96ccabf95daa41cbf/Root/Root/Raven/Animation/AnimatorStateMachine.h)
- [AnimatorStateMachine.cpp](https://github.com/kou42/Raven/blob/27406d02777af9ea017263d96ccabf95daa41cbf/Root/Root/Raven/Animation/AnimatorStateMachine.cpp)
- [Scene.cpp](https://github.com/kou42/Raven/blob/27406d02777af9ea017263d96ccabf95daa41cbf/Root/Root/Raven/Scene/Scene.cpp)
- [Components.h](https://github.com/kou42/Raven/blob/27406d02777af9ea017263d96ccabf95daa41cbf/Root/Root/Raven/Scene/Components.h)
- [SceneTransformSelfTests.cpp](https://github.com/kou42/Raven/blob/27406d02777af9ea017263d96ccabf95daa41cbf/Root/Root/Raven/Scene/Tests/SceneTransformSelfTests.cpp)
- [AnimationSignalBakeIntegrationTests.cpp](https://github.com/kou42/Raven/blob/27406d02777af9ea017263d96ccabf95daa41cbf/Root/Tests/AnimationSignalBakeIntegrationTests.cpp)
- [Scene Graph SG3](https://github.com/kou42/Raven/blob/27406d02777af9ea017263d96ccabf95daa41cbf/roadmap/scene/RAVEN_SCENE_GRAPH_SG3.md)
- [Physics Standalone Roadmap](https://github.com/kou42/Raven/blob/27406d02777af9ea017263d96ccabf95daa41cbf/roadmap/physics/Raven_Physics_Standalone_Roadmap.md)

Notionの運用ガイドとraven-development / cpp-implementationスキルを参照済み。リポジトリ固有の正本は本ファイルとし、事前確認稿を別の正本として運用しない。
