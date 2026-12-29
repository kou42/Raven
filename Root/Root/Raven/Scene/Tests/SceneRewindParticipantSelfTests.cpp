#include "Raven/Scene/Tests/SceneRewindParticipantSelfTests.h"
#include "Raven/Animation/SkeletalMeshDeformer.h"
#include "Raven/Character/Debug/CharacterControllerDemoLayer.h"
#include "Raven/Core/MouseCodes.h"
#include "Raven/Gltf/SkinnedMeshRuntime.h"
#include "Raven/Renderer/Mesh/Deformation/MeshDeformationInstance.h"
#include "Raven/Scene/SceneCameraSystem.h"
#include "Raven/Scene/SceneRewindHistory.h"

#include <GLFW/glfw3.h>

#include <cmath>
#include <cstddef>
#include <functional>
#include <memory>
#include <stdexcept>
#include <string>
#include <string_view>
#include <type_traits>
#include <utility>
#include <vector>

namespace Raven::tests
{
namespace
{
constexpr std::size_t RecordedFrameCount = 160u;
constexpr const char* HumanoidModelPath = "Raven/Assets/Models/Quaternius/UAL1_Standard.glb";

void Require(bool condition, const std::string& message)
{
    if (condition == false)
    {
        throw std::runtime_error("Scene rewind participant self-test failed: " + message);
    }
}

// 許容誤差なしで比較するため、値のbyte列をそのまま並べます。paddingを含む構造体は渡しません。
class StateWriter
{
public:
    template<class TValue>
    void Write(const TValue& value)
    {
        static_assert(std::is_arithmetic_v<TValue> || std::is_enum_v<TValue>);
        m_Bytes.append(reinterpret_cast<const char*>(&value), sizeof(value));
    }
    void Write(const math::Vec2& value) { Write(value.x); Write(value.y); }
    void Write(const math::Vec3& value) { Write(value.x); Write(value.y); Write(value.z); }
    void Write(const math::Quat& value) { Write(value.x); Write(value.y); Write(value.z); Write(value.w); }
    void Write(const std::string& value) { m_Bytes.append(value); m_Bytes.push_back('\0'); }
    void Write(const SkeletonPose& pose)
    {
        for (std::size_t bone = 0u; bone < pose.GetBoneCount(); ++bone)
        {
            const BoneTransform& transform = pose.GetLocalTransform(static_cast<BoneIndex>(bone));
            Write(transform.Translation);
            Write(transform.Rotation);
            Write(transform.Scale);
        }
    }

    const std::string& GetBytes() const { return m_Bytes; }

private:
    std::string m_Bytes;
};

struct RewindFrameComponent
{
    int Value = 0;
};

// 更新回数もComponentに置き、巻き戻すと同じ入力が同じフレームで再び与えられるようにします。
class ScriptedScene final : public Scene
{
public:
    ScriptedScene()
        : m_Clock(CreateEntity("Clock"))
    {
        AddComponent<RewindFrameComponent>(m_Clock.GetIndex());
    }

    int GetFrame()
    {
        return GetComponent<RewindFrameComponent>(m_Clock.GetIndex()).Value;
    }

    void Advance() { OnUpdate(GetFixedPhysicsDeltaTime()); }
    void SetPaused(bool isPaused) { m_IsPaused = isPaused; }

    std::function<void(int)> OnFrame;

protected:
    void OnUpdateGame(float) override
    {
        if (m_IsPaused == true)
        {
            return;
        }
        const int frame = ++GetComponent<RewindFrameComponent>(m_Clock.GetIndex()).Value;
        if (OnFrame != nullptr)
        {
            OnFrame(frame);
        }
    }
    bool ShouldUpdateSimulation() const override { return m_IsPaused == false; }

private:
    Entity m_Clock;
    bool m_IsPaused = false;
};

// 指定したフレーム数だけ前へ戻し、元の最新フレームまで進めた全フレームが一致することを確認します。
void RequireReplay(
    ScriptedScene& scene,
    const std::function<std::string()>& read,
    const std::vector<std::size_t>& distances,
    const std::string& name)
{
    Require(scene.EnableRewind(SceneRewindSettings{}) == true, name + ": the rewind is enabled");
    std::vector<std::string> frames;
    for (std::size_t frame = 0u; frame < RecordedFrameCount; ++frame)
    {
        scene.Advance();
        frames.push_back(read());
        Require(scene.GetRewindHistory()->GetLastCaptureStatus().IsSucceeded() == true, name + ": a frame is captured");
    }
    for (const std::size_t framesAgo : distances)
    {
        Require(scene.RequestRewind(framesAgo) == true, name + ": a past frame is requested");
        for (std::size_t frame = RecordedFrameCount - framesAgo; frame < RecordedFrameCount; ++frame)
        {
            scene.Advance();
            Require(read() == frames[frame], name + ": frame " + std::to_string(frame)
                + " is reproduced after rewinding " + std::to_string(framesAgo));
        }
    }
}

std::vector<std::size_t> GetAllDistances()
{
    std::vector<std::size_t> distances;
    for (std::size_t framesAgo = 1u; framesAgo < SceneRewindSettings{}.MaxFrameCount; ++framesAgo)
    {
        distances.push_back(framesAgo);
    }
    return distances;
}

// ============================================================================
// 登録と解除
// ============================================================================
class CounterState final : public SceneRewindState
{
public:
    std::unique_ptr<SceneRewindState> Clone() const override { return std::make_unique<CounterState>(*this); }
    std::size_t GetAllocatedBytes() const override { return 1024u; }

