#pragma once

#include "Raven/Math/MathQuaternion.h"
#include "Raven/Physics/Conservation/Observation/ConservationCollector.h"
#include "Raven/Physics/SoftBody/SoftBodyParticle.h"

#include <cstdint>
#include <optional>
#include <span>

namespace Raven::ph
{
struct SoftBodyFrameVelocity
{
    conservation::ConservationVector3 m_Linear; // 原点のworld速度 [m/s]。
    conservation::ConservationVector3 m_Angular; // world軸の角速度 [rad/s]。
};

// 粒子座標からworldへの剛体変換。Solverがworld座標で動く場合は既定値を使う。
struct SoftBodyFrame
{
    math::DQuat m_Orientation{0.0, 0.0, 0.0, 1.0};
    conservation::ConservationVector3 m_Position;
    math::Vec3 m_Scale{1.0f, 1.0f, 1.0f}; // 1以外は速度と質量の対応を定義できないため対象外。
    // 不明なら空にする。静止していると仮定せず、速度に依存する量を未計測とする。
    std::optional<SoftBodyFrameVelocity> m_Velocity = SoftBodyFrameVelocity{};
};

struct SoftBodyParticleSet
{
    std::uint64_t m_OwnerId = 0;
    std::uint64_t m_OwnerGeneration = 0;
    std::uint64_t m_MembershipGeneration = 0;
    std::span<const SoftBodyParticle> m_Particles;
    // 粒子と同じ順の物理質量 [kg]。InverseMassが0の固定粒子からは質量を復元できない。
    // 空の配列または空の要素は未計測とし、逆質量から推定しない。
    std::span<const std::optional<double>> m_Masses;
    SoftBodyFrame m_Frame;
};

enum class SoftBodyObservationError { None, InvalidSet, UnsupportedFrame, InvalidParticle };

struct SoftBodyObservation
{
    conservation::ConservationSnapshot m_Snapshot;
    SoftBodyObservationError m_Error = SoftBodyObservationError::None;
    std::size_t m_FixedParticles = 0;
    std::size_t m_MissingMasses = 0;
};

// 質量、運動量、stampの原点まわりの角運動量、運動エネルギーをworld軸で集計する。
// XPBD拘束の仕事と減衰は観測しないため、全エネルギーはPartialになる。
// Collectorの作業領域には粒子数の4倍が必要。
SoftBodyObservation ObserveSoftBodyParticles(const SoftBodyParticleSet& set,
    const conservation::ConservationObservationStamp& stamp, conservation::ConservationCollector& collector);
}
