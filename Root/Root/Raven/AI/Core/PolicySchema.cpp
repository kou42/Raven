#include "Raven/AI/Core/PolicySchema.h"

#include <cmath>
#include <numeric>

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
    std::vector<std::size_t> categoryCounts;
    for (std::size_t index = 0; index < m_ActionKinds.size(); ++index)
    {
        const auto& spec = m_Schema.m_Actions[index];
        switch (m_ActionKinds[index])
        {
        case ActionKind::Binary:
            if (spec.m_Minimum != 0.0 || spec.m_Maximum != 1.0 || categoryCounts.empty() == false)
            {
                return experiment::ExperimentStatus::InvalidInput;
            }
            hasBinary = true;
            break;
        case ActionKind::UnitVector:
            // 長さを縮めた結果が範囲外にならないよう、0を含む範囲だけを許可します。
            if (spec.m_Minimum > 0.0 || spec.m_Maximum < 0.0 || hasBinary || categoryCounts.empty() == false)
            {
                return experiment::ExperimentStatus::InvalidInput;
            }
            break;
        case ActionKind::Continuous:
            if (hasBinary || categoryCounts.empty() == false)
            {
                return experiment::ExperimentStatus::InvalidInput;
            }
            break;
        case ActionKind::Categorical:
            // 選択肢が1つの場合は選ぶ必要がないため、設定の誤りとして扱います。
            if (spec.m_Minimum != 0.0 || spec.m_Maximum < 1.0 || spec.m_Maximum != std::floor(spec.m_Maximum))
            {
                return experiment::ExperimentStatus::InvalidInput;
            }
            if (spec.m_Maximum >= static_cast<double>(experiment::ExperimentSchema::s_MaxDimension))
            {
                return experiment::ExperimentStatus::LimitReached;
            }
            categoryCounts.insert(categoryCounts.end(), spec.m_Dimension, static_cast<std::size_t>(spec.m_Maximum) + 1);
            break;
        default:
            return experiment::ExperimentStatus::Unsupported;
        }
    }
    if (m_NeutralCategories.size() != categoryCounts.size())
    {
        return experiment::ExperimentStatus::InvalidInput;
    }
    for (std::size_t choice = 0; choice < categoryCounts.size(); ++choice)
    {
        if (m_NeutralCategories[choice] >= categoryCounts[choice])
        {
            return experiment::ExperimentStatus::InvalidInput;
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
    return GetDimension(ActionKind::Continuous) + GetDimension(ActionKind::UnitVector);
}

std::size_t PolicySchema::GetBinaryDimension() const
{
    return GetDimension(ActionKind::Binary);
}

std::vector<std::size_t> PolicySchema::GetCategoryCounts() const
{
    std::vector<std::size_t> counts;
    for (std::size_t index = 0; index < m_ActionKinds.size(); ++index)
    {
        const auto& spec = m_Schema.m_Actions[index];
        if (m_ActionKinds[index] == ActionKind::Categorical)
        {
            counts.insert(counts.end(), spec.m_Dimension, static_cast<std::size_t>(spec.m_Maximum) + 1);
        }
    }
    return counts;
}

std::size_t PolicySchema::GetModelOutputDimension() const
{
    const std::vector<std::size_t> counts = GetCategoryCounts();
    return std::accumulate(counts.begin(), counts.end(), GetContinuousDimension() + GetBinaryDimension());
}

std::size_t PolicySchema::GetDimension(ActionKind kind) const
{
    std::size_t dimension = 0;
    for (std::size_t index = 0; index < m_ActionKinds.size(); ++index)
    {
        if (m_ActionKinds[index] == kind)
        {
            dimension += m_Schema.m_Actions[index].m_Dimension;
        }
    }
    return dimension;
}
}