    int Value = 0;
};

class CounterParticipant final : public SceneRewindParticipant
{
public:
    explicit CounterParticipant(Scene& scene)
        : m_Registration(scene.RegisterRewindParticipant(*this))
    {
    }

    int Value = 0;
    bool IsCompatible = true;
    SceneRewindRegistration& GetRegistration() { return m_Registration; }

private:
    const char* GetRewindName() const override { return "Counter"; }
    std::unique_ptr<SceneRewindState> CreateRewindState() const override { return std::make_unique<CounterState>(); }
    void CaptureRewindState(SceneRewindState& state) const override { static_cast<CounterState&>(state).Value = Value; }
    bool CanRestoreRewindState(const SceneRewindState&) const override { return IsCompatible; }
    void RestoreRewindState(SceneRewindState& state) noexcept override
    {
        Value = static_cast<CounterState&>(state).Value;
    }

    SceneRewindRegistration m_Registration;
};

void TestRegistration()
{
    ScriptedScene scene;
    SceneSnapshot empty;
    Require(empty.Capture(scene).IsSucceeded() == true, "a scene without participants is captured");
    auto first = std::make_unique<CounterParticipant>(scene);
    first->Value = 1;
    Require(empty.Restore(scene).Result == SceneSnapshotResult::ParticipantsChanged, "a later registration is rejected");

    SceneSnapshot snapshot;
    Require(snapshot.Capture(scene).IsSucceeded() == true, "the participant is captured");
    Require(snapshot.GetAllocatedBytes() >= empty.GetAllocatedBytes() + 1024u, "the participant size is counted");
    first->Value = 2;
    Require(snapshot.Restore(scene).IsSucceeded() == true && first->Value == 1, "the participant is restored");
    first->Value = 3;
    Require(snapshot.Restore(scene).IsSucceeded() == true && first->Value == 1, "the saved value is not consumed");

    // 拒否された場合は、Sceneの側も変えません。
    first->Value = 4;
    first->IsCompatible = false;
    scene.Advance();
    const SceneSnapshotStatus rejected = snapshot.Restore(scene);
    Require(rejected.Result == SceneSnapshotResult::ParticipantRejected, "the participant can reject the restore");
    Require(std::string_view(rejected.pParticipantName) == "Counter", "the rejecting participant is reported");
    Require(first->Value == 4 && scene.GetFrame() == 1, "a rejected restore changes nothing");
    first->IsCompatible = true;

    // 解除した後は、保存した値があっても参照しません。
    first.reset();
    Require(snapshot.Restore(scene).Result == SceneSnapshotResult::ParticipantsChanged, "a removed participant is rejected");
    CounterParticipant replacement(scene);
    replacement.Value = 9;
    Require(snapshot.Restore(scene).Result == SceneSnapshotResult::ParticipantsChanged
        && replacement.Value == 9, "a replacement does not receive the old value");

    SceneRewindRegistration moved = std::move(replacement.GetRegistration());
    Require(moved.IsRegistered() == true && replacement.GetRegistration().IsRegistered() == false, "the ownership is moved");
    moved.Reset();
    Require(empty.Restore(scene).IsSucceeded() == true, "the original set can be restored after the removal");
}

void TestRegistrationLifetime()
{
    auto scene = std::make_unique<ScriptedScene>();
    CounterParticipant participant(*scene);
    scene.reset();
    Require(participant.GetRegistration().IsRegistered() == false, "the scene can be destroyed first");

    // 履歴に残ったParticipantが破棄されても、次の要求で触れません。
    ScriptedScene active;
    auto shortLived = std::make_unique<CounterParticipant>(active);
    Require(active.EnableRewind(SceneRewindSettings{}) == true, "the rewind is enabled");
    active.Advance();
    active.Advance();
    Require(active.RequestRewind(1u) == true, "a frame is requested");
    shortLived.reset();
    active.Advance();
    Require(active.GetRewindHistory()->GetLastRestoreStatus().Result == SceneSnapshotResult::ParticipantsChanged,
        "the request is rejected after the participant is destroyed");
    Require(active.GetFrame() == 3, "the rejected request keeps the scene");
    Require(active.RequestRewind(0u) == true, "a newer frame is requested");
    active.Advance();
    Require(active.GetFrame() == 4 && active.GetSnapshotRestoreCount() == 1u, "a newer frame can be restored");
}

// ============================================================================
// AnimatorとStateMachine
// ============================================================================
std::shared_ptr<AnimationClip> CreateClip(float duration, float amplitude)
{
    auto clip = std::make_shared<AnimationClip>(duration);
    TransformAnimationTrack track;
    track.PositionKeys = {
        { 0.0f, math::Vec3{ 0.0f, amplitude, 0.0f } },
        { duration * 0.4f, math::Vec3{ amplitude, 0.3f, 1.0f } },
        { duration, math::Vec3{ 0.0f, amplitude, 0.0f } } };
    track.RotationKeys = {
        { 0.0f, math::Quat::Identity() },
        { duration, math::Quat::FromAxisAngle(math::Vec3{ 0.0f, 1.0f, 0.0f }, amplitude) } };
    clip->GetTransformTrack() = track;
    for (BoneIndex bone = 0u; bone < 2u; ++bone)
    {
        BoneAnimationTrack boneTrack;
        boneTrack.Bone = bone;
        boneTrack.Transform = track;
        Require(clip->AddBoneTrack(boneTrack) == true, "the bone track is added");
    }
    return clip;
}

struct AnimatedEntity
{
    explicit AnimatedEntity(Scene& scene)
        : Handle(scene.CreateEntity("Animated"))
    {
        Bone root;
        root.Name = "Root";
        const BoneIndex rootIndex = SkeletonData.AddBone(root);
        Bone child;
        child.Name = "Child";
        child.Parent = rootIndex;
        child.BindLocalTransform.Translation = math::Vec3{ 0.0f, 1.0f, 0.0f };
        SkeletonData.AddBone(child);

        AnimatorComponent component;
        component.Instance = std::make_shared<Animator>();
        component.Instance->SetSkeleton(&SkeletonData);
        component.StateMachine = std::make_shared<AnimatorStateMachine>(*component.Instance);
        AnimatorStateMachine& machine = *component.StateMachine;
        auto tree = std::make_shared<BlendTree1D>();
        Require(tree->AddChild(0.0f, CreateClip(1.0f, 0.2f)) && tree->AddChild(4.0f, CreateClip(0.7f, 0.9f)),
            "the blend tree is built");
        Require(machine.AddFloatParameter("Speed") && machine.AddBoolParameter("Grounded", true)
            && machine.AddTriggerParameter("Jump"), "the parameters are added");
        Require(machine.AddBlendTreeState("Move", tree, "Speed", 0.2f)
            && machine.AddState("Jump", CreateClip(0.5f, 1.5f), 0.15f)
            && machine.AddState("Land", CreateClip(0.3f, 0.4f), 0.25f), "the states are added");
        AnimatorTransition jump;
        jump.FromState = "Move";
        jump.ToState = "Jump";
        jump.CrossFadeDuration = 0.15f;
        jump.Conditions = { { "Jump", AnimatorConditionOperator::Equal, true } };
        AnimatorTransition land;
        land.FromState = "Jump";
        land.ToState = "Land";
        land.HasExitTime = true;
        land.ExitTime = 0.6f;
        AnimatorTransition move;
        move.FromState = "Land";
        move.ToState = "Move";
        move.Conditions = { { "Grounded", AnimatorConditionOperator::Equal, true } };
        Require(machine.AddTransition(jump) && machine.AddTransition(land) && machine.AddTransition(move),
            "the transitions are added");
        Require(machine.SetInitialState("Move") == true, "the initial state is set");
        scene.AddComponent<AnimatorComponent>(Handle.GetIndex()) = component;
        pAnimator = component.Instance;
        pMachine = component.StateMachine;
    }

