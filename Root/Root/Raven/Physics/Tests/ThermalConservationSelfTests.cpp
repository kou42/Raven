#include "Raven/Physics/Tests/ThermalConservationSelfTests.h"

#include "Raven/Physics/Conservation/Diagnostics/ConservationTolerance.h"
#include "Raven/Physics/Thermal/ThermalConservation.h"

#include <array>
#include <cmath>
#include <iostream>
#include <limits>
#include <optional>
#include <vector>

namespace Raven::ph::tests
{
namespace
{
using Quantity = conservation::ConservedQuantity;
using Coverage = conservation::Coverage;
using Term = conservation::EnergyTerm;
using Snapshot = conservation::ConservationSnapshot;
using Stamp = conservation::ConservationObservationStamp;
using Error = ThermalObservationError;

constexpr conservation::ConservationTolerance Tolerance{1e-6, 2e-5};
constexpr std::size_t Capacity = 8;
constexpr double ReferenceKelvin = 300.0;

bool Near(double actual, double reference)
{
    return std::isfinite(actual)
        && std::abs(actual - reference) <= Tolerance.m_Absolute + Tolerance.m_Relative * std::abs(reference);
}

Stamp MakeStamp(std::uint64_t generation = 1, double seconds = 0.0)
{
    Stamp stamp;
    stamp.m_Context.m_Scope = {1, 2, conservation::ConservationBoundary::Open};
    stamp.m_Context.m_FrameId = 3;
    stamp.m_Context.m_Tick = generation;
    stamp.m_Context.m_TimeSeconds = seconds;
    stamp.m_RunId = 4;
    stamp.m_Epoch = 5;
    stamp.m_StateGeneration = generation;
    return stamp;
}

bool HasEnergy(const Snapshot& snapshot, Term term, double reference)
{
    const auto& result = *snapshot.FindEnergyTerm(term);
    return result.m_Coverage == Coverage::Complete && Near(std::get<double>(result.m_Value), reference)
        && snapshot.Find(Quantity::Energy)->m_Coverage == Coverage::Partial;
}

ThermalBody MakeBody(float temperature)
{
    ThermalBody body;
    body.Mass = 2.0f;
    body.Material.SpecificHeatCapacity = 500.0f;
    body.Temperature = temperature;
    return body;
}

ThermalObservation Observe(std::span<const ThermalGridSource> grids, std::span<const ThermalBodySource> bodies,
    double reference = ReferenceKelvin)
{
    conservation::ConservationCollector collector(Capacity);
    return ObserveThermalEnergy({1, reference, grids, bodies}, MakeStamp(), collector);
}

ThermalObservation ObserveBody(const ThermalBody& body, double reference = ReferenceKelvin,
    std::uint64_t observedGeneration = 1)
{
    const ThermalBodySource source{{7, 1, 1, 1, observedGeneration}, body};
    return Observe({}, {&source, 1}, reference);
}

bool TestSensibleHeat()
{
    auto body = MakeBody(303.0f);
    const auto known = ObserveBody(body);
    const auto shifted = ObserveBody(body, 301.0);
    body.ApplyHeat(1000.0f);
    const auto heated = ObserveBody(body);
    return known.m_Error == Error::None && HasEnergy(known.m_Snapshot, Term::Thermal, 3000.0)
        && HasEnergy(shifted.m_Snapshot, Term::Thermal, 2000.0)
        && known.m_Snapshot.Find(Quantity::Energy)->m_DefinitionId
            != shifted.m_Snapshot.Find(Quantity::Energy)->m_DefinitionId
        && HasEnergy(heated.m_Snapshot, Term::Thermal, 4000.0)
        && ObserveBody(body, -1.0).m_Error == Error::InvalidSelection && Observe({}, {}).m_Error == Error::InvalidSelection;
}

bool TestLatentHeat()
{
    // 融点310 K、潜熱100 J/kg、液相比熱1000 J/(kg K)。
    auto body = MakeBody(300.0f);
    body.PhaseChangeTemperature = 310.0f;
    body.LatentHeatOfFusion = 100.0f;
    body.LiquidSpecificHeatCapacity = 1000.0f;
    body.ApplyHeat(10100.0f);
    const bool isMelting = body.MeltFraction > 0.4f && body.MeltFraction < 0.6f
        && HasEnergy(ObserveBody(body).m_Snapshot, Term::Thermal, 10100.0);
    body.ApplyHeat(4100.0f);
    const bool isLiquid = body.MeltFraction == 1.0f && HasEnergy(ObserveBody(body).m_Snapshot, Term::Thermal, 14200.0)
        && HasEnergy(ObserveBody(body, 311.0).m_Snapshot, Term::Thermal, 2000.0);
    body.MeltFraction = 0.5f;
    return isMelting && isLiquid && ObserveBody(body).m_Error == Error::InvalidBody;
}

bool TestGridAndBody()
{
    constexpr double capacity = 1000.0;
    // 体積0.125 m³のセルが4個。熱容量は1セルあたり125 J/K。
    const DenseSDFGrid grid{{}, {0.5f, 0.5f, 0.5f}, {4, 1, 1}};
    const std::array temperatures{301.0, 302.0, 303.0, 304.0};
    const auto field = GridTemperatureField::Create(grid, capacity, 0.0, temperatures);
    if (field.has_value() == false)
    {
        return false;
    }
    const auto body = MakeBody(303.0f);
    const auto observe = [&](std::uint64_t bodyId, double heatCapacity, std::span<const std::size_t> covered)
    {
        const ThermalGridSource gridSource{{7, 1, 1, 1, 1}, *field, heatCapacity, covered};
        const ThermalBodySource bodySource{{8, 1, bodyId, 1, 1}, body};
        return Observe({&gridSource, 1}, {&bodySource, 1});
    };
    constexpr std::array<std::size_t, 1> covered{3};
    constexpr std::array<std::size_t, 2> repeated{3, 3};
    constexpr std::array<std::size_t, 1> outside{4};
    return HasEnergy(observe(2, capacity, {}).m_Snapshot, Term::Thermal, 4250.0)
        && HasEnergy(observe(2, capacity, covered).m_Snapshot, Term::Thermal, 3750.0)
        && observe(1, capacity, {}).m_Error == Error::InvalidObservation
        && observe(1, capacity, {}).m_Snapshot.FindEnergyTerm(Term::Thermal)->m_Coverage == Coverage::Failed
        && observe(2, 2.0 * capacity, {}).m_Error == Error::InvalidGrid
        && observe(2, capacity, repeated).m_Error == Error::InvalidGrid
        && observe(2, capacity, outside).m_Error == Error::InvalidGrid;
}

bool TestGenerations()
{
    const auto body = MakeBody(303.0f);
    const auto stale = ObserveBody(body, ReferenceKelvin, 2);
    // 発熱前の温度と発熱後の温度を同じ世代として混ぜると、Joule熱を二重または欠落させる。
    const auto heated = MakeBody(304.0f);
    const std::array sources{ThermalBodySource{{7, 1, 1, 2, 2}, heated}, ThermalBodySource{{7, 1, 2, 2, 1}, body}};
    const auto mixed = Observe({}, sources);
    return stale.m_Error == Error::InvalidObservation
        && stale.m_Snapshot.GetError() == conservation::CollectionError::Incompatible
        && mixed.m_Error == Error::InvalidObservation
        && mixed.m_Snapshot.FindEnergyTerm(Term::Thermal)->m_Coverage == Coverage::Failed
        && ObserveBody(MakeBody(std::numeric_limits<float>::quiet_NaN())).m_Error == Error::InvalidBody;
}
}

bool RunThermalConservationSelfTests()
{
    bool hasPassed = true;
    const auto check = [&](bool condition, const char* name)
    {
        if (condition == false)
        {
            std::cerr << "Thermal conservation self-test failed: " << name << '\n';
            hasPassed = false;
        }
    };
    check(TestSensibleHeat(), "D-TH01 sensible heat and reference");
    check(TestLatentHeat(), "D-TH02 latent heat");
    check(TestGridAndBody(), "D-TH03 grid and body overlap");
    check(TestGenerations(), "D-TH04 generations");
    if (hasPassed)
    {
        std::cout << "Thermal conservation self-tests passed (D-TH01 through D-TH04).\n";
    }
    return hasPassed;
}
}
