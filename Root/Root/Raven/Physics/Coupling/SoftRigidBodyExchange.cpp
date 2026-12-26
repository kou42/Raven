#include "Raven/Physics/Coupling/SoftRigidBodyExchange.h"

#include <algorithm>

namespace Raven::ph
{
namespace
{
using Vector = conservation::ConservationVector3;
using Kind = conservation::EndpointKind;
using Status = conservation::EndpointStatus;
using Outcome = SoftRigidExchangeOutcome;
using MathDVec3 = math::DVec3;

MathDVec3 Rotate(const math::Mat4& transform, const MathDVec3& value)
{
    const auto axis = [&](const math::Vec4& basis)
    {
        const auto column = transform * basis;
        return MathDVec3{column.x, column.y, column.z};
    };
    return axis({1, 0, 0, 0}) * value.x + axis({0, 1, 0, 0}) * value.y + axis({0, 0, 1, 0}) * value.z;
}

Vector ToVector(const MathDVec3& value)
{
    return {value.x, value.y, value.z};
}

MomentumEndpoint MeasureSoftBody(const SoftRigidExchangeSample& sample, Vector origin,
    const SoftExchangeOwner* pOwner, std::uint64_t reservoirId)
{
    if (pOwner == nullptr)
    {
        return {Kind::Reservoir, reservoirId};
    }
    MomentumEndpoint endpoint{Kind::Owner, pOwner->m_OwnerId, pOwner->m_OwnerGeneration};
    if (sample.m_Soft.has_value() == false || sample.m_SoftFrame.has_value() == false
        || sample.m_SoftFrame->m_Scale != math::Vec3{1.0f, 1.0f, 1.0f})
    {
        // 観測していない量やworldへ変換できない量を、剛体側の値から補わない。
        return endpoint;
    }
    const auto& transform = sample.m_SoftFrame->m_ToWorld;
    const auto position = transform * math::Vec4{0, 0, 0, 1};
    const auto linear = Rotate(transform, sample.m_Soft->m_LinearImpulse);
    const MathDVec3 arm{position.x - origin.m_X, position.y - origin.m_Y, position.z - origin.m_Z};
    endpoint.m_Status = Status::Applied;
    endpoint.m_Linear = ToVector(linear);
    endpoint.m_Angular = ToVector(Rotate(transform, sample.m_Soft->m_AngularImpulse) + MathDVec3::Cross(arm, linear));
    return endpoint;
}

MomentumEndpoint MeasureRigidBody(const SoftRigidExchangeSample& sample, Vector origin,
    const RigidBodyExchangeOwner* pOwner, std::uint64_t reservoirId)
{
    const auto& intended = sample.m_IntendedOnRigid;
    auto endpoint = MeasureRigidBodyImpulse(sample.m_Rigid, origin, pOwner, reservoirId,
        Vector{intended.x, intended.y, intended.z});
    if (pOwner != nullptr && sample.m_Outcome != Outcome::Delivered)
    {
        // 力積を渡していないため、受け取った量はゼロで確定する。
        endpoint.m_Status = Status::Rejected;
    }
    return endpoint;
}

bool HasExchange(const SoftRigidExchangeSample& sample)
{
    if (sample.m_Outcome == Outcome::Delivered)
    {
        return true;
    }
    if (sample.m_Soft.has_value() == false)
    {
        // 接触がなかったと確認できる場合を除き、未計測の交換が残っている。
        return sample.m_Outcome != Outcome::NoContact;
    }
    return sample.m_Soft->m_LinearImpulse != MathDVec3{} || sample.m_Soft->m_AngularImpulse != MathDVec3{};
}
}

ExchangeReport RecordSoftRigidBodyExchange(const SoftRigidBodyExchangeLog& log,
    std::span<const SoftExchangeOwner> softBodies, std::span<const RigidBodyExchangeOwner> rigids,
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
        const auto soft = std::ranges::find(softBodies, sample.m_pSolver, &SoftExchangeOwner::m_pSolver);
        const auto* pSoft = soft == softBodies.end() ? nullptr : &*soft;
        const auto match = FindRigidBodyOwner(rigids, sample.m_Rigid.m_Entity);
        if (match.m_IsStale)
        {
            report.m_Error = ExchangeReportError::StaleOwner;
            return report;
        }
        if ((pSoft == nullptr && match.m_pOwner == nullptr) || HasExchange(sample) == false)
        {
            continue;
        }
        const auto particle = MeasureSoftBody(sample, origin, pSoft, target.m_ReservoirId);
        const auto rigid = MeasureRigidBody(sample, origin, match.m_pOwner, target.m_ReservoirId);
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
