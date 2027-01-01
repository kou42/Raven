#pragma once

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <limits>

#include "Raven/Math/MathMatrix.h"
#include "Raven/Math/MathQuatanion.h"
#include "Raven/Physics/Conservation/MassProperties/PrimitiveMassProperties.h"
#include "Raven/Physics/RigidBody/RigidBodyShape.h"
#include "Raven/Physics/RigidBody/RigidBodyState.h"

namespace Raven::ph
{

class GravityField;

// ============================================================================
// RigidBodyView
// ============================================================================
// 1つの剛体を計算するために借りる参照の組です。所有権は持たず、使う間は参照先を動かさないでください。
// SceneではComponentを、RigidBodyWorldでは自身が持つ値を指します。
//
// pPosition / pRotationは姿勢の原点の位置とEuler角（Rx * Ry * Rz、Radian）です。
// pStateがnullptrの相手は動かない形状、pShapeがnullptrの剛体は慣性を持たない剛体として扱います。
struct RigidBodyView
{
    math::Vec3* pPosition = nullptr;
    math::Vec3* pRotation = nullptr;
    RigidBodyState* pState = nullptr;
    const RigidBodyShape* pShape = nullptr;
    CenterOfMassMode CenterMode = CenterOfMassMode::LegacyOrigin;

