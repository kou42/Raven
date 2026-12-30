#include "Raven/AI/Learning/TrainConfig.h"

#include <cmath>

namespace Raven::ai
{
AiStatus TrainConfig::Validate(std::size_t outputDimension) const
{
    if (m_MaxEpochs == 0 || m_BatchSize == 0 || std::isfinite(m_TargetLoss) == false || m_TargetLoss < 0.0)
    {
        return AiStatus::InvalidInput;
    }
    if (m_MaxEpochs > s_MaxEpochs)
    {
        return AiStatus::LimitReached;
    }
    const AiStatus status = m_Optimizer.Validate();
    return status == AiStatus::Success ? m_Loss.Validate(outputDimension) : status;
}
}
