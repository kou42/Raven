#include "Raven/Physics/Tests/ConservationSnapshotSelfTests.h"

#include "Raven/Physics/Conservation/Observation/ConservationCollector.h"

#include <algorithm>
#include <iostream>
#include <limits>

namespace Raven::ph::tests
{
namespace
{
namespace Conservation = Raven::ph::conservation;
using Quantity = Conservation::ConservedQuantity;
using Vector = Conservation::ConservationVector3;
using Validity = Conservation::ConservationValidity;
using Coverage = Conservation::Coverage;
using Error = Conservation::CollectionError;
using Term = Conservation::EnergyTerm;
using Expected = Conservation::ExpectedContribution;
using Input = Conservation::ConservationContribution;
using Selection = Conservation::ConservationSelection;
using Snapshot = Conservation::ConservationSnapshot;

Conservation::ConservationObservationStamp Stamp()
{
    Conservation::ConservationObservationStamp stamp;
    stamp.m_Context.m_Scope = {1, 2, Conservation::ConservationBoundary::Closed};
    stamp.m_Context.m_FrameId = 3;
    stamp.m_RunId = 4;
    stamp.m_Epoch = 5;
    stamp.m_StateGeneration = 6;
    return stamp;
}

Expected Owner(std::uint64_t id, Quantity quantity, Term term = Term::Total)
{
    return {{id, id, quantity, term}, id + 1, id + 2, 7};
}

Input Measure(const Expected& expected, Conservation::ObservationValue value)
{
    return {expected, Stamp(), value, Validity::Valid};
}

bool Complete(const Snapshot& snapshot, Quantity quantity, const Conservation::ObservationValue& value)
{
    const auto& result = *snapshot.Find(quantity);
    return result.m_Coverage == Coverage::Complete && result.m_Validity == Validity::Valid
        && result.m_Expected == result.m_Measured && result.m_Value == value;
}
}

bool RunConservationSnapshotSelfTests()
{
    int failures = 0;
    const auto check = [&](bool passed, const char* pName)
    {
        if (passed == false)
        {
            ++failures;
            std::cerr << "Conservation Snapshot failed: " << pName << '\n';
        }
    };
    Conservation::ConservationCollector collector(10);
    const Expected expected[] = {
        Owner(1, Quantity::Mass), Owner(2, Quantity::Mass),
        Owner(1, Quantity::LinearMomentum), Owner(2, Quantity::LinearMomentum),
        Owner(1, Quantity::AngularMomentum), Owner(2, Quantity::AngularMomentum),
        Owner(1, Quantity::Energy), Owner(2, Quantity::Energy),
        Owner(1, Quantity::ElectricCharge), Owner(2, Quantity::ElectricCharge)
    };
    const Input values[] = {
        Measure(expected[0], 2.0), Measure(expected[1], 3.0),
        Measure(expected[2], Vector{2, 0, 0}), Measure(expected[3], Vector{0, 3, 0}),
        Measure(expected[4], Vector{0, 0, 2}), Measure(expected[5], Vector{0, 0, -1}),
        Measure(expected[6], 6.0), Measure(expected[7], 8.0),
        Measure(expected[8], 1.0), Measure(expected[9], -2.0)
    };
    const Selection selection{Stamp(), 8, expected, {}, {}};
    const Snapshot all = collector.Collect(selection, values);
    check(all.GetError() == Error::None && all.GetMembershipGeneration() == 8
        && Complete(all, Quantity::Mass, 5.0) && Complete(all, Quantity::LinearMomentum, Vector{2, 3, 0})
        && Complete(all, Quantity::AngularMomentum, Vector{0, 0, 1})
        && Complete(all, Quantity::Energy, 14.0) && Complete(all, Quantity::ElectricCharge, -1.0)
        && all.Find(Quantity::Mass)->m_Measured == 2, "S01");

    const Conservation::EmptyQuantity empty[] = {{Quantity::Mass, 7}, {Quantity::LinearMomentum, 7}};
    const Quantity unsupported[] = {Quantity::Energy};
    const Snapshot zero = collector.Collect({Stamp(), 8, {}, empty, unsupported}, {});
    check(Complete(zero, Quantity::Mass, 0.0) && Complete(zero, Quantity::LinearMomentum, Vector{})
        && zero.Find(Quantity::Energy)->m_Coverage == Coverage::Unsupported
        && zero.Find(Quantity::ElectricCharge)->m_Coverage == Coverage::Missing
        && collector.Collect({Stamp(), 8, {}, {}, {}}, {}).Find(Quantity::Mass)->m_Coverage == Coverage::Missing, "S02");

    Input duplicate[] = {values[0], values[0]};
    const auto rejectsDuplicate = [&]()
    {
        const auto result = collector.Collect(selection, duplicate);
        return result.GetError() == Error::Duplicate && result.Find(Quantity::Mass)->m_Measured == 0
            && result.Find(Quantity::Mass)->m_Coverage == Coverage::Failed;
    };
    check(rejectsDuplicate(), "S03 same owner");
    duplicate[1].m_Source.m_Key.m_OwnerId = 9;
    const Expected repeated[] = {duplicate[0].m_Source, duplicate[1].m_Source};
    check(rejectsDuplicate() && collector.Collect({Stamp(), 8, repeated, {}, {}}, {}).GetError()
        == Error::InvalidSelection, "S03 same degree");

    const auto partial = collector.Collect(selection, std::span{values}.subspan(1));
    check(partial.Find(Quantity::Mass)->m_Coverage == Coverage::Partial
        && partial.Find(Quantity::Mass)->m_Measured == 1 && Complete(partial, Quantity::Energy, 14.0), "S04 missing");
    Input foreign = values[0];
    foreign.m_Source.m_Key.m_OwnerId = 9;
    check(collector.Collect(selection, {&foreign, 1}).GetError() == Error::UnexpectedContribution, "S04 owner");

    const auto incompatible = [&](Input input)
    {
        const auto result = collector.Collect(selection, {&input, 1});
        return result.Find(Quantity::Mass)->m_Validity == Validity::IncompatibleContext
            && result.Find(Quantity::Mass)->m_Coverage == Coverage::Failed;
    };
    Input stale = values[0];
    ++stale.m_Stamp.m_Context.m_Scope.m_SelectionId;
    check(incompatible(stale), "S05 scope");
    stale = values[0];
    ++stale.m_Stamp.m_Context.m_FrameId;
    check(incompatible(stale), "S05 frame");
    stale = values[0];
    ++stale.m_Stamp.m_StateGeneration;
    check(incompatible(stale), "S05 stamp");
    stale = values[0];
    ++stale.m_Source.m_DefinitionId;
    check(incompatible(stale), "S05 model");
    stale = values[0];
    ++stale.m_Source.m_ProducerGeneration;
    check(incompatible(stale), "S05 producer");
    stale = values[0];
    stale.m_Stamp.m_Context.m_TimeSeconds = 1.0;
    check(incompatible(stale), "S05 time");

    stale = values[0];
    stale.m_Stamp.m_Phase = Conservation::ObservationPhase::NamedStage;
    stale.m_Stamp.m_StageId = 2;
    check(incompatible(stale), "S05 stage");
    stale = values[0];
    stale.m_Stamp.m_Context.m_AngularMomentumOrigin.m_X = 1.0;
    check(incompatible(stale), "S05 origin");
    stale = values[0];
    stale.m_Stamp.m_Context.m_Tick = 1;
    check(incompatible(stale), "S05 tick");

    const auto invalidMass = [&](double value, Validity validity)
    {
        const Input input = Measure(expected[0], value);
        return collector.Collect(selection, {&input, 1}).Find(Quantity::Mass)->m_Validity == validity;
    };
    check(invalidMass(std::numeric_limits<double>::quiet_NaN(), Validity::NonFinite)
        && invalidMass(std::numeric_limits<double>::infinity(), Validity::NonFinite)
        && invalidMass(-1.0, Validity::InvalidInput), "S06 scalar");
    const double maximum = std::numeric_limits<double>::max();
    const Input overflow[] = {Measure(expected[0], maximum), Measure(expected[1], maximum)};
    check(collector.Collect(selection, overflow).Find(Quantity::Mass)->m_Validity
        == Validity::ArithmeticOverflow, "S06 overflow");
    const Input wrongType = Measure(expected[2], 1.0);
    check(collector.Collect(selection, {&wrongType, 1}).Find(Quantity::LinearMomentum)->m_Validity
        == Validity::InvalidInput, "S06 type");
    const Input badVector = Measure(expected[2], Vector{0, maximum, std::numeric_limits<double>::infinity()});
    check(collector.Collect(selection, {&badVector, 1}).Find(Quantity::LinearMomentum)->m_Validity
        == Validity::NonFinite, "S06 vector");

    const Expected charges[] = {expected[8], expected[9], Owner(3, Quantity::ElectricCharge)};
    std::array inputs{Measure(charges[0], 1e12), Measure(charges[1], 1.0), Measure(charges[2], -1e12)};
    for (int i = 0; i < 3; ++i)
    {
        check(Complete(collector.Collect({Stamp(), 8, charges, {}, {}}, inputs), Quantity::ElectricCharge, 1.0),
            "S07 cancellation");
        std::rotate(inputs.begin(), inputs.begin() + 1, inputs.end());
    }

    // 1e16では単純加算が中央の1を失うため、補償和の動作も独立して確かめる。
    inputs[0].m_Value = 1e16;
    inputs[2].m_Value = -1e16;
    check(Complete(collector.Collect({Stamp(), 8, charges, {}, {}}, inputs), Quantity::ElectricCharge, 1.0),
        "S07 compensated sum");

    const Expected kinetic = Owner(1, Quantity::Energy, Term::Kinetic);
    const Input energy = Measure(kinetic, 6.0);
    const auto parts = collector.Collect({Stamp(), 8, {&kinetic, 1}, {}, {}}, {&energy, 1});
    check(parts.Find(Quantity::Energy)->m_Coverage == Coverage::Partial
        && parts.Find(Quantity::Energy)->m_Validity == Validity::Missing
        && parts.FindEnergyTerm(Term::Kinetic)->m_Coverage == Coverage::Complete
        && parts.FindEnergyTerm(Term::Kinetic)->m_Value == Conservation::ObservationValue{6.0}
        && parts.FindEnergyTerm(Term::Potential)->m_Coverage == Coverage::Missing, "S08");
    const Expected mixed[] = {kinetic, expected[6]};
    check(collector.Collect({Stamp(), 8, mixed, {}, {}}, {}).GetError() == Error::InvalidSelection, "S08 mixed");

    const Snapshot saved = [&]()
    {
        Expected owner = expected[0];
        Input input = Measure(owner, 2.0);
        const auto result = collector.Collect({Stamp(), 8, {&owner, 1}, {}, {}}, {&input, 1});
        input.m_Value = 99.0;
        return result;
    }();
    stale = values[0];
    ++stale.m_Source.m_OwnerGeneration;
    check(Complete(saved, Quantity::Mass, 2.0) && incompatible(stale), "S09 lifetime");
    stale = values[0];
    ++stale.m_Stamp.m_Epoch;
    check(incompatible(stale) && saved.GetStamp().Matches(stale.m_Stamp) == false, "S09 epoch");

    Conservation::ConservationCollector limited(1);
    check(limited.Collect(selection, {}).GetError() == Error::CapacityExceeded
        && limited.Collect({Stamp(), 8, {}, {}, {}}, values).GetError() == Error::CapacityExceeded, "S10 capacity");
    const auto rejected = limited.Collect(selection, {});
    check(rejected.Find(Quantity::Mass)->m_Coverage == Coverage::Failed
        && rejected.Find(Quantity::Mass)->m_Validity != Validity::Valid, "S10 rejected result");
    for (int i = 0; i < 100; ++i)
    {
        check(Complete(collector.Collect(selection, values), Quantity::Mass, 5.0)
            && collector.Collect(selection, {}).Find(Quantity::Mass)->m_Coverage == Coverage::Missing,
            "S10 reuse");
    }

    if (failures == 0)
    {
        std::cout << "Conservation Snapshot self-tests passed (S01 through S10).\n";
    }
    return failures == 0;
}
}
