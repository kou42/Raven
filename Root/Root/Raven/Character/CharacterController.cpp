// Raven/Character/CharacterController.cpp
#include "Raven/Character/CharacterController.h"

#include <algorithm>
#include <cmath>
#include <string>

#include <GLFW/glfw3.h>

#include "Raven/Core/Input.h"
#include "Raven/Gltf/SkinnedBlendTreeRuntime.h"
#include "Raven/Physics/PhysicsWorld.h"
#include "Raven/Scene/Scene.h"

namespace Raven
{
namespace
{

bool SetError(std::string* errorMessage, const std::string& message)
{
    if (errorMessage != nullptr)
    {
        *errorMessage = message;
    }

    return false;
}

bool IsFinite(const math::Vec3& value)
{
    return std::isfinite(value.x)
        && std::isfinite(value.y)
        && std::isfinite(value.z);
}

float NormalizeAngle(float angle)
{
    constexpr float Pi = 3.14159265358979323846f;
    constexpr float TwoPi = Pi * 2.0f;

    while (angle > Pi)
    {
        angle -= TwoPi;
    }
    while (angle < -Pi)
    {
        angle += TwoPi;
    }

    return angle;
}

} // namespace

bool CharacterController::ValidateConfig(std::string* errorMessage) const
{
    if ((m_Config.VelocityMode != HorizontalVelocityMode::LegacyMoveTowards &&
        m_Config.VelocityMode != HorizontalVelocityMode::Proportional) ||
        std::isfinite(m_Config.HorizontalVelocityGain) == false || m_Config.HorizontalVelocityGain < 0.0f)
    {
        return SetError(errorMessage, "Invalid horizontal velocity control configuration");
    }

    if (std::isfinite(m_Config.WalkSpeed) == false
        || std::isfinite(m_Config.RunSpeed) == false
        || std::isfinite(m_Config.SprintSpeed) == false
        || std::isfinite(m_Config.Acceleration) == false
        || std::isfinite(m_Config.Deceleration) == false
        || std::isfinite(m_Config.TurnSpeed) == false
        || std::isfinite(m_Config.Gravity) == false
        || std::isfinite(m_Config.JumpSpeed) == false
        || std::isfinite(m_Config.CapsuleRadius) == false
        || std::isfinite(m_Config.CapsuleHalfLength) == false
        || std::isfinite(m_Config.CollisionSkinWidth) == false
        || std::isfinite(m_Config.DynamicBodyPushMass) == false
        || std::isfinite(m_Config.DynamicBodyPushScale) == false
        || std::isfinite(m_Config.MaxDynamicBodyPushImpulse) == false
        || std::isfinite(m_Config.MaxStepHeight) == false
        || std::isfinite(m_Config.GroundProbeStartOffset) == false
        || std::isfinite(m_Config.GroundSnapDistance) == false
        || std::isfinite(m_Config.MaxGroundSlopeRadians) == false
        || std::isfinite(m_Config.GroundHeight) == false)
    {
        return SetError(errorMessage, "CharacterController Configに非有限値が含まれています");
    }

    constexpr float HalfPi = 1.57079632679489661923f;
    if (m_Config.WalkSpeed < 0.0f
        || m_Config.RunSpeed < m_Config.WalkSpeed
        || m_Config.SprintSpeed < m_Config.RunSpeed
        || m_Config.Acceleration < 0.0f
        || m_Config.Deceleration < 0.0f
        || m_Config.JumpSpeed < 0.0f
        || m_Config.CapsuleRadius <= 0.0f
        || m_Config.CapsuleHalfLength < 0.0f
        || m_Config.CollisionSkinWidth < 0.0f
        || m_Config.MaxSlideIterations == 0u
        || m_Config.MaxCapsuleCastSubsteps == 0u
        || m_Config.DynamicBodyPushMass <= 0.0f
        || m_Config.DynamicBodyPushScale < 0.0f
        || m_Config.MaxDynamicBodyPushImpulse < 0.0f
        || m_Config.MaxStepHeight < 0.0f
        || m_Config.GroundProbeStartOffset < 0.0f
        || m_Config.GroundSnapDistance < 0.0f
        || m_Config.MaxGroundSlopeRadians < 0.0f
        || m_Config.MaxGroundSlopeRadians > HalfPi)
    {
        return SetError(errorMessage, "CharacterController Configの速度/衝突/Push/Step/Ground Query値が不正です");
    }

    return true;
}

CharacterControllerInput CharacterController::ReadDefaultKeyboardInput()
{
    CharacterControllerInput input{};

    if (Input::IsKeyPressed(GLFW_KEY_D))
    {
        input.Move.x += 1.0f;
    }
    if (Input::IsKeyPressed(GLFW_KEY_A))
    {
        input.Move.x -= 1.0f;
    }
    if (Input::IsKeyPressed(GLFW_KEY_W))
    {
        input.Move.y += 1.0f;
    }
    if (Input::IsKeyPressed(GLFW_KEY_S))
    {
        input.Move.y -= 1.0f;
    }

    input.Run = Input::IsKeyPressed(GLFW_KEY_LEFT_SHIFT);
    input.Sprint = Input::IsKeyPressed(GLFW_KEY_LEFT_CONTROL);
    input.Jump = Input::IsKeyPressed(GLFW_KEY_SPACE);
    input.Dash = Input::IsKeyPressed(GLFW_KEY_LEFT_ALT);
    return input;
}

bool CharacterController::Update(
    const CharacterControllerInput& input,
    float deltaTime,
    TransformComponent& transform,
    std::string* errorMessage)
{
    // PhysicsWorldを渡さない既存呼び出しはGroundHeight互換経路を使います。
    return UpdateInternal(input, deltaTime, nullptr, transform, errorMessage);
}

bool CharacterController::Update(
    const CharacterControllerInput& input,
    float deltaTime,
    Scene& scene,
    TransformComponent& transform,
    std::string* errorMessage)
{
    // 新しい標準経路ではSceneのPhysicsWorldへGround Query / Capsule Castを行います。
    return UpdateInternal(input, deltaTime, &scene, transform, errorMessage);
}

bool CharacterController::TrySnapToPhysicsGround(
    Scene& scene,
    TransformComponent& transform,
    bool allowSnap,
    std::string* errorMessage)
{
    static_cast<void>(errorMessage);

    if (allowSnap == false)
    {
        return false;
    }

    ph::PhysicsGroundQuerySettings settings{};
    settings.MaxDistance = m_Config.GroundProbeStartOffset + m_Config.GroundSnapDistance;
    settings.MaxSlopeRadians = m_Config.MaxGroundSlopeRadians;
    settings.IncludeStatic = true;
    settings.IncludeKinematic = true;
    settings.IncludeDynamic = false;
    settings.IncludePlanes = true;

    // ========================================================================
    // Root Foot Point -> Ground Probe Origin
    // ========================================================================
    // Transform::Positionは現在のKinematic Controllerでは足元Rootとして扱います。
    // 少し上からQueryすることで、床へ数mm潜った状態や小段差の上面も安定して検出できます。
    const math::Vec3 probeOrigin = transform.Position
        + math::Vec3{ 0.0f, m_Config.GroundProbeStartOffset, 0.0f };

    ph::PhysicsGroundQueryHit groundHit{};
    if (scene.GetPhysicsWorld().GroundQuery(
            scene,
            probeOrigin,
            settings,
            groundHit) == false)
    {
        return false;
    }

    // HitがProbe開始位置から近すぎても、GroundQuery側で上向きWalkable Normalを検証済みです。
    // Root Yを実際のContact Pointへ合わせることで、水平GroundHeight固定では不可能だった
    // 上り坂 / 下り坂 / 高さの異なる床へ追従できます。
    transform.Position.y = groundHit.Point.y;
    m_Velocity.y = 0.0f;
    m_Grounded = true;
    m_GroundNormal = groundHit.Normal;
    return true;
}

bool CharacterController::TryStepUp(
    Scene& scene,
    const math::Vec3& horizontalDisplacement,
    TransformComponent& transform,
    std::string* errorMessage)
{
    static_cast<void>(errorMessage);

    if (m_Grounded == false
        || m_Config.MaxStepHeight <= math::Epsilon
        || horizontalDisplacement.LengthSq() <= 1.0e-12f)
    {
        return false;
    }

    ph::PhysicsCapsuleCastSettings castSettings{};
    castSettings.Radius = m_Config.CapsuleRadius;
    castSettings.HalfLength = m_Config.CapsuleHalfLength;
    castSettings.SkinWidth = m_Config.CollisionSkinWidth;
    castSettings.MaxSubsteps = m_Config.MaxCapsuleCastSubsteps;
    castSettings.BinarySearchIterations = 10u;
    castSettings.IncludeStatic = true;
    castSettings.IncludeKinematic = true;
    castSettings.IncludeDynamic = false;
    castSettings.IncludePlanes = true;
    castSettings.IncludeTriggers = false;

    // ========================================================================
    // Step Up clearance test
    // ========================================================================
    // 現在位置からMaxStepHeightだけCapsule全体を持ち上げ、同じ水平変位を再Castします。
    // ここでもHitする場合は障害物が高すぎる、または上方空間が塞がっているため通常のWall Slideへ戻します。
    const math::Vec3 raisedStart = transform.Position
        + math::Vec3{ 0.0f, m_Config.MaxStepHeight, 0.0f };

    ph::PhysicsCapsuleCastHit raisedHit{};
    if (scene.GetPhysicsWorld().CapsuleCast(
            scene,
            raisedStart,
            horizontalDisplacement,
            castSettings,
            raisedHit) == true)
    {
        return false;
    }

    const math::Vec3 raisedDestination = raisedStart + horizontalDisplacement;

    // ========================================================================
    // Landing surface search
    // ========================================================================
    // 上側が空いていても、その先に床が無ければ段差として乗り越えてはいけません。
    // raisedDestinationより少し上から下向きへGround Queryし、現在足元からMaxStepHeight以内の
    // 上面、またはGroundSnapDistance以内の下り面へ安全に着地できることを確認します。
    ph::PhysicsGroundQuerySettings groundSettings{};
    groundSettings.MaxDistance = m_Config.GroundProbeStartOffset
        + m_Config.MaxStepHeight
        + m_Config.GroundSnapDistance;
    groundSettings.MaxSlopeRadians = m_Config.MaxGroundSlopeRadians;
    groundSettings.IncludeStatic = true;
    groundSettings.IncludeKinematic = true;
    groundSettings.IncludeDynamic = false;
    groundSettings.IncludePlanes = true;

    const math::Vec3 groundProbeOrigin = raisedDestination
        + math::Vec3{ 0.0f, m_Config.GroundProbeStartOffset, 0.0f };

    ph::PhysicsGroundQueryHit groundHit{};
    if (scene.GetPhysicsWorld().GroundQuery(
            scene,
            groundProbeOrigin,
            groundSettings,
            groundHit) == false)
    {
        return false;
    }

    const float stepHeight = groundHit.Point.y - transform.Position.y;
    if (stepHeight > m_Config.MaxStepHeight + 1.0e-4f
        || stepHeight < -m_Config.GroundSnapDistance - 1.0e-4f)
    {
        return false;
    }

    // Stepが成立した場合は水平変位を全て消費し、着地点の実Ground高さへ足元を合わせます。
    // 狭い低障害物を1Frameで跨いだ場合も、raised Castが上方Clearanceを保証しているため、
    // 着地点が元の床高さならそのまま向こう側へ降りることができます。
    transform.Position.x = raisedDestination.x;
    transform.Position.y = groundHit.Point.y;
    transform.Position.z = raisedDestination.z;
    m_Velocity.y = 0.0f;
    m_Grounded = true;
    m_GroundNormal = groundHit.Normal;
    return true;
}

bool CharacterController::TryPushDynamicBody(
    Scene& scene,
    const ph::PhysicsCapsuleCastHit& hit)
{
    if (m_Config.EnableDynamicBodyInteraction == false)
    {
        return false;
    }

    // ========================================================================
    // Dynamic Body判定
    // ========================================================================
    // Capsule CastはCollider Entityを返すため、RigidBodyComponentが存在し、かつDynamicである場合だけ
    // Character Push対象にします。Static/Kinematicは従来どおりStep/Slide処理へ流します。
    if (scene.IsEntityAlive(hit.HitEntity) == false)
    {
        return false;
    }

    RigidBodyComponent* rigidBody = scene.TryGetComponent<RigidBodyComponent>(hit.HitEntity.GetIndex());
    if (rigidBody == nullptr
        || rigidBody->Type != BodyType::Dynamic
        || rigidBody->InverseMass <= 0.0f)
    {
        return false;
    }

    // ========================================================================
    // Horizontal contact normal
    // ========================================================================
    // Characterの通常移動はXZ平面なので、斜面形状などでHit NormalにY成分が含まれても
    // Dynamic Bodyへ上下Impulseを注入しません。水平成分だけを正規化して押す方向に使用します。
    math::Vec3 horizontalNormal{ hit.Normal.x, 0.0f, hit.Normal.z };
    const float horizontalNormalLengthSquared = horizontalNormal.LengthSq();
    if (horizontalNormalLengthSquared <= 1.0e-10f)
    {
        return true;
    }
    horizontalNormal /= std::sqrt(horizontalNormalLengthSquared);

    // ========================================================================
    // Relative closing speed
    // ========================================================================
    // hit.Normalは「障害物表面からCharacter側」を向くため、CharacterがBodyへ近付いている場合、
    // relativeVelocity・normal は負になります。Bodyが同方向へ十分速く離れている場合は
    // 追加Impulseを与えず、すでに離れつつある運動を邪魔しません。
    const math::Vec3 characterHorizontalVelocity{ m_Velocity.x, 0.0f, m_Velocity.z };
    const math::Vec3 bodyVelocity = scene.GetPhysicsWorld().GetLinearVelocity(scene, hit.HitEntity);
    const math::Vec3 bodyHorizontalVelocity{ bodyVelocity.x, 0.0f, bodyVelocity.z };
    const math::Vec3 relativeVelocity = characterHorizontalVelocity - bodyHorizontalVelocity;
    const float velocityIntoBody = math::Vec3::Dot(relativeVelocity, horizontalNormal);
    if (velocityIntoBody >= 0.0f || m_Config.DynamicBodyPushScale <= 0.0f)
    {
        return true;
    }

    // ========================================================================
    // Kinematic Character用のReduced Mass
    // ========================================================================
    // Character自身はSolver上のDynamic Bodyではないため、Push計算専用の仮想質量を導入します。
    //   effectiveMass = 1 / (1 / characterPushMass + bodyInverseMass)
    // とすることで、軽いBodyは大きく速度変化し、重いBodyは押しにくい挙動になります。
    const float inverseCharacterPushMass = 1.0f / m_Config.DynamicBodyPushMass;
    const float effectiveInverseMass = inverseCharacterPushMass + rigidBody->InverseMass;
    if (effectiveInverseMass <= math::Epsilon)
    {
        return true;
    }

    const float closingSpeed = -velocityIntoBody;
    float impulseMagnitude = (closingSpeed / effectiveInverseMass) * m_Config.DynamicBodyPushScale;

    if (m_Config.MaxDynamicBodyPushImpulse > 0.0f)
    {
        impulseMagnitude = std::min(impulseMagnitude, m_Config.MaxDynamicBodyPushImpulse);
    }

    if (impulseMagnitude <= math::Epsilon)
    {
        return true;
    }

    // Contact PointへImpulseを与えるため、重心から外れた位置を押した箱には自然にTorqueも発生します。
    // Character側はこの後通常のBlocking Hit / Slideとして解決し、Dynamic Body内部へ貫通しません。
    const math::Vec3 impulse = -horizontalNormal * impulseMagnitude;
    scene.GetPhysicsWorld().AddImpulseAtPoint(
        scene,
        hit.HitEntity,
        impulse,
        hit.Point);

    return true;
}

bool CharacterController::ResolvePhysicsMovement(
    Scene& scene,
    const math::Vec3& horizontalDisplacement,
    TransformComponent& transform,
    std::string* errorMessage)
{
    static_cast<void>(errorMessage);

    if (horizontalDisplacement.LengthSq() <= 1.0e-12f)
    {
        return true;
    }

    ph::PhysicsCapsuleCastSettings castSettings{};
    castSettings.Radius = m_Config.CapsuleRadius;
    castSettings.HalfLength = m_Config.CapsuleHalfLength;
    castSettings.SkinWidth = m_Config.CollisionSkinWidth;
    castSettings.MaxSubsteps = m_Config.MaxCapsuleCastSubsteps;
    castSettings.BinarySearchIterations = 10u;
    castSettings.IncludeStatic = true;
    castSettings.IncludeKinematic = true;
    castSettings.IncludeDynamic = m_Config.EnableDynamicBodyInteraction;
    castSettings.IncludePlanes = true;
    castSettings.IncludeTriggers = false;

    math::Vec3 remainingDisplacement = horizontalDisplacement;

    // ========================================================================
    // Kinematic Capsule Move And Slide
    // ========================================================================
    // 1. 残り変位をCapsule Cast
    // 2. Dynamic Bodyなら接触点へPush Impulseを与える
    // 3. Static/Kinematicの低い段差ならStep Upを試す
    // 4. Step不可なら最初のHit位置まで移動
    // 5. 壁へ向かう成分を法線方向から除去
    // 6. 残った接線方向変位を再Cast
    //
    // Dynamic BodyもCharacter側ではBlocking Hitとして扱うため、Impulseを与えた同じFrameに
    // CharacterだけがBody内部へ進んでしまうことを防ぎます。
    for (uint32_t iteration = 0u; iteration < m_Config.MaxSlideIterations; ++iteration)
    {
        if (remainingDisplacement.LengthSq() <= 1.0e-10f)
        {
            break;
        }

        ph::PhysicsCapsuleCastHit hit{};
        if (scene.GetPhysicsWorld().CapsuleCast(
                scene,
                transform.Position,
                remainingDisplacement,
                castSettings,
                hit) == false)
        {
            transform.Position += remainingDisplacement;
            remainingDisplacement = math::Vec3{};
            break;
        }

        // Dynamic BodyはStepとして跨がず、接触点へImpulseを与えたうえで通常のBlocking Hitとして扱います。
        // Static/Kinematicだけ従来のStep Up候補にすることで、低いDynamic箱をCharacterが瞬間移動で
        // 飛び越え、その後から箱だけが押される不整合を避けます。
        const bool hitDynamicBody = TryPushDynamicBody(scene, hit);
        if (hitDynamicBody == false)
        {
            if (TryStepUp(
                    scene,
                    remainingDisplacement,
                    transform,
                    errorMessage) == true)
            {
                remainingDisplacement = math::Vec3{};
                break;
            }
        }

        // Shape CastはSkinWidth込みCapsuleで最初の接触時刻を返すため、Hit Fractionまで進めても
        // 実Capsuleには僅かな隙間が残ります。数値誤差だけ避けるためFractionを微小量手前へ寄せます。
        const float safeFraction = std::clamp(hit.Fraction - 1.0e-4f, 0.0f, 1.0f);
        transform.Position += remainingDisplacement * safeFraction;

        math::Vec3 remainingAfterHit = remainingDisplacement * (1.0f - safeFraction);
        const float intoSurface = math::Vec3::Dot(remainingAfterHit, hit.Normal);
        if (intoSurface < 0.0f)
        {
            // 壁へ入る法線成分だけ除去し、接線成分を次反復へ残します。
            remainingAfterHit -= hit.Normal * intoSurface;
        }
        else
        {
            remainingAfterHit = math::Vec3{};
        }

        // ====================================================================
        // Velocity projection
        // ====================================================================
        // PositionだけSlideさせてもVelocityが毎Frame壁へ向いたままだと、次Frameも同じ押し込みを
        // 繰り返します。Characterの水平速度からも壁法線方向成分を除去します。
        math::Vec3 horizontalNormal{ hit.Normal.x, 0.0f, hit.Normal.z };
        const float horizontalNormalLengthSquared = horizontalNormal.LengthSq();
        if (horizontalNormalLengthSquared > 1.0e-10f)
        {
            horizontalNormal /= std::sqrt(horizontalNormalLengthSquared);
            const math::Vec3 horizontalVelocity{ m_Velocity.x, 0.0f, m_Velocity.z };
            const float velocityIntoSurface = math::Vec3::Dot(horizontalVelocity, horizontalNormal);
            if (velocityIntoSurface < 0.0f)
            {
                const math::Vec3 correctedVelocity = horizontalVelocity
                    - horizontalNormal * velocityIntoSurface;
                m_Velocity.x = correctedVelocity.x;
                m_Velocity.z = correctedVelocity.z;
            }
        }

        remainingDisplacement = remainingAfterHit;
    }

    return true;
}

bool CharacterController::UpdateInternal(
    const CharacterControllerInput& input,
    float deltaTime,
    Scene* scene,
    TransformComponent& transform,
    std::string* errorMessage)
{
    if (errorMessage != nullptr)
    {
        errorMessage->clear();
    }

    if (ValidateConfig(errorMessage) == false)
    {
        return false;
    }
    if (std::isfinite(deltaTime) == false || deltaTime < 0.0f)
    {
        return SetError(errorMessage, "deltaTimeは0以上の有限値である必要があります");
    }
    if (input.HasHorizontalVelocityOverride == true
        && (std::isfinite(input.HorizontalVelocityOverride.x) == false
            || std::isfinite(input.HorizontalVelocityOverride.y) == false))
    {
        return SetError(errorMessage, "HorizontalVelocityOverrideは有限値である必要があります");
    }

    math::Vec2 moveInput = input.Move;
    if (m_Config.VelocityMode == HorizontalVelocityMode::Proportional &&
        (std::isfinite(moveInput.x) == false || std::isfinite(moveInput.y) == false ||
        std::isfinite(m_Velocity.x) == false || std::isfinite(m_Velocity.z) == false))
    {
        return SetError(errorMessage, "Invalid horizontal velocity control input");
    }
    const float inputLengthSquared = moveInput.x * moveInput.x + moveInput.y * moveInput.y;
    if (inputLengthSquared > 1.0f)
    {
        const float inverseLength = 1.0f / std::sqrt(inputLengthSquared);
        moveInput.x *= inverseLength;
        moveInput.y *= inverseLength;
    }

    const bool hasMoveInput = (moveInput.x * moveInput.x + moveInput.y * moveInput.y) > 1.0e-6f;

    // Dash Actionは入力Edgeと継続時間をControllerの通常Updateと同じFrame時間で進めます。
    // Dash方向は開始Frameで固定し、途中のStick旋回で軌道が不自然に曲がらないようにします。
    // 水平制御の失敗時に Dash の時間・入力履歴だけが進まないよう一時状態で更新します。
    CharacterDashAction nextDashAction = m_DashAction;
    nextDashAction.Update(
        input.Dash,
        moveInput,
        transform.Rotation.y,
        true,
        deltaTime);

    // Sprint要求を最優先し、次にRun、最後にWalkを選択します。
    // Input flagを速度値へ直接埋め込まず、Gameplay設定の責務をCharacterControllerConfigへ維持します。
    float targetSpeed = m_Config.WalkSpeed;
    if (input.Sprint == true)
    {
        targetSpeed = m_Config.SprintSpeed;
    }
    else if (input.Run == true)
    {
        targetSpeed = m_Config.RunSpeed;
    }

    const bool hasActionVelocityOverride = input.HasHorizontalVelocityOverride == true
        || nextDashAction.IsActive() == true;

    math::Vec3 desiredVelocity{ 0.0f, 0.0f, 0.0f };
    if (input.HasHorizontalVelocityOverride == true)
    {
        // 外部Gameplay Actionの明示Overrideを最優先します。
        desiredVelocity.x = input.HorizontalVelocityOverride.x;
        desiredVelocity.z = input.HorizontalVelocityOverride.y;
    }
    else if (nextDashAction.IsActive() == true)
    {
        const math::Vec2 dashVelocity = nextDashAction.GetHorizontalVelocity();
        desiredVelocity.x = dashVelocity.x;
        desiredVelocity.z = dashVelocity.y;
    }
    else if (hasMoveInput)
    {
        desiredVelocity.x = moveInput.x * targetSpeed;
        desiredVelocity.z = moveInput.y * targetSpeed;
    }

    // ========================================================================
    // Horizontal acceleration / deceleration
    // ========================================================================
    // Dash等のAction Override中は立ち上がりを通常Accelerationで鈍らせず、指定速度を即座に採用します。
    // 位置更新自体はこの後の既存Capsule Castへ流すため、Collision-aware移動経路は共通のままです。
    if (hasActionVelocityOverride == true)
    {
        m_Velocity.x = desiredVelocity.x;
        m_Velocity.z = desiredVelocity.z;
    }
    else
    {
        // 入力がある間はAcceleration、入力を離した後はDecelerationで0へ戻します。
        // これによりKey入力を直接Positionへ足す実装より、Character Controllerらしい慣性を持たせます。
        const float horizontalRate = hasMoveInput ? m_Config.Acceleration : m_Config.Deceleration;
        const auto result = StepHorizontalVelocity({m_Velocity.x, m_Velocity.z},
            {desiredVelocity.x, desiredVelocity.z}, horizontalRate, deltaTime,
            m_Config.VelocityMode, m_Config.HorizontalVelocityGain);
        if (result.IsValid == false)
        {
            return SetError(errorMessage, "Horizontal velocity control failed");
        }
        m_Velocity.x = result.Velocity.x;
        m_Velocity.z = result.Velocity.y;
    }

    m_DashAction = nextDashAction;

    // ========================================================================
    // Facing rotation
    // ========================================================================
    // CharacterのForwardを+Zとして、移動方向へYawだけを向けます。
    // Character本体はKinematicなので、床のNormalに合わせてPitch/Rollを傾けず直立を維持します。
    const float horizontalSpeedSquared = m_Velocity.x * m_Velocity.x + m_Velocity.z * m_Velocity.z;
    if (horizontalSpeedSquared > 1.0e-6f)
    {
        const float targetYaw = std::atan2(m_Velocity.x, m_Velocity.z);
        const float deltaYaw = NormalizeAngle(targetYaw - transform.Rotation.y);

        if (m_Config.TurnSpeed <= 0.0f)
        {
            transform.Rotation.y = targetYaw;
        }
        else
        {
            const float maxYawDelta = m_Config.TurnSpeed * deltaTime;
            const float appliedYawDelta = std::clamp(deltaYaw, -maxYawDelta, maxYawDelta);
            transform.Rotation.y = NormalizeAngle(transform.Rotation.y + appliedYawDelta);
        }
    }

    // ========================================================================
    // Grounded / Gravity / Jump
    // ========================================================================
    // 上昇中は下に床があってもSnapするとJumpを即座に打ち消してしまうため、Ground Probeは
    // 鉛直速度が0以下のFrameだけ許可します。
    m_Grounded = false;
    m_GroundNormal = math::Vec3{ 0.0f, 1.0f, 0.0f };

    if (scene != nullptr)
    {
        TrySnapToPhysicsGround(
            *scene,
            transform,
            m_Velocity.y <= 0.0f,
            errorMessage);
    }
    else if (transform.Position.y <= m_Config.GroundHeight + 1.0e-4f
        && m_Velocity.y <= 0.0f)
    {
        // Legacy fallback: PhysicsWorldを渡さない呼び出しだけ固定水平Groundを使います。
        transform.Position.y = m_Config.GroundHeight;
        m_Velocity.y = 0.0f;
        m_Grounded = true;
    }

    if (input.Jump && m_Grounded)
    {
        m_Velocity.y = m_Config.JumpSpeed;
        m_Grounded = false;
        m_GroundNormal = math::Vec3{ 0.0f, 1.0f, 0.0f };
    }
    else if (m_Grounded == false)
    {
        m_Velocity.y += m_Config.Gravity * deltaTime;
    }

    // ========================================================================
    // Horizontal Capsule Move
    // ========================================================================
    const math::Vec3 horizontalDisplacement{
        m_Velocity.x * deltaTime,
        0.0f,
        m_Velocity.z * deltaTime
    };

    if (scene != nullptr)
    {
        if (ResolvePhysicsMovement(
                *scene,
                horizontalDisplacement,
                transform,
                errorMessage) == false)
        {
            return false;
        }
    }
    else
    {
        transform.Position += horizontalDisplacement;
    }

    // ========================================================================
    // Vertical Capsule Move / Ceiling Collision
    // ========================================================================
    // 上昇時は足元RootからCharacter Capsule全体を+YへSweepし、天井へ当たる直前で停止します。
    // PositionだけClampしてVelocityを残すと次Frameも天井へ押し込み続けるため、上向き速度も0へします。
    // 下降時の床処理は既存Ground Query / Ground Snapが担当するため、ここでは上昇だけをCapsule Castします。
    const float verticalDisplacement = m_Velocity.y * deltaTime;
    if (scene != nullptr && verticalDisplacement > 0.0f)
    {
        ph::PhysicsCapsuleCastSettings castSettings{};
        castSettings.Radius = m_Config.CapsuleRadius;
        castSettings.HalfLength = m_Config.CapsuleHalfLength;
        castSettings.SkinWidth = m_Config.CollisionSkinWidth;
        castSettings.MaxSubsteps = m_Config.MaxCapsuleCastSubsteps;
        castSettings.BinarySearchIterations = 10u;
        castSettings.IncludeStatic = true;
        castSettings.IncludeKinematic = true;
        castSettings.IncludeDynamic = false;
        castSettings.IncludePlanes = true;
        castSettings.IncludeTriggers = false;

        const math::Vec3 upwardDisplacement{ 0.0f, verticalDisplacement, 0.0f };
        ph::PhysicsCapsuleCastHit ceilingHit{};
        if (scene->GetPhysicsWorld().CapsuleCast(
                *scene,
                transform.Position,
                upwardDisplacement,
                castSettings,
                ceilingHit) == true)
        {
            // SkinWidth込みCapsuleが最初に接触する位置より僅かに手前まで進みます。
            // Ceiling法線は通常下向きですが、Shape種類に依存せず「上昇SweepでHitした」ことを
            // Blocking条件として扱うため、法線符号だけには依存しません。
            const float safeFraction = std::clamp(ceilingHit.Fraction - 1.0e-4f, 0.0f, 1.0f);
            transform.Position += upwardDisplacement * safeFraction;
            m_Velocity.y = 0.0f;
        }
        else
        {
            transform.Position += upwardDisplacement;
        }
    }
    else
    {
        transform.Position.y += verticalDisplacement;
    }

    // ========================================================================
    // End-of-frame Ground Snap / Step Down
    // ========================================================================
    // 水平移動後の新しいXZで再Queryすることで、坂や小段差を降りたFrameにも床へ追従します。
    // GroundSnapDistance以内なら小さな下り段差をStep Downとして吸収し、Airborne化を防ぎます。
    if (scene != nullptr)
    {
        if (m_Velocity.y <= 0.0f)
        {
            TrySnapToPhysicsGround(*scene, transform, true, errorMessage);
        }
    }
    else if (transform.Position.y < m_Config.GroundHeight
        && m_Velocity.y <= 0.0f)
    {
        // 大きなdeltaTimeでLegacy Groundを突き抜けた場合もFrame末尾で必ずClampします。
        transform.Position.y = m_Config.GroundHeight;
        m_Velocity.y = 0.0f;
        m_Grounded = true;
    }

    return true;
}

bool CharacterController::RestoreAfterRagdoll(
    const math::Vec3& worldPosition,
    float yawRadians,
    const math::Vec3& inheritedVelocity,
    bool grounded,
    TransformComponent& transform,
    std::string* errorMessage)
{
    if (errorMessage != nullptr)
    {
        errorMessage->clear();
    }

    if (ValidateConfig(errorMessage) == false)
    {
        return false;
    }
    if (IsFinite(worldPosition) == false
        || IsFinite(inheritedVelocity) == false
        || std::isfinite(yawRadians) == false)
    {
        return SetError(errorMessage, "Ragdoll復帰Stateに非有限値が含まれています");
    }

    // ========================================================================
    // Dynamic Ragdoll -> Kinematic Controller
    // ========================================================================
    // Ragdoll中のCharacter本体TransformはPhysics Boneと独立しているため、復帰時には
    // Reference Boneから解決したWorld位置へController Rootを明示的に移動させます。
    // 倒れていたPitch / Rollを残すと次のKinematic UpdateでもCharacter全体が傾いたままになるため、
    // Controllerが責任を持つYawだけを維持して直立状態へ戻します。
    transform.Position = worldPosition;
    transform.Rotation.x = 0.0f;
    transform.Rotation.y = NormalizeAngle(yawRadians);
    transform.Rotation.z = 0.0f;

    m_Velocity = inheritedVelocity;
    m_Grounded = grounded;
    m_GroundNormal = math::Vec3{ 0.0f, 1.0f, 0.0f };
    m_DashAction.Reset();

    // Grounded復帰時にRagdoll最後の下向き速度を残すと、次UpdateのGround判定前後で
    // Characterが一瞬床へ潜る可能性があります。水平慣性は保持しつつ鉛直方向だけ安全に止めます。
    if (m_Grounded && m_Velocity.y < 0.0f)
    {
        m_Velocity.y = 0.0f;
    }

    return true;
}

float CharacterController::GetHorizontalSpeed() const
{
    return std::sqrt(m_Velocity.x * m_Velocity.x + m_Velocity.z * m_Velocity.z);
}

bool CharacterController::UpdateLocomotionAnimation(
    Gltf::SkinnedBlendTreeRuntime& animationRuntime,
    std::size_t skinIndex,
    std::string* errorMessage) const
{
    // BlendTreeへ渡すのは入力値ではなく「実際の現在水平速度」です。
    // 加減速中のCharacter見た目も物理的な速度へ追従するため、Inputを離した瞬間に
    // AnimationだけIdleへ飛ぶことを防げます。
    // Sprint-aware版は4 Child時のAuthored Motion Speedを正しく解決し、3 Childでは従来と同じ結果になります。
    return animationRuntime.SetMovementSpeedSprintAware(
        skinIndex,
        GetHorizontalSpeed(),
        errorMessage);
}

void CharacterController::RestoreRuntimeState(const CharacterController& saved) noexcept
{
    const CharacterControllerConfig config = m_Config;
    CharacterDashAction dashAction = m_DashAction;
    dashAction.RestoreRuntimeState(saved.m_DashAction);
    *this = saved;
    m_Config = config;
    m_DashAction = dashAction;
}

} // namespace Raven
