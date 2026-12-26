#include "Raven/Physics/Tests/FluidConservationSelfTests.h"

#include "Raven/Physics/Conservation/Diagnostics/ConservationTolerance.h"
#include "Raven/Physics/Fluid/FluidConservation.h"
#include "Raven/Physics/Fluid/SPHSolver.h"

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
using Error = FluidObservationError;

constexpr conservation::ConservationTolerance Tolerance{1e-6, 2e-5};
constexpr std::size_t Capacity = 64;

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

FluidParticle MakeParticle(float mass, math::Vec3 position, math::Vec3 velocity)
{
    FluidParticle particle;
    particle.Mass = mass;
    particle.Position = position;
    particle.Velocity = velocity;
    return particle;
}

std::vector<FluidParticle> MakePair()
{
    return {MakeParticle(1.0f, {0, 1, 0}, {1, 0, 0}), MakeParticle(2.0f, {2, 0, 0}, {0, 2, 0})};
}

FluidObservation Observe(const std::vector<FluidParticle>& particles, Vector origin = {},
    std::uint64_t membership = 1)
{
    conservation::ConservationCollector collector(Capacity);
    return ObserveFluidParticles({7, 1, membership, particles, {}}, MakeStamp(1, 0.0, origin), collector);
}

bool TestKnownPair()
{
    // L = (0,1,0)×(1,0,0) + (2,0,0)×(0,4,0)。原点を(1,0,0)へ移すと(1,0,0)×(1,4,0)だけ減る。
    const auto particles = MakePair();
    const auto base = Observe(particles);
    const auto shifted = Observe(particles, {1, 0, 0});
    return base.m_Error == Error::None && HasScalar(base.m_Snapshot, Quantity::Mass, 3.0)
        && HasVector(base.m_Snapshot, Quantity::LinearMomentum, {1, 4, 0})
        && HasVector(base.m_Snapshot, Quantity::AngularMomentum, {0, 0, 7})
        && HasVector(shifted.m_Snapshot, Quantity::AngularMomentum, {0, 0, 3})
        && HasEnergy(base.m_Snapshot, Term::Kinetic, 4.5)
        && base.m_Snapshot.FindEnergyTerm(Term::Potential)->m_Coverage == Coverage::Missing
        && base.m_Snapshot.Find(Quantity::ElectricCharge)->m_Coverage == Coverage::Missing;
}

bool TestSelection()
{
    const auto particles = MakePair();
    conservation::ConservationCollector collector(Capacity);
    const auto observe = [&](std::span<const std::uint32_t> indices, std::uint64_t owner = 7)
    {
        return ObserveFluidParticles({owner, 1, 1, particles, indices}, MakeStamp(), collector);
    };
    constexpr std::array<std::uint32_t, 1> second{1};
    constexpr std::array<std::uint32_t, 2> repeated{1, 1};
    constexpr std::array<std::uint32_t, 1> outside{2};
    const auto partial = observe(second);
    const auto duplicate = observe(repeated);
    conservation::ConservationCollector small(1);
    const auto exceeded = ObserveFluidParticles({7, 1, 1, particles, {}}, MakeStamp(), small);
    return HasScalar(partial.m_Snapshot, Quantity::Mass, 2.0)
        && HasVector(partial.m_Snapshot, Quantity::LinearMomentum, {0, 4, 0})
        && duplicate.m_Error == Error::InvalidSet
        && duplicate.m_Snapshot.Find(Quantity::Mass)->m_Coverage == Coverage::Failed
        && observe(outside).m_Error == Error::InvalidSet && observe(second, 0).m_Error == Error::InvalidSet
        && exceeded.m_Error == Error::InvalidSet
        && exceeded.m_Snapshot.GetError() == conservation::CollectionError::CapacityExceeded;
}

