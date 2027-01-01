#include "Raven/Physics/RigidBody/ContactConstraintSolver.h"

#include <algorithm>
#include <cmath>
#include <vector>

#include "Raven/Physics/Solver/PhysicsMeasurement.h"

namespace Raven::ph
{
namespace
{
// Contact Solver設計:
// - Velocity段で反発/摩擦を解く
// - Position段で残留貫通を補正
// - Warm Startで前フレーム解を初期値として収束を高速化
float GetInverseMass(const RigidBodyState* body)
{
    if (body == nullptr || body->Type != BodyType::Dynamic)
    {
        return 0.0f;
    }

    return std::max(body->InverseMass, 0.0f);
}

bool IsAwakeDynamic(const RigidBodyState* body)
{
    return body != nullptr && body->Type == BodyType::Dynamic && body->IsSleeping == false;
}

void WakeIfSleeping(RigidBodyState* body)
{
    if (body != nullptr
        && body->Type == BodyType::Dynamic
        && body->IsSleeping)
    {
        body->IsSleeping = false;
        body->SleepTimer = 0.0f;
    }
}

// 1つの接触を解く間だけ使う、2つの剛体の参照と求めた値です。
struct SolverBodies
{
    RigidBodyView A{};
    RigidBodyView B{};
    float InverseMassA = 0.0f;
    float InverseMassB = 0.0f;
    float InverseMassSum = 0.0f;
    math::Vec3 CenterA{};
    math::Vec3 CenterB{};
    bool ShapeCenterA = false;
    bool ShapeCenterB = false;
    bool FixedSphereAnchorA = false;
    bool FixedSphereAnchorB = false;
    math::Mat3 InverseInertiaA{};
    math::Mat3 InverseInertiaB{};
};

// 接触の解法に必要な剛体、重心、慣性の情報を1か所で収集します。
bool GetSolverBodies(const ContactConstraint& constraint, SolverBodies& outBodies)
{
    const RigidBodyView& a = constraint.A;
    const RigidBodyView& b = constraint.B;
    if (a.pPosition == nullptr || a.pRotation == nullptr || b.pPosition == nullptr || b.pRotation == nullptr)
    {
        return false;
    }

    // 起きている剛体がなければ解きません。重力を加えていない剛体へ前のStepのインパルスを加えると、動き出すためです。
    if (IsAwakeDynamic(a.pState) == false && IsAwakeDynamic(b.pState) == false)
    {
        return false;
    }

    outBodies.A = a;
    outBodies.B = b;
    outBodies.ShapeCenterA = a.UsesShapeCenter();
    outBodies.ShapeCenterB = b.UsesShapeCenter();
    outBodies.FixedSphereAnchorA = outBodies.ShapeCenterA && a.pShape->Type == ColliderType::Sphere;
    outBodies.FixedSphereAnchorB = outBodies.ShapeCenterB && b.pShape->Type == ColliderType::Sphere;
    outBodies.CenterA = GetWorldCenterOfMass(a);
    outBodies.CenterB = GetWorldCenterOfMass(b);

    outBodies.InverseMassA = GetInverseMass(a.pState);
    outBodies.InverseMassB = GetInverseMass(b.pState);
    outBodies.InverseMassSum = outBodies.InverseMassA + outBodies.InverseMassB;

    outBodies.InverseInertiaA = ComputeWorldInverseInertia(*a.pRotation, a.pState, a.pShape);
    outBodies.InverseInertiaB = ComputeWorldInverseInertia(*b.pRotation, b.pState, b.pShape);

    return outBodies.InverseMassSum > 0.0f;
}

bool GetNormal(const ContactConstraintData& manifold, math::Vec3& outNormal)
{
    // 正規化不能な法線は制約として不正なので棄却します。
    const float lengthSq = manifold.Normal.LengthSq();
    if (lengthSq <= 1.0e-12f)
    {
        return false;
    }

    outNormal = manifold.Normal / std::sqrt(lengthSq);
    return true;
}

math::Vec3 RotateByOrientation(
    const RigidBodyState* body,
    const math::Vec3& rotationEuler,
    const math::Vec3& local)
{
    if (body != nullptr && body->OrientationInitialized)
    {
        return body->Orientation.Rotate(local);
    }

    // Static等でOrientation未初期化でも、Euler角の姿勢と一致した回転を使います。
    const math::Quat orientation = PhysicsOrientationFromEuler(rotationEuler);
    return orientation.Rotate(local);
}

math::Vec3 InverseRotateByOrientation(
    const RigidBodyState* body,
    const math::Vec3& rotationEuler,
    const math::Vec3& world)
{
    math::Quat orientation = (body != nullptr && body->OrientationInitialized)
        ? body->Orientation
        : PhysicsOrientationFromEuler(rotationEuler);
    orientation = orientation.Normalized();
    return orientation.Conjugate().Rotate(world);
}

// Position Solverで使う接触アンカーをローカル座標へ固定し、反復ごとの誤差蓄積を抑えます。
void InitializePositionAnchors(SolverBodies& bodies, ContactConstraintData& manifold)
{
    // 初回だけローカルアンカーと初期separationを固定し、反復中の再投影を安定化します。
    for (std::size_t i = 0; i < manifold.PointCount; ++i)
    {
        ContactPoint& point = manifold.Points[i];
        if (point.PositionAnchorsInitialized)
        {
            continue;
        }

        point.LocalAnchorA = bodies.FixedSphereAnchorA ? point.Position - bodies.CenterA : InverseRotateByOrientation(
            bodies.A.pState,
            *bodies.A.pRotation,
            point.Position - *bodies.A.pPosition);
        point.LocalAnchorB = bodies.FixedSphereAnchorB ? point.Position - bodies.CenterB : InverseRotateByOrientation(
            bodies.B.pState,
            *bodies.B.pRotation,
            point.Position - *bodies.B.pPosition);
        point.InitialSeparation = -std::max(point.Penetration, 0.0f);
        point.PositionAnchorsInitialized = true;
    }
}

math::Vec3 WorldAnchorA(const SolverBodies& bodies, const ContactPoint& point)
{
    if (bodies.FixedSphereAnchorA)
    {
        return bodies.CenterA + point.LocalAnchorA;
    }
    return *bodies.A.pPosition
        + RotateByOrientation(bodies.A.pState, *bodies.A.pRotation, point.LocalAnchorA);
}

math::Vec3 WorldAnchorB(const SolverBodies& bodies, const ContactPoint& point)
{
    if (bodies.FixedSphereAnchorB)
    {
        return bodies.CenterB + point.LocalAnchorB;
    }
    return *bodies.B.pPosition
        + RotateByOrientation(bodies.B.pState, *bodies.B.pRotation, point.LocalAnchorB);
}

// 線形・角速度の両方へインパルスを反映し、接触点まわりの回転効果も含めて更新します。
void ApplyImpulseAtPoint(
    SolverBodies& bodies,
    const math::Vec3& point,
    const math::Vec3& impulse)
{
    if (bodies.A.pState != nullptr && bodies.InverseMassA > 0.0f)
    {
        WakeIfSleeping(bodies.A.pState);
        bodies.A.pState->LinearVelocity -= impulse * bodies.InverseMassA;
        bodies.A.pState->AngularVelocity -= bodies.InverseInertiaA
            * math::Vec3::Cross(point - bodies.CenterA, impulse);
    }

    if (bodies.B.pState != nullptr && bodies.InverseMassB > 0.0f)
    {
        WakeIfSleeping(bodies.B.pState);
        bodies.B.pState->LinearVelocity += impulse * bodies.InverseMassB;
        bodies.B.pState->AngularVelocity += bodies.InverseInertiaB
            * math::Vec3::Cross(point - bodies.CenterB, impulse);
    }
}

// J = -(v・n) / 有効質量 を求めるための分母を計算します。
float ComputeEffectiveMassDenominator(
    const SolverBodies& bodies,
    const math::Vec3& point,
    const math::Vec3& direction)
{
    const math::Vec3 ra = point - bodies.CenterA;
    const math::Vec3 rb = point - bodies.CenterB;
    const math::Vec3 angularA = math::Vec3::Cross(
        bodies.InverseInertiaA * math::Vec3::Cross(ra, direction),
        ra);
    const math::Vec3 angularB = math::Vec3::Cross(
        bodies.InverseInertiaB * math::Vec3::Cross(rb, direction),
        rb);

    return bodies.InverseMassSum + math::Vec3::Dot(direction, angularA + angularB);
}

// 貫通補正フェーズ: 位置誤差を減らす方向に位置と姿勢を直接補正します。
void SolvePositionConstraint(
    const ContactConstraint& constraint,
    const ContactSolverSettings& settings)
{
    ContactConstraintData& manifold = *constraint.pData;
    if (manifold.IsTrigger || manifold.PointCount == 0)
    {
        return;
    }

    SolverBodies bodies{};
    math::Vec3 normal{};
    if (GetSolverBodies(constraint, bodies) == false || GetNormal(manifold, normal) == false)
    {
        return;
    }

    InitializePositionAnchors(bodies, manifold);

    const float percent = std::clamp(settings.PositionCorrectionPercent, 0.0f, 1.0f);
    const float slop = std::max(settings.PenetrationSlop, 0.0f);

    for (std::size_t i = 0; i < manifold.PointCount; ++i)
    {
        ContactPoint& point = manifold.Points[i];
        const math::Vec3 anchorA = WorldAnchorA(bodies, point);
        const math::Vec3 anchorB = WorldAnchorB(bodies, point);

        // 初期separationに現在アンカー差を足し、逐次更新で貫通量を追従させます。
        const float separation = point.InitialSeparation + math::Vec3::Dot(anchorB - anchorA, normal);
        const float penetration = std::max(-separation, 0.0f);
        point.Penetration = penetration;

        const float error = std::max(penetration - slop, 0.0f);
        if (error <= 0.0f)
        {
            continue;
        }

        const math::Vec3 contactPoint = (anchorA + anchorB) * 0.5f;
        const math::Vec3 ra = contactPoint - bodies.CenterA;
        const math::Vec3 rb = contactPoint - bodies.CenterB;

        // 反復中の姿勢変化を反映するため、ワールド慣性は毎点更新します。
        bodies.InverseInertiaA = ComputeWorldInverseInertia(*bodies.A.pRotation, bodies.A.pState, bodies.A.pShape);
        bodies.InverseInertiaB = ComputeWorldInverseInertia(*bodies.B.pRotation, bodies.B.pState, bodies.B.pShape);

        const float denominator = ComputeEffectiveMassDenominator(bodies, contactPoint, normal);
        if (denominator <= 1.0e-12f)
        {
            continue;
        }

        const float lambda = error * percent / denominator;

        if (bodies.A.pState != nullptr && bodies.InverseMassA > 0.0f)
        {
            const math::Vec3 translation = normal * (lambda * bodies.InverseMassA);
            if (bodies.ShapeCenterA == false)
            {
                *bodies.A.pPosition -= translation;
            }
            bodies.CenterA -= translation;
            ApplyRigidBodyRotationCorrection(
                *bodies.A.pRotation,
                bodies.A.pState,
                -(bodies.InverseInertiaA * math::Vec3::Cross(ra, normal)) * lambda);
            if (bodies.ShapeCenterA)
            {
                SetOriginFromCenter(bodies.A, bodies.CenterA);
                bodies.CenterA = GetWorldCenterOfMass(bodies.A);
            }
        }

        if (bodies.B.pState != nullptr && bodies.InverseMassB > 0.0f)
        {
            const math::Vec3 translation = normal * (lambda * bodies.InverseMassB);
            if (bodies.ShapeCenterB == false)
            {
                *bodies.B.pPosition += translation;
            }
            bodies.CenterB += translation;
            ApplyRigidBodyRotationCorrection(
                *bodies.B.pRotation,
                bodies.B.pState,
                (bodies.InverseInertiaB * math::Vec3::Cross(rb, normal)) * lambda);
            if (bodies.ShapeCenterB)
            {
                SetOriginFromCenter(bodies.B, bodies.CenterB);
                bodies.CenterB = GetWorldCenterOfMass(bodies.B);
            }
        }
    }
}

// Warm Startと速度反復は位置と姿勢を変えないため、剛体の情報と法線は反復の前に一度だけ求めます。
struct PreparedContact
{
    ContactConstraintData* pData = nullptr;
    SolverBodies Bodies{};
    math::Vec3 Normal{};
};

void PrepareContact(const ContactConstraint& constraint, std::vector<PreparedContact>& contacts)
{
    ContactConstraintData& manifold = *constraint.pData;
    if (manifold.IsTrigger || manifold.PointCount == 0)
    {
        return;
    }
    PreparedContact contact{};
    contact.pData = &manifold;
    if (GetSolverBodies(constraint, contact.Bodies) && GetNormal(manifold, contact.Normal))
    {
        contacts.push_back(contact);
    }
}

// 反発で離れる速さを、インパルスを加える前の近づく速さから一度だけ決めます。
// 反復のたびに現在の速度から求めると、2回目は離れる速度を0へ戻す計算になり、反発が消えるためです。
void PrepareRestitution(std::vector<PreparedContact>& contacts, const ContactSolverSettings& settings)
{
    const float threshold = std::max(settings.RestitutionVelocityThreshold, 0.0f);
    for (PreparedContact& contact : contacts)
    {
        const SolverBodies& bodies = contact.Bodies;
        const float restitution = std::clamp(contact.pData->Restitution, 0.0f, 1.0f);
        for (std::size_t index = 0; index < contact.pData->PointCount; ++index)
        {
            ContactPoint& point = contact.pData->Points[index];
            const math::Vec3 relativeVelocity =
                GetVelocityAtPoint(bodies.B.pState, bodies.CenterB, point.Position)
                - GetVelocityAtPoint(bodies.A.pState, bodies.CenterA, point.Position);
            const float normalVelocity = math::Vec3::Dot(relativeVelocity, contact.Normal);
            point.RestitutionSpeed = normalVelocity < -threshold ? -restitution * normalVelocity : 0.0f;
        }
    }
}

// Warm Startフェーズ: 前フレームの蓄積インパルスを初期値として先に適用します。
void WarmStartConstraint(PreparedContact& contact)
{
    ContactConstraintData& manifold = *contact.pData;
    SolverBodies& bodies = contact.Bodies;
    const math::Vec3& normal = contact.Normal;
    for (std::size_t i = 0; i < manifold.PointCount; ++i)
    {
        ContactPoint& point = manifold.Points[i];

        math::Vec3 impulse = normal * std::max(point.AccumulatedNormalImpulse, 0.0f);
        if (point.CachedTangent.LengthSq() > 1.0e-12f)
        {
            // Contact法線が前Stepから傾いた場合も、摩擦を現在の接平面へ戻してから適用します。
            // 旧接線の法線成分を支持Impulseへ混ぜると、拘束ごとの蓄積値と運動量が一致しません。
            math::Vec3 friction = point.CachedTangent.Normalized() * point.AccumulatedTangentImpulse;
            friction -= normal * math::Vec3::Dot(friction, normal);
            point.AccumulatedTangentImpulse = friction.Length();
            point.CachedTangent = friction.Normalized();
            impulse += friction;
        }

        ApplyImpulseAtPoint(bodies, point.Position, impulse);
    }
}

// 速度制約の1接触点解法: 法線方向反発と接線方向摩擦を順に解きます。
void SolvePointVelocityConstraint(
    SolverBodies& bodies,
    ContactConstraintData& manifold,
    ContactPoint& point,
    const math::Vec3& normal)
{
    // 法線方向の相対速度を先に解いて貫入側速度を抑え、
    // その後に接線方向を解いて摩擦を適用します。
    math::Vec3 relativeVelocity =
        GetVelocityAtPoint(bodies.B.pState, bodies.CenterB, point.Position)
        - GetVelocityAtPoint(bodies.A.pState, bodies.CenterA, point.Position);

    const float normalVelocity = math::Vec3::Dot(relativeVelocity, normal);

    const float normalDenominator = ComputeEffectiveMassDenominator(bodies, point.Position, normal);
    if (normalDenominator <= 1.0e-12f)
    {
        return;
    }

    const float deltaImpulse = -(normalVelocity - point.RestitutionSpeed) / normalDenominator;
    const float oldNormalImpulse = point.AccumulatedNormalImpulse;
    point.AccumulatedNormalImpulse = std::max(oldNormalImpulse + deltaImpulse, 0.0f);

    ApplyImpulseAtPoint(
        bodies,
        point.Position,
        normal * (point.AccumulatedNormalImpulse - oldNormalImpulse));

    relativeVelocity =
        GetVelocityAtPoint(bodies.B.pState, bodies.CenterB, point.Position)
        - GetVelocityAtPoint(bodies.A.pState, bodies.CenterA, point.Position);

    // 接線が反転/回転しても、すでに適用した摩擦ImpulseのWorld方向は変わりません。
    // 新しい接線へ古いスカラーをそのまま移すと、保存値と実際の運動量変化が食い違い、
    // 次StepのWarm Startが架空のImpulseを再適用します。Worldベクトルで蓄積し差分だけを適用します。
    const math::Vec3 oldTangentImpulse = point.CachedTangent.Normalized() * point.AccumulatedTangentImpulse;
    math::Vec3 candidateImpulse = oldTangentImpulse;
    const math::Vec3 tangentVelocity = relativeVelocity - normal * math::Vec3::Dot(relativeVelocity, normal);
    if (tangentVelocity.LengthSq() > 1.0e-12f)
    {
        const math::Vec3 tangent = tangentVelocity.Normalized();
        const float tangentDenominator = ComputeEffectiveMassDenominator(bodies, point.Position, tangent);
        if (tangentDenominator <= 1.0e-12f)
        {
            return;
        }
        candidateImpulse -= tangent * (math::Vec3::Dot(relativeVelocity, tangent) / tangentDenominator);
    }
    candidateImpulse -= normal * math::Vec3::Dot(candidateImpulse, normal);
    const float staticLimit = point.AccumulatedNormalImpulse * std::max(manifold.StaticFriction, 0.0f);
    math::Vec3 newTangentImpulse = candidateImpulse;
    const float candidateLength = candidateImpulse.Length();
    if (candidateLength > staticLimit)
    {
        const float dynamicLimit = point.AccumulatedNormalImpulse * std::max(manifold.DynamicFriction, 0.0f);
        newTangentImpulse = candidateLength > 1.0e-12f
            ? candidateImpulse * (std::min(candidateLength, dynamicLimit) / candidateLength) : math::Vec3{};
    }
    point.AccumulatedTangentImpulse = newTangentImpulse.Length();
    point.CachedTangent = newTangentImpulse.Normalized();
    ApplyImpulseAtPoint(bodies, point.Position, newTangentImpulse - oldTangentImpulse);
}

// 速度制約フェーズ: 全接触の全接触点を1回ずつ更新します。
void SolveVelocityConstraints(std::vector<PreparedContact>& contacts)
{
    for (auto& contact : contacts)
    {
        auto& manifold = *contact.pData;
        for (std::size_t index = 0; index < manifold.PointCount; ++index)
        {
            SolvePointVelocityConstraint(contact.Bodies, manifold, manifold.Points[index], contact.Normal);
        }
    }
}

} // namespace

// ソルバー全体: Warm Start -> Velocity Iteration -> Position Iteration の順で実行します。
void SolveContactConstraints(
    std::span<const ContactConstraint> constraints,
    float dt,
    const ContactSolverSettings& settings)
{
    if (dt <= 0.0f)
    {
        return;
    }

    std::vector<PreparedContact> contacts;
    contacts.reserve(constraints.size());
    for (const ContactConstraint& constraint : constraints)
    {
        PrepareContact(constraint, contacts);
    }
    PrepareRestitution(contacts, settings);

    {
        RAVEN_PHYSICS_PROFILE_SCOPE("Physics.ContactSolver.WarmStart");
        if (settings.EnableWarmStart)
        {
            for (PreparedContact& contact : contacts)
            {
                WarmStartConstraint(contact);
            }
        }
    }
    {
        RAVEN_PHYSICS_PROFILE_SCOPE("Physics.ContactSolver.VelocityIterations");
        const uint32_t velocityIterations = std::max(settings.VelocityIterations, 1u);
        // Gauss-Seidel反復: 新しい速度を即時反映しながら順次収束させます。
        for (uint32_t iteration = 0; iteration < velocityIterations; ++iteration)
        {
            SolveVelocityConstraints(contacts);
        }
    }
    {
        RAVEN_PHYSICS_PROFILE_SCOPE("Physics.ContactSolver.PositionIterations");
        const uint32_t positionIterations = std::max(settings.PositionIterations, 1u);
        // 位置補正は速度解法後に実行し、残留貫通を段階的に押し戻します。
        for (uint32_t iteration = 0; iteration < positionIterations; ++iteration)
        {
            for (const ContactConstraint& constraint : constraints)
            {
                SolvePositionConstraint(constraint, settings);
            }
        }
    }
}

void SolveContactConstraintVelocities(
    std::span<const ContactConstraint> constraints,
    std::uint32_t iterations,
    const std::function<bool()>& solveOthers)
{
    std::vector<PreparedContact> contacts;
    contacts.reserve(constraints.size());
    for (const ContactConstraint& constraint : constraints)
    {
        PrepareContact(constraint, contacts);
    }
    for (std::uint32_t iteration = 0; iteration < iterations; ++iteration)
    {
        if (solveOthers() == false)
        {
            return;
        }
        SolveVelocityConstraints(contacts);
    }
}

} // namespace Raven::ph
