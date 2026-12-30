#include "Raven/AI/Policy/MlpPolicy.h"

#include <utility>

namespace Raven::ai
{
std::optional<MlpPolicy> MlpPolicy::Create(const PolicySchema& schema, std::shared_ptr<const MlpWeights> weights,
    AiStatus& status)
{
    if (schema.Validate() != experiment::ExperimentStatus::Success)
    {
        status = AiStatus::InvalidInput;
        return std::nullopt;
    }
    MlpPolicy policy;
    policy.m_Schema = schema;
    status = policy.ReplaceWeights(std::move(weights));
    if (status != AiStatus::Success)
    {
        return std::nullopt;
    }
    return policy;
}

AiStatus MlpPolicy::ReplaceWeights(std::shared_ptr<const MlpWeights> weights)
{
    if (weights == nullptr)
    {
        return AiStatus::InvalidInput;
    }
    const AiStatus status = weights->Validate();
    if (status != AiStatus::Success)
    {
        return status;
    }
    if (weights->m_Config.m_InputDimension != m_Schema.GetObservationDimension()
        || weights->m_Config.m_OutputDimension != m_Schema.GetActionDimension())
    {
        return AiStatus::ShapeMismatch;
    }
    m_Weights = std::move(weights);
    return AiStatus::Success;
}

PolicyResult MlpPolicy::Evaluate(const experiment::Observation& observation)
{
    PolicyResult result;
    result.m_Status = observation.Validate(m_Schema.m_Schema);
    if (result.m_Status != experiment::ExperimentStatus::Success)
    {
        return result;
    }
    const ConstMatrixView<double> input(observation.m_Values.data(), 1, observation.m_Values.size());
    result.m_Status = ToExperimentStatus(EvaluateMlp(*m_Weights, input, m_Scratch, m_Output));
    if (result.m_Status != experiment::ExperimentStatus::Success)
    {
        return result;
    }
    const std::span<const double> output = m_Output.GetValues();
    result.m_Action.m_Values.assign(output.begin(), output.end());
    // PolicySchemaの検査により、Binaryは必ず連続値の後に並びます。
    for (std::size_t index = m_Schema.GetContinuousDimension(); index < result.m_Action.m_Values.size(); ++index)
    {
        result.m_Action.m_Values[index] = result.m_Action.m_Values[index] > 0.0 ? 1.0 : 0.0;
    }
    return result;
}
}