    void ApplyInput(int frame)
    {
        pMachine->SetFloat("Speed", 2.0f + 2.0f * std::sin(static_cast<float>(frame) * 0.07f));
        pMachine->SetBool("Grounded", frame % 11 != 0);
        if (frame % 45 == 10)
        {
            pMachine->SetTrigger("Jump");
        }
        // CrossFade中に別のStateを要求し、完了後の遷移を予約した状態を作ります。
        if (frame % 45 == 14)
        {
            pMachine->UpdateLocomotion(1.0f, LocomotionThresholds{}, LocomotionStateNames{ "Move", "Land", "Jump" });
        }
        if (frame % 60 == 0)
        {
            pAnimator->SetSpeed(frame % 120 == 0 ? 1.0f : 1.3f);
        }
    }

    std::string Read() const
    {
        StateWriter writer;
        const auto writeState = [&writer](const AnimatorState& state)
        {
            writer.Write(state.MotionType);
            writer.Write(state.BlendParameter);
            writer.Write(state.Time);
            writer.Write(state.NormalizedTime);
        };
        writeState(pAnimator->GetCurrentState());
        writeState(pAnimator->GetNextState());
        writer.Write(pAnimator->GetSpeed());
        writer.Write(pAnimator->GetCrossFadeWeight());
        writer.Write(pAnimator->IsCrossFading());
        writer.Write(pAnimator->IsFinished());
        writer.Write(pAnimator->GetCurrentPose().Position);
        writer.Write(pAnimator->GetCurrentPose().Rotation);
        writer.Write(pAnimator->GetCurrentPose().Scale);
        writer.Write(pAnimator->GetCurrentSkeletonPose());
        writer.Write(pMachine->GetCurrentStateName());
        writer.Write(pMachine->GetPendingStateName());
        writer.Write(pMachine->GetQueuedStateName());
        float speed = 0.0f;
        bool isGrounded = false;
        pMachine->GetFloat("Speed", speed);
        pMachine->GetBool("Grounded", isGrounded);
        writer.Write(speed);
        writer.Write(isGrounded);
        writer.Write(Handle.GetComponent<TransformComponent>().Position);
        writer.Write(Handle.GetComponent<TransformComponent>().Rotation);
        return writer.GetBytes();
    }

