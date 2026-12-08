#pragma once

#include "Raven/Physics/Conservation/Core/ConservationScope.h"
#include "Raven/Physics/Conservation/Core/ConservationValidity.h"
#include "Raven/Physics/Conservation/Core/ConservationVector3.h"
#include "Raven/Physics/Conservation/Core/ConservedQuantity.h"

namespace Raven::ph::conservation
{
struct ConservationContext
{
    ConservationScope m_Scope;
    std::uint64_t m_FrameId = 0; // 共通の慣性座標系を示す非ゼロID。
    ConservationVector3 m_AngularMomentumOrigin; // 同じ慣性座標系での固定原点 [m]。
    std::uint64_t m_Tick = 0; // 0も有効。
    double m_TimeSeconds = 0.0; // 前後で共通の時計を使用する。
};

ConservationValidity ValidateConservationComparison(
    ConservedQuantity quantity, const ConservationContext& before, const ConservationContext& after);
}
