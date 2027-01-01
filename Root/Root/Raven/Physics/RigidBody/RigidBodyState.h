#pragma once

#include "Raven/Math/MathQuatanion.h"
#include "Raven/Math/MathVector.h"

namespace Raven
{

enum class BodyType
{
    Static,
    Dynamic,
    Kinematic
};

namespace ph
{

// 並進速度と質量中心をどの点で扱うかの選択です。既定は従来のLegacyOriginです。
//   LegacyOrigin : 姿勢の原点（TransformのPosition）を質量中心として扱います。
//   ShapeCenter  : 形状のOffsetを含む中心を質量中心として扱います。
enum class CenterOfMassMode
{
    LegacyOrigin,
    ShapeCenter
};

// ============================================================================
// RigidBodyState
// ============================================================================
// 1つの剛体の質量、速度、蓄積した力、姿勢、減衰、Sleepの値です。SceneやEntityは扱いません。
// SceneのRigidBodyComponentと独立したRigidBodyWorldが、同じ値と同じ計算を使うための型です。
//
// 単位はSIです。速度・角速度・力・トルクはワールド座標で、角速度はrad/sです。
// 値の検査は行いません。外部入力の確認にはIsValidRigidBodyState()（RigidBodyKernel.h）を使ってください。
struct RigidBodyState
{
    BodyType Type = BodyType::Dynamic;

    float Mass = 1.0f;
    float InverseMass = 1.0f;

    math::Vec3 LinearVelocity{ 0.0f, 0.0f, 0.0f };
    math::Vec3 AngularVelocity{ 0.0f, 0.0f, 0.0f };

    math::Vec3 Force{ 0.0f, 0.0f, 0.0f };
    math::Vec3 Torque{ 0.0f, 0.0f, 0.0f };

    // ========================================================================
    // Physics Orientation
    // ========================================================================
    // 物理内部ではEuler角を積分せずQuaternionを正規姿勢として扱います。
    // Euler角へ直接 AngularVelocity * dt を足す方法では、複数軸回転時に回転順依存と
    // gimbal lockの影響が積み重なるためです。
    //
    // Transform::RotationはRenderer / Scene互換用のミラーとして残し、Physics Step中に
    // Orientationから同期します。初回StepだけTransform::Rotationから初期化します。
    math::Quat Orientation = math::Quat::Identity();
    bool OrientationInitialized = false;

    float LinearDamping = 0.01f;
    float AngularDamping = 0.01f;

    bool UseGravity = true;
    bool AllowSleep = true;
    bool IsSleeping = false;

    float SleepThreshold = 0.01f;
    float AngularSleepThreshold = 0.01f;
    float SleepTimeThreshold = 0.5f;
    float SleepTimer = 0.0f;

    void SetMass(float mass)
    {
        if (Type == BodyType::Static || mass <= 0.0f)
        {
            Mass = 0.0f;
            InverseMass = 0.0f;
            return;
        }

        Mass = mass;
        InverseMass = 1.0f / mass;
    }

    void SetBodyType(BodyType type)
    {
        Type = type;

        if (Type == BodyType::Static)
        {
            InverseMass = 0.0f;
            LinearVelocity = math::Vec3{};
            AngularVelocity = math::Vec3{};
            Force = math::Vec3{};
            Torque = math::Vec3{};
            IsSleeping = true;
            SleepTimer = 0.0f;
        }
        else
        {
            InverseMass = Mass > 0.0f ? 1.0f / Mass : 0.0f;
            IsSleeping = false;
            SleepTimer = 0.0f;
        }
    }
};

} // namespace ph
} // namespace Raven