    Skeleton SkeletonData;
    Entity Handle;
    std::shared_ptr<Animator> pAnimator;
    std::shared_ptr<AnimatorStateMachine> pMachine;
};

void TestAnimator()
{
    ScriptedScene scene;
    AnimatedEntity animated(scene);
    // StateMachineを使わない再生も、同じSceneで確認します。
    Entity simple = scene.CreateEntity("Simple");
    auto simpleAnimator = std::make_shared<Animator>();
    simpleAnimator->Play(CreateClip(0.8f, 0.7f), true);
    scene.AddComponent<AnimatorComponent>(simple.GetIndex()).Instance = simpleAnimator;
    // AnimatorのないComponentが途中にあっても、保存した値との対応がずれないことを確認します。
    scene.AddComponent<AnimatorComponent>(scene.CreateEntity("Empty").GetIndex());
    AnimatedEntity second(scene);

    scene.OnFrame = [&](int frame)
    {
        animated.ApplyInput(frame);
        second.ApplyInput(frame + 17);
    };
    std::size_t crossFadeCount = 0u;
    std::size_t queuedCount = 0u;
    std::size_t steadyCount = 0u;
    RequireReplay(scene, [&]()
    {
        const std::size_t frame = static_cast<std::size_t>(scene.GetFrame());
        if (frame + SceneRewindSettings{}.MaxFrameCount > RecordedFrameCount)
        {
            crossFadeCount += animated.pAnimator->IsCrossFading() == true ? 1u : 0u;
            queuedCount += animated.pMachine->GetQueuedStateName().empty() == false ? 1u : 0u;
            steadyCount += animated.pAnimator->IsCrossFading() == false ? 1u : 0u;
        }
        StateWriter writer;
        writer.Write(simpleAnimator->GetCurrentTime());
        writer.Write(simpleAnimator->GetCurrentPose().Position);
        return animated.Read() + second.Read() + writer.GetBytes();
    }, GetAllDistances(), "Animator");
    Require(crossFadeCount > 0u && queuedCount > 0u && steadyCount > 0u,
        "the replayed range covers playback, a cross fade and a queued transition");
}

void TestAnimatorChanges()
{
    ScriptedScene scene;
    AnimatedEntity animated(scene);
    SceneSnapshot snapshot;
    Require(snapshot.Capture(scene).IsSucceeded() == true, "the animator is captured");
    const std::string expected = animated.Read();

    // Entityを破棄しても、保存したComponentがAnimatorを保持し、元の値へ戻します。
    scene.OnFrame = [&](int frame) { animated.ApplyInput(frame); };
    scene.Advance();
    scene.DestroyEntity(animated.Handle);
    animated.pMachine->TransitionTo("Jump");
    Require(snapshot.Restore(scene).IsSucceeded() == true, "the destroyed animator is restored");
    Require(animated.Read() == expected, "the destroyed animator returns to the saved values");

    Require(animated.pMachine->AddState("Extra", CreateClip(1.0f, 1.0f)) == true, "a state is added");
    const std::string changed = animated.Read();
    Require(snapshot.Restore(scene).Result == SceneSnapshotResult::AnimationChanged, "a changed definition is rejected");
    Require(animated.Read() == changed, "a rejected restore keeps the animator");
    Require(snapshot.Capture(scene).IsSucceeded() == true, "the new definition is captured");
    Require(animated.pMachine->RemoveParameter("Grounded") == true, "a parameter is removed");
    Require(snapshot.Restore(scene).Result == SceneSnapshotResult::AnimationChanged, "a removed parameter is rejected");
    Require(snapshot.Capture(scene).IsSucceeded() == true, "the animator is captured again");
    Skeleton otherSkeleton;
    otherSkeleton.AddBone(Bone{});
    animated.pAnimator->SetSkeleton(&otherSkeleton);
    Require(snapshot.Restore(scene).Result == SceneSnapshotResult::AnimationChanged, "a changed skeleton is rejected");
    animated.pAnimator->SetSkeleton(&animated.SkeletonData);
}

// ============================================================================
// キャラクターとCamera
// ============================================================================
// フレーム番号だけから決まる入力です。Windowは使いません。
class ScriptedInput final : public Input
{
public:
    explicit ScriptedInput(ScriptedScene& scene)
        : m_Scene(scene)
    {
    }

