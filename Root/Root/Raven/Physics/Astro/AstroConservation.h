#pragma once

#include "Raven/Physics/Astro/OrbitalDiagnostics.h"
#include "Raven/Physics/Conservation/Observation/ConservationCollector.h"

#include <cstdint>
#include <span>
#include <vector>

namespace Raven::ph
{
enum class AstroForceModel { Direct, BarnesHut };

// 同じ時点で採取した天体の状態を観測中だけ借用する。
struct AstroBodySet
{
    std::uint64_t m_OwnerId = 0;
    std::uint64_t m_OwnerGeneration = 0;
    std::uint64_t m_MembershipGeneration = 0;
    std::uint64_t m_ExpectedGeneration = 0;
    std::uint64_t m_ObservedGeneration = 0;
    const std::vector<AstroBodyState>& m_Bodies;
    GravitySolverSettings m_Settings;
    AstroForceModel m_ForceModel = AstroForceModel::Direct;
    // 剛体など別の集計で既に数えたEntity。重なる場合は集計全体を拒否する。
    std::span<const EntityHandle> m_CountedEntities;
};

enum class AstroObservationError { None, InvalidSet, AlreadyCounted, InvalidBody, InvalidObservation };

struct AstroObservation
{
    conservation::ConservationSnapshot m_Snapshot;
    AstroObservationError m_Error = AstroObservationError::None;
    // 最小距離より近い対。既存のポテンシャルはこの範囲で一定だが、力はゼロにならない。
    std::size_t m_ClampedPairs = 0;
    // 片方向の重力や同一点の対。対ポテンシャルを定義できないため、U全体を未計測とする。
    std::size_t m_UndefinedPairs = 0;
    // 力が近似の場合、厳密な対ポテンシャルとの和は時間発展の保存量を表さない。
    bool m_IsForceApproximate = false;
};

// 質量、運動量、stampの原点まわりの角運動量、運動・重力ポテンシャルエネルギーを集計する。
// 他の力を観測しないため、全エネルギーはPartialになる。
// ポテンシャルの計算は天体数の2乗に比例する。毎ステップの自動実行を前提にしない。
// Collectorの作業領域には天体数の4倍に1を加えた件数が必要。
AstroObservation ObserveAstroBodies(const AstroBodySet& set,
    const conservation::ConservationObservationStamp& stamp, conservation::ConservationCollector& collector);
}