    bool UsesShapeCenter() const
    {
        return CenterMode == CenterOfMassMode::ShapeCenter && pState != nullptr && pShape != nullptr;
    }
};

// ============================================================================
// Orientation / Inertia Utility
// ============================================================================
// Physicsでは回転の正本をQuaternionで保持し、TransformのEulerは表示互換用に同期します。
// これにより積分時の数値安定性を保ちつつ、既存Inspectorとの互換性も維持します。

// Transform::GetTransform()の回転順 Rx * Ry * Rz と同じ姿勢をQuaternionで作ります。
// 既存Quat::FromEulerXYZ()は別の積順なので、Physicsでは明示的にこちらを使います。
inline math::Quat PhysicsOrientationFromEuler(const math::Vec3& euler)
{
    const math::Quat qx = math::Quat::FromAxisAngle({ 1.0f, 0.0f, 0.0f }, euler.x);
    const math::Quat qy = math::Quat::FromAxisAngle({ 0.0f, 1.0f, 0.0f }, euler.y);
    const math::Quat qz = math::Quat::FromAxisAngle({ 0.0f, 0.0f, 1.0f }, euler.z);
    return (qx * qy * qz).Normalized();
}

// QuaternionをTransform互換の Rx * Ry * Rz Eulerへ戻します。
// Physicsの正規姿勢はQuaternion側なので、このEulerは描画・Inspector互換用のミラーです。
inline math::Vec3 PhysicsEulerFromOrientation(const math::Quat& orientation)
{
    const math::Mat3 m = orientation.Normalized().ToMat3();
    const float sy = std::clamp(m[0][2], -1.0f, 1.0f);
    const float y = std::asin(sy);
    const float cy = std::cos(y);

    if (std::abs(cy) > 1.0e-6f)
    {
        return {
            std::atan2(-m[1][2], m[2][2]),
            y,
            std::atan2(-m[0][1], m[0][0])
        };
    }

    // Gimbal lock近傍ではEuler表現そのものが一意ではありません。
    // z=0を選び、Quaternionの姿勢と等価な代表Eulerを返します。
    return { std::atan2(m[2][1], m[1][1]), y, 0.0f };
}

// rotationEulerは姿勢の初期値です。
inline void EnsurePhysicsOrientation(
    const math::Vec3& rotationEuler,
    RigidBodyState& body)
{
    // 初回アクセス時だけTransform姿勢からQuaternionを初期化します。
    // 以後はQuaternionを正本として維持し、Eulerはそこから再計算します。
    if (body.OrientationInitialized == false)
    {
        body.Orientation = PhysicsOrientationFromEuler(rotationEuler);
        body.OrientationInitialized = true;
    }
}

inline void IntegratePhysicsOrientation(
    math::Vec3& rotationEuler,
    RigidBodyState& body,
    float dt)
{
    EnsurePhysicsOrientation(rotationEuler, body);
    if (dt <= 0.0f || body.AngularVelocity.LengthSq() <= 1.0e-16f)
    {
        rotationEuler = PhysicsEulerFromOrientation(body.Orientation);
        return;
    }

    // AngularVelocityはworld-spaceです。
    // qDot = 1/2 * omegaQuat * q をsemi-implicit Eulerで積分し、毎Step正規化します。
    // 正規化を省くと長時間実行で基底が歪み、慣性計算や接触法線が不安定化します。
    const math::Quat omega{
        body.AngularVelocity.x,
        body.AngularVelocity.y,
        body.AngularVelocity.z,
        0.0f
    };
    body.Orientation = (body.Orientation + (omega * body.Orientation) * (0.5f * dt)).Normalized();
    rotationEuler = PhysicsEulerFromOrientation(body.Orientation);
}

// 位置補正に伴う微小な回転（ワールド軸まわり、Radian）を姿勢へ加えます。Dynamic以外とpStateがnullptrの剛体は変更しません。
inline void ApplyRigidBodyRotationCorrection(
    math::Vec3& rotationEuler,
    RigidBodyState* pState,
    const math::Vec3& delta)
{
    // 位置補正に伴う角度補正をQuaternion微小回転で適用します。
    if (pState == nullptr
        || pState->Type != BodyType::Dynamic
        || delta.LengthSq() <= 1.0e-16f)
    {
        return;
    }

    EnsurePhysicsOrientation(rotationEuler, *pState);
    const math::Quat deltaQuat{ delta.x, delta.y, delta.z, 0.0f };
    pState->Orientation = (pState->Orientation + (deltaQuat * pState->Orientation) * 0.5f).Normalized();
    rotationEuler = PhysicsEulerFromOrientation(pState->Orientation);
}

namespace detail
{
// 接触反復で行列を受け渡すコストを避けるため、Solverの変換を呼び出し側でインライン化できるようにする。
// [2^-12, 2^12] 内では旧式の中間値と逆数が正規floatに収まり、最小慣性も
// 0.4 * 2^-36 > 1e-12。正値の積・和・逆数なので桁落ちがなく、旧float式の
// 最大5段の丸めとdouble結果のfloat変換を合わせても8 epsilon以内に収まる。
inline bool IsWithinInertiaFastRange(float value)
{
    return value >= 0x1p-12f && value <= 0x1p12f;
}

inline math::Mat3 InvertPrincipalInertia(double xx, double yy, double zz)
{
    math::Mat3 inverse{};
    inverse[0][0] = static_cast<float>(1.0 / xx);
    inverse[1][1] = static_cast<float>(1.0 / yy);
    inverse[2][2] = static_cast<float>(1.0 / zz);
    return inverse;
}

inline bool ConvertCompatibleAxis(double inertia, float legacy, float& candidate)
{
    constexpr float LegacyCutoff = 1.0e-12f;
    constexpr double RelativeTolerance = 8.0 * std::numeric_limits<float>::epsilon();
    if (std::isfinite(inertia) == false || inertia <= 0.0
        || inertia > static_cast<double>(std::numeric_limits<float>::max()))
    {
        return false;
    }
    const bool isActive = static_cast<float>(inertia) > LegacyCutoff;
    if (isActive != (legacy > 0.0f))
    {
        return false;
    }
    candidate = isActive ? static_cast<float>(1.0 / inertia) : 0.0f;
    return std::abs(static_cast<double>(candidate) - legacy) <= RelativeTolerance * std::abs(legacy);
}

inline math::Mat3 ResolveCenteredInverseInertia(
    const RigidBodyState& body, const RigidBodyShape& collider, const math::Mat3& legacy)
{
    // 呼び出し元で既存Dynamic gateとOffset判定を通った場合でも、NaN等は旧経路に残す。
    if (std::isfinite(body.InverseMass) == false)
    {
        return legacy;
    }
    // 正の有限float寸法と質量なら、体積・密度・中心慣性はdoubleの範囲に収まる。
    // 対角成分は解析式から物理条件を満たすため、体積や一般テンソル検証を接触ごとに求めない。
    constexpr float MaxInput = std::numeric_limits<float>::max();
    const double mass = body.Mass;
    if ((mass > 0.0 && mass <= MaxInput) == false)
    {
        return legacy;
    }
    math::Mat3 candidate{};
    if (collider.Type == ColliderType::Sphere)
    {
        const double radius = collider.Radius;
        if ((radius > 0.0 && radius <= MaxInput) == false
            || ConvertCompatibleAxis(conservation::ComputeSphereCenterInertia(radius, mass),
                legacy[0][0], candidate[0][0]) == false)
        {
            return legacy;
        }
        candidate[1][1] = candidate[0][0];
        candidate[2][2] = candidate[0][0];
        return candidate;
    }

    const auto& extents = collider.HalfExtents;
    if ((extents.x > 0.0f && extents.x <= MaxInput && extents.y > 0.0f && extents.y <= MaxInput
        && extents.z > 0.0f && extents.z <= MaxInput) == false)
    {
        return legacy;
    }
    const auto inertia = conservation::ComputeBoxCenterInertia({ extents.x, extents.y, extents.z }, mass);
    if (ConvertCompatibleAxis(inertia.m_XX, legacy[0][0], candidate[0][0]) == false
        || ConvertCompatibleAxis(inertia.m_YY, legacy[1][1], candidate[1][1]) == false
        || ConvertCompatibleAxis(inertia.m_ZZ, legacy[2][2], candidate[2][2]) == false)
    {
        return legacy;
    }
    return candidate;
}
}

// ============================================================================
// Rigid body inertia helpers
// ============================================================================
// Box/Sphere/Capsuleの簡易慣性モデルを使い、動的剛体の逆慣性テンソルを返します。
// 本プロジェクトではTrigger/Static/Kinematicは拘束解法対象外としてゼロ行列を返します。
inline math::Mat3 ComputeLocalInverseInertia(
    const RigidBodyState* body,
    const RigidBodyShape* collider)
{
    math::Mat3 inverse{};
    if (body == nullptr || collider == nullptr || body->Type != BodyType::Dynamic
        || body->Mass <= 0.0f || body->InverseMass <= 0.0f)
    {
        return inverse;
    }

    const bool isCentered = collider->Offset.x == 0.0f && collider->Offset.y == 0.0f
        && collider->Offset.z == 0.0f;
    const bool canSkipLegacyComparison = isCentered && detail::IsWithinInertiaFastRange(body->Mass)
        && body->InverseMass <= std::numeric_limits<float>::max();
    if (collider->Type == ColliderType::Box)
    {
        const auto& extents = collider->HalfExtents;
        if (canSkipLegacyComparison && detail::IsWithinInertiaFastRange(extents.x)
            && detail::IsWithinInertiaFastRange(extents.y) && detail::IsWithinInertiaFastRange(extents.z))
        {
            const auto inertia = conservation::ComputeBoxCenterInertia({ extents.x, extents.y, extents.z }, body->Mass);
            return detail::InvertPrincipalInertia(inertia.m_XX, inertia.m_YY, inertia.m_ZZ);
        }

        // 直方体慣性: Ixx = m/3*(hy^2+hz^2) など（半長hx/hy/hz定義）。
        const float hx = std::abs(collider->HalfExtents.x);
        const float hy = std::abs(collider->HalfExtents.y);
        const float hz = std::abs(collider->HalfExtents.z);
        const float ixx = (body->Mass / 3.0f) * (hy * hy + hz * hz);
        const float iyy = (body->Mass / 3.0f) * (hx * hx + hz * hz);
        const float izz = (body->Mass / 3.0f) * (hx * hx + hy * hy);
        inverse[0][0] = ixx > 1.0e-12f ? 1.0f / ixx : 0.0f;
        inverse[1][1] = iyy > 1.0e-12f ? 1.0f / iyy : 0.0f;
        inverse[2][2] = izz > 1.0e-12f ? 1.0f / izz : 0.0f;
    }
    else if (collider->Type == ColliderType::Sphere)
    {
        if (canSkipLegacyComparison && detail::IsWithinInertiaFastRange(collider->Radius))
        {
            const double inertia = conservation::ComputeSphereCenterInertia(collider->Radius, body->Mass);
            return detail::InvertPrincipalInertia(inertia, inertia, inertia);
        }
        // 球慣性: I = 2/5 * m * r^2
        const float radius = std::max(collider->Radius, 0.0f);
        const float inertia = 0.4f * body->Mass * radius * radius;
        const float value = inertia > 1.0e-12f ? 1.0f / inertia : 0.0f;
        inverse[0][0] = value;
        inverse[1][1] = value;
        inverse[2][2] = value;
    }
    else if (collider->Type == ColliderType::Capsule)
    {
        // ====================================================================
        // Capsule慣性の近似
        // ====================================================================
        // 現段階ではCapsuleを同じRadius / 全高を持つsolid cylinderとして近似します。
        // RagdollではBox近似より軸方向の慣性比を自然に保て、計算も安定しています。
        // 厳密な「円柱 + 2半球」の合成慣性は質量分配と平行軸の定理を使って将来
        // 高精度化できますが、Collider形状そのものの接触精度とは独立した改善項目です。
        const float radius = std::max(std::abs(collider->Radius), 0.0f);
        const float halfHeight = std::max(
            std::abs(collider->HalfLength) + radius,
            radius);
        const float fullHeight = halfHeight * 2.0f;
        const float iyy = 0.5f * body->Mass * radius * radius;
        const float ixx = (body->Mass / 12.0f)
            * (3.0f * radius * radius + fullHeight * fullHeight);
        const float izz = ixx;

        inverse[0][0] = ixx > 1.0e-12f ? 1.0f / ixx : 0.0f;
        inverse[1][1] = iyy > 1.0e-12f ? 1.0f / iyy : 0.0f;
        inverse[2][2] = izz > 1.0e-12f ? 1.0f / izz : 0.0f;
    }
    // Offset付き形状は既存のTransform原点基準を維持する。ここでは平行軸を適用しない。
    if ((collider->Type == ColliderType::Box || collider->Type == ColliderType::Sphere)
        && isCentered)
    {
        return detail::ResolveCenteredInverseInertia(*body, *collider, inverse);
    }
    return inverse;
}

inline math::Mat3 ComputeWorldInverseInertia(
    const math::Vec3& rotationEuler,
    const RigidBodyState* body,
    const RigidBodyShape* collider)
{
    const math::Mat3 localInverse = ComputeLocalInverseInertia(body, collider);
    if (collider == nullptr || body == nullptr || body->Type != BodyType::Dynamic)
    {
        return localInverse;
    }

    // Sphereは等方慣性なので回転してもテンソルが変化しません。
    // Box/Capsuleはローカル軸ごとの慣性が異なるため、現在姿勢でworld-spaceへ回します。
    if (collider->Type != ColliderType::Box
        && collider->Type != ColliderType::Capsule)
    {
        return localInverse;
    }

    // Physics姿勢が初期化済みならQuaternionを直接使います。
    // 未初期化時だけTransform Eulerから構築することで、最初の衝突判定にも対応します。
    const math::Quat orientation = body->OrientationInitialized
        ? body->Orientation.Normalized()
        : PhysicsOrientationFromEuler(rotationEuler);
    const math::Mat3 rotation = orientation.ToMat3();
    // ワールド逆慣性: Iw^-1 = R * Ilocal^-1 * R^T
    return rotation * localInverse * rotation.Transposed();
}

inline bool IsFiniteCenterOfMassVector(const math::Vec3& value)
{
    return std::isfinite(value.x) && std::isfinite(value.y) && std::isfinite(value.z);
}

// ============================================================================
// 質量中心と点の速度
// ============================================================================

// 姿勢の原点から形状の中心へのワールド座標のOffsetです。SphereのOffsetだけは回転しません。
inline math::Vec3 ResolveShapeCenterOffset(
    const RigidBodyState& state,
    const math::Vec3& rotationEuler,
    const RigidBodyShape& shape)
{
    if (shape.Type == ColliderType::Sphere)
    {
        return shape.Offset;
    }
    const math::Quat orientation = state.OrientationInitialized
        ? state.Orientation.Normalized() : PhysicsOrientationFromEuler(rotationEuler);
    return orientation.Rotate(shape.Offset);
}

// pPositionとpRotationがnullptrでないことが前提です。
inline math::Vec3 GetWorldCenterOfMass(const RigidBodyView& body)
{
    if (body.UsesShapeCenter() == true)
    {
        return *body.pPosition + ResolveShapeCenterOffset(*body.pState, *body.pRotation, *body.pShape);
    }
    return *body.pPosition;
}

// 質量中心がcenterへ来るように、姿勢の原点を置き直します。UsesShapeCenter()がtrueの剛体だけに使います。
inline void SetOriginFromCenter(const RigidBodyView& body, const math::Vec3& center)
{
    *body.pPosition = center - ResolveShapeCenterOffset(*body.pState, *body.pRotation, *body.pShape);
}

inline math::Vec3 GetVelocityAtPoint(const RigidBodyState* pState, const math::Vec3& center,
    const math::Vec3& worldPoint)
{
    // 剛体上の任意点速度 v = v_linear + omega x r
    if (pState == nullptr)
    {
        return {};
    }
    return pState->LinearVelocity + math::Vec3::Cross(pState->AngularVelocity, worldPoint - center);
}

// ============================================================================
// 入力の検査
// ============================================================================
// 下の計算は毎回の検査を行いません。外部入力は、計算へ渡す前にこれらで確認してください。

// 全成分が有限で、減衰とSleepの閾値が0以上、初期化済みの姿勢の長さが0でなければtrueです。
// Dynamicは、MassとInverseMassが正で、積が1（誤差1e-6以内）であることも確認します。
bool IsValidRigidBodyState(const RigidBodyState& state);

// Sphere / Box / Capsuleで、Offsetが有限、寸法が正（CapsuleのHalfLengthは0以上）ならtrueです。
bool IsValidRigidBodyShape(const RigidBodyShape& shape);

// 3軸とも有限で正の逆慣性を求められるDynamicならtrueです。
bool HasValidInertia(const RigidBodyState& state, const RigidBodyShape& shape);

// ============================================================================
// 1剛体の時間積分
// ============================================================================
// 1Stepの呼び出し順は 力 -> 減衰 -> 接触と関節 -> 位置と姿勢 -> Sleep -> 力のクリア です。
// いずれも、対象外の状態（説明に書いた種別やSleep中）では何も変更しません。
// dtは正の有限値が前提です。非有限値が渡された場合の結果は非有限値になります。

// 重力・力・トルクを速度へ加えます。起きているDynamicで、InverseMassが正の場合だけ働きます。
// 力とトルクは消さないため、1Stepに2回呼ぶと二重に加わります。
void ApplyRigidBodyForces(const RigidBodyView& body, const GravityField& gravity, float dt);

// 起きているDynamicの速度へ減衰を掛けます。負の減衰は0として扱います。
void ApplyRigidBodyDamping(RigidBodyState& state, float dt);

// 速度から位置と姿勢を進めます。Static、Sleep中のDynamic、形状のないShapeCenterの剛体は動かしません。
// 慣性が等方的でないDynamicは、角運動量を保つように角速度も更新します。
void IntegrateRigidBodyPose(const RigidBodyView& body, float dt);

// 静止が続いたDynamicをSleepにし、Sleep中の速度を0にします。AllowSleepがfalseなら起こします。
// ほかの剛体とつながる場合は、RigidBodySleepIslandsでまとめて判定してください。
void UpdateRigidBodySleep(RigidBodyState& state, float dt);

// 起きているDynamicの静止時間を進め、Sleepにできる状態ならtrueを返します。Sleep中もtrueです。
bool UpdateRigidBodySleepTimer(RigidBodyState& state, float dt);
// DynamicをSleepにし、速度を0にします。
void PutRigidBodyToSleep(RigidBodyState& state);

inline void ClearRigidBodyForces(RigidBodyState& state)
{
    state.Force = {};
    state.Torque = {};
}

// ============================================================================
// 外力と力積
// ============================================================================

// 次のStepから計算へ参加するように起こします。
inline void WakeRigidBody(RigidBodyState& state)
{
    state.IsSleeping = false;
    state.SleepTimer = 0.0f;
}

// 力積は呼んだ時点で速度へ反映します。種別やInverseMassの確認は呼び出し側が行ってください。
// pPosition、pRotation、pState、pShapeがnullptrでないことが前提です。剛体は起こします。
void ApplyRigidBodyImpulseAtPoint(const RigidBodyView& body, const math::Vec3& impulse, const math::Vec3& worldPoint);
void ApplyRigidBodyAngularImpulse(const RigidBodyView& body, const math::Vec3& angularImpulse);

} // namespace Raven::ph
