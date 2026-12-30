#include "Raven/AI/Core/PolicySchema.h"

namespace Raven::ai
{
experiment::ExperimentStatus PolicySchema::Validate() const
{
    const auto status = m_Schema.Validate();
    if (status != experiment::ExperimentStatus::Success)
    {
        return status;
    }
    if (m_ActionKinds.size() != m_Schema.m_Actions.size())
    {
        return experiment::ExperimentStatus::InvalidInput;
    }
    bool hasBinary = false;
    for (std::size_t index = 0; index < m_ActionKinds.size(); ++index)
    {
        const auto& spec = m_Schema.m_Actions[index];
        switch (m_ActionKinds[index])
        {
        case ActionKind::Binary:
            if (spec.m_Minimum != 0.0 || spec.m_Maximum != 1.0)
            {
                return experiment::ExperimentStatus::InvalidInput;
            }
            hasBinary = true;
            break;
        case ActionKind::UnitVector:
            // 長さを縮めた結果が範囲外にならないよう、0を含む範囲だけを許可します。
            if (spec.m_Minimum > 0.0 || spec.m_Maximum < 0.0 || hasBinary)
            {
                return experiment::ExperimentStatus::InvalidInput;
            }
            break;
        case ActionKind::Continuous:
            if (hasBinary)
            {
                return experiment::ExperimentStatus::InvalidInput;
            }
            break;
        default:
            return experiment::ExperimentStatus::Unsupported;
        }
    }
    return experiment::ExperimentStatus::Success;
}

std::size_t PolicySchema::GetObservationDimension() const
{
    std::size_t dimension = 0;
    for (const auto& spec : m_Schema.m_Features)
    {
        dimension += spec.m_Dimension;
    }
    return dimension;
}

std::size_t PolicySchema::GetActionDimension() const
{
    std::size_t dimension = 0;
    for (const auto& spec : m_Schema.m_Actions)
    {
        dimension += spec.m_Dimension;
    }
    return dimension;
}

std::size_t PolicySchema::GetContinuousDimension() const
{
    std::size_t dimension = 0;
    for (std::size_t index = 0; index < m_ActionKinds.size(); ++index)
    {
        if (m_ActionKinds[index] != ActionKind::Binary)
        {
            dimension += m_Schema.m_Actions[index].m_Dimension;
        }
    }
    return dimension;
}
}
