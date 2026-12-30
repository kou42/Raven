#include "Raven/AI/Policy/ReplayPolicy.h"

#include <utility>

namespace Raven::ai
{
ReplayPolicy::ReplayPolicy(std::vector<experiment::Action> actions)
    : m_Actions(std::move(actions))
{
}

PolicyResult ReplayPolicy::Evaluate(const experiment::Observation& observation)
{
    static_cast<void>(observation);
    PolicyResult result;
    if (m_NextIndex >= m_Actions.size())
    {
        result.m_Status = experiment::ExperimentStatus::LimitReached;
        return result;
    }
    result.m_Action = m_Actions[m_NextIndex];
    result.m_Status = experiment::ExperimentStatus::Success;
    ++m_NextIndex;
    return result;
}

void ReplayPolicy::Reset()
{
    m_NextIndex = 0;
}
}
