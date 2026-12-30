#pragma once

namespace Raven::ai
{
template<Policy TReference, Policy TCandidate>
std::optional<PolicyComparison> ComparePolicies(const PolicySchema& schema, TReference& reference, TCandidate& candidate,
    std::span<const experiment::Observation> observations, experiment::ExperimentStatus& status)
{
    status = schema.Validate();
    if (status == experiment::ExperimentStatus::Success && observations.empty())
    {
        status = experiment::ExperimentStatus::InvalidInput;
    }
    if (status != experiment::ExperimentStatus::Success)
    {
        return std::nullopt;
    }
    PolicyComparison comparison;
    comparison.m_BinaryActions.resize(schema.GetActionDimension() - schema.GetContinuousDimension());
    const auto evaluate = [&schema](auto& policy, const experiment::Observation& observation)
    {
        const PolicyResult result = policy.Evaluate(observation);
        if (result.m_Status != experiment::ExperimentStatus::Success)
        {
            ValidatedAction failed;
            failed.m_Status = result.m_Status;
            return failed;
        }
        return ValidateAction(schema, result.m_Action);
    };
    for (const experiment::Observation& observation : observations)
    {
        const ValidatedAction referenceAction = evaluate(reference, observation);
        const ValidatedAction candidateAction = evaluate(candidate, observation);
        const bool isReferenceValid = referenceAction.m_Status == experiment::ExperimentStatus::Success;
        const bool isCandidateValid = candidateAction.m_Status == experiment::ExperimentStatus::Success;
        comparison.m_ReferenceFailureCount += isReferenceValid ? 0 : 1;
        comparison.m_CandidateFailureCount += isCandidateValid ? 0 : 1;
        if (isReferenceValid && isCandidateValid)
        {
            AccumulateComparison(schema, referenceAction.m_Applied, candidateAction.m_Applied, comparison);
        }
    }
    FinalizeComparison(schema, comparison);
    return comparison;
}
}