    bool IsMouseDragging = false;
    float MouseX = 0.0f;

private:
    bool IsKeyPressedImpl(int keycode) override
    {
        const int frame = m_Scene.GetFrame();
        if (keycode == GLFW_KEY_W) { return frame > 30 && frame % 50 < 40; }
        if (keycode == GLFW_KEY_D) { return frame % 35 > 20; }
        if (keycode == GLFW_KEY_LEFT_SHIFT) { return frame % 60 > 30; }
        if (keycode == GLFW_KEY_SPACE) { return frame % 47 == 33; }
        if (keycode == GLFW_KEY_LEFT_ALT) { return frame % 40 > 34; }
        return false;
    }
    bool IsMousePressedImpl(int button) override { return button == Mouse::Right && IsMouseDragging == true; }
    std::pair<float, float> GetMousePositionImpl() override { return { MouseX, 0.0f }; }
    bool IsGamepadConnectedImpl(int) override { return true; }
    bool GetGamepadStateImpl(int, GamepadState& outState) override
    {
        const float frame = static_cast<float>(m_Scene.GetFrame());
        outState = GamepadState{};
        outState.RightStickX = std::sin(frame * 0.05f);
        outState.RightStickY = std::cos(frame * 0.08f);
        return true;
    }

    ScriptedScene& m_Scene;
};

// OnAttach()は描画用のResourceを作るため呼ばず、更新と通知だけを実際のLayerへ渡します。
class CharacterForwardingLayer final : public Layer
{
public:
    explicit CharacterForwardingLayer(Scene& scene)
        : m_Character(scene)
    {
    }

