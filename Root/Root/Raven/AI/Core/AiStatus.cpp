#include "Raven/AI/Core/AiStatus.h"

namespace Raven::ai
{
const char* ToString(AiStatus status)
{
    switch (status)
    {
    case AiStatus::Success:
        return "Success";
    case AiStatus::InvalidInput:
        return "InvalidInput";
    case AiStatus::ShapeMismatch:
        return "ShapeMismatch";
    case AiStatus::AliasedOutput:
        return "AliasedOutput";
    case AiStatus::NonFiniteInput:
        return "NonFiniteInput";
    case AiStatus::NumericalFailure:
        return "NumericalFailure";
    case AiStatus::LimitReached:
        return "LimitReached";
    case AiStatus::StaleCache:
        return "StaleCache";
    case AiStatus::Cancelled:
        return "Cancelled";
    case AiStatus::NotConverged:
        return "NotConverged";
    case AiStatus::Overfitting:
        return "Overfitting";
    }
    return "Unknown";
}

experiment::ExperimentStatus ToExperimentStatus(AiStatus status)
{
    switch (status)
    {
    case AiStatus::Success:
        return experiment::ExperimentStatus::Success;
    case AiStatus::InvalidInput:
    case AiStatus::ShapeMismatch:
    case AiStatus::AliasedOutput:
        return experiment::ExperimentStatus::InvalidInput;
    case AiStatus::NonFiniteInput:
    case AiStatus::NumericalFailure:
        return experiment::ExperimentStatus::NumericalFailure;
    // 未収束と過学習は、回数または検証の条件で学習を打ち切った結果として扱います。
    case AiStatus::LimitReached:
    case AiStatus::NotConverged:
    case AiStatus::Overfitting:
        return experiment::ExperimentStatus::LimitReached;
    case AiStatus::StaleCache:
        return experiment::ExperimentStatus::StaleResult;
    case AiStatus::Cancelled:
        return experiment::ExperimentStatus::Cancelled;
    }
    return experiment::ExperimentStatus::InvalidInput;
}
}
