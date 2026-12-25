#include "Raven/Physics/Tests/ConservationBudgetSelfTests.h"

#include "Raven/Physics/Conservation/Balance/ConservationBudget.h"
#include "Raven/Physics/Conservation/Observation/ConservationCollector.h"

#include <cmath>
#include <iostream>
#include <limits>

namespace Raven::ph::tests
{
namespace
{
namespace Conservation = Raven::ph::conservation;
using Quantity = Conservation::ConservedQuantity;
using Phase = Conservation::ObservationPhase;
using Vector = Conservation::ConservationVector3;
using Validity = Conservation::ConservationValidity;
using Verdict = Conservation::ConservationVerdict;
using Error = Conservation::BudgetError;
using Value = Conservation::ObservationValue;
using Snapshot = Conservation::ConservationSnapshot;
using Exchange = Conservation::BudgetExchange;
using Interval = Conservation::BudgetInterval;
using Result = Conservation::BudgetResult;
using Term = Conservation::EnergyTerm;

constexpr Conservation::ConservationTolerance Tolerance{1e-12, 1e-12};

Snapshot Observe(Quantity quantity, Value value, Phase phase, std::uint64_t tick,
    std::uint64_t membership = 1, std::uint64_t definition = 7, Term term = Term::Total)
{
    Conservation::ConservationObservationStamp stamp;
    stamp.m_Context.m_Scope = {1, 2, Conservation::ConservationBoundary::Closed};
    stamp.m_Context.m_FrameId = 3;
    stamp.m_Context.m_Tick = tick;
    stamp.m_Context.m_TimeSeconds = static_cast<double>(tick);
    stamp.m_RunId = 4;
    stamp.m_Epoch = 5;
    stamp.m_StateGeneration = tick;
    const Conservation::ExpectedContribution expected{{1, 1, quantity, term}, 1, tick, definition};
    stamp.m_Phase = phase;
    const Conservation::ConservationContribution input{expected, stamp, value, Validity::Valid};
    Conservation::ConservationCollector collector(1);
    return collector.Collect({stamp, membership, {&expected, 1}, {}, {}}, {&input, 1});
}

Exchange KnownZero(const Snapshot& before, const Snapshot& after, Quantity quantity)
{
    Exchange exchange;
    exchange.m_Before = before.GetStamp();
    exchange.m_After = after.GetStamp();
    exchange.m_Quantity = quantity;
    exchange.m_DefinitionId = before.Find(quantity)->m_DefinitionId;
    exchange.m_MembershipGeneration = before.GetMembershipGeneration();
    const auto info = Conservation::GetConservedQuantityInfo(quantity);
    const Value zero = info->m_Kind == Conservation::ConservationValueKind::Scalar ? Value{0.0} : Value{Vector{}};
    exchange.m_In = {zero, Validity::Valid};
    exchange.m_Out = exchange.m_In;
    exchange.m_Source = exchange.m_In;
    exchange.m_Sink = exchange.m_In;
    return exchange;
}

bool Rejected(const Result& result, Error error, Validity validity)
{
    return result.m_Verdict == Verdict::NotEvaluated && result.m_Error == error
        && result.m_Validity == validity && result.m_Residual.has_value() == false;
}

bool Near(const std::optional<Value>& value, double expected)
{
    return value.has_value() && std::holds_alternative<double>(*value)
        && std::abs(std::get<double>(*value) - expected) <= Tolerance.m_Absolute;
}
}

bool RunConservationBudgetSelfTests()
{
    int failures = 0;
    const auto check = [&](bool passed, const char* pName)
    {
        if (passed == false)
        {
            ++failures;
            std::cerr << "Conservation Budget failed: " << pName << '\n';
        }
    };
    const auto before = Observe(Quantity::Mass, 2.0, Phase::Before, 0);
    const auto after = Observe(Quantity::Mass, 2.6, Phase::After, 1);
    auto flow = KnownZero(before, after, Quantity::Mass);
    flow.m_In.m_Value = 1.0;
    flow.m_Out.m_Value = 0.4;
    const auto balanced = Conservation::EvaluateBudget({before, after, flow}, Tolerance);
    check(balanced.m_Verdict == Verdict::Pass && balanced.m_Validity == Validity::Valid
        && Near(balanced.m_NetExchange, 0.6) && Near(balanced.m_Residual, 0.0)
        && balanced.m_Scale == 2.6 && balanced.m_GrossExchange == 1.4, "B01");

    const auto excess = Observe(Quantity::Mass, 2.7, Phase::After, 1);
    const auto mismatch = Conservation::EvaluateBudget({before, excess, flow}, Tolerance);
    check(mismatch.m_Verdict == Verdict::Fail && Near(mismatch.m_Residual, 0.1), "B02");

    const auto p0 = Observe(Quantity::LinearMomentum, Vector{1, 0, 0}, Phase::Before, 0);
    const auto p1 = Observe(Quantity::LinearMomentum, Vector{1, 2, 0}, Phase::After, 1);
    auto impulse = KnownZero(p0, p1, Quantity::LinearMomentum);
    impulse.m_Source.m_Value = Vector{0, 2, 0};
    const auto forward = Conservation::EvaluateBudget({p0, p1, impulse}, Tolerance);
    check(forward.m_Verdict == Verdict::Pass && forward.m_Residual == Value{Vector{}}, "B03 impulse");
    impulse.m_Source.m_Value = Vector{0, -2, 0};
    const auto reverse = Conservation::EvaluateBudget({p0, p1, impulse}, Tolerance);
    check(reverse.m_Verdict == Verdict::Fail && reverse.m_Residual == Value{Vector{0, 4, 0}}
        && reverse.m_Norm == 4.0, "B03 direction");

    const auto unchanged = Observe(Quantity::Mass, 2.0, Phase::After, 1);
    auto zero = KnownZero(before, unchanged, Quantity::Mass);
    check(Conservation::EvaluateBudget({before, unchanged, zero}, Tolerance).m_Verdict == Verdict::Pass,
        "B04 known zero");
    zero.m_In.m_Value = 100.0;
    zero.m_Out.m_Value = 100.0;
    const auto cancellation = Conservation::EvaluateBudget({before, unchanged, zero}, Tolerance);
    check(cancellation.m_Verdict == Verdict::Pass && cancellation.m_Scale == 200.0, "B04 gross");
    zero.m_Out.m_Validity = Validity::Missing;
    check(Rejected(Conservation::EvaluateBudget({before, unchanged, zero}, Tolerance),
        Error::IncompleteExchange, Validity::Missing), "B04 missing");
    const auto wrong = [&](const Interval& interval)
    {
        return Rejected(Conservation::EvaluateBudget(interval, Tolerance),
            Error::IncompatibleInterval, Validity::IncompatibleContext);
    };
    auto incorrect = flow;
    ++incorrect.m_Before.m_Epoch;
    check(wrong({before, after, incorrect}), "B05 epoch");
    incorrect = flow;
    ++incorrect.m_After.m_RunId;
    check(wrong({before, after, incorrect}), "B05 run");
    incorrect = flow;
    ++incorrect.m_After.m_Context.m_FrameId;
    check(wrong({before, after, incorrect}), "B05 frame");
    incorrect = flow;
    ++incorrect.m_After.m_Context.m_Scope.m_SelectionId;
    check(wrong({before, after, incorrect}), "B05 selection");
    incorrect = flow;
    ++incorrect.m_After.m_Context.m_Tick;
    check(wrong({before, after, incorrect}), "B05 tick");
    incorrect = flow;
    incorrect.m_Before.m_Context.m_TimeSeconds = 2.0;
    check(wrong({before, after, incorrect}), "B05 time");
    incorrect = flow;
    ++incorrect.m_After.m_StateGeneration;
    check(wrong({before, after, incorrect}), "B05 generation");
    check(wrong({after, before, flow}), "B05 stage");
    const auto previous = Observe(Quantity::Mass, 2.0, Phase::Before, 2);
    check(wrong({previous, after, KnownZero(previous, after, Quantity::Mass)}), "B05 reverse clock");
    const auto changed = Observe(Quantity::Mass, 2.6, Phase::After, 1, 2);
    check(wrong({before, changed, flow}), "B05 membership");
    const auto l0 = Observe(Quantity::AngularMomentum, Vector{}, Phase::Before, 0);
    const auto l1 = Observe(Quantity::AngularMomentum, Vector{}, Phase::After, 1);
    auto angular = KnownZero(l0, l1, Quantity::AngularMomentum);
    angular.m_After.m_Context.m_AngularMomentumOrigin.m_Y = 3.0;
    check(wrong({l0, l1, angular}), "B05 origin");

    const auto kinetic = Observe(Quantity::Energy, 6.0, Phase::Before, 0, 1, 7, Term::Kinetic);
    const auto total = Observe(Quantity::Energy, 6.0, Phase::After, 1);
    const auto energy = KnownZero(kinetic, total, Quantity::Energy);
    check(Rejected(Conservation::EvaluateBudget({kinetic, total, energy}, Tolerance),
        Error::IncompleteSnapshot, Validity::Missing), "B06 partial");
    const auto model = Observe(Quantity::Energy, 6.0, Phase::Before, 0, 1, 8);
    check(wrong({model, total, KnownZero(model, total, Quantity::Energy)}), "B06 model");

    const auto invalid = [&](const Interval& interval, Conservation::ConservationTolerance tolerance,
        Error error, Validity validity)
    {
        return Rejected(Conservation::EvaluateBudget(interval, tolerance), error, validity);
    };
    const double nan = std::numeric_limits<double>::quiet_NaN();
    const double maximum = std::numeric_limits<double>::max();
    auto bad = flow;
    bad.m_In.m_Value = Vector{};
    check(invalid({before, after, bad}, Tolerance, Error::InvalidExchange, Validity::InvalidInput), "B07 type");
    bad.m_In.m_Value = nan;
    check(invalid({before, after, bad}, Tolerance, Error::InvalidExchange, Validity::NonFinite), "B07 NaN");
    bad.m_In.m_Value = maximum;
    bad.m_Source.m_Value = maximum;
    check(invalid({before, after, bad}, Tolerance, Error::InvalidExchange, Validity::ArithmeticOverflow),
        "B07 exchange overflow");
    check(invalid({before, after, flow}, {-1.0, 0.0}, Error::ResidualError, Validity::InvalidInput)
        && invalid({before, after, flow}, {0.0, nan}, Error::ResidualError, Validity::NonFinite)
        && invalid({before, after, flow, -1.0}, Tolerance, Error::InvalidScale, Validity::InvalidInput)
        && invalid({before, after, flow, nan}, Tolerance, Error::InvalidScale, Validity::NonFinite)
        && invalid({before, after, flow, maximum}, {0.0, 2.0}, Error::ResidualError, Validity::ArithmeticOverflow),
        "B07 threshold");
    const auto negative = Observe(Quantity::ElectricCharge, -maximum, Phase::Before, 0);
    const auto positive = Observe(Quantity::ElectricCharge, maximum, Phase::After, 1);
    check(invalid({negative, positive, KnownZero(negative, positive, Quantity::ElectricCharge)},
        Tolerance, Error::ResidualError, Validity::ArithmeticOverflow), "B07 residual overflow");

    // 0からの変化にすることで、閾値と同じdouble値を減算の丸め誤差なしで比較できる。
    const auto start = Observe(Quantity::Mass, 0.0, Phase::Before, 0);
    const auto edge = Observe(Quantity::Mass, 0.2, Phase::After, 1);
    const auto over = Observe(Quantity::Mass, 0.21, Phase::After, 1);
    const auto none = KnownZero(start, edge, Quantity::Mass);
    const auto limit = Conservation::EvaluateBudget({start, edge, none, 10.0}, {0.1, 0.01});
    check(limit.m_Threshold == 0.2 && limit.m_Verdict == Verdict::Pass
        && Conservation::EvaluateBudget({start, over, none, 10.0}, {0.1, 0.01}).m_Verdict == Verdict::Fail,
        "B08 threshold");

    const auto a1 = Observe(Quantity::Mass, 3.0, Phase::After, 1);
    const auto b1 = Observe(Quantity::Mass, 3.0, Phase::Before, 1);
    const auto a2 = Observe(Quantity::Mass, 5.0, Phase::After, 2);
    const auto b2 = Observe(Quantity::Mass, 5.0, Phase::Before, 2);
    const auto a3 = Observe(Quantity::Mass, 4.0, Phase::After, 3);
    auto first = KnownZero(before, a1, Quantity::Mass);
    auto second = KnownZero(b1, a2, Quantity::Mass);
    auto third = KnownZero(b2, a3, Quantity::Mass);
    first.m_In.m_Value = 1.0;
    second.m_Source.m_Value = 2.0;
    third.m_Sink.m_Value = 1.0;
    const Interval intervals[] = {{before, a1, first}, {b1, a2, second}, {b2, a3, third}};
    const auto series = Conservation::EvaluateBudgetSeries(intervals, Tolerance);
    check(series.m_Intervals.size() == 3 && series.m_Intervals[0].m_Verdict == Verdict::Pass
        && series.m_Intervals[1].m_Verdict == Verdict::Pass && series.m_Intervals[2].m_Verdict == Verdict::Pass
        && series.m_Total.m_Verdict == Verdict::Pass && Near(series.m_Total.m_NetExchange, 2.0)
        && Near(series.m_Total.m_Residual, 0.0) && series.m_Total.m_GrossExchange == 4.0, "B09 total");
    // 区間ごとの誤差が相殺されても、初終の判定で各区間の失敗を上書きしない。
    first.m_In.m_Value = 0.5;
    second.m_Source.m_Value = 2.5;
    const auto offset = Conservation::EvaluateBudgetSeries(intervals, Tolerance);
    check(offset.m_Intervals[0].m_Verdict == Verdict::Fail && Near(offset.m_Intervals[0].m_Residual, 0.5)
        && offset.m_Intervals[1].m_Verdict == Verdict::Fail && Near(offset.m_Intervals[1].m_Residual, -0.5)
        && offset.m_Total.m_Verdict == Verdict::Pass && Near(offset.m_Total.m_Residual, 0.0),
        "B09 independent residuals");
    first.m_In.m_Value = 1.0;
    second.m_Source.m_Value = 2.0;
    second.m_Source.m_Validity = Validity::Missing;
    const auto gap = Conservation::EvaluateBudgetSeries(intervals, Tolerance);
    check(Rejected(gap.m_Total, Error::IncompleteExchange, Validity::Missing)
        && gap.m_Intervals[0].m_Verdict == Verdict::Pass && gap.m_Intervals[2].m_Verdict == Verdict::Pass,
        "B09 missing");
    const Interval disconnected[] = {{before, a1, first}, {b2, a3, third}};
    check(Rejected(Conservation::EvaluateBudgetSeries(disconnected, Tolerance).m_Total,
        Error::IncompatibleInterval, Validity::IncompatibleContext), "B09 discontinuity");

    const auto p2 = Observe(Quantity::LinearMomentum, Vector{1, 2, 0}, Phase::Before, 1);
    const auto p3 = Observe(Quantity::LinearMomentum, Vector{0, 2, 0}, Phase::After, 2);
    impulse.m_Source.m_Value = Vector{0, 2, 0};
    auto outgoing = KnownZero(p2, p3, Quantity::LinearMomentum);
    outgoing.m_Out.m_Value = Vector{1, 0, 0};
    const Interval momentum[] = {{p0, p1, impulse}, {p2, p3, outgoing}};
    const auto vectorSeries = Conservation::EvaluateBudgetSeries(momentum, Tolerance);
    check(vectorSeries.m_Total.m_Verdict == Verdict::Pass
        && vectorSeries.m_Total.m_NetExchange == Value{Vector{-1, 2, 0}}
        && vectorSeries.m_Total.m_Residual == Value{Vector{}}, "B09 vector");

    if (failures == 0)
    {
        std::cout << "Conservation Budget self-tests passed (B01 through B09).\n";
    }
    return failures == 0;
}
}
