#include "Raven/AI/Policy/ActionValidator.h"

#include <algorithm>
#include <cmath>
#include <utility>

namespace Raven::ai
{
experiment::Action CreateNeutralAction(const PolicySchema& schema)
{
    experiment::Action action;
    action.m_Values.reserve(schema.GetActionDimension());
    for (const auto& spec : schema.m_Schema.m_Actions)
    {
        action.m_Values.insert(action.m_Values.end(), spec.m_Dimension, std::clamp(0.0, spec.m_Minimum, spec.m_Maximum));
    }
    return action;
}

ValidatedAction ValidateAction(const PolicySchema& schema, const experiment::Action& requested)
{
    ValidatedAction result;
    result.m_Requested = requested;
    result.m_Status = schema.Validate();
    if (result.m_Status != experiment::ExperimentStatus::Success)
    {
        return result;
    }
    result.m_Applied = CreateNeutralAction(schema);
    if (requested.m_Values.size() != result.m_Applied.m_Values.size())
    {
        result.m_Status = experiment::ExperimentStatus::InvalidInput;
        return result;
    }
    for (const double value : requested.m_Values)
    {
        if (std::isfinite(value) == false)
        {
            result.m_Status = experiment::ExperimentStatus::NumericalFailure;
            return result;
        }
    }

    // 途中で失敗しても中立の行動を返せるよう、別の変数で組み立てます。
    std::vector<double> applied = requested.m_Values;
    std::size_t begin = 0;
    for (std::size_t index = 0; index < schema.m_ActionKinds.size(); ++index)
    {
        const auto& spec = schema.m_Schema.m_Actions[index];
        const std::size_t end = begin + spec.m_Dimension;
        double length = 0.0;
        for (std::size_t component = begin; component < end; ++component)
        {
            if (schema.m_ActionKinds[index] == ActionKind::Binary)
            {
                if (applied[component] != 0.0 && applied[component] != 1.0)
                {
                    result.m_Status = experiment::ExperimentStatus::InvalidInput;
                    return result;
                }
                continue;
            }
            applied[component] = std::clamp(applied[component], spec.m_Minimum, spec.m_Maximum);
            length = std::hypot(length, applied[component]);
        }
        if (schema.m_ActionKinds[index] == ActionKind::UnitVector && length > 1.0)
        {
            for (std::size_t component = begin; component < end; ++component)
            {
                applied[component] /= length;
            }
        }
        begin = end;
    }
    result.m_WasLimited = applied != requested.m_Values;
    result.m_Applied.m_Values = std::move(applied);
    return result;
}
}
