#include "Raven/Physics/Conservation/Core/ConservationContext.h"

#include <cmath>

namespace Raven::ph::conservation
{
namespace
{
ConservationValidity ValidateContext(ConservedQuantity quantity, const ConservationContext& context)
{
    using Validity = ConservationValidity;
    const ConservationVector3& origin = context.m_AngularMomentumOrigin;
    if (std::isfinite(context.m_TimeSeconds) == false
        || (quantity == ConservedQuantity::AngularMomentum
            && (std::isfinite(origin.m_X) == false || std::isfinite(origin.m_Y) == false
                || std::isfinite(origin.m_Z) == false)))
    {
        return Validity::NonFinite;
    }

    const ConservationScope& scope = context.m_Scope;
    if (scope.m_SystemId == 0 || scope.m_SelectionId == 0 || context.m_FrameId == 0
        || context.m_TimeSeconds < 0.0
        || (scope.m_Boundary != ConservationBoundary::Closed && scope.m_Boundary != ConservationBoundary::Open))
    {
        return Validity::InvalidInput;
    }

    return Validity::Valid;
}
}

ConservationValidity ValidateConservationComparison(
    ConservedQuantity quantity, const ConservationContext& before, const ConservationContext& after)
{
    using Validity = ConservationValidity;
    if (GetConservedQuantityInfo(quantity).has_value() == false)
    {
        return Validity::InvalidInput;
    }

    const Validity beforeValidity = ValidateContext(quantity, before);
    if (beforeValidity != Validity::Valid)
    {
        return beforeValidity;
    }
    const Validity afterValidity = ValidateContext(quantity, after);
    if (afterValidity != Validity::Valid)
    {
        return afterValidity;
    }

    // 同じtickのstage間比較は許容する。別tickの同時刻は時計の不整合として扱う。
    if (before.m_Scope != after.m_Scope || before.m_FrameId != after.m_FrameId
        || before.m_Tick > after.m_Tick || before.m_TimeSeconds > after.m_TimeSeconds
        || (before.m_Tick != after.m_Tick && before.m_TimeSeconds == after.m_TimeSeconds)
        || (quantity == ConservedQuantity::AngularMomentum
            && before.m_AngularMomentumOrigin != after.m_AngularMomentumOrigin))
    {
        return Validity::IncompatibleContext;
    }

    return Validity::Valid;
}
}