bool TestLifecycle()
{
    // 境界で反射しても質量は変わらず、運動量の変化が境界の仕事として隠されずに見える。
    SPHSettings settings;
    settings.Gravity = {};
    settings.BoundaryEnabled = true;
    settings.BoundaryRestitution = 1.0f;
    SPHSolver solver;
    solver.SetSettings(settings);
    std::vector<FluidParticle> particles{MakeParticle(2.0f, {1.5f, 0, 0}, {3, 0, 0})};
    const auto before = Observe(particles);
    solver.ResolveBoundary(particles);
    const auto after = Observe(particles);
    const bool isBoundaryVisible = HasVector(before.m_Snapshot, Quantity::LinearMomentum, {6, 0, 0})
        && HasVector(after.m_Snapshot, Quantity::LinearMomentum, {-6, 0, 0})
        && HasScalar(after.m_Snapshot, Quantity::Mass, 2.0) && HasEnergy(after.m_Snapshot, Term::Kinetic, 9.0);

    particles.push_back(MakeParticle(0.5f, {}, {}));
    const auto created = Observe(particles, {}, 2);
    particles.clear();
    const auto destroyed = Observe(particles, {}, 3);
    const auto invalid = [](FluidParticle particle)
    {
        return Observe({particle, MakeParticle(1.0f, {}, {})});
    };
    const auto negative = invalid(MakeParticle(-1.0f, {}, {}));
    const auto infinite = invalid(MakeParticle(std::numeric_limits<float>::infinity(), {}, {}));
    const auto badPosition = invalid(MakeParticle(1.0f, {std::numeric_limits<float>::quiet_NaN(), 0, 0}, {}));
    return isBoundaryVisible && HasScalar(created.m_Snapshot, Quantity::Mass, 2.5)
        && created.m_Snapshot.GetMembershipGeneration() == 2 && destroyed.m_Error == Error::None
        && HasScalar(destroyed.m_Snapshot, Quantity::Mass, 0.0)
        && destroyed.m_Snapshot.Find(Quantity::Energy)->m_Coverage == Coverage::Missing
        && negative.m_Error == Error::InvalidParticle
        && negative.m_Snapshot.Find(Quantity::Mass)->m_Coverage == Coverage::Failed
        && infinite.m_Error == Error::InvalidParticle && badPosition.m_Error == Error::InvalidParticle
        && badPosition.m_Snapshot.Find(Quantity::AngularMomentum)->m_Coverage == Coverage::Failed
        && HasScalar(badPosition.m_Snapshot, Quantity::Mass, 2.0);
}

bool HasBalancedPairForce(float viscosity)
{
    // 密度の異なる2粒子に内力だけを与える。圧力と粘性のどちらも、合力は0になる。
    SPHSettings settings;
    settings.Gravity = {};
    settings.Viscosity = viscosity;
    SPHSolver solver;
    solver.SetSettings(settings);
    std::vector<FluidParticle> particles{MakeParticle(0.01f, {}, {1, 0, 0}),
        MakeParticle(0.02f, {0.05f, 0, 0}, {-1, 0, 0})};
    particles[0].Density = 1000.0f;
    particles[0].Pressure = 200.0f;
    particles[1].Density = 1500.0f;
    particles[1].Pressure = 900.0f;
    solver.ComputeForces(particles);
    const double first = particles[0].Force.x;
    const double second = particles[1].Force.x;
    const auto before = Observe(particles);
    constexpr float step = 1e-3f;
    solver.Integrate(particles, step);
    const auto after = Observe(particles);
    if (before.m_Error != Error::None || after.m_Error != Error::None || first == 0.0 || second == 0.0)
    {
        return false;
    }
    const auto start = std::get<Vector>(before.m_Snapshot.Find(Quantity::LinearMomentum)->m_Value);
    const auto end = std::get<Vector>(after.m_Snapshot.Find(Quantity::LinearMomentum)->m_Value);
    const double change = end.m_X - start.m_X;
    std::cout << "[FluidConservation] viscosity=" << viscosity << " force0=" << first << " force1=" << second
        << " sum=" << first + second << " momentum_rate=" << change / step << '\n';
    // 力はfloatで求めるため、2粒子の力の差は最終桁の丸めだけになる。
    constexpr double relativeTolerance = 1e-6;
    const double allowed = relativeTolerance * std::abs(first);
    return std::abs(first + second) <= allowed && std::abs(change / step) <= allowed + relativeTolerance;
}

bool TestPairForce()
{
    return HasBalancedPairForce(0.0f) && HasBalancedPairForce(0.1f);
}
}

bool RunFluidConservationSelfTests()
{
    bool hasPassed = true;
    const auto check = [&](bool condition, const char* name)
    {
        if (condition == false)
        {
            std::cerr << "Fluid conservation self-test failed: " << name << '\n';
            hasPassed = false;
        }
    };
    check(TestKnownPair(), "D-FL01 known pair");
    check(TestSelection(), "D-FL02 selection");
    check(TestLifecycle(), "D-FL03 lifecycle and invalid input");
    check(TestPairForce(), "D-FL04 pair force");
    if (hasPassed)
    {
        std::cout << "Fluid conservation self-tests passed (D-FL01 through D-FL04).\n";
    }
    return hasPassed;
}
}
