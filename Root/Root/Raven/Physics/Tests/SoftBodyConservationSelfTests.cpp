#include "Raven/Physics/Tests/SoftBodyConservationSelfTests.h"

#include "Raven/Physics/Conservation/Diagnostics/ConservationTolerance.h"
#include "Raven/Physics/SoftBody/SoftBodyConservation.h"
#include "Raven/Physics/SoftBody/SoftBodySolver.h"

#include <array>
#include <cmath>
#include <iostream>
#include <limits>
#include <numbers>
#include <optional>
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
using Error = SoftBodyObservationError;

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

using Masses = std::array<std::optional<double>, 3>;
constexpr Masses KnownMasses{1.0, 2.0, 4.0};

// 3番目は固定粒子。物理質量は4 kgだが、逆質量は0。
std::vector<SoftBodyParticle> MakeParticles()
{
    return {{{1, 0, 0}, {}, {0, 1, 0}, 1.0f}, {{0, 1, 0}, {}, {1, 0, 0}, 0.5f}, {{0, 0, 1}, {}, {}, 0.0f}};
}

SoftBodyObservation Observe(const std::vector<SoftBodyParticle>& particles,
    std::span<const std::optional<double>> masses, const SoftBodyFrame& frame = {}, Vector origin = {},
    std::uint64_t owner = 7)
{
    conservation::ConservationCollector collector(Capacity);
    return ObserveSoftBodyParticles({owner, 1, 1, particles, masses, frame}, MakeStamp(1, 0.0, origin), collector);
}

bool TestKnownParticles()
{
    // L = (1,0,0)×(0,1,0) + (0,1,0)×(2,0,0) = (0,0,-1)。
    const auto result = Observe(MakeParticles(), KnownMasses);
    const auto shifted = Observe(MakeParticles(), KnownMasses, {}, {1, 0, 0});
    return result.m_Error == Error::None && HasScalar(result.m_Snapshot, Quantity::Mass, 7.0)
        && HasVector(result.m_Snapshot, Quantity::LinearMomentum, {2, 1, 0})
        && HasVector(result.m_Snapshot, Quantity::AngularMomentum, {0, 0, -1})
        && HasVector(shifted.m_Snapshot, Quantity::AngularMomentum, {0, 0, -2})
        && HasEnergy(result.m_Snapshot, Term::Kinetic, 1.5);
}

bool TestFixedMass()
{
    auto masses = KnownMasses;
    masses[2].reset();
    const auto missing = Observe(MakeParticles(), masses);
    const auto none = Observe(MakeParticles(), {});
    const auto& mass = *missing.m_Snapshot.Find(Quantity::Mass);
    masses[2] = 4.0;
    masses[1] = 3.0;
    const auto mismatched = Observe(MakeParticles(), masses);
    masses[1] = std::numeric_limits<double>::quiet_NaN();
    const auto invalid = Observe(MakeParticles(), masses);
    masses[1] = 2.0;
    masses[2] = 0.0;
    const auto zero = Observe(MakeParticles(), masses);
    return missing.m_Error == Error::None && missing.m_FixedParticles == 1 && missing.m_MissingMasses == 1
        && mass.m_Coverage == Coverage::Partial && mass.m_Measured == 2 && mass.m_Expected == 3
        && missing.m_Snapshot.Find(Quantity::LinearMomentum)->m_Coverage == Coverage::Partial
        && none.m_MissingMasses == 3 && none.m_Snapshot.Find(Quantity::Mass)->m_Coverage == Coverage::Missing
        && mismatched.m_Error == Error::InvalidParticle && invalid.m_Error == Error::InvalidParticle
        && zero.m_Error == Error::InvalidParticle;
}

