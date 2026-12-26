#include "Raven/Physics/Tests/AstroConservationSelfTests.h"

#include "Raven/Physics/Astro/AstroConservation.h"
#include "Raven/Physics/Astro/Gravity/BarnesHutGravitySolver.h"
#include "Raven/Physics/Astro/Gravity/DirectGravitySolver.h"
#include "Raven/Physics/Conservation/Diagnostics/ConservationTolerance.h"

#include <array>
#include <cmath>
#include <iostream>
#include <limits>
#include <vector>

namespace Raven::ph::tests
{
namespace
{
using Quantity = conservation::ConservedQuantity;
using Vector = conservation::ConservationVector3;
using Coverage = conservation::Coverage;
using Term = conservation::EnergyTerm;
using Snapshot = conservation::ConservationSnapshot;
using Stamp = conservation::ConservationObservationStamp;
using Error = AstroObservationError;

constexpr conservation::ConservationTolerance Tolerance{1e-12, 1e-12};
constexpr std::size_t Capacity = 64;
constexpr GravitySolverSettings Settings{2.0, 0.5};

bool Near(double actual, double reference)
{
    return std::isfinite(actual)
        && std::abs(actual - reference) <= Tolerance.m_Absolute + Tolerance.m_Relative * std::abs(reference);
}

bool Near(Vector actual, Vector reference)
{
    return Near(actual.m_X, reference.m_X) && Near(actual.m_Y, reference.m_Y) && Near(actual.m_Z, reference.m_Z);
}

Stamp MakeStamp(std::uint64_t generation = 1, double seconds = 0.0, Vector origin = {})
{
    Stamp stamp;
    stamp.m_Context.m_Scope = {1, 2, conservation::ConservationBoundary::Open};
    stamp.m_Context.m_FrameId = 3;
    stamp.m_Context.m_Tick = generation;
    stamp.m_Context.m_TimeSeconds = seconds;
    stamp.m_Context.m_AngularMomentumOrigin = origin;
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

bool HasVector(const Snapshot& snapshot, Quantity quantity, Vector reference)
{
    const auto& result = *snapshot.Find(quantity);
    return result.m_Coverage == Coverage::Complete && Near(std::get<Vector>(result.m_Value), reference);
}

bool HasEnergy(const Snapshot& snapshot, Term term, double reference)
{
    const auto& result = *snapshot.FindEnergyTerm(term);
    return result.m_Coverage == Coverage::Complete && Near(std::get<double>(result.m_Value), reference)
        && snapshot.Find(Quantity::Energy)->m_Coverage == Coverage::Partial;
}

std::vector<AstroBodyState> MakePair(double distance = 4.0)
{
    return {{{1, 1}, {0, 0, 0}, {0, -2, 0}, 3.0}, {{2, 1}, {distance, 0, 0}, {0, 1, 0}, 5.0}};
}

AstroObservation Observe(const std::vector<AstroBodyState>& bodies, Vector origin = {},
    std::span<const EntityHandle> counted = {}, std::uint64_t observedGeneration = 1,
    AstroForceModel model = AstroForceModel::Direct)
{
    conservation::ConservationCollector collector(Capacity);
    return ObserveAstroBodies({7, 1, 1, 1, observedGeneration, bodies, Settings, model, counted},
        MakeStamp(1, 0.0, origin), collector);
}

bool TestKnownPair()
{
    // K = 3*4/2 + 5/2、U = -2*3*5/4。
    const auto result = Observe(MakePair());
    return result.m_Error == Error::None && result.m_ClampedPairs == 0 && result.m_UndefinedPairs == 0
        && HasScalar(result.m_Snapshot, Quantity::Mass, 8.0) && HasEnergy(result.m_Snapshot, Term::Kinetic, 8.5)
        && HasEnergy(result.m_Snapshot, Term::Potential, -7.5);
}

bool TestMomentumOrigin()
{
    const auto base = Observe(MakePair());
    const auto shifted = Observe(MakePair(), {1, 2, 0});
    return HasVector(base.m_Snapshot, Quantity::LinearMomentum, {0, -1, 0})
        && HasVector(base.m_Snapshot, Quantity::AngularMomentum, {0, 0, 20})
        && HasVector(shifted.m_Snapshot, Quantity::AngularMomentum, {0, 0, 21});
}

bool TestOwnership()
{
    constexpr std::array<EntityHandle, 1> rigid{EntityHandle{2, 1}};
    constexpr std::array<EntityHandle, 1> replaced{EntityHandle{2, 2}};
    const auto rejected = Observe(MakePair(), {}, rigid);
    auto repeated = MakePair();
    repeated[1].Entity = repeated[0].Entity;
    auto invalid = MakePair();
    invalid[1].Mass = 0.0;
    auto infinite = MakePair();
    infinite[1].Velocity.x = std::numeric_limits<double>::infinity();
    return rejected.m_Error == Error::AlreadyCounted
        && rejected.m_Snapshot.Find(Quantity::Mass)->m_Coverage == Coverage::Missing
        && Observe(MakePair(), {}, replaced).m_Error == Error::None
        && Observe(repeated).m_Error == Error::InvalidObservation && Observe(invalid).m_Error == Error::InvalidBody
        && Observe(infinite).m_Error == Error::InvalidBody && Observe({}).m_Error == Error::InvalidSet;
}

bool TestApproximationRecord()
{
    // 最小距離0.5の内側では U = -G m1 m2 (2/a - r/a^2)。r = 0.25で -30 × 3。
    constexpr double clampedPotential = -90.0;
    constexpr double distanceChange = 0.125;
    const auto clamped = Observe(MakePair(0.25));
    auto oneWay = MakePair();
    oneWay[0].ReceiveGravity = false;
    const auto undefined = Observe(oneWay);
    const auto stale = Observe(MakePair(), {}, {}, 2);
    const auto approximate = Observe(MakePair(), {}, {}, 1, AstroForceModel::BarnesHut);
    std::vector<AstroVector3> forces;
    DirectGravitySolver{}.ComputeForces(MakePair(0.25), Settings, forces);
    if (forces.size() != 2)
    {
        return false;
    }
    const auto readPotential = [](const AstroObservation& observation)
    {
        return std::get<double>(observation.m_Snapshot.FindEnergyTerm(Term::Potential)->m_Value);
    };
    const double potentialChange = readPotential(Observe(MakePair(0.25 + distanceChange))) - readPotential(clamped);
    std::cout << "[AstroConservation] clamped_force=" << forces[0].Length()
        << " potential_change=" << potentialChange << '\n';

    // 近似力の総和と、Direct法の総和を記録する。近似が働いたことだけを確認し、作用反作用の成立は判定しない。
    const std::vector<AstroBodyState> cluster{{{1, 1}, {-9, 0, 0}, {}, 1.0}, {{2, 1}, {8, 7, 7}, {}, 2.0},
        {{3, 1}, {9, 8, 7}, {}, 3.0}, {{4, 1}, {7, 9, 8}, {}, 4.0}};
    BarnesHutGravitySolver barnesHut;
    barnesHut.SetTheta(1.0);
    const DirectGravitySolver direct;
    const auto sum = [&](const GravitySolver& solver)
    {
        std::vector<AstroVector3> result;
        solver.ComputeForces(cluster, Settings, result);
        AstroVector3 total;
        for (const auto& force : result)
        {
            total += force;
        }
        return total.Length();
    };
    const double approximateSum = sum(barnesHut);
    const double directSum = sum(direct);
    std::cout << "[AstroConservation] net_force barnes_hut=" << approximateSum << " direct=" << directSum << '\n';
    return clamped.m_ClampedPairs == 1 && HasEnergy(clamped.m_Snapshot, Term::Potential, clampedPotential)
        && Near(potentialChange / distanceChange, forces[0].Length())
        && undefined.m_UndefinedPairs == 1
        && undefined.m_Snapshot.FindEnergyTerm(Term::Potential)->m_Coverage == Coverage::Missing
        && HasEnergy(undefined.m_Snapshot, Term::Kinetic, 8.5) && stale.m_Error == Error::InvalidObservation
        && stale.m_Snapshot.GetError() == conservation::CollectionError::Incompatible
        && approximate.m_IsForceApproximate && std::isfinite(directSum) && std::isfinite(approximateSum)
        && approximateSum > 1e3 * directSum;
}
}

bool RunAstroConservationSelfTests()
{
    bool hasPassed = true;
    const auto check = [&](bool condition, const char* name)
    {
        if (condition == false)
        {
            std::cerr << "Astro conservation self-test failed: " << name << '\n';
            hasPassed = false;
        }
    };
    check(TestKnownPair(), "D-AS01 known pair potential");
    check(TestMomentumOrigin(), "D-AS02 momentum origin");
    check(TestOwnership(), "D-AS03 ownership");
    check(TestApproximationRecord(), "D-AS04 approximation and time");
    if (hasPassed)
    {
        std::cout << "Astro conservation self-tests passed (D-AS01 through D-AS04).\n";
    }
    return hasPassed;
}
}
