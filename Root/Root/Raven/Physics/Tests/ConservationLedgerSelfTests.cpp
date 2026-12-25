#include "Raven/Physics/Tests/ConservationLedgerSelfTests.h"

#include "Raven/Physics/Conservation/Balance/ConservationLedger.h"
#include "Raven/Physics/Conservation/Observation/ConservationCollector.h"

#include <array>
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
using Coverage = Conservation::Coverage;
using Value = Conservation::ObservationValue;
using Snapshot = Conservation::ConservationSnapshot;
using Stamp = Conservation::ConservationObservationStamp;
using Kind = Conservation::EndpointKind;
using Status = Conservation::EndpointStatus;
using Endpoint = Conservation::ExchangeEndpoint;
using Error = Conservation::LedgerError;
using Exchange = Conservation::ExchangeRecord;
using Producer = Conservation::ExpectedProducer;
using Completion = Conservation::ProducerCompletion;
using Ledger = Conservation::ConservationLedger;

constexpr Conservation::ConservationTolerance Tolerance{1e-12, 1e-12};
constexpr std::uint64_t Definition = 7;
constexpr std::uint64_t OwnerA = 11;
constexpr std::uint64_t OwnerB = 12;
constexpr std::uint64_t Outside = 90;
constexpr std::uint64_t ProducerId = 21;

Stamp MakeStamp(Phase phase, std::uint64_t tick)
{
    Stamp stamp;
    stamp.m_Context.m_Scope = {1, 2, Conservation::ConservationBoundary::Open};
    stamp.m_Context.m_FrameId = 3;
    stamp.m_Context.m_Tick = tick;
    stamp.m_Context.m_TimeSeconds = static_cast<double>(tick);
    stamp.m_RunId = 4;
    stamp.m_Epoch = 5;
    stamp.m_StateGeneration = tick;
    stamp.m_Phase = phase;
    return stamp;
}

// 交換記録とは独立に与えた状態量。Ledgerの合計から逆算しない。
Snapshot Observe(Quantity quantity, Value value, Phase phase, std::uint64_t tick)
{
    const Conservation::ExpectedContribution expected{{1, 1, quantity}, 1, tick, Definition};
    const auto stamp = MakeStamp(phase, tick);
    const Conservation::ConservationContribution input{expected, stamp, value, Validity::Valid};
    Conservation::ConservationCollector collector(1);
    return collector.Collect({stamp, 1, {&expected, 1}, {}, {}}, {&input, 1});
}

Conservation::LedgerInterval MakeInterval(std::uint64_t id = 1)
{
    return {MakeStamp(Phase::Before, 0), MakeStamp(Phase::After, 1), id, 1};
}

Producer MakeProducer(Quantity quantity, std::uint64_t substeps = 1)
{
    return {ProducerId, 1, substeps, quantity, Definition};
}

Endpoint Applied(std::uint64_t owner, Value value)
{
    return {Kind::Owner, owner, 1, Status::Applied, {value, Validity::Valid}, std::nullopt};
}

Endpoint Unmeasured(std::uint64_t owner)
{
    return {Kind::Owner, owner, 1, Status::Missing, {}, std::nullopt};
}

Endpoint External(Kind kind = Kind::Reservoir)
{
    return {kind, Outside, 0, Status::Missing, {}, std::nullopt};
}

Exchange MakeRecord(Quantity quantity, std::uint64_t sequence, Endpoint a, Endpoint b,
    std::uint64_t substep = 0, std::uint64_t interval = 1)
{
    Exchange record;
    record.m_Key = {4, 5, interval, ProducerId, 1, substep, sequence};
    record.m_Before = MakeStamp(Phase::Before, 0);
    record.m_After = MakeStamp(Phase::After, 1);
    record.m_Quantity = quantity;
    record.m_DefinitionId = Definition;
    record.m_A = a;
    record.m_B = b;
    return record;
}

Error Begin(Ledger& ledger, std::span<const Producer> producers, std::uint64_t id = 1)
{
    const Conservation::LedgerOwner owners[] = {{OwnerA, 1}, {OwnerB, 1}};
    return ledger.BeginInterval(MakeInterval(id), owners, producers);
}

