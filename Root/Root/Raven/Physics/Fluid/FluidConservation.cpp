#include "Raven/Physics/Fluid/FluidConservation.h"

#include <vector>

namespace Raven::ph
{
namespace
{
using Quantity = conservation::ConservedQuantity;
using Vector = conservation::ConservationVector3;
using Validity = conservation::ConservationValidity;
using Term = conservation::EnergyTerm;

constexpr std::uint64_t ParticleDefinition = 1;
}

FluidObservation ObserveFluidParticles(const FluidParticleSet& set,
    const conservation::ConservationObservationStamp& stamp, conservation::ConservationCollector& collector)
{
    FluidObservation observation;
    const auto count = set.m_Indices.has_value() ? set.m_Indices->size() : set.m_Particles.size();
    bool isSetValid = set.m_OwnerId != 0;
    for (std::size_t i = 0; set.m_Indices.has_value() && i < count; ++i)
    {
        isSetValid = isSetValid && (*set.m_Indices)[i] < set.m_Particles.size();
    }
    if (isSetValid == false)
    {
        observation.m_Snapshot = collector.Collect({stamp, set.m_MembershipGeneration, {}, {}, {}}, {});
        observation.m_Error = FluidObservationError::InvalidSet;
        return observation;
    }
    if (count == 0)
    {
        // 粒子がないことは列挙で確認済み。エネルギーは運動項しか扱わないため、ゼロとも宣言しない。
        constexpr conservation::EmptyQuantity empty[] = {{Quantity::Mass, ParticleDefinition},
            {Quantity::LinearMomentum, ParticleDefinition}, {Quantity::AngularMomentum, ParticleDefinition}};
        observation.m_Snapshot = collector.Collect({stamp, set.m_MembershipGeneration, {}, empty, {}}, {});
        return observation;
    }

    std::vector<conservation::ExpectedContribution> expected;
    std::vector<conservation::ConservationContribution> values;
    expected.reserve(count * 4);
    values.reserve(count * 4);
    const auto& origin = stamp.m_Context.m_AngularMomentumOrigin;
    for (std::size_t i = 0; i < count; ++i)
    {
        const std::size_t index = set.m_Indices.has_value() ? (*set.m_Indices)[i] : i;
        const auto& particle = set.m_Particles[index];
        const double mass = particle.Mass;
        const Vector velocity{particle.Velocity.x, particle.Velocity.y, particle.Velocity.z};
        const Vector momentum{mass * velocity.m_X, mass * velocity.m_Y, mass * velocity.m_Z};
        const Vector arm{particle.Position.x - origin.m_X, particle.Position.y - origin.m_Y,
            particle.Position.z - origin.m_Z};
        const Vector angular{arm.m_Y * momentum.m_Z - arm.m_Z * momentum.m_Y,
            arm.m_Z * momentum.m_X - arm.m_X * momentum.m_Z, arm.m_X * momentum.m_Y - arm.m_Y * momentum.m_X};
        const double kinetic = 0.5 * (velocity.m_X * momentum.m_X + velocity.m_Y * momentum.m_Y
            + velocity.m_Z * momentum.m_Z);

        // Solverは負の質量を0として進めるが、診断では無効な入力を既知ゼロに置き換えない。
        // 非有限値はCollectorが量ごとに拒否するため、位置だけが不正ならM/P/Kは残る。
        const auto validity = mass < 0.0 ? Validity::InvalidInput : Validity::Valid;
        const auto add = [&](Quantity quantity, conservation::ObservationValue value, Term term = Term::Total)
        {
            const conservation::ExpectedContribution source{{set.m_OwnerId, index + 1, quantity, term},
                set.m_OwnerGeneration, stamp.m_StateGeneration, ParticleDefinition};
            expected.push_back(source);
            values.push_back({source, stamp, value, validity});
        };
        add(Quantity::Mass, mass);
        add(Quantity::LinearMomentum, momentum);
        add(Quantity::AngularMomentum, angular);
        add(Quantity::Energy, kinetic, Term::Kinetic);
    }
    observation.m_Snapshot = collector.Collect({stamp, set.m_MembershipGeneration, expected, {}, {}}, values);
    const auto error = observation.m_Snapshot.GetError();
    if (error == conservation::CollectionError::InvalidValue)
    {
        observation.m_Error = FluidObservationError::InvalidParticle;
    }
    else if (error != conservation::CollectionError::None)
    {
        observation.m_Error = FluidObservationError::InvalidSet;
    }
    return observation;
}
}
