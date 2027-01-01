#pragma once

#include "Raven/Physics/Collision/Geometry/ShapeGeometry.h"
#include "Raven/Physics/Conservation/MassProperties/InertiaTensor.h"
#include "Raven/Physics/Conservation/Observation/ConservationCollector.h"
#include "Raven/Physics/RigidBody/RigidBodyHandle.h"
#include "Raven/Physics/RigidBody/RigidBodyShape.h"
#include "Raven/Physics/RigidBody/RigidBodyState.h"

namespace Raven::ph
{
class RigidBodyWorld;

enum class RigidBodyObservationError
{
    None,
    MissingEntity,
    MissingComponents,
    UnsupportedBodyType,
    UnsupportedShape,
    UnsupportedHierarchy,
    InvalidCenterOfMass,
    InvalidMassProperties,
    InvalidPose,
    InvalidVelocity,
    InvalidObservation
};

struct RigidBodyObservation
{
    conservation::ConservationSnapshot m_Snapshot;
    RigidBodyObservationError m_Error = RigidBodyObservationError::None;
    std::optional<conservation::ConservationVector3> m_Center;
    std::optional<conservation::SymmetricInertiaTensor> m_WorldInertia;
};

// 1つの剛体の観測に使う値。呼び出し中だけ借用する。
struct RigidBodyObservationInput
{
    std::uint32_t m_Index = 0; // 寄与を区別する番号と世代。番号0は観測で拒否する。
    std::uint32_t m_Generation = 0;
    const RigidBodyState& m_State;
    const ShapePose& m_Pose;
    const RigidBodyShape& m_Shape;
    bool m_IsTrigger = false;
    CenterOfMassMode m_CenterMode = CenterOfMassMode::LegacyOrigin;
    // 親子関係やAnimationで動く剛体は、単独の剛体として観測しない。
    bool m_HasUnsupportedHierarchy = false;
    // 重心の基準が無効になった剛体と、使える状態にない剛体は観測しない。
    bool m_IsCenterBlocked = false;
    bool m_IsCenterAvailable = true;
};

// 質量、運動量、stampの原点まわりの角運動量、運動エネルギーを同じ時点の状態から求める。
// Dynamicの箱・球・Capsuleだけに対応する。Collectorの作業領域には4寄与分が必要。
RigidBodyObservation ObserveRigidBodyState(const RigidBodyObservationInput& input,
    const conservation::ConservationObservationStamp& stamp, std::uint64_t membershipGeneration,
    conservation::ConservationCollector& collector);

// 対象を読めない場合の結果を作る。isUnsupportedなら全量を未対応、それ以外は欠測とする。
RigidBodyObservation RejectRigidBodyObservation(RigidBodyObservationError error, bool isUnsupported,
    const conservation::ConservationObservationStamp& stamp, std::uint64_t membershipGeneration,
    conservation::ConservationCollector& collector);

// 独立したRigidBodyWorldの剛体を観測する。選択集合の世代は呼び出し側が管理する。
RigidBodyObservation ObserveRigidBody(const RigidBodyWorld& world, RigidBodyId id,
    const conservation::ConservationObservationStamp& stamp, std::uint64_t membershipGeneration,
    conservation::ConservationCollector& collector);
}
