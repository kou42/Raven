#include "Raven/Physics/Astro/AstroConservation.h"

#include <algorithm>
#include <cmath>

namespace Raven::ph
{
namespace
{
using Quantity = conservation::ConservedQuantity;
using Validity = conservation::ConservationValidity;
using Term = conservation::EnergyTerm;
using Error = AstroObservationError;

constexpr std::uint64_t BodyDefinition = 1;

conservation::ConservationVector3 ToVector(const AstroVector3& value)
{
    return {value.x, value.y, value.z};
}
}

AstroObservation ObserveAstroBodies(const AstroBodySet& set,
    const conservation::ConservationObservationStamp& stamp, conservation::ConservationCollector& collector)
{
    AstroObservation observation;
    observation.m_IsForceApproximate = set.m_ForceModel == AstroForceModel::BarnesHut;
    const auto reject = [&](Error error)
    {
        observation.m_Snapshot = collector.Collect({stamp, set.m_MembershipGeneration, {}, {}, {}}, {});
        observation.m_Error = error;
        return observation;
    };
    if (set.m_OwnerId == 0 || set.m_Bodies.empty() || std::isfinite(set.m_Settings.GravitationalConstant) == false
        || set.m_Settings.GravitationalConstant <= 0.0 || std::isfinite(set.m_Settings.MinimumDistance) == false)
    {
        return reject(Error::InvalidSet);
    }
    for (const auto& body : set.m_Bodies)
    {
        if (body.Entity.IsValid() == false)
        {
            return reject(Error::InvalidSet);
        }
        if (std::find(set.m_CountedEntities.begin(), set.m_CountedEntities.end(), body.Entity)
            != set.m_CountedEntities.end())
        {
            return reject(Error::AlreadyCounted);
        }
        // 既存の診断は無効な天体を黙って除外する。欠けた合計を完全な値として返さないよう先に拒否する。
        if (std::isfinite(body.Mass) == false || body.Mass <= 0.0 || std::isfinite(body.Position.LengthSq()) == false
            || std::isfinite(body.Velocity.LengthSq()) == false)
        {
            return reject(Error::InvalidBody);
        }
    }

    const double minimumDistance = std::max(set.m_Settings.MinimumDistance, 0.0);
    for (std::size_t i = 0; i < set.m_Bodies.size(); ++i)
    {
        for (std::size_t j = i + 1; j < set.m_Bodies.size(); ++j)
        {
            const auto& a = set.m_Bodies[i];
            const auto& b = set.m_Bodies[j];
            const double distance = (b.Position - a.Position).Length();
            const bool isMutual = a.GenerateGravity && a.ReceiveGravity && b.GenerateGravity && b.ReceiveGravity;
            if (isMutual == false || std::isfinite(distance) == false || distance <= 0.0)
            {
                ++observation.m_UndefinedPairs;
            }
            else if (distance < minimumDistance)
            {
                ++observation.m_ClampedPairs;
            }
        }
    }

    std::vector<conservation::ExpectedContribution> expected;
    std::vector<conservation::ConservationContribution> values;
    expected.reserve(set.m_Bodies.size() * 4 + 1);
    values.reserve(set.m_Bodies.size() * 4 + 1);
    const auto add = [&](std::uint64_t degree, Quantity quantity, Term term, conservation::ObservationValue value,
        Validity validity)
    {
        conservation::ExpectedContribution source{{set.m_OwnerId, degree, quantity, term},
            set.m_OwnerGeneration, set.m_ExpectedGeneration, BodyDefinition};
        expected.push_back(source);
        source.m_ProducerGeneration = set.m_ObservedGeneration;
        values.push_back({source, stamp, value, validity});
    };
    const auto& originValue = stamp.m_Context.m_AngularMomentumOrigin;
    const AstroVector3 origin{originValue.m_X, originValue.m_Y, originValue.m_Z};
    for (const auto& body : set.m_Bodies)
    {
        // 有効なEntityは番号が1以上なので、Valueが0になることはない。
        const auto degree = body.Entity.Value();
        const auto momentum = body.Velocity * body.Mass;
        add(degree, Quantity::Mass, Term::Total, body.Mass, Validity::Valid);
        add(degree, Quantity::LinearMomentum, Term::Total, ToVector(momentum), Validity::Valid);
        add(degree, Quantity::AngularMomentum, Term::Total,
            ToVector(AstroVector3::Cross(body.Position - origin, momentum)), Validity::Valid);
        add(degree, Quantity::Energy, Term::Kinetic, 0.5 * body.Mass * body.Velocity.LengthSq(), Validity::Valid);
    }
    const auto diagnostics = OrbitalDiagnosticsCalculator::Compute(set.m_Bodies, set.m_Settings);
    add(set.m_OwnerId, Quantity::Energy, Term::Potential, diagnostics.PotentialEnergy,
        observation.m_UndefinedPairs == 0 ? Validity::Valid : Validity::Missing);

    observation.m_Snapshot = collector.Collect({stamp, set.m_MembershipGeneration, expected, {}, {}}, values);
    if (observation.m_Snapshot.GetError() != conservation::CollectionError::None)
    {
        observation.m_Error = Error::InvalidObservation;
    }
    return observation;
}
}
