#include "Raven/Physics/Conservation/Observation/ConservationSnapshot.h"

namespace Raven::ph::conservation
{
ConservationValidity ConservationObservationStamp::Validate() const
{
    if (m_RunId == 0 || m_Epoch == 0
        || (m_Phase != ObservationPhase::Before && m_Phase != ObservationPhase::After
            && m_Phase != ObservationPhase::NamedStage)
        || (m_Phase == ObservationPhase::NamedStage) != (m_StageId != 0))
    {
        return ConservationValidity::InvalidInput;
    }

    // 角運動量の検査は共通の時計・座標系に加えて原点の有限性も確認する。
    return ValidateConservationComparison(ConservedQuantity::AngularMomentum, m_Context, m_Context);
}

bool ConservationObservationStamp::Matches(const ConservationObservationStamp& other) const
{
    return m_RunId == other.m_RunId && m_Epoch == other.m_Epoch
        && m_StateGeneration == other.m_StateGeneration && m_Phase == other.m_Phase
        && m_StageId == other.m_StageId && m_Context.m_Tick == other.m_Context.m_Tick
        && m_Context.m_TimeSeconds == other.m_Context.m_TimeSeconds
        && ValidateConservationComparison(ConservedQuantity::AngularMomentum, m_Context, other.m_Context)
            == ConservationValidity::Valid;
}

const ConservationObservationStamp& ConservationSnapshot::GetStamp() const
{
    return m_Stamp;
}

std::uint64_t ConservationSnapshot::GetMembershipGeneration() const
{
    return m_MembershipGeneration;
}

CollectionError ConservationSnapshot::GetError() const
{
    return m_Error;
}

const ConservationQuantityCoverage* ConservationSnapshot::Find(ConservedQuantity quantity) const
{
    const auto index = static_cast<std::size_t>(quantity);
    return index < m_Quantities.size() ? &m_Quantities[index] : nullptr;
}

const ConservationQuantityCoverage* ConservationSnapshot::FindEnergyTerm(EnergyTerm term) const
{
    const auto index = static_cast<std::size_t>(term);
    return index > 0 && index <= m_EnergyTerms.size() ? &m_EnergyTerms[index - 1] : nullptr;
}

}
