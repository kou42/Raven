#pragma once

#include "Raven/Physics/Conservation/MassProperties/InertiaTensor.h"
#include "Raven/Physics/Conservation/Observation/ConservationCollector.h"
#include "Raven/Scene/Entity.h"

namespace Raven::ph
{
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

// 呼び出し中だけSceneを借用する。Entityの世代を照合してから成分を読み、戻り値は値を所有する。
// 選択集合の世代は呼び出し側が管理する。Collectorの作業領域には4寄与分が必要。
RigidBodyObservation ObserveRigidBody(const Scene& scene, Entity entity,
    const conservation::ConservationObservationStamp& stamp, std::uint64_t membershipGeneration,
    conservation::ConservationCollector& collector);
}