    void OnUpdate(float deltaTime) override { m_Character.OnUpdate(deltaTime); }
    void OnSceneRewound(Scene& scene) override { m_Character.OnSceneRewound(scene); }
    const CharacterControllerDemoLayer& GetCharacter() const { return m_Character; }

private:
    CharacterControllerDemoLayer m_Character;
};

void AddCharacterWorld(ScriptedScene& scene)
{
    Entity ground = scene.CreateEntity("Ground");
    ground.GetComponent<TransformComponent>().Position.y = -3.0f;
    ColliderComponent& plane = ground.AddComponent<ColliderComponent>();
    plane.Type = ColliderType::Plane;
    plane.PlaneNormal = math::Vec3{ 0.0f, 1.0f, 0.0f };

    // キャラクターの初期位置に、左右へ動く床を置きます。
    Entity platform = scene.CreateEntity("Platform");
    platform.GetComponent<TransformComponent>().Position = math::Vec3{ 0.0f, -0.1f, 18.0f };
    ColliderComponent& box = platform.AddComponent<ColliderComponent>();
    box.Type = ColliderType::Box;
    box.HalfExtents = math::Vec3{ 30.0f, 0.1f, 30.0f };
    RigidBodyComponent& body = platform.AddComponent<RigidBodyComponent>();
    body.SetBodyType(BodyType::Kinematic);
    body.UseGravity = false;

    Entity camera = scene.CreateEntity("Camera");
    camera.AddComponent<CameraComponent>();

    scene.OnFrame = [platform](int frame) mutable
    {
        platform.GetComponent<TransformComponent>().Position.x = std::sin(static_cast<float>(frame) * 0.04f);
    };
}

void TestCharacter()
{
    ScriptedScene scene;
    ScriptedInput input(scene);
    AddCharacterWorld(scene);
    auto ownedLayer = CreateScope<CharacterForwardingLayer>(scene);
    const CharacterControllerDemoLayer& character = ownedLayer->GetCharacter();
    scene.PushLayer(std::move(ownedLayer));

    Entity camera = SceneCameraSystem::ResolveRuntimeCameraEntity(scene);
    std::size_t walkCount = 0u;
    std::size_t airborneCount = 0u;
    std::size_t dashCount = 0u;
    std::size_t platformCount = 0u;
    RequireReplay(scene, [&]()
    {
        const CharacterController& controller = character.GetCharacterController();
        if (static_cast<std::size_t>(scene.GetFrame()) + SceneRewindSettings{}.MaxFrameCount > RecordedFrameCount)
        {
            walkCount += controller.IsGrounded() == true && controller.GetHorizontalSpeed() > 0.5f ? 1u : 0u;
            airborneCount += controller.IsGrounded() == false ? 1u : 0u;
            dashCount += controller.IsDashing() == true ? 1u : 0u;
            platformCount += controller.IsOnMovingPlatform() == true ? 1u : 0u;
        }
        StateWriter writer;
        writer.Write(character.GetCharacterWorldPosition());
        writer.Write(controller.GetVelocity());
        writer.Write(controller.IsGrounded());
        writer.Write(character.GetCameraAngles());
        writer.Write(camera.GetComponent<TransformComponent>().Position);
        writer.Write(camera.GetComponent<TransformComponent>().Rotation);
        return writer.GetBytes();
    }, GetAllDistances(), "Character");
    Require(walkCount > 0u && airborneCount > 0u && dashCount > 0u && platformCount > 0u,
        "the replayed range covers walking, jumping, dashing and a moving platform");

    // 調整用の設定は、復元しても現在の値を維持します。
    CharacterController current = character.GetCharacterController();
    CharacterControllerConfig config = current.GetConfig();
    config.WalkSpeed += 1.0f;
    current.SetConfig(config);
    current.RestoreRuntimeState(character.GetCharacterController());
    Require(current.GetConfig().WalkSpeed == config.WalkSpeed, "the current character settings are kept");

    // 右ドラッグ中に戻しても、過去のMouse座標との差でCameraを動かしません。
    input.IsMouseDragging = true;
    scene.Advance();
    input.MouseX = 400.0f;
    scene.Advance();
    const float savedYaw = character.GetCameraAngles().x;
    input.MouseX = 5000.0f;
    scene.Advance();
    Require(scene.RequestRewind(1u) == true, "a frame during the drag is requested");
    scene.Advance();
    Require(std::fabs(character.GetCameraAngles().x - savedYaw) < 0.1f, "the camera does not jump after a rewind");
}

// ============================================================================
// 歩行アニメーション
// ============================================================================
const SkeletonPose& GetMeshPose(const Gltf::SkinnedMeshRuntimeAsset& asset)
{
    MeshDeformer* pDeformer = asset.GetPrimitives().front().DeformationInstance->GetDeformer();
    return dynamic_cast<SkeletalMeshDeformer&>(*pDeformer).GetPose();
}

class LocomotionState final : public SceneRewindState
{
public:
    std::unique_ptr<SceneRewindState> Clone() const override { return std::make_unique<LocomotionState>(*this); }
    std::size_t GetAllocatedBytes() const override { return Runtime.GetAllocatedBytes(); }

