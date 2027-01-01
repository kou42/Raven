#include "Raven/Physics/RigidBody/RigidBodyKernel.h"

#include "Raven/Physics/Field/GravityField.h"

namespace Raven::ph
{
namespace
{
bool IsAwakeDynamic(const RigidBodyState& state)
{
    return state.Type == BodyType::Dynamic && state.IsSleeping == false;
}

bool IsNonNegativeFinite(float value)
{
    return std::isfinite(value) && value >= 0.0f;
}

math::Vec3 ComputeAngularVelocity(const math::Quat& orientation, const math::Vec3& inverseInertia,
    const math::Vec3& angularMomentum)
{
    const math::Mat3 rotation = orientation.ToMat3();
    const math::Vec3 local = rotation.Transposed() * angularMomentum;
    return rotation * math::Vec3{ local.x * inverseInertia.x, local.y * inverseInertia.y, local.z * inverseInertia.z };
}

// 主慣性が軸ごとに異なる剛体は、外力がなくても姿勢とともに角速度が変わります。角速度を固定して姿勢だけを進めると
// 角運動量が変わるため、角運動量を固定し、進めた姿勢から角速度を求め直します（ジャイロ項に相当します）。
void IntegrateOrientation(math::Vec3& rotationEuler, RigidBodyState& body, const RigidBodyShape* pShape, float dt)
{
    const math::Mat3 inverse = ComputeLocalInverseInertia(&body, pShape);
    const math::Vec3 inverseInertia{ inverse[0][0], inverse[1][1], inverse[2][2] };
    const bool canRotate = inverseInertia.x > 0.0f && inverseInertia.y > 0.0f && inverseInertia.z > 0.0f;
    const bool isIsotropic = inverseInertia.x == inverseInertia.y && inverseInertia.y == inverseInertia.z;
    if (dt <= 0.0f || canRotate == false || isIsotropic)
    {
        // Kinematicは指定された角速度を保ち、等方的な慣性では角速度が変わりません。
        IntegratePhysicsOrientation(rotationEuler, body, dt);
        return;
    }

    EnsurePhysicsOrientation(rotationEuler, body);
    const math::Quat initialOrientation = body.Orientation.Normalized();
    const math::Mat3 rotation = initialOrientation.ToMat3();
    const math::Vec3 local = rotation.Transposed() * body.AngularVelocity;
    const math::Vec3 angularMomentum = rotation
        * math::Vec3{ local.x / inverseInertia.x, local.y / inverseInertia.y, local.z / inverseInertia.z };

    // Step開始時の角速度で進めると運動エネルギーが増え続けるため、中間の姿勢の角速度を使います（中点法）。
    IntegratePhysicsOrientation(rotationEuler, body, 0.5f * dt);
    body.AngularVelocity = ComputeAngularVelocity(body.Orientation, inverseInertia, angularMomentum);
    body.Orientation = initialOrientation;
    IntegratePhysicsOrientation(rotationEuler, body, dt);
    body.AngularVelocity = ComputeAngularVelocity(body.Orientation, inverseInertia, angularMomentum);
}
} // namespace

bool IsValidRigidBodyState(const RigidBodyState& state)
{
    if (IsFiniteCenterOfMassVector(state.LinearVelocity) == false
        || IsFiniteCenterOfMassVector(state.AngularVelocity) == false
        || IsFiniteCenterOfMassVector(state.Force) == false
        || IsFiniteCenterOfMassVector(state.Torque) == false
        || IsNonNegativeFinite(state.LinearDamping) == false
        || IsNonNegativeFinite(state.AngularDamping) == false
        || IsNonNegativeFinite(state.SleepThreshold) == false
        || IsNonNegativeFinite(state.AngularSleepThreshold) == false
        || IsNonNegativeFinite(state.SleepTimeThreshold) == false
        || IsNonNegativeFinite(state.SleepTimer) == false)
    {
        return false;
    }
    if (state.OrientationInitialized)
    {
        const float length = state.Orientation.LengthSq();
        if (std::isfinite(length) == false || length <= 1.0e-12f)
        {
            return false;
        }
    }
    if (state.Type != BodyType::Dynamic)
    {
        return state.Type == BodyType::Static || state.Type == BodyType::Kinematic;
    }
    return std::isfinite(state.Mass) && state.Mass > 0.0f
        && std::isfinite(state.InverseMass) && state.InverseMass > 0.0f
        && std::abs(static_cast<double>(state.Mass) * state.InverseMass - 1.0) <= 1.0e-6;
}

bool IsValidRigidBodyShape(const RigidBodyShape& shape)
{
    if (IsFiniteCenterOfMassVector(shape.Offset) == false)
    {
        return false;
    }
    if (shape.Type == ColliderType::Box)
    {
        return IsFiniteCenterOfMassVector(shape.HalfExtents) && shape.HalfExtents.x > 0.0f
            && shape.HalfExtents.y > 0.0f && shape.HalfExtents.z > 0.0f;
    }
    if (shape.Type == ColliderType::Sphere || shape.Type == ColliderType::Capsule)
    {
        return std::isfinite(shape.Radius) && shape.Radius > 0.0f
            && (shape.Type == ColliderType::Sphere || IsNonNegativeFinite(shape.HalfLength));
    }
    return false;
}

bool HasValidInertia(const RigidBodyState& state, const RigidBodyShape& shape)
{
    const math::Mat3 inertia = ComputeLocalInverseInertia(&state, &shape);
    return inertia[0][0] > 0.0f && inertia[1][1] > 0.0f && inertia[2][2] > 0.0f
        && IsFiniteCenterOfMassVector({ inertia[0][0], inertia[1][1], inertia[2][2] });
}

void ApplyRigidBodyForces(const RigidBodyView& body, const GravityField& gravity, float dt)
{
    RigidBodyState& state = *body.pState;
    if (IsAwakeDynamic(state) == false || state.InverseMass <= 0.0f)
    {
        return;
    }

    math::Vec3 acceleration{};
    if (state.UseGravity == true)
    {
        // GravityFieldはForceではなくworld-space加速度を返します。
        // 位置をField契約へ渡し、将来の非一様重力場でも積分経路を変更せず利用できるようにします。
        acceleration += gravity.Evaluate(GetWorldCenterOfMass(body));
    }

    acceleration += state.Force * state.InverseMass;
    state.LinearVelocity += acceleration * dt;

    // Torqueはworld-space逆慣性テンソルを通して角加速度へ変換します。
    EnsurePhysicsOrientation(*body.pRotation, state);
    state.AngularVelocity += (ComputeWorldInverseInertia(*body.pRotation, &state, body.pShape) * state.Torque) * dt;
}

void ApplyRigidBodyDamping(RigidBodyState& state, float dt)
{
    if (IsAwakeDynamic(state) == false)
    {
        return;
    }
    state.LinearVelocity *= 1.0f / (1.0f + std::max(state.LinearDamping, 0.0f) * dt);
    state.AngularVelocity *= 1.0f / (1.0f + std::max(state.AngularDamping, 0.0f) * dt);
}

void IntegrateRigidBodyPose(const RigidBodyView& body, float dt)
{
    RigidBodyState& state = *body.pState;
    if (state.Type == BodyType::Static || (state.Type == BodyType::Dynamic && state.IsSleeping))
    {
        return;
    }

    if (body.CenterMode == CenterOfMassMode::ShapeCenter && body.pShape == nullptr)
    {
        // 速度が形状の中心を基準にしているのに、その中心を求められないため動かしません。
        return;
    }

    if (body.UsesShapeCenter() == true)
    {
        const math::Vec3 center = GetWorldCenterOfMass(body) + state.LinearVelocity * dt;
        IntegrateOrientation(*body.pRotation, state, body.pShape, dt);
        SetOriginFromCenter(body, center);
        return;
    }

    *body.pPosition += state.LinearVelocity * dt;
    IntegrateOrientation(*body.pRotation, state, body.pShape, dt);
}

void UpdateRigidBodySleep(RigidBodyState& state, float dt)
{
    if (UpdateRigidBodySleepTimer(state, dt) == true)
    {
        PutRigidBodyToSleep(state);
    }
}

bool UpdateRigidBodySleepTimer(RigidBodyState& state, float dt)
{
    if (state.Type != BodyType::Dynamic)
    {
        return false;
    }

    if (state.AllowSleep == false)
    {
        WakeRigidBody(state);
        return false;
    }

    if (state.IsSleeping)
    {
        return true;
    }

    const float linearThreshold = std::max(state.SleepThreshold, 0.0f);
    const float angularThreshold = std::max(state.AngularSleepThreshold, 0.0f);

    // 速度が十分に小さければ睡眠候補と見なし、静止時間を積み上げます。
    if (state.LinearVelocity.LengthSq() > linearThreshold * linearThreshold
        || state.AngularVelocity.LengthSq() > angularThreshold * angularThreshold)
    {
        state.SleepTimer = 0.0f;
        return false;
    }
    state.SleepTimer += dt;
    return state.SleepTimer >= std::max(state.SleepTimeThreshold, 0.0f);
}

void PutRigidBodyToSleep(RigidBodyState& state)
{
    if (state.IsSleeping == false)
    {
        state.IsSleeping = true;
        state.SleepTimer = std::max(state.SleepTimeThreshold, 0.0f);
    }
    state.LinearVelocity = {};
    state.AngularVelocity = {};
}

void ApplyRigidBodyImpulseAtPoint(const RigidBodyView& body, const math::Vec3& impulse, const math::Vec3& worldPoint)
{
    RigidBodyState& state = *body.pState;
    WakeRigidBody(state);
    EnsurePhysicsOrientation(*body.pRotation, state);

    // Linear impulseは作用点によらず同じです。
    state.LinearVelocity += impulse * state.InverseMass;

    // ------------------------------------------------------------------------
    // Angular impulse
    // ------------------------------------------------------------------------
    // r: 剛体重心からImpulse作用点までのworld-space腕ベクトル
    // L = r x J: Impulseによる角運動量変化
    // deltaOmega = I_world^-1 * L
    //
    // 作用点が重心ならr=0となり角速度は変化しません。箱の端を押す・爆発で
    // オブジェクトを回す、といったゲーム側の操作をCollision Solverと同じ式で扱えます。
    const math::Vec3 r = worldPoint - GetWorldCenterOfMass(body);
    const math::Vec3 angularImpulse = math::Vec3::Cross(r, impulse);
    const math::Mat3 inverseInertia = ComputeWorldInverseInertia(*body.pRotation, &state, body.pShape);
    state.AngularVelocity += inverseInertia * angularImpulse;
}

void ApplyRigidBodyAngularImpulse(const RigidBodyView& body, const math::Vec3& angularImpulse)
{
    RigidBodyState& state = *body.pState;
    WakeRigidBody(state);
    EnsurePhysicsOrientation(*body.pRotation, state);
    state.AngularVelocity += ComputeWorldInverseInertia(*body.pRotation, &state, body.pShape) * angularImpulse;
}

} // namespace Raven::ph
