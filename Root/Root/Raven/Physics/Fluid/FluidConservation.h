#pragma once

#include "Raven/Physics/Conservation/Observation/ConservationCollector.h"
#include "Raven/Physics/Fluid/FluidParticle.h"

#include <cstdint>
#include <optional>
#include <span>

namespace Raven::ph
{
// CPU SPHの粒子配列を観測中だけ借用する。粒子自身は識別子を持たないため、配列番号で区別する。
// 粒子の生成・消滅・並べ替えがあれば、呼び出し側はm_MembershipGenerationを進める。
struct FluidParticleSet
{
    std::uint64_t m_OwnerId = 0;
    std::uint64_t m_OwnerGeneration = 0;
    std::uint64_t m_MembershipGeneration = 0;
    std::span<const FluidParticle> m_Particles;
    // 対象粒子の配列番号。省略時は全粒子。同じ番号の重複は集計全体を拒否する。
    std::optional<std::span<const std::uint32_t>> m_Indices;
};

enum class FluidObservationError { None, InvalidSet, InvalidParticle };

struct FluidObservation
{
    conservation::ConservationSnapshot m_Snapshot;
    FluidObservationError m_Error = FluidObservationError::None;
};

// 質量、運動量、stampの原点まわりの角運動量、運動エネルギーを同じ時点の粒子から集計する。
// 圧力・粘性・外力・境界の仕事は観測しないため、全エネルギーはPartialになる。
// Collectorの作業領域には対象粒子数の4倍が必要。
FluidObservation ObserveFluidParticles(const FluidParticleSet& set,
    const conservation::ConservationObservationStamp& stamp, conservation::ConservationCollector& collector);
}