    CharacterController Controller{};
    TransformComponent Transform{};
    CharacterControllerDemoLocomotionRuntime::RewindState Runtime{};
};

// 描画用のResourceなしで、GLBのAnimationとキャラクターの移動を接続します。
class LocomotionLayer final : public Layer, private SceneRewindParticipant
{
public:
    explicit LocomotionLayer(ScriptedScene& scene)
        : m_Scene(scene)
        , m_Runtime(m_Controller, m_Input, m_Transform)
        , m_Registration(scene.RegisterRewindParticipant(*this))
    {
        std::string error;
        Require(m_Asset.LoadFromGlb(HumanoidModelPath, &error) == true, "the humanoid is loaded: " + error);
        m_SkinIndex = m_Asset.GetPrimitives().front().SkinIndex;
        const HumanoidLocomotionProfile profile = CreateQuaterniusUAL1StandardAnimationProfile().Locomotion;
        Gltf::LocomotionBlendTreeConfig config;
        config.IdleAnimationName = profile.IdleAnimationName;
        config.WalkAnimationName = profile.WalkAnimationName;
        config.RunAnimationName = profile.RunAnimationName;
        config.SprintAnimationName = profile.SprintAnimationName;
        config.IdleThreshold = profile.IdleThreshold;
        config.WalkThreshold = profile.WalkThreshold;
        config.RunThreshold = profile.RunThreshold;
        config.SprintThreshold = profile.SprintThreshold;
        config.WalkAuthoredMotionSpeed = profile.WalkAuthoredMotionSpeed;
        config.RunAuthoredMotionSpeed = profile.RunAuthoredMotionSpeed;
        config.SprintAuthoredMotionSpeed = profile.SprintAuthoredMotionSpeed;
        Require(m_Runtime.AttachFromGlb(HumanoidModelPath, m_Asset, &error) == true
            && m_Runtime.ConfigureSprint(m_SkinIndex, config, &error) == true, "the locomotion is configured: " + error);
    }

    void SetMode(CharacterLocomotionRuntimeMode mode)
    {
        std::string error;
        Require(m_Runtime.SetMode(mode, &error) == true, "the locomotion mode is changed: " + error);
    }

    void OnUpdate(float deltaTime) override
    {
        const int frame = m_Scene.GetFrame();
        m_Input = CharacterControllerInput{};
        m_Input.Move = math::Vec2{ frame % 50 < 25 ? 0.6f : -0.4f, frame % 40 < 30 ? 1.0f : 0.0f };
        m_Input.Run = frame % 60 > 20;
        m_Input.Sprint = frame % 60 > 45;
        std::string error;
        Require(m_Controller.Update(m_Input, deltaTime, m_Transform, &error) == true
            && m_Controller.UpdateLocomotionAnimation(m_Runtime, m_SkinIndex, &error) == true
            && m_Runtime.Update(deltaTime, &error) == true, "the locomotion is updated: " + error);
    }

    void OnSceneRewound(Scene&) override
    {
        Require(m_Runtime.ApplyCurrentPose() == true, "the restored pose is applied to the mesh");
    }

    std::string Read() const
    {
        StateWriter writer;
        writer.Write(m_Transform.Position);
        writer.Write(GetMeshPose(m_Asset));
        CharacterLocomotionRuntimeDebugInfo info;
        m_Runtime.GetRuntimeDebugInfo(info);
        writer.Write(info.MotionMatching.SelectedFrameIndex);
        writer.Write(info.MotionMatching.ClipTime);
        writer.Write(info.MotionMatching.InertializationElapsedTime);
        return writer.GetBytes();
    }

private:
    const char* GetRewindName() const override { return "Locomotion"; }
    std::unique_ptr<SceneRewindState> CreateRewindState() const override { return std::make_unique<LocomotionState>(); }
    void CaptureRewindState(SceneRewindState& state) const override
    {
        LocomotionState& destination = static_cast<LocomotionState&>(state);
        destination.Controller = m_Controller;
        destination.Transform = m_Transform;
        m_Runtime.CaptureRewindState(destination.Runtime);
    }
    bool CanRestoreRewindState(const SceneRewindState& state) const override
    {
        return m_Runtime.CanRestoreRewindState(static_cast<const LocomotionState&>(state).Runtime);
    }
    void RestoreRewindState(SceneRewindState& state) noexcept override
    {
        LocomotionState& source = static_cast<LocomotionState&>(state);
        m_Controller.RestoreRuntimeState(source.Controller);
        m_Transform = source.Transform;
        m_Runtime.RestoreRewindState(source.Runtime);
    }

