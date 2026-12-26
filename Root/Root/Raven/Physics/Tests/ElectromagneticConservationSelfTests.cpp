#include "Raven/Physics/Tests/ElectromagneticConservationSelfTests.h"

#include "Raven/Physics/Conservation/Diagnostics/ConservationTolerance.h"
#include "Raven/Physics/Electromagnetism/CoulombForce.h"
#include "Raven/Physics/Electromagnetism/ElectricPotentialField.h"
#include "Raven/Physics/Electromagnetism/ElectromagneticConservation.h"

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
using Error = ElectromagneticObservationError;

constexpr conservation::ConservationTolerance Tolerance{1e-12, 1e-12};
constexpr std::size_t Capacity = 8;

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

bool HasScalar(const Snapshot& snapshot, Quantity quantity, double reference)
{
    const auto& result = *snapshot.Find(quantity);
    return result.m_Coverage == Coverage::Complete && Near(std::get<double>(result.m_Value), reference);
}

bool HasEnergy(const Snapshot& snapshot, Term term, double reference)
{
    const auto& result = *snapshot.FindEnergyTerm(term);
    return result.m_Coverage == Coverage::Complete && Near(std::get<double>(result.m_Value), reference)
        && snapshot.Find(Quantity::Energy)->m_Coverage == Coverage::Partial;
}

using GridGeometry = numerical::GridGeometry;

ElectromagneticObservation Observe(const ElectromagneticSelection& selection, double seconds = 0.0)
{
    conservation::ConservationCollector collector(Capacity);
    return ObserveElectromagnetism(selection, MakeStamp(1, seconds), collector);
}

bool TestPointCharges()
{
    const ElectricChargeComponent positive{2.0, true};
    const ElectricChargeComponent negative{-1.0, true};
    const ElectricChargeComponent disabled{5.0, false};
    const ElectricChargeComponent invalid{std::numeric_limits<double>::quiet_NaN(), true};
    const auto observe = [&](const ElectricChargeComponent& second)
    {
        const std::array sources{PointChargeSource{{7, 1, 1, 1, 1}, positive},
            PointChargeSource{{7, 1, 2, 1, 1}, second}};
        return Observe({1, sources, {}, nullptr});
    };
    const auto known = observe(negative);
    const auto partial = observe(disabled);
    return known.m_Error == Error::None && HasScalar(known.m_Snapshot, Quantity::ElectricCharge, 1.0)
        && known.m_Snapshot.Find(Quantity::LinearMomentum)->m_Coverage == Coverage::Unsupported
        && known.m_Snapshot.Find(Quantity::Energy)->m_Coverage == Coverage::Missing
        && partial.m_Snapshot.Find(Quantity::ElectricCharge)->m_Coverage == Coverage::Partial
        && observe(invalid).m_Error == Error::InvalidCharge
        && Observe({1, {}, {}, nullptr}).m_Error == Error::InvalidSelection;
}

bool TestGridCharges()
{
    const ElectricChargeComponent point{2.0, true};
    const std::array density{-4.0, 1.0};
    const auto observe = [&](std::uint64_t gridId, double volume, std::uint64_t observedGeneration = 1)
    {
        const PointChargeSource pointSource{{7, 1, 1, 1, 1}, point};
        const GridChargeSource gridSource{{8, 1, gridId, 1, observedGeneration}, density, volume};
        return Observe({1, {&pointSource, 1}, {&gridSource, 1}, nullptr});
    };
    const auto duplicate = observe(1, 0.5);
    return HasScalar(observe(2, 0.5).m_Snapshot, Quantity::ElectricCharge, 0.5)
        && duplicate.m_Error == Error::InvalidObservation
        && duplicate.m_Snapshot.Find(Quantity::ElectricCharge)->m_Coverage == Coverage::Failed
        && observe(2, 0.0).m_Error == Error::InvalidCharge && observe(2, 0.5, 2).m_Error == Error::InvalidObservation;
}

