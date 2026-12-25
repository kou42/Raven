#include "Raven/Physics/Electromagnetism/ElectromagneticConservation.h"

#include "Raven/Math/MathNumeric.h"

#include <algorithm>
#include <cmath>
#include <vector>

namespace Raven::ph
{
namespace
{
using Quantity = conservation::ConservedQuantity;
using Validity = conservation::ConservationValidity;
using Term = conservation::EnergyTerm;
using Error = ElectromagneticObservationError;

constexpr std::uint64_t ChargeDefinition = 1;
constexpr std::uint64_t YeeEnergyDefinition = 2;
constexpr double TimeTolerance = 1e-9;

struct ScalarResult
{
    double m_Value = 0.0;
    Validity m_Validity = Validity::InvalidInput;
};

ScalarResult EvaluateGridCharge(const GridChargeSource& source)
{
    if (source.m_Density.empty() || std::isfinite(source.m_CellVolume) == false || source.m_CellVolume <= 0.0)
    {
        return {};
    }
    const double charge = math::NeumaierSum(source.m_Density) * source.m_CellVolume;
    return {charge, std::isfinite(charge) ? Validity::Valid : Validity::NonFinite};
}
}

ElectromagneticObservation ObserveElectromagnetism(const ElectromagneticSelection& selection,
    const conservation::ConservationObservationStamp& stamp, conservation::ConservationCollector& collector)
{
    ElectromagneticObservation observation;
    const auto count = selection.m_PointCharges.size() + selection.m_GridCharges.size()
        + (selection.m_pField != nullptr ? 1 : 0);
    constexpr Quantity unsupported[] = {Quantity::LinearMomentum, Quantity::AngularMomentum};
    std::vector<conservation::ExpectedContribution> expected;
    std::vector<conservation::ConservationContribution> values;
    expected.reserve(count);
    values.reserve(count);
    const auto fail = [&](Error error)
    {
        if (observation.m_Error == Error::None)
        {
            observation.m_Error = error;
        }
    };
    const auto add = [&](const ElectromagneticSourceIdentity& identity, Quantity quantity, Term term,
        std::uint64_t definition, ScalarResult result)
    {
        conservation::ExpectedContribution source{{identity.m_OwnerId, identity.m_SourceId, quantity, term},
            identity.m_OwnerGeneration, identity.m_ExpectedGeneration, definition};
        expected.push_back(source);
        source.m_ProducerGeneration = identity.m_ObservedGeneration;
        values.push_back({source, stamp, result.m_Value, result.m_Validity});
    };

    for (const auto& source : selection.m_PointCharges)
    {
        const double charge = source.m_Charge.ChargeCoulombs;
        ScalarResult result{charge, std::isfinite(charge) ? Validity::Valid : Validity::NonFinite};
        if (source.m_Charge.IsEnabled == false)
        {
            result = {0.0, Validity::Missing};
        }
        if (result.m_Validity == Validity::NonFinite)
        {
            fail(Error::InvalidCharge);
        }
        add(source.m_Identity, Quantity::ElectricCharge, Term::Total, ChargeDefinition, result);
    }
    for (const auto& source : selection.m_GridCharges)
    {
        const auto result = EvaluateGridCharge(source);
        if (result.m_Validity != Validity::Valid)
        {
            fail(Error::InvalidCharge);
        }
        add(source.m_Identity, Quantity::ElectricCharge, Term::Total, ChargeDefinition, result);
    }
    if (selection.m_pField != nullptr)
    {
        const auto& source = *selection.m_pField;
        const double time = source.m_StartTimeSeconds + source.m_Field.GetTime();
        const double difference = std::abs(time - stamp.m_Context.m_TimeSeconds);
        ScalarResult result{0.0, Validity::Missing};
        // 補間や外挿で時刻を合わせず、別の時刻の場は集計しない。
        if (std::isfinite(source.m_TimeStep) == false || source.m_TimeStep <= 0.0 || std::isfinite(difference) == false
            || difference > TimeTolerance * std::max(1.0, std::abs(time)))
        {
            fail(Error::FieldTimeMismatch);
            result.m_Validity = Validity::IncompatibleContext;
        }
        else
        {
            observation.m_ElectricTimeSeconds = time;
            observation.m_MagneticTimeSeconds = time - 0.5 * source.m_TimeStep;
            const auto diagnostics = source.m_Field.GetPeriodicDiagnostics();
            if (diagnostics.has_value())
            {
                result = {diagnostics->m_Energy, Validity::Valid};
            }
            else
            {
                fail(Error::UnsupportedField);
            }
        }
        add(source.m_Identity, Quantity::Energy, Term::Field, YeeEnergyDefinition, result);
    }

    observation.m_Snapshot = collector.Collect({stamp, selection.m_MembershipGeneration, expected, {}, unsupported}, values);
    if (count == 0)
    {
        fail(Error::InvalidSelection);
    }
    if (observation.m_Snapshot.GetError() != conservation::CollectionError::None)
    {
        fail(Error::InvalidObservation);
    }
    return observation;
}
}
