#include "Raven/Physics/Thermal/ThermalConservation.h"

#include "Raven/Math/MathNumeric.h"

#include <algorithm>
#include <bit>
#include <cmath>
#include <vector>

namespace Raven::ph
{
namespace
{
using Quantity = conservation::ConservedQuantity;
using Validity = conservation::ConservationValidity;
using Error = ThermalObservationError;

constexpr double CapacityTolerance = 1e-9;
constexpr double PhaseTolerance = 1e-6;

struct EnergyResult
{
    double m_Joules = 0.0;
    Validity m_Validity = Validity::InvalidInput;
};

bool IsPositive(double value)
{
    return std::isfinite(value) && value > 0.0;
}

// 基準温度が違う熱量を比較できないように、温度の表現を定義IDへ含める。
// 基準温度は0以上なので、最上位bitを立てた値が0になることはない。
std::uint64_t MakeDefinition(double referenceKelvin)
{
    return std::bit_cast<std::uint64_t>(referenceKelvin + 0.0) | (std::uint64_t{1} << 63);
}

EnergyResult EvaluateGrid(const ThermalGridSource& source, double referenceKelvin)
{
    const auto temperatures = source.m_Field.GetTemperatures();
    const auto& spacing = source.m_Field.GetGrid().Spacing;
    const double capacity = static_cast<double>(spacing.x) * spacing.y * spacing.z * source.m_VolumetricHeatCapacity;
    if (temperatures.empty() || IsPositive(capacity) == false)
    {
        return {};
    }
    // 既存の総熱量は0 K基準。別に計算した値と照合し、熱容量の取り違えを検出する。
    const double absolute = math::NeumaierSum(temperatures) * capacity;
    const double total = source.m_Field.GetTotalEnergy();
    if (std::isfinite(absolute) == false || std::isfinite(total) == false)
    {
        return {0.0, Validity::NonFinite};
    }
    if (std::abs(absolute - total) > CapacityTolerance * std::max(std::abs(absolute), std::abs(total)))
    {
        return {};
    }

    std::vector<double> differences(temperatures.size());
    std::transform(temperatures.begin(), temperatures.end(), differences.begin(), [&](double temperature)
    {
        return temperature - referenceKelvin;
    });
    std::vector<bool> isCovered(temperatures.size());
    for (const auto cell : source.m_CoveredCells)
    {
        if (cell >= differences.size() || isCovered[cell])
        {
            return {};
        }
        isCovered[cell] = true;
        differences[cell] = 0.0;
    }
    return {math::NeumaierSum<double>(differences) * capacity, Validity::Valid};
}

EnergyResult EvaluateBody(const ThermalBody& body, double referenceKelvin)
{
    const double mass = body.Mass;
    const double solid = mass * body.Material.SpecificHeatCapacity;
    const double temperature = body.Temperature;
    if (std::isfinite(mass) == false || std::isfinite(solid) == false || std::isfinite(temperature) == false
        || std::isfinite(body.LatentHeatOfFusion) == false || std::isfinite(body.MeltFraction) == false)
    {
        return {0.0, Validity::NonFinite};
    }
    if (mass <= 0.0 || solid <= 0.0 || temperature < 0.0)
    {
        return {};
    }
    // ApplyHeatと同じく、潜熱がなければ相に関係なく固相の熱容量を使う。
    if (body.LatentHeatOfFusion <= 0.0f)
    {
        return {solid * (temperature - referenceKelvin), Validity::Valid};
    }

    const double transition = body.PhaseChangeTemperature;
    const double liquid = mass * body.LiquidSpecificHeatCapacity;
    const double latent = mass * body.LatentHeatOfFusion;
    const double fraction = body.MeltFraction;
    if (IsPositive(transition) == false || IsPositive(liquid) == false || fraction < 0.0 || fraction > 1.0)
    {
        return {};
    }
    // 融点以外で固相と液相が混在する状態は、熱量を一意に決められない。
    const double difference = temperature - transition;
    const bool isAtTransition = std::abs(difference) <= PhaseTolerance * transition;
    if (isAtTransition == false && ((difference > 0.0 && fraction < 1.0) || (difference < 0.0 && fraction > 0.0)))
    {
        return {};
    }
    // 固相の融点を0 Jとした熱量。基準状態は、融点以下なら固相、上なら液相とする。
    const double current = latent * fraction + (fraction >= 1.0 ? liquid : solid) * difference;
    const double reference = referenceKelvin <= transition ? solid * (referenceKelvin - transition)
        : latent + liquid * (referenceKelvin - transition);
    return {current - reference, Validity::Valid};
}
}

ThermalObservation ObserveThermalEnergy(const ThermalSelection& selection,
    const conservation::ConservationObservationStamp& stamp, conservation::ConservationCollector& collector)
{
    ThermalObservation observation;
    if (std::isfinite(selection.m_ReferenceKelvin) == false || selection.m_ReferenceKelvin < 0.0
        || (selection.m_Grids.empty() && selection.m_Bodies.empty()))
    {
        observation.m_Snapshot = collector.Collect({stamp, selection.m_MembershipGeneration, {}, {}, {}}, {});
        observation.m_Error = Error::InvalidSelection;
        return observation;
    }

    const auto count = selection.m_Grids.size() + selection.m_Bodies.size();
    const auto definition = MakeDefinition(selection.m_ReferenceKelvin);
    std::vector<conservation::ExpectedContribution> expected;
    std::vector<conservation::ConservationContribution> values;
    expected.reserve(count);
    values.reserve(count);
    const auto add = [&](const ThermalSourceIdentity& identity, EnergyResult energy, Error error)
    {
        conservation::ExpectedContribution source{{identity.m_OwnerId, identity.m_BodyId, Quantity::Energy,
            conservation::EnergyTerm::Thermal}, identity.m_OwnerGeneration, identity.m_ExpectedGeneration, definition};
        expected.push_back(source);
        source.m_ProducerGeneration = identity.m_ObservedGeneration;
        values.push_back({source, stamp, energy.m_Joules, energy.m_Validity});
        if (energy.m_Validity != Validity::Valid && observation.m_Error == Error::None)
        {
            observation.m_Error = error;
        }
    };
    for (const auto& source : selection.m_Grids)
    {
        add(source.m_Identity, EvaluateGrid(source, selection.m_ReferenceKelvin), Error::InvalidGrid);
    }
    for (const auto& source : selection.m_Bodies)
    {
        add(source.m_Identity, EvaluateBody(source.m_Body, selection.m_ReferenceKelvin), Error::InvalidBody);
    }
    observation.m_Snapshot = collector.Collect({stamp, selection.m_MembershipGeneration, expected, {}, {}}, values);
    if (observation.m_Error == Error::None
        && observation.m_Snapshot.GetError() != conservation::CollectionError::None)
    {
        observation.m_Error = Error::InvalidObservation;
    }
    return observation;
}
}
