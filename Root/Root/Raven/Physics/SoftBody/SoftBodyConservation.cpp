#include "Raven/Physics/SoftBody/SoftBodyConservation.h"

#include <cmath>
#include <vector>

namespace Raven::ph
{
namespace
{
using Quantity = conservation::ConservedQuantity;
using Vector = conservation::ConservationVector3;
using Validity = conservation::ConservationValidity;
using Term = conservation::EnergyTerm;
using Error = SoftBodyObservationError;

constexpr std::uint64_t ParticleDefinition = 1;
constexpr double MassTolerance = 1e-6;

Vector Cross(Vector a, Vector b)
{
    return {a.m_Y * b.m_Z - a.m_Z * b.m_Y, a.m_Z * b.m_X - a.m_X * b.m_Z, a.m_X * b.m_Y - a.m_Y * b.m_X};
}

Vector Add(Vector a, Vector b)
{
    return {a.m_X + b.m_X, a.m_Y + b.m_Y, a.m_Z + b.m_Z};
}

Vector Rotate(const math::DQuat& orientation, const math::Vec3& value)
{
    const auto result = orientation.Rotate({value.x, value.y, value.z});
    return {result.x, result.y, result.z};
}

Validity ValidateMass(const SoftBodyParticle& particle, const std::optional<double>& mass)
{
    if (mass.has_value() == false)
    {
        return Validity::Missing;
    }
    if (std::isfinite(*mass) == false || std::isfinite(particle.InverseMass) == false)
    {
        return Validity::NonFinite;
    }
    // 動く粒子ではSolverの逆質量と一致する必要がある。固定粒子の逆質量0は可動性だけを表す。
    if (*mass <= 0.0 || particle.InverseMass < 0.0f
        || (particle.IsFixed() == false && std::abs(*mass * particle.InverseMass - 1.0) > MassTolerance))
    {
        return Validity::InvalidInput;
    }
    return Validity::Valid;
}
}

SoftBodyObservation ObserveSoftBodyParticles(const SoftBodyParticleSet& set,
    const conservation::ConservationObservationStamp& stamp, conservation::ConservationCollector& collector)
{
    SoftBodyObservation observation;
    const auto count = set.m_Particles.size();
    const auto reject = [&](Error error)
    {
        observation.m_Snapshot = collector.Collect({stamp, set.m_MembershipGeneration, {}, {}, {}}, {});
        observation.m_Error = error;
        return observation;
    };
    if (set.m_OwnerId == 0 || (set.m_Masses.empty() == false && set.m_Masses.size() != count))
    {
        return reject(Error::InvalidSet);
    }
    const auto& frame = set.m_Frame;
    const double length = frame.m_Orientation.LengthSq();
    if (std::isfinite(length) == false || length <= 1e-12 || frame.m_Scale != math::Vec3{1.0f, 1.0f, 1.0f})
    {
        return reject(Error::UnsupportedFrame);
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
    const auto orientation = frame.m_Orientation.Normalized();
    const auto& origin = stamp.m_Context.m_AngularMomentumOrigin;
    for (std::size_t i = 0; i < count; ++i)
    {
        const auto& particle = set.m_Particles[i];
        const auto massInput = set.m_Masses.empty() ? std::optional<double>{} : set.m_Masses[i];
        const auto massValidity = ValidateMass(particle, massInput);
        observation.m_FixedParticles += particle.IsFixed() ? 1 : 0;
        observation.m_MissingMasses += massInput.has_value() ? 0 : 1;

        const double mass = massInput.value_or(0.0);
        const auto offset = Rotate(orientation, particle.Position);
        const auto position = Add(frame.m_Position, offset);
        auto velocity = Rotate(orientation, particle.Velocity);
        auto motionValidity = massValidity;
        if (frame.m_Velocity.has_value())
        {
            // 動く座標系では、座標系の並進と回転による速度を粒子の相対速度へ加える。
            velocity = Add(velocity, Add(frame.m_Velocity->m_Linear, Cross(frame.m_Velocity->m_Angular, offset)));
        }
        else if (motionValidity == Validity::Valid)
        {
            motionValidity = Validity::Missing;
        }
        const Vector momentum{mass * velocity.m_X, mass * velocity.m_Y, mass * velocity.m_Z};
        const Vector arm{position.m_X - origin.m_X, position.m_Y - origin.m_Y, position.m_Z - origin.m_Z};
        const double kinetic = 0.5 * (velocity.m_X * momentum.m_X + velocity.m_Y * momentum.m_Y
            + velocity.m_Z * momentum.m_Z);

        const auto add = [&](Quantity quantity, conservation::ObservationValue value, Validity validity,
            Term term = Term::Total)
        {
            const conservation::ExpectedContribution source{{set.m_OwnerId, i + 1, quantity, term},
                set.m_OwnerGeneration, stamp.m_StateGeneration, ParticleDefinition};
            expected.push_back(source);
            values.push_back({source, stamp, value, validity});
        };
        add(Quantity::Mass, mass, massValidity);
        add(Quantity::LinearMomentum, momentum, motionValidity);
        add(Quantity::AngularMomentum, Cross(arm, momentum), motionValidity);
        add(Quantity::Energy, kinetic, motionValidity, Term::Kinetic);
    }
    observation.m_Snapshot = collector.Collect({stamp, set.m_MembershipGeneration, expected, {}, {}}, values);
    const auto error = observation.m_Snapshot.GetError();
    if (error == conservation::CollectionError::InvalidValue)
    {
        observation.m_Error = Error::InvalidParticle;
    }
    else if (error != conservation::CollectionError::None)
    {
        observation.m_Error = Error::InvalidSet;
    }
    return observation;
}
}