    ScriptedScene& m_Scene;
    CharacterController m_Controller{};
    CharacterControllerInput m_Input{};
    TransformComponent m_Transform{};
    Gltf::SkinnedMeshRuntimeAsset m_Asset;
    std::size_t m_SkinIndex = Gltf::InvalidGltfIndex;
    CharacterControllerDemoLocomotionRuntime m_Runtime;
    SceneRewindRegistration m_Registration;
};

void TestLocomotion()
{
    ScriptedScene scene;
    auto ownedLayer = CreateScope<LocomotionLayer>(scene);
    LocomotionLayer& layer = *ownedLayer;
    scene.PushLayer(std::move(ownedLayer));
    const auto read = [&layer]() { return layer.Read(); };
    RequireReplay(scene, read, { 1u, 10u, 30u, 59u }, "BlendTree");

    // 停止中に戻した場合も、Meshの姿勢を保存時に合わせます。
    const std::string expected = read();
    scene.Advance();
    scene.Advance();
    scene.SetPaused(true);
    Require(read() != expected, "the pose has advanced");
    Require(scene.RequestRewind(2u) == true, "a frame is requested while paused");
    scene.Advance();
    Require(read() == expected, "the mesh shows the restored pose while paused");
    scene.SetPaused(false);

    // Modeの切り替えで破棄したRuntimeへは戻せないため、切り替え前のフレームは拒否します。
    layer.SetMode(CharacterLocomotionRuntimeMode::MotionMatching);
    Require(scene.RequestRewind(0u) == true, "a frame before the mode change is requested");
    scene.Advance();
    Require(scene.GetRewindHistory()->GetLastRestoreStatus().Result == SceneSnapshotResult::ParticipantRejected,
        "a frame before the mode change is rejected");
    RequireReplay(scene, read, { 1u, 10u, 30u, 59u }, "MotionMatching");
}

// UAL1_StandardのMotion Matchingは同じClipを選び続けるため、Clipの切り替えと補間は別に確認します。
void TestMotionSwitch()
{
    Skeleton skeleton;
    Bone root;
    root.Name = "Root";
    const BoneIndex rootIndex = skeleton.AddBone(root);
    Bone child;
    child.Name = "Child";
    child.Parent = rootIndex;
    const BoneIndex childIndex = skeleton.AddBone(child);
    auto database = std::make_shared<MotionDatabase>();
    Require(database->AddClip(CreateClip(1.0f, 0.2f)) == true && database->AddClip(CreateClip(0.8f, 2.0f)) == true
        && database->Build(30.0f) == true
        && database->BuildPoseFeatures(skeleton, MotionPoseFeatureConfig{ rootIndex, { childIndex } }) == true
        && database->BuildTrajectoryFeatures(skeleton, MotionTrajectoryFeatureConfig{ rootIndex, { 0.2f } }) == true,
        "the motion database is built");
    MotionMatcher matcher;
    matcher.SetDatabase(database);

    // 20フレームごとに、もう一方のClipの特徴と一致する検索条件を与えます。
    const auto advance = [&](std::size_t frame)
    {
        const std::size_t half = database->GetFrameCount() / 2u;
        const std::size_t target = (frame / 20u % 2u == 0u ? 0u : half) + frame % 10u;
        const MotionFrame& source = *database->GetFrame(target);
        SkeletonPose pose;
        Require(matcher.Update(skeleton, MotionSearchQuery{ source.PoseFeatures, source.Trajectory },
            1.0f / 60.0f, pose) == true, "the matcher is updated");
        StateWriter writer;
        writer.Write(pose);
        writer.Write(matcher.GetSelectedFrameIndex());
        writer.Write(matcher.GetCurrentTime());
        writer.Write(matcher.GetInertializationElapsedTime());
        return writer.GetBytes();
    };
    constexpr std::size_t FrameCount = 80u;
    std::vector<MotionMatcher> saved;
    std::vector<std::string> frames;
    std::size_t inertializingCount = 0u;
    for (std::size_t frame = 0u; frame < FrameCount; ++frame)
    {
        frames.push_back(advance(frame));
        saved.push_back(matcher);
        inertializingCount += matcher.IsInertializing() == true ? 1u : 0u;
    }
    Require(inertializingCount > 0u && inertializingCount < FrameCount, "the matcher switches the motion");

    MotionMatcherConfig config = matcher.GetConfig();
    for (std::size_t start = 0u; start < FrameCount; ++start)
    {
        matcher.RestoreRuntimeState(saved[start]);
        for (std::size_t frame = start + 1u; frame < FrameCount; ++frame)
        {
            Require(advance(frame) == frames[frame], "the motion switch is reproduced");
        }
    }
    // 調整用の設定は、復元しても現在の値を維持します。
    config.SwitchCost = 3.0f;
    MotionMatcher past = matcher;
    matcher.SetConfig(config);
    matcher.RestoreRuntimeState(past);
    Require(matcher.GetConfig().SwitchCost == 3.0f, "the current settings are kept");
}
}

void RunSceneRewindParticipantSelfTests()
{
    TestRegistration();
    TestRegistrationLifetime();
    TestAnimator();
    TestAnimatorChanges();
    TestCharacter();
    TestLocomotion();
    TestMotionSwitch();
}
}
