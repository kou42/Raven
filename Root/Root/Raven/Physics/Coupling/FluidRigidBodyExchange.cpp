#include "Raven/Physics/Coupling/FluidRigidBodyExchange.h"

#include "Raven/Physics/RigidBodyDynamics.h"
#include "Raven/Scene/Components.h"
#include "Raven/Scene/Scene.h"

#include <functional>

namespace Raven::ph
{
namespace
{
using Vector = conservation::ConservationVector3;
using Quantity = conservation::ConservedQuantity;
using Kind = conservation::EndpointKind;
using Status = conservation::EndpointStatus;
using MathDVec3 = math::DVec3;

MathDVec3 ToDouble(const math::Vec3& value)
{
    return {value.x, value.y, value.z};
}

MathDVec3 ToDouble(Vector value)
{
    return {value.m_X, value.m_Y, value.m_Z};
}

Vector ToVector(const MathDVec3& value)
{
    return {value.x, value.y, value.z};
}

MomentumEndpoint MeasureParticle(const FluidExchangeSample& sample, Vector origin,
    const FluidExchangeOwner* pOwner, std::uint64_t reservoirId)
{
    if (pOwner == nullptr)
    {
        return {Kind::Reservoir, reservoirId};
    }
    const double mass = sample.m_ParticleMass;
    const auto before = ToDouble(sample.m_Before.m_Velocity) * mass;
    const auto after = ToDouble(sample.m_After.m_Velocity) * mass;
    const auto center = ToDouble(origin);
    // 前後それぞれの位置で角運動量を求める。位置補正だけでも角運動量は変わる。
    const auto angular = MathDVec3::Cross(ToDouble(sample.m_After.m_Position) - center, after)
        - MathDVec3::Cross(ToDouble(sample.m_Before.m_Position) - center, before);
    MomentumEndpoint endpoint{Kind::Owner, pOwner->m_OwnerId, pOwner->m_OwnerGeneration, Status::Applied,
        ToVector(after - before), ToVector(angular)};
    if (sample.m_Kind != FluidExchangeKind::PositionCorrection && sample.m_Kind != FluidExchangeKind::StaticCollider)
    {
        endpoint.m_IntendedLinear = ToVector(ToDouble(-sample.m_IntendedOnRigid));
    }
    return endpoint;
}

const FluidExchangeOwner* FindFluidOwner(std::span<const FluidExchangeOwner> owners, const FluidParticle* pParticle)
{
    // 異なる配列のポインタ同士も比較できるように、順序が保証されたstd::lessを使う。
    const std::less<const FluidParticle*> isBefore;
    for (const auto& owner : owners)
    {
        const auto* pBegin = owner.m_Particles.data();
        if (isBefore(pParticle, pBegin) == false && isBefore(pParticle, pBegin + owner.m_Particles.size()))
        {
            return &owner;
        }
    }
    return nullptr;
}
}

RigidBodyImpulseSample BeginRigidBodyImpulse(const Scene& scene, EntityHandle entity)
{
    RigidBodyImpulseSample sample;
    sample.m_Entity = entity;
    if (scene.IsEntityAlive(entity) == false)
    {
        return sample;
    }
    const auto* pBody = scene.TryGetComponent<RigidBodyComponent>(entity.m_Index);
    const auto* pTransform = scene.TryGetComponent<TransformComponent>(entity.m_Index);
    const auto* pCollider = scene.TryGetComponent<ColliderComponent>(entity.m_Index);
    if (pBody == nullptr || pTransform == nullptr || pCollider == nullptr)
    {
        return sample;
    }
    sample.m_HasBody = true;
    sample.m_InverseMass = pBody->InverseMass;
    sample.m_InverseInertia = ComputeWorldInverseInertia(pTransform, pBody, pCollider);
    sample.m_Center = GetWorldCenterOfMass(pBody, *pTransform, pCollider);
    sample.m_Before = {pBody->LinearVelocity, pBody->AngularVelocity};
    sample.m_After = sample.m_Before;
    return sample;
}

void EndRigidBodyImpulse(const Scene& scene, RigidBodyImpulseSample& sample)
{
    if (sample.m_HasBody)
    {
        const auto* pBody = scene.TryGetComponent<RigidBodyComponent>(sample.m_Entity.m_Index);
        sample.m_After = {pBody->LinearVelocity, pBody->AngularVelocity};
    }
}

std::uint64_t GetExchangeOwnerGeneration(EntityHandle entity)
{
    return static_cast<std::uint64_t>(entity.m_Generation) + 1;
}

RigidBodyOwnerMatch FindRigidBodyOwner(std::span<const RigidBodyExchangeOwner> owners, EntityHandle entity)
{
    RigidBodyOwnerMatch match;
    for (const auto& owner : owners)
    {
        if (owner.m_Entity == entity)
        {
            return {&owner, false};
        }
        match.m_IsStale = match.m_IsStale || owner.m_Entity.m_Index == entity.m_Index;
    }
    return match;
}

MomentumEndpoint MeasureRigidBodyImpulse(const RigidBodyImpulseSample& sample, Vector origin,
    const RigidBodyExchangeOwner* pOwner, std::uint64_t reservoirId, std::optional<Vector> intended)
{
    if (pOwner == nullptr)
    {
        return {Kind::Reservoir, reservoirId};
    }
    MomentumEndpoint endpoint{Kind::Owner, pOwner->m_OwnerId, GetExchangeOwnerGeneration(pOwner->m_Entity), Status::Applied,
        {}, Vector{}, intended};
    const bool hasChanged = sample.m_Before.m_Linear != sample.m_After.m_Linear
        || sample.m_Before.m_Angular != sample.m_After.m_Angular;
    if (sample.m_HasBody == false || hasChanged == false)
    {
        // 速度が変わらなければ、受け取った量はゼロで確定する。予定量がなければ拒否ではない。
        endpoint.m_Status = intended.value_or(Vector{}) == Vector{} ? Status::Applied : Status::Rejected;
        return endpoint;
    }
    if (sample.m_InverseMass <= 0.0f)
    {
        endpoint.m_Status = Status::Missing;
        return endpoint;
    }
    const auto momentum = (ToDouble(sample.m_After.m_Linear) - ToDouble(sample.m_Before.m_Linear))
        * (1.0 / static_cast<double>(sample.m_InverseMass));
    endpoint.m_Linear = ToVector(momentum);

    math::DMat3 inverseInertia;
    for (std::size_t row = 0; row < 3; ++row)
    {
        for (std::size_t column = 0; column < 3; ++column)
        {
            inverseInertia[row][column] = sample.m_InverseInertia[row][column];
        }
    }
    const auto inertia = inverseInertia.Inverse();
    if (inertia.has_value() == false)
    {
        // 回転を固定した剛体などでは、受け取った角力積を速度から復元できない。
        endpoint.m_Angular.reset();
        return endpoint;
    }
    const auto spin = *inertia * (ToDouble(sample.m_After.m_Angular) - ToDouble(sample.m_Before.m_Angular));
    endpoint.m_Angular = ToVector(MathDVec3::Cross(ToDouble(sample.m_Center) - ToDouble(origin), momentum) + spin);
    return endpoint;
}

conservation::LedgerError RecordMomentumExchange(const ExchangeTarget& target, std::uint64_t sequence,
    const MomentumEndpoint& first, const MomentumEndpoint& second)
{
    const auto& interval = target.m_Interval;
    const auto record = [&](Quantity quantity)
    {
        const auto makeEndpoint = [&](const MomentumEndpoint& source)
        {
            conservation::ExchangeEndpoint endpoint{source.m_Kind, source.m_Id, source.m_Generation, source.m_Status, {}, {}};
            const bool isLinear = quantity == Quantity::LinearMomentum;
            if (isLinear == false && source.m_Angular.has_value() == false)
            {
                endpoint.m_Status = Status::Missing;
            }
            if (endpoint.m_Status != Status::Missing)
            {
                endpoint.m_Actual = {isLinear ? source.m_Linear : *source.m_Angular,
                    conservation::ConservationValidity::Valid};
            }
            if (isLinear && source.m_IntendedLinear.has_value())
            {
                endpoint.m_Intended = *source.m_IntendedLinear;
            }
            return endpoint;
        };
        return target.m_Ledger.RecordActual({{interval.m_Before.m_RunId, interval.m_Before.m_Epoch,
            interval.m_IntervalId, target.m_ProducerId, target.m_ExpectedStep, 0, sequence}, interval.m_Before,
            interval.m_After, quantity, MomentumExchangeDefinition, makeEndpoint(first), makeEndpoint(second)});
    };
    const auto linear = record(Quantity::LinearMomentum);
    const auto angular = record(Quantity::AngularMomentum);
    return linear != conservation::LedgerError::None ? linear : angular;
}

ExchangeReport RecordFluidRigidBodyExchange(const FluidRigidBodyExchangeLog& log,
    std::span<const FluidExchangeOwner> fluids, std::span<const RigidBodyExchangeOwner> rigids,
    const ExchangeTarget& target)
{
    ExchangeReport report = BeginExchangeReport(log, target);
    if (report.m_Error != ExchangeReportError::None)
    {
        return report;
    }

    const auto origin = target.m_Interval.m_Before.m_Context.m_AngularMomentumOrigin;
    const auto samples = log.GetSamples();
    for (std::size_t i = 0; i < samples.size(); ++i)
    {
        const auto& sample = samples[i];
        const auto* pFluid = FindFluidOwner(fluids, sample.m_pParticle);
        const auto match = FindRigidBodyOwner(rigids, sample.m_Rigid.m_Entity);
        if (match.m_IsStale)
        {
            report.m_Error = ExchangeReportError::StaleOwner;
            return report;
        }
        // 固定コライダーは運動量を保持しないため、選択の有無にかかわらず系の外側とする。
        const auto* pRigid = sample.m_Kind == FluidExchangeKind::StaticCollider ? nullptr : match.m_pOwner;
        if (pFluid == nullptr && pRigid == nullptr)
        {
            continue;
        }
        const auto particle = MeasureParticle(sample, origin, pFluid, target.m_ReservoirId);
        const auto rigid = MeasureRigidBodyImpulse(sample.m_Rigid, origin, pRigid, target.m_ReservoirId,
            ToVector(ToDouble(sample.m_IntendedOnRigid)));
        if (RecordMomentumExchange(target, i, particle, rigid) != conservation::LedgerError::None)
        {
            report.m_Error = ExchangeReportError::LedgerRejected;
            return report;
        }
        ++report.m_Records;
    }
    report.m_Completion.m_CompletedSubsteps = 1;
    return report;
}
}