Error Seal(Ledger& ledger, std::uint64_t substeps = 1)
{
    const Completion completion{ProducerId, 1, substeps};
    return ledger.SealInterval({&completion, 1});
}

bool Near(const Value& value, double expected)
{
    return std::holds_alternative<double>(value)
        && std::abs(std::get<double>(value) - expected) <= Tolerance.m_Absolute;
}

bool Near(const Value& value, Vector expected)
{
    const auto* pVector = std::get_if<Vector>(&value);
    return pVector != nullptr && std::hypot(pVector->m_X - expected.m_X, pVector->m_Y - expected.m_Y,
        pVector->m_Z - expected.m_Z) <= Tolerance.m_Absolute;
}

template <typename TValue>
bool IsValid(const Conservation::ConservationMeasurement<Value>& measurement, TValue expected)
{
    return measurement.m_Validity == Validity::Valid && Near(measurement.m_Value, expected);
}

template <typename TValue>
bool IsOwnerValid(const Ledger& ledger, std::uint64_t owner, Quantity quantity, TValue expected)
{
    const auto* pTotal = ledger.FindOwner(owner, quantity);
    return pTotal != nullptr && IsValid(pTotal->m_Actual, expected);
}
}

bool RunConservationLedgerSelfTests()
{
    int failures = 0;
    const auto check = [&](bool passed, const char* pName)
    {
        if (passed == false)
        {
            ++failures;
            std::cerr << "Conservation Ledger failed: " << pName << '\n';
        }
    };
    constexpr auto P = Quantity::LinearMomentum;
    constexpr auto L = Quantity::AngularMomentum;
    constexpr auto E = Quantity::Energy;
    const Producer momentum[] = {MakeProducer(P)};
    const Producer energy[] = {MakeProducer(E)};
    const Conservation::LedgerCapacity capacity{8, 2, 2};

    // L01: 内部交換は所有者ごとに符号を持ち、外部の正味交換には現れない。
    {
        Ledger ledger(capacity);
        check(Begin(ledger, momentum) == Error::None && ledger.Find(P) == nullptr
            && ledger.MakeBudgetExchange(P).has_value() == false, "L01 begin");
        check(ledger.RecordActual(MakeRecord(P, 0, Applied(OwnerA, Vector{-3, 0, 0}),
            Applied(OwnerB, Vector{3, 0, 0}))) == Error::None && Seal(ledger) == Error::None, "L01 record");
        const auto& result = *ledger.Find(P);
        check(IsOwnerValid(ledger, OwnerA, P, Vector{-3, 0, 0}) && IsOwnerValid(ledger, OwnerB, P, Vector{3, 0, 0}),
            "L01 owners");
        check(result.m_Coverage == Coverage::Complete && IsValid(result.m_InternalImbalance, Vector{})
            && result.m_InternalMismatch == 0.0 && result.m_InternalGross == 6.0
            && IsValid(result.m_ExternalNet, Vector{}) && result.m_ExternalGross == 0.0, "L01 totals");
        const auto state = Observe(P, Vector{1, 0, 0}, Phase::Before, 0);
        const auto evaluation = Conservation::EvaluateLedger(ledger, P, state,
            Observe(P, Vector{1, 0, 0}, Phase::After, 1), 0.0, Tolerance);
        check(evaluation.m_Overall == Verdict::Pass, "L01 budget");
        // 完了報告のない量や宣言していない量を既知ゼロにしない。
        check(ledger.Find(E)->m_Coverage == Coverage::Missing
            && ledger.Find(E)->m_ExternalNet.m_Validity == Validity::Missing, "L01 undeclared");
    }

    // L02: 外部交換の向きを保つ。端点の並び順は結果に影響しない。
    {
        Ledger ledger(capacity);
        Begin(ledger, energy);
        ledger.RecordActual(MakeRecord(E, 0, Applied(OwnerA, -2.0), External()));
        ledger.RecordActual(MakeRecord(E, 1, External(), Applied(OwnerB, 5.0)));
        Seal(ledger);
        const auto& result = *ledger.Find(E);
        check(IsValid(result.m_ExternalNet, 3.0) && IsValid(result.m_In, 5.0) && IsValid(result.m_Out, 2.0)
            && IsValid(result.m_Source, 0.0) && IsValid(result.m_Sink, 0.0) && result.m_ExternalGross == 7.0,
            "L02 net");
        const auto before = Observe(E, 10.0, Phase::Before, 0);
        const auto balanced = Conservation::EvaluateLedger(ledger, E, before,
            Observe(E, 13.0, Phase::After, 1), 0.0, Tolerance);
        const auto reversed = Conservation::EvaluateLedger(ledger, E, before,
            Observe(E, 7.0, Phase::After, 1), 0.0, Tolerance);
        check(balanced.m_Overall == Verdict::Pass && balanced.m_Budget.m_GrossExchange == 7.0
            && reversed.m_Overall == Verdict::Fail && Near(*reversed.m_Budget.m_Residual, -6.0), "L02 budget");
        const auto bad = Conservation::EvaluateLedger(ledger, E, before,
            Observe(E, 13.0, Phase::After, 1), -1.0, Tolerance);
        check(bad.m_Budget.m_Error == Conservation::BudgetError::InvalidScale
            && bad.m_Overall == Verdict::NotEvaluated, "L02 invalid scale");
    }

    // L03: 内部の不一致を外部交換で帳尻合わせしない。
    {
        Ledger ledger(capacity);
        Begin(ledger, momentum);
        ledger.RecordActual(MakeRecord(P, 0, Applied(OwnerA, Vector{-3, 0, 0}), Applied(OwnerB, Vector{2, 0, 0})));
        Seal(ledger);
        const auto& result = *ledger.Find(P);
        check(IsValid(result.m_InternalImbalance, Vector{-1, 0, 0}) && result.m_InternalMismatch == 1.0
            && IsValid(result.m_ExternalNet, Vector{}), "L03 imbalance");
        const auto evaluation = Conservation::EvaluateLedger(ledger, P, Observe(P, Vector{}, Phase::Before, 0),
            Observe(P, Vector{-1, 0, 0}, Phase::After, 1), 0.0, Tolerance);
        check(evaluation.m_Internal == Verdict::Fail && evaluation.m_Budget.m_Verdict == Verdict::Fail
            && Near(*evaluation.m_Budget.m_Residual, Vector{-1, 0, 0}) && evaluation.m_Overall == Verdict::Fail,
            "L03 verdict");

        // 逆向きの不一致が別の交換にあっても、和がゼロになるだけでは合格しない。
        Ledger opposite(capacity);
        Begin(opposite, momentum);
        opposite.RecordActual(MakeRecord(P, 0, Applied(OwnerA, Vector{-3, 0, 0}), Applied(OwnerB, Vector{2, 0, 0})));
        opposite.RecordActual(MakeRecord(P, 1, Applied(OwnerA, Vector{-2, 0, 0}), Applied(OwnerB, Vector{3, 0, 0})));
        Seal(opposite);
        const auto still = Observe(P, Vector{}, Phase::Before, 0);
        const auto hidden = Conservation::EvaluateLedger(opposite, P, still,
            Observe(P, Vector{}, Phase::After, 1), 0.0, Tolerance);
        check(IsValid(opposite.Find(P)->m_InternalImbalance, Vector{}) && opposite.Find(P)->m_InternalMismatch == 2.0
            && hidden.m_Internal == Verdict::Fail && hidden.m_Budget.m_Verdict == Verdict::Pass
            && hidden.m_Overall == Verdict::Fail, "L03 cancelled mismatches");
    }

    // L04: 未計測と、適用されなかったことが確定した拒否を区別する。
    {
        Ledger missing(capacity);
        Begin(missing, momentum);
        check(missing.RecordActual(MakeRecord(P, 0, Applied(OwnerA, Vector{-3, 0, 0}), Unmeasured(OwnerB)))
            == Error::None, "L04 record");
        Seal(missing);
        check(missing.Find(P)->m_Coverage == Coverage::Partial
            && missing.Find(P)->m_InternalImbalance.m_Validity == Validity::Missing
            && IsOwnerValid(missing, OwnerA, P, Vector{-3, 0, 0})
            && missing.FindOwner(OwnerB, P)->m_Actual.m_Validity == Validity::Missing, "L04 missing");

        Ledger rejected(capacity);
        Begin(rejected, momentum);
        auto refused = Applied(OwnerB, Vector{});
        refused.m_Status = Status::Rejected;
        refused.m_Intended = Vector{3, 0, 0};
        rejected.RecordActual(MakeRecord(P, 0, Applied(OwnerA, Vector{-3, 0, 0}), refused));
        Seal(rejected);
        const auto evaluation = Conservation::EvaluateLedger(rejected, P, Observe(P, Vector{}, Phase::Before, 0),
            Observe(P, Vector{-3, 0, 0}, Phase::After, 1), 0.0, Tolerance);
        check(rejected.Find(P)->m_Coverage == Coverage::Complete
            && IsValid(rejected.Find(P)->m_InternalImbalance, Vector{-3, 0, 0})
            && IsOwnerValid(rejected, OwnerB, P, Vector{}) && evaluation.m_Internal == Verdict::Fail, "L04 rejected");

        // 拒否なのに値がある報告は矛盾している。
        Ledger invalid(capacity);
        Begin(invalid, momentum);
        refused.m_Actual.m_Value = Vector{1, 0, 0};
        check(invalid.RecordActual(MakeRecord(P, 0, Applied(OwnerA, Vector{}), refused)) == Error::InvalidValue,
            "L04 contradictory rejection");
    }

    // L05: 再送と競合を拒否し、先に記録した合計を保つ。
    {
        Ledger ledger(capacity);
        Begin(ledger, energy);
        const auto record = MakeRecord(E, 0, Applied(OwnerA, 4.0), External());
        ledger.RecordActual(record);
        check(ledger.RecordActual(record) == Error::Duplicate && ledger.GetRecordCount() == 1
            && ledger.GetRejectedCount() == 1, "L05 duplicate");
        check(Begin(ledger, energy, 2) == Error::InvalidState, "L05 begin while open");
        Seal(ledger);
        check(IsValid(ledger.Find(E)->m_ExternalNet, 4.0) && ledger.Find(E)->m_Coverage == Coverage::Complete,
            "L05 total");
        check(ledger.RecordActual(MakeRecord(E, 1, Applied(OwnerA, 1.0), External())) == Error::InvalidState
            && Seal(ledger) == Error::InvalidState && IsValid(ledger.Find(E)->m_ExternalNet, 4.0), "L05 sealed");

        Ledger conflict(capacity);
        Begin(conflict, energy);
        conflict.RecordActual(record);
        check(conflict.RecordActual(MakeRecord(E, 0, Applied(OwnerA, 5.0), External())) == Error::Conflict,
            "L05 conflict");
        Seal(conflict);
        const auto& result = *conflict.Find(E);
        check(result.m_Error == Error::Conflict && result.m_Coverage == Coverage::Failed
            && result.m_ExternalNet.m_Validity == Validity::InvalidInput
            && Near(result.m_ExternalNet.m_Value, 4.0), "L05 conflict total");
    }

    // L06: 区間、座標系、定義、所有者の不一致を受け付けない。
    {
        const auto rejects = [&](auto change, bool isSameInterval)
        {
            Ledger ledger(capacity);
            Begin(ledger, momentum);
            auto record = MakeRecord(P, 0, Applied(OwnerA, Vector{1, 0, 0}), External());
            change(record);
            const bool isRejected = ledger.RecordActual(record) == Error::IncompatibleRecord
                && ledger.GetRecordCount() == 0 && ledger.GetRejectedCount() == 1;
            Seal(ledger);
            // 別区間の遅延報告は、この区間の完全性に影響しない。
            const auto expected = isSameInterval ? Coverage::Failed : Coverage::Complete;
            return isRejected && ledger.Find(P)->m_Coverage == expected;
        };
        check(rejects([](Exchange& record) { ++record.m_After.m_Context.m_Tick; }, true), "L06 tick");
        check(rejects([](Exchange& record) { ++record.m_Key.m_Substep; }, true), "L06 substep");
        check(rejects([](Exchange& record) { ++record.m_Before.m_Context.m_FrameId; }, true), "L06 frame");
        check(rejects([](Exchange& record) { record.m_After.m_Context.m_AngularMomentumOrigin.m_X = 1.0; }, true),
            "L06 origin");
        check(rejects([](Exchange& record) { ++record.m_DefinitionId; }, true), "L06 definition");
        check(rejects([](Exchange& record) { ++record.m_Key.m_ProducerGeneration; }, true), "L06 producer");
        check(rejects([](Exchange& record) { ++record.m_A.m_Generation; }, true), "L06 owner generation");
        check(rejects([](Exchange& record) { record.m_A.m_Id = 99; }, true), "L06 owner");
        check(rejects([](Exchange& record) { --record.m_Key.m_Epoch; }, false), "L06 epoch");
        check(rejects([](Exchange& record) { ++record.m_Key.m_RunId; }, false), "L06 run");
        check(rejects([](Exchange& record) { ++record.m_Key.m_IntervalId; }, false), "L06 interval");

        Ledger ledger(capacity);
        Begin(ledger, momentum);
        check(ledger.RecordActual(MakeRecord(L, 0, Applied(OwnerA, Vector{}), External()))
            == Error::IncompatibleRecord, "L06 quantity");
        check(ledger.RecordActual(MakeRecord(P, 0, Applied(OwnerA, 1.0), External())) == Error::InvalidValue,
            "L06 value type");
        check(ledger.RecordActual(MakeRecord(P, 0, External(), External())) == Error::InvalidRecord
            && ledger.RecordActual(MakeRecord(P, 0, Applied(OwnerA, Vector{}), Applied(OwnerA, Vector{})))
                == Error::InvalidRecord, "L06 endpoints");
    }

    // L07: 合力積がゼロでも、作用点ごとの純偶力を保持する。
    {
        const Producer producers[] = {MakeProducer(P), MakeProducer(L)};
        Ledger ledger(capacity);
        Begin(ledger, producers);
        const Vector points[] = {{1, 0, 0}, {-1, 0, 0}};
        const Vector impulses[] = {{0, 2, 0}, {0, -2, 0}};
        for (std::uint64_t i = 0; i < 2; ++i)
        {
            ledger.RecordActual(MakeRecord(P, i, Applied(OwnerA, impulses[i]), External()));
            ledger.RecordActual(MakeRecord(L, i, Applied(OwnerA,
                Conservation::ComputeAngularImpulse(points[i], {}, impulses[i])), External()));
        }
        Seal(ledger);
        check(IsValid(ledger.Find(P)->m_ExternalNet, Vector{}) && ledger.Find(P)->m_ExternalGross == 4.0
            && IsValid(ledger.Find(L)->m_ExternalNet, Vector{0, 0, 4}), "L07 couple");
        const auto evaluation = Conservation::EvaluateLedger(ledger, P, Observe(P, Vector{}, Phase::Before, 0),
            Observe(P, Vector{}, Phase::After, 1), 0.0, Tolerance);
        check(evaluation.m_Overall == Verdict::Pass && evaluation.m_Budget.m_Scale == 4.0, "L07 scale");
        check(Conservation::ComputeAngularImpulse({2, 0, 0}, {1, 0, 0}, {0, 2, 0}, {1, 0, 3}) == Vector{1, 0, 5},
            "L07 origin and pure couple");
    }

    // L08: 失敗したsubstepの予定量を加えず、適用済みの量を保持する。
    {
        const Producer heat[] = {MakeProducer(E, 3)};
        Ledger ledger(capacity);
        Begin(ledger, heat);
        ledger.RecordActual(MakeRecord(E, 0, Applied(OwnerA, 1.0), External(Kind::Source), 0));
        ledger.RecordActual(MakeRecord(E, 0, Applied(OwnerA, 2.0), External(Kind::Source), 1));
        auto failed = Unmeasured(OwnerA);
        failed.m_Intended = 4.0;
        ledger.RecordActual(MakeRecord(E, 0, failed, External(Kind::Source), 2));
        check(Seal(ledger, 4) == Error::InvalidCompletion && ledger.IsSealed() == false, "L08 completion");
        Seal(ledger, 2);
        const auto& result = *ledger.Find(E);
        check(result.m_Coverage == Coverage::Partial && result.m_Source.m_Validity == Validity::Missing
            && Near(result.m_Source.m_Value, 3.0) && Near(result.m_ExternalNet.m_Value, 3.0), "L08 partial");
        const auto evaluation = Conservation::EvaluateLedger(ledger, E, Observe(E, 0.0, Phase::Before, 0),
            Observe(E, 3.0, Phase::After, 1), 0.0, Tolerance);
        check(evaluation.m_Overall == Verdict::NotEvaluated
            && evaluation.m_Budget.m_Error == Conservation::BudgetError::IncompleteExchange, "L08 not evaluated");

        Ledger absent(capacity);
        Begin(absent, heat);
        check(absent.SealInterval({}) == Error::None && absent.Find(E)->m_Coverage == Coverage::Missing,
            "L08 missing producer");
        Ledger none(capacity);
        Begin(none, heat);
        Seal(none, 3);
        check(none.Find(E)->m_Coverage == Coverage::Complete && IsValid(none.Find(E)->m_ExternalNet, 0.0),
            "L08 reported zero");
    }

    // L09: 記録できなかった交換を隠さず、再利用後に古い値を残さない。
    {
        const double maximum = std::numeric_limits<double>::max();
        const double nan = std::numeric_limits<double>::quiet_NaN();
        Ledger small({1, 2, 1});
        Begin(small, energy);
        small.RecordActual(MakeRecord(E, 0, Applied(OwnerA, 1.0), External()));
        check(small.RecordActual(MakeRecord(E, 1, Applied(OwnerA, 1.0), External())) == Error::CapacityExceeded,
            "L09 capacity");
        Seal(small);
        check(small.Find(E)->m_Coverage == Coverage::Failed && small.Find(E)->m_Error == Error::CapacityExceeded
            && Near(small.Find(E)->m_ExternalNet.m_Value, 1.0), "L09 capacity result");
        // 確定済みの結果は、次の区間の開始に失敗しても変わらない。
        check(Begin(small, energy, 1) == Error::IdentifierReused && small.IsSealed()
            && Near(small.Find(E)->m_ExternalNet.m_Value, 1.0), "L09 reused interval");
        check(Begin(small, energy, 2) == Error::None && small.GetRecordCount() == 0
            && small.GetRejectedCount() == 0, "L09 reuse");
        small.RecordActual(MakeRecord(E, 0, Applied(OwnerA, 6.0), External(), 0, 2));
        small.Reset();
        check(small.Find(E) == nullptr && Begin(small, energy, 2) == Error::IdentifierReused
            && Begin(small, energy, std::numeric_limits<std::uint64_t>::max()) == Error::None, "L09 reset");
        Seal(small);
        check(IsValid(small.Find(E)->m_ExternalNet, 0.0) && small.FindOwner(OwnerA, E) == nullptr, "L09 no stale value");
        // 識別子が一周した場合は、epochを進めるまで開始できない。
        check(Begin(small, energy, 0) == Error::InvalidInterval && Begin(small, energy, 1) == Error::IdentifierReused,
            "L09 wrap");
        auto next = MakeInterval(1);
        next.m_Before.m_Epoch = 6;
        next.m_After.m_Epoch = 6;
        const Conservation::LedgerOwner owner{OwnerA, 1};
        check(small.BeginInterval(next, {&owner, 1}, energy) == Error::None, "L09 epoch");

        Ledger invalid(capacity);
        Begin(invalid, energy);
        check(invalid.RecordActual(MakeRecord(E, 0, Applied(OwnerA, nan), External())) == Error::InvalidValue,
            "L09 NaN");
        Seal(invalid);
        check(invalid.Find(E)->m_ExternalNet.m_Validity == Validity::NonFinite
            && invalid.Find(E)->m_Coverage == Coverage::Failed, "L09 NaN result");

        Ledger overflow(capacity);
        Begin(overflow, energy);
        overflow.RecordActual(MakeRecord(E, 0, Applied(OwnerA, maximum), External()));
        overflow.RecordActual(MakeRecord(E, 1, Applied(OwnerB, maximum), External()));
        overflow.RecordActual(MakeRecord(E, 2, Applied(OwnerB, -maximum), External()));
        Seal(overflow);
        check(overflow.Find(E)->m_ExternalNet.m_Validity == Validity::ArithmeticOverflow
            && overflow.Find(E)->m_Coverage == Coverage::Failed, "L09 overflow");

        // 記録順が違っても、桁差のある合計は同じ値になる。
        const double values[] = {1e12, 1.0, -1e12};
        bool isStable = true;
        for (const auto& order : {std::array{0, 1, 2}, std::array{2, 1, 0}, std::array{1, 2, 0}})
        {
            Ledger ordered(capacity);
            Begin(ordered, energy);
            for (const int index : order)
            {
                ordered.RecordActual(MakeRecord(E, static_cast<std::uint64_t>(index),
                    Applied(OwnerA, values[index]), External()));
            }
            Seal(ordered);
            isStable = isStable && ordered.Find(E)->m_ExternalNet.m_Value == Value{1.0};
        }
        check(isStable, "L09 deterministic order");
    }

    // L10: 全域の残差がゼロでも、内部交換の欠落を合格にしない。
    {
        Ledger ledger(capacity);
        Begin(ledger, momentum);
        ledger.RecordActual(MakeRecord(P, 0, Applied(OwnerA, Vector{0, 2, 0}), External(Kind::Source)));
        ledger.RecordActual(MakeRecord(P, 1, Applied(OwnerB, Vector{0, -1, 0}), External(Kind::Sink)));
        ledger.RecordActual(MakeRecord(P, 2, Applied(OwnerA, Vector{-3, 0, 0}), Unmeasured(OwnerB)));
        Seal(ledger);
        const auto evaluation = Conservation::EvaluateLedger(ledger, P, Observe(P, Vector{1, 0, 0}, Phase::Before, 0),
            Observe(P, Vector{1, 1, 0}, Phase::After, 1), 0.0, Tolerance);
        check(evaluation.m_Budget.m_Verdict == Verdict::Pass && Near(*evaluation.m_Budget.m_Residual, Vector{})
            && evaluation.m_Internal == Verdict::NotEvaluated && evaluation.m_InternalValidity == Validity::Missing
            && evaluation.m_Overall == Verdict::NotEvaluated, "L10 missing internal");

        Ledger scalar(capacity);
        Begin(scalar, energy);
        scalar.RecordActual(MakeRecord(E, 0, Applied(OwnerA, 5.0), External(Kind::Source)));
        scalar.RecordActual(MakeRecord(E, 1, Applied(OwnerB, -2.0), External(Kind::Sink)));
        Seal(scalar);
        const auto complete = Conservation::EvaluateLedger(scalar, E, Observe(E, 1.0, Phase::Before, 0),
            Observe(E, 4.0, Phase::After, 1), 0.0, Tolerance);
        check(IsValid(scalar.Find(E)->m_Source, 5.0) && IsValid(scalar.Find(E)->m_Sink, 2.0)
            && complete.m_Overall == Verdict::Pass, "L10 source and sink");
    }

    if (failures == 0)
    {
        std::cout << "Conservation Ledger self-tests passed (L01 through L10).\n";
    }
    return failures == 0;
}
}
