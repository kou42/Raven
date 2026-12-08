#include "Raven/Physics/Tests/ConservationCoreSelfTests.h"

#include "Raven/Physics/Conservation/Diagnostics/ConservationResidual.h"

#include <initializer_list>
#include <iostream>
#include <limits>

namespace Raven::ph::tests
{
namespace
{
using namespace conservation;
using Quantity = ConservedQuantity;
using Validity = ConservationValidity;
using Verdict = ConservationVerdict;
using Vector = ConservationVector3;

constexpr ConservationContext Closed{ { 1, 2, ConservationBoundary::Closed }, 3, {}, 0, 0.0 };
constexpr ConservationTolerance ZeroTolerance{ 0.0, 0.0 };

ConservationResidual<double> Scalar(double before, double after, double exchange,
    ConservationTolerance tolerance = ZeroTolerance, double scale = 0.0)
{
    return EvaluateResidual(Quantity::Energy, { before, Validity::Valid },
        { after, Validity::Valid }, { exchange, Validity::Valid }, Closed, Closed, tolerance, scale);
}

ConservationResidual<Vector> Momentum(Vector before, Vector after, Vector exchange,
    const ConservationContext& end = Closed, Quantity quantity = Quantity::LinearMomentum)
{
    return EvaluateResidual(quantity, { before, Validity::Valid }, { after, Validity::Valid },
        { exchange, Validity::Valid }, Closed, end, ZeroTolerance, 0.0);
}

template <typename TValue>
bool IsUnavailable(const ConservationResidual<TValue>& result, Validity expected)
{
    return result.m_Validity == expected && result.m_Verdict == Verdict::NotEvaluated
        && result.m_Residual.has_value() == false && result.m_Norm.has_value() == false
        && result.m_Threshold.has_value() == false;
}
}

bool RunConservationCoreSelfTests()
{
    int failures = 0;
    const auto check = [&failures](bool passed, const char* pCase)
    {
        if (passed == false)
        {
            ++failures;
            std::cerr << "Conservation Core failed: " << pCase << '\n';
        }
    };

    struct QuantityCase
    {
        Quantity m_Quantity;
        std::string_view m_Unit;
        ConservationValueKind m_Kind;
    };
    const QuantityCase quantities[] = {
        { Quantity::Mass, "kg", ConservationValueKind::Scalar },
        { Quantity::LinearMomentum, "kg*m/s", ConservationValueKind::Vector },
        { Quantity::AngularMomentum, "kg*m^2/s", ConservationValueKind::Vector },
        { Quantity::Energy, "J", ConservationValueKind::Scalar },
        { Quantity::ElectricCharge, "C", ConservationValueKind::Scalar }
    };
    for (const auto& entry : quantities)
    {
        const auto info = GetConservedQuantityInfo(entry.m_Quantity);
        check(info && info->m_SIUnit == entry.m_Unit && info->m_Kind == entry.m_Kind, "CC01-01 metadata");
    }
    check(GetConservedQuantityInfo(static_cast<Quantity>(99)).has_value() == false
        && IsUnavailable(Momentum({}, {}, {}, Closed, Quantity::Energy), Validity::InvalidInput),
        "CC01-01 unknown quantity and kind mismatch");

    check(Scalar(10.0, 11.0, 0.0).m_Residual == 1.0
        && Scalar(-10.0, -11.0, 0.0).m_Residual == -1.0
        && Scalar(0.0, 0.0, 0.0).m_Verdict == Verdict::Pass, "CC01-02 scalar residual");

    const auto vector = Momentum({ 1.0, 0.0, 0.0 }, { 4.0, -4.0, 0.0 }, {});
    check(vector.m_Residual == Vector{ 3.0, -4.0, 0.0 } && vector.m_Norm == 5.0
        && vector.m_Verdict == Verdict::Fail, "CC01-03 vector direction and norm");
    check(Scalar(10.0, 12.0, 2.0).m_Verdict == Verdict::Pass
        && Scalar(12.0, 10.0, -2.0).m_Verdict == Verdict::Pass
        && Scalar(10.0, 12.0, -2.0).m_Residual == 4.0
        && Momentum({}, { 3.0, -4.0, 0.0 }, { 3.0, -4.0, 0.0 }).m_Verdict == Verdict::Pass,
        "CC01-04 signed exchange");

    const auto mixed = Scalar(0.0, 2.0, 0.0, { 1.0, 0.25 }, 4.0);
    check(mixed.m_Threshold == 2.0 && mixed.m_Verdict == Verdict::Pass
        && Scalar(0.0, 2.5, 0.0, { 1.0, 0.25 }, 4.0).m_Verdict == Verdict::Fail
        && Scalar(0.0, 1.0, 0.0, { 1.0, 0.0 }).m_Verdict == Verdict::Pass
        && Scalar(0.0, 1.0, 0.0, { 0.0, 0.25 }, 4.0).m_Verdict == Verdict::Pass
        && Scalar(0.0, 1.0, 0.0).m_Verdict == Verdict::Fail
        && IsUnavailable(Scalar(0.0, 0.0, 0.0, { -1.0, 0.0 }), Validity::InvalidInput)
        && IsUnavailable(Scalar(0.0, 0.0, 0.0, { 0.0, -1.0 }), Validity::InvalidInput)
        && IsUnavailable(Scalar(0.0, 0.0, 0.0, ZeroTolerance, -1.0), Validity::InvalidInput),
        "CC01-05 tolerances and inclusive threshold");

    const ConservationMeasurement<double> zero{ 0.0, Validity::Valid };
    const ConservationMeasurement<double> invalid{ 0.0, Validity::InvalidInput };
    check(IsUnavailable(EvaluateResidual(Quantity::Mass, zero, zero, {}, Closed, Closed, ZeroTolerance, 0.0),
            Validity::Missing)
        && IsUnavailable(EvaluateResidual(Quantity::Mass, zero, invalid, zero, Closed, Closed, ZeroTolerance, 0.0),
            Validity::InvalidInput)
        && EvaluateResidual(Quantity::ElectricCharge, { -1.0, Validity::Valid }, { -1.0, Validity::Valid },
            zero, Closed, Closed, ZeroTolerance, 0.0).m_Verdict == Verdict::Pass, "CC01-06 measurement validity");

    const double infinity = std::numeric_limits<double>::infinity();
    const double nan = std::numeric_limits<double>::quiet_NaN();
    for (double nonFinite : { infinity, nan })
    {
        auto end = Closed;
        end.m_TimeSeconds = nonFinite;
        check(IsUnavailable(Momentum({}, {}, {}, end), Validity::NonFinite), "CC01-07 nonfinite time");
        end = Closed;
        end.m_AngularMomentumOrigin.m_Z = nonFinite;
        check(IsUnavailable(Momentum({}, {}, {}, end, Quantity::AngularMomentum), Validity::NonFinite),
            "CC01-07 nonfinite angular origin");
        check(IsUnavailable(Scalar(nonFinite, 0.0, 0.0), Validity::NonFinite)
            && IsUnavailable(Scalar(0.0, nonFinite, 0.0), Validity::NonFinite)
            && IsUnavailable(Scalar(0.0, 0.0, nonFinite), Validity::NonFinite)
            && IsUnavailable(Momentum({ 0.0, nonFinite, 0.0 }, {}, {}), Validity::NonFinite)
            && IsUnavailable(Momentum({}, { nonFinite, 0.0, 0.0 }, {}), Validity::NonFinite)
            && IsUnavailable(Momentum({}, {}, { 0.0, 0.0, nonFinite }), Validity::NonFinite)
            && IsUnavailable(Scalar(0.0, 0.0, 0.0, { nonFinite, 0.0 }), Validity::NonFinite)
            && IsUnavailable(Scalar(0.0, 0.0, 0.0, { 0.0, nonFinite }), Validity::NonFinite)
            && IsUnavailable(Scalar(0.0, 0.0, 0.0, ZeroTolerance, nonFinite), Validity::NonFinite),
            "CC01-07 nonfinite measured values, tolerances and scale");
    }

    const double max = std::numeric_limits<double>::max();
    const auto largeNorm = Momentum({}, { max / 2.0, max / 2.0, 0.0 }, {});
    check(IsUnavailable(Scalar(-max, max, max), Validity::ArithmeticOverflow)
        && IsUnavailable(Scalar(0.0, max, -max), Validity::ArithmeticOverflow)
        && IsUnavailable(Momentum({}, { max, max, 0.0 }, {}), Validity::ArithmeticOverflow)
        && IsUnavailable(Scalar(0.0, 0.0, 0.0, { 0.0, max }, 2.0), Validity::ArithmeticOverflow)
        && IsUnavailable(Scalar(0.0, 0.0, 0.0, { max, max }, 1.0), Validity::ArithmeticOverflow)
        && largeNorm.m_Validity == Validity::Valid && largeNorm.m_Norm > max / 2.0,
        "CC01-08 overflow and large finite norm");

    auto end = Closed;
    ++end.m_Scope.m_SystemId;
    check(IsUnavailable(Momentum({}, {}, {}, end), Validity::IncompatibleContext), "CC01-09 system ID");
    end = Closed;
    ++end.m_Scope.m_SelectionId;
    check(IsUnavailable(Momentum({}, {}, {}, end), Validity::IncompatibleContext), "CC01-09 selection ID");
    end = Closed;
    ++end.m_FrameId;
    check(IsUnavailable(Momentum({}, {}, {}, end), Validity::IncompatibleContext), "CC01-09 frame ID");
    end = Closed;
    end.m_AngularMomentumOrigin.m_X = 1.0;
    check(IsUnavailable(Momentum({}, {}, {}, end, Quantity::AngularMomentum), Validity::IncompatibleContext)
        && Momentum({}, {}, {}, end).m_Verdict == Verdict::Pass, "CC01-09 angular origin");
    check(IsUnavailable(Momentum({}, {}, {}, ConservationContext{}), Validity::InvalidInput),
        "CC01-09 default context");

    end = Closed;
    end.m_TimeSeconds = 1.0;
    check(Momentum({}, {}, {}, end).m_Verdict == Verdict::Pass
        && ValidateConservationComparison(Quantity::Energy, end, Closed) == Validity::IncompatibleContext,
        "CC01-10 same tick and time reversal");
    end.m_Tick = 1;
    auto later = Closed;
    later.m_TimeSeconds = 2.0;
    check(Momentum({}, {}, {}, end).m_Verdict == Verdict::Pass
        && ValidateConservationComparison(Quantity::Energy, end, later) == Validity::IncompatibleContext,
        "CC01-10 increasing and reversed tick");
    end.m_TimeSeconds = 0.0;
    check(IsUnavailable(Momentum({}, {}, {}, end), Validity::IncompatibleContext), "CC01-10 distinct ticks at same time");
    end.m_TimeSeconds = -1.0;
    check(IsUnavailable(Momentum({}, {}, {}, end), Validity::InvalidInput), "CC01-10 negative time");

    end = Closed;
    end.m_Scope.m_Boundary = ConservationBoundary::Open;
    check(EvaluateResidual(Quantity::Mass, zero, { 1.0, Validity::Valid }, { 1.0, Validity::Valid },
            end, end, ZeroTolerance, 0.0).m_Verdict == Verdict::Pass
        && IsUnavailable(Momentum({}, {}, {}, end), Validity::IncompatibleContext), "CC01-11 open and closed scopes");
    end.m_Scope.m_Boundary = ConservationBoundary::Unknown;
    check(IsUnavailable(Momentum({}, {}, {}, end), Validity::InvalidInput), "CC01-11 unknown boundary");

    if (failures == 0)
    {
        std::cout << "Conservation Core self-tests passed (CC01-01 through CC01-11).\n";
    }
    return failures == 0;
}
}