bool TestMovingFrame()
{
    // z軸まわりに90度回し、原点(10,0,0)を速度(0,0,3)、角速度(0,0,2)で動かす。
    SoftBodyFrame frame;
    frame.m_Orientation = math::DQuat::FromAxisAngle({0.0, 0.0, 1.0}, std::numbers::pi / 2.0);
    frame.m_Position = {10, 0, 0};
    frame.m_Velocity = SoftBodyFrameVelocity{{0, 0, 3}, {0, 0, 2}};
    const auto moving = Observe(MakeParticles(), KnownMasses, frame);
    // world位置は(10,1,0),(9,0,0),(10,0,1)、速度は(-3,0,3),(0,-1,3),(0,0,3)。
    const bool isMovingValid = HasScalar(moving.m_Snapshot, Quantity::Mass, 7.0)
        && HasVector(moving.m_Snapshot, Quantity::LinearMomentum, {-3, -2, 21})
        && HasVector(moving.m_Snapshot, Quantity::AngularMomentum, {3, -204, -15})
        && HasEnergy(moving.m_Snapshot, Term::Kinetic, 37.0);
    frame.m_Velocity.reset();
    const auto unknown = Observe(MakeParticles(), KnownMasses, frame);
    return isMovingValid && unknown.m_Error == Error::None && HasScalar(unknown.m_Snapshot, Quantity::Mass, 7.0)
        && unknown.m_Snapshot.Find(Quantity::LinearMomentum)->m_Coverage == Coverage::Missing
        && unknown.m_Snapshot.FindEnergyTerm(Term::Kinetic)->m_Coverage == Coverage::Missing;
}

bool TestUnsupported()
{
    SoftBodyFrame scaled;
    scaled.m_Scale = {2, 1, 1};
    SoftBodyFrame degenerate;
    degenerate.m_Orientation = {0.0, 0.0, 0.0, 0.0};
    const auto rejected = Observe(MakeParticles(), KnownMasses, scaled);
    const bool isRejected = rejected.m_Error == Error::UnsupportedFrame
        && rejected.m_Snapshot.Find(Quantity::Mass)->m_Coverage == Coverage::Missing
        && Observe(MakeParticles(), KnownMasses, degenerate).m_Error == Error::UnsupportedFrame
        && Observe(MakeParticles(), std::span(KnownMasses).first(2)).m_Error == Error::InvalidSet
        && Observe(MakeParticles(), KnownMasses, {}, {}, 0).m_Error == Error::InvalidSet;

    // 伸びた距離拘束を実Solverで解く。拘束と減衰の仕事は計測していないため、総エネルギーは未完のまま残す。
    SoftBodySolver solver;
    solver.SetGravity({});
    const auto a = solver.AddParticle({0, 0, 0}, 1.0f);
    const auto b = solver.AddParticle({1, 0, 0}, 0.5f);
    solver.AddDistanceConstraint(a, b);
    solver.GetParticles()[b].Position.x = 1.5f;
    constexpr std::array<std::optional<double>, 2> masses{1.0, 2.0};
    const auto before = Observe(solver.GetParticles(), masses);
    solver.Step(0.01f);
    const auto after = Observe(solver.GetParticles(), masses);
    const auto& kinetic = *after.m_Snapshot.FindEnergyTerm(Term::Kinetic);
    std::cout << "[SoftBodyConservation] constraint kinetic_after=" << std::get<double>(kinetic.m_Value) << '\n';
    return isRejected && HasEnergy(before.m_Snapshot, Term::Kinetic, 0.0) && kinetic.m_Coverage == Coverage::Complete
        && std::get<double>(kinetic.m_Value) > 0.0
        && after.m_Snapshot.FindEnergyTerm(Term::Potential)->m_Coverage == Coverage::Missing
        && after.m_Snapshot.Find(Quantity::Energy)->m_Coverage == Coverage::Partial;
}
}

bool RunSoftBodyConservationSelfTests()
{
    bool hasPassed = true;
    const auto check = [&](bool condition, const char* name)
    {
        if (condition == false)
        {
            std::cerr << "SoftBody conservation self-test failed: " << name << '\n';
            hasPassed = false;
        }
    };
    check(TestKnownParticles(), "D-SB01 known particles");
    check(TestFixedMass(), "D-SB02 fixed particle mass");
    check(TestMovingFrame(), "D-SB03 moving frame");
    check(TestUnsupported(), "D-SB04 unsupported frame and unmeasured work");
    if (hasPassed)
    {
        std::cout << "SoftBody conservation self-tests passed (D-SB01 through D-SB04).\n";
    }
    return hasPassed;
}
}
