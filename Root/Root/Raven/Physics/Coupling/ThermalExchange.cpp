#include "Raven/Physics/Coupling/ThermalExchange.h"

#include "Raven/Physics/Thermal/ThermalConservation.h"

#include <algorithm>
#include <array>
#include <cmath>

namespace Raven::ph
{
namespace
{
using Quantity = conservation::ConservedQuantity;
using Validity = conservation::ConservationValidity;
using Kind = conservation::EndpointKind;
using Status = conservation::EndpointStatus;
using Endpoint = conservation::ExchangeEndpoint;

// 温度と液相率はfloatで保持するため、2 ulp相当までは同じ熱量とみなす。格子の温度はdouble。
constexpr double BodyTolerance = 2.4e-7;
constexpr double GridTolerance = 1e-12;

// 1つの状態変化。熱量の合計が一致しない場合、境界ごとの内訳は分からない。
struct EnergyChange
{
    std::optional<double> m_Joules;
    std::size_t m_Contributions = 0;
    double m_ContributedJoules = 0.0;
    double m_Tolerance = 0.0;
};

std::optional<double> Attribute(const EnergyChange& change, double contribution)
{
    if (change.m_Joules.has_value() == false || change.m_Contributions == 1)
    {
        return change.m_Joules;
    }
    if (std::abs(change.m_ContributedJoules - *change.m_Joules) > change.m_Tolerance)
    {
        return std::nullopt;
    }
    return contribution;
}

Endpoint MakeOwner(std::uint64_t id, std::uint64_t generation, std::optional<double> actual, double intended)
{
    Endpoint endpoint{Kind::Owner, id, generation, Status::Missing, {}, {}};
    if (actual.has_value())
    {
        endpoint.m_Status = Status::Applied;
        endpoint.m_Actual = {*actual, Validity::Valid};
    }
    endpoint.m_Intended = intended;
    return endpoint;
}

Endpoint MakeExternal(Kind kind, std::uint64_t id)
{
    return {kind, id, 0, Status::Missing, {}, {}};
}

conservation::LedgerError RecordEnergy(const ExchangeTarget& target, std::size_t substep, std::size_t sequence,
    const Endpoint& first, const Endpoint& second)
{
    const auto& interval = target.m_Interval;
    return target.m_Ledger.RecordActual({{interval.m_Before.m_RunId, interval.m_Before.m_Epoch,
        interval.m_IntervalId, target.m_ProducerId, target.m_ExpectedStep, substep, sequence}, interval.m_Before,
        interval.m_After, Quantity::Energy, ThermalExchangeDefinition, first, second});
}

std::optional<double> ObserveBody(const ThermalBody& body, const ExchangeTarget& target,
    conservation::ConservationCollector& collector)
{
    // 相転移を含む熱量の定義を、状態量の観測と共有する。
    const ThermalBodySource source{{1, 1, 1, 1, 1}, body};
    const auto observation = ObserveThermalEnergy({1, 0.0, {}, {&source, 1}}, target.m_Interval.m_Before, collector);
    if (observation.m_Error != ThermalObservationError::None)
    {
        return std::nullopt;
    }
    return std::get<double>(observation.m_Snapshot.FindEnergyTerm(conservation::EnergyTerm::Thermal)->m_Value);
}

EnergyChange MeasureBody(const ThermalBodyExchangeLog& log, const ThermalBody* pBody, std::size_t substep,
    const ExchangeTarget& target, conservation::ConservationCollector& collector)
{
    EnergyChange change;
    // 記録はsubstepの順に並ぶため、対象の範囲だけを調べる。
    for (const auto& heat : std::ranges::equal_range(log.m_Heats.GetSamples(), substep, {}, &ThermalHeatSample::m_Substep))
    {
        if (heat.m_pBodyA == pBody || heat.m_pBodyB == pBody)
        {
            ++change.m_Contributions;
            change.m_ContributedJoules += heat.m_pBodyA == pBody ? heat.m_HeatToA : -heat.m_HeatToA;
        }
    }
    const auto states = std::ranges::equal_range(log.m_States.GetSamples(), substep, {}, &ThermalStateSample::m_Substep);
    const auto state = std::ranges::find(states, pBody, &ThermalStateSample::m_pBody);
    if (state == states.end())
    {
        return change;
    }
    const auto before = ObserveBody(state->m_Before, target, collector);
    const auto after = ObserveBody(state->m_After, target, collector);
    if (before.has_value() && after.has_value())
    {
        change.m_Joules = *after - *before;
        change.m_Tolerance = BodyTolerance * std::max(std::abs(*before), std::abs(*after));
    }
    return change;
}
}

ThermalBodyExchangeLog::ThermalBodyExchangeLog(std::size_t heatCapacity, std::size_t stateCapacity)
    : m_Heats(heatCapacity)
    , m_States(stateCapacity)
{
}

void ThermalBodyExchangeLog::BeginStep()
{
    m_Heats.BeginStep();
    m_States.BeginStep();
    m_Substeps = 1;
}

void ThermalBodyExchangeLog::CompleteStep(std::size_t substeps)
{
    m_Substeps = std::max<std::size_t>(substeps, 1);
    m_Heats.CompleteStep();
    m_States.CompleteStep();
}

ExchangeReport RecordThermalBodyExchange(const ThermalBodyExchangeLog& log,
    std::span<const ThermalBodyExchangeOwner> bodies, const ExchangeTarget& target)
{
    ExchangeReport report = BeginExchangeReport(log.m_Heats, target);
    if (report.m_Error == ExchangeReportError::None)
    {
        report = BeginExchangeReport(log.m_States, target);
    }
    if (report.m_Error != ExchangeReportError::None)
    {
        return report;
    }

    conservation::ConservationCollector collector(1);
    const auto makeEndpoint = [&](const ThermalBody* pBody, const ThermalHeatSample& sample, double heat)
    {
        const auto owner = std::ranges::find(bodies, pBody, &ThermalBodyExchangeOwner::m_pBody);
        if (pBody == nullptr || owner == bodies.end())
        {
            return MakeExternal(Kind::Reservoir, target.m_ReservoirId);
        }
        const auto change = MeasureBody(log, pBody, sample.m_Substep, target, collector);
        return MakeOwner(owner->m_OwnerId, owner->m_OwnerGeneration, Attribute(change, heat), heat);
    };
    const auto heats = log.m_Heats.GetSamples();
    for (std::size_t i = 0; i < heats.size(); ++i)
    {
        const auto& sample = heats[i];
        const auto first = makeEndpoint(sample.m_pBodyA, sample, sample.m_HeatToA);
        const auto second = makeEndpoint(sample.m_pBodyB, sample, -sample.m_HeatToA);
        if (first.m_Kind != Kind::Owner && second.m_Kind != Kind::Owner)
        {
            continue;
        }
        if (RecordEnergy(target, sample.m_Substep, i, first, second) != conservation::LedgerError::None)
        {
            report.m_Error = ExchangeReportError::LedgerRejected;
            return report;
        }
        ++report.m_Records;
    }
    report.m_Completion.m_CompletedSubsteps = log.m_Substeps;
    return report;
}

ExchangeReport RecordGridThermalExchange(const GridThermalExchangeLog& log,
    const conservation::LedgerOwner& owner, const ExchangeTarget& target)
{
    ExchangeReport report = BeginExchangeReport(log, target);
    if (report.m_Error != ExchangeReportError::None)
    {
        return report;
    }

    struct HeatSource
    {
        double m_Supplied = 0.0;
        double m_Accepted = 0.0;
    };
    const auto samples = log.GetSamples();
    for (std::size_t substep = 0; substep < samples.size(); ++substep)
    {
        const auto& sample = samples[substep];
        const std::array sources{HeatSource{sample.m_JouleSupplied, sample.m_JouleAccepted},
            HeatSource{sample.m_Combustion, sample.m_Combustion},
            HeatSource{sample.m_ParticleSupplied, sample.m_ParticleAccepted}};
        EnergyChange change{sample.m_EnergyAfter - sample.m_EnergyBefore, 0, 0.0,
            GridTolerance * std::max(std::abs(sample.m_EnergyBefore), std::abs(sample.m_EnergyAfter))};
        for (const auto& source : sources)
        {
            change.m_Contributions += source.m_Accepted != 0.0 ? 1 : 0;
            change.m_ContributedJoules += source.m_Accepted;
        }
        for (std::size_t i = 0; i < sources.size(); ++i)
        {
            const auto& source = sources[i];
            if (source.m_Supplied == 0.0)
            {
                continue;
            }
            // 供給量のうち格子へ入らなかった分は、受け取った量との差として残る。
            const auto actual = source.m_Accepted == 0.0 ? std::optional(0.0) : Attribute(change, source.m_Accepted);
            if (RecordEnergy(target, substep, i, MakeOwner(owner.m_OwnerId, owner.m_Generation, actual, source.m_Supplied),
                MakeExternal(Kind::Source, target.m_ReservoirId)) != conservation::LedgerError::None)
            {
                report.m_Error = ExchangeReportError::LedgerRejected;
                return report;
            }
            ++report.m_Records;
        }
    }
    report.m_Completion.m_CompletedSubsteps = samples.size();
    return report;
}
}