std::optional<YeeFDTD> MakeUniformField(YeeBoundary boundary)
{
    // 一様な周期場は回転が0なので、E=(3,0,0)、H=(0,0.5,0)のまま変化しない。
    const auto geometry = GridGeometry::Create({}, {0.5, 0.5, 0.5}, {4, 4, 4});
    YeeField electric;
    YeeField magnetic;
    for (std::size_t axis = 0; axis < 3; ++axis)
    {
        const auto gridAxis = static_cast<numerical::GridAxis>(axis);
        const auto edges = numerical::GridLayout::Create(*geometry, numerical::GridPlacement::EdgeCentered, gridAxis);
        const auto faces = numerical::GridLayout::Create(*geometry, numerical::GridPlacement::FaceCentered, gridAxis);
        electric[axis].assign(edges->GetSampleCount(), axis == 0 ? 3.0 : 0.0);
        magnetic[axis].assign(faces->GetSampleCount(), axis == 1 ? 0.5 : 0.0);
    }
    YeeBoundarySettings settings;
    settings.m_Axes.fill(boundary);
    return YeeFDTD::Create(*geometry, {2.0, 1.5}, settings, electric, magnetic);
}

bool TestYeeField()
{
    auto periodic = MakeUniformField(YeeBoundary::Periodic);
    auto conductor = MakeUniformField(YeeBoundary::PerfectConductor);
    if (periodic.has_value() == false || conductor.has_value() == false)
    {
        return false;
    }
    const double step = 0.5 * periodic->GetMaximumTimeStep();
    constexpr double start = 10.0;
    const auto observe = [&](const YeeFDTD& field, double seconds)
    {
        const YeeFieldSource source{{7, 1, 1, 1, 1}, field, start, step};
        return Observe({1, {}, {}, &source}, seconds);
    };
    // Step前は磁場の前後の値がそろわないため、エネルギーを確定できない。
    const auto initial = observe(*periodic, start);
    if (periodic->Step(step) == false || conductor->Step(step) == false)
    {
        return false;
    }
    const auto sampled = observe(*periodic, start + step);
    const auto delayed = observe(*periodic, start + 0.5 * step);
    const auto bounded = observe(*conductor, start + step);
    // u = εE²/2 + μH²/2、体積は8 m³。
    constexpr double energy = 8.0 * (0.5 * 2.0 * 9.0 + 0.5 * 1.5 * 0.25);
    return initial.m_Error == Error::UnsupportedField
        && initial.m_Snapshot.FindEnergyTerm(Term::Field)->m_Coverage == Coverage::Missing
        && sampled.m_Error == Error::None && HasEnergy(sampled.m_Snapshot, Term::Field, energy)
        && Near(*sampled.m_ElectricTimeSeconds, start + step) && Near(*sampled.m_MagneticTimeSeconds, start + 0.5 * step)
        && delayed.m_Error == Error::FieldTimeMismatch && delayed.m_ElectricTimeSeconds.has_value() == false
        && delayed.m_Snapshot.FindEnergyTerm(Term::Field)->m_Coverage != Coverage::Complete
        && bounded.m_Error == Error::UnsupportedField;
}

bool TestCoulombClampPotential()
{
    // 最小距離の内側、境界の外側近く、十分な外側のどれでも、力は電位の勾配に対応する。
    CoulombForceSettings settings;
    settings.CoulombConstant = 1.0;
    settings.MinimumDistance = 1.0f;
    const PointChargeElectricPotentialField potential({}, 1.0, settings);
    const auto matches = [&](float distance)
    {
        // 中心差分の誤差は相対で (offset / distance)^2 になる。
        constexpr float offset = 1.0f / 64.0f;
        constexpr double tolerance = 1e-3;
        const double gradient = (static_cast<double>(potential.Evaluate({distance + offset, 0, 0}))
            - potential.Evaluate({distance - offset, 0, 0})) / (2.0 * offset);
        const double force = ComputeCoulombForce({}, 1.0, {distance, 0, 0}, 1.0, settings).x;
        std::cout << "[ElectromagneticConservation] distance=" << distance << " force=" << force
            << " negative_gradient=" << -gradient << '\n';
        return std::isfinite(force) && std::abs(force + gradient) <= tolerance * force;
    };
    return matches(0.25f) && matches(0.75f) && matches(1.25f) && matches(4.0f);
}
}

bool RunElectromagneticConservationSelfTests()
{
    bool hasPassed = true;
    const auto check = [&](bool condition, const char* name)
    {
        if (condition == false)
        {
            std::cerr << "Electromagnetic conservation self-test failed: " << name << '\n';
            hasPassed = false;
        }
    };
    check(TestPointCharges(), "D-EM01 point charges");
    check(TestGridCharges(), "D-EM02 particle and grid charge overlap");
    check(TestYeeField(), "D-EM03 Yee field time");
    check(TestCoulombClampPotential(), "D-EM04 Coulomb clamp potential");
    if (hasPassed)
    {
        std::cout << "Electromagnetic conservation self-tests passed (D-EM01 through D-EM04).\n";
    }
    return hasPassed;
}
}
