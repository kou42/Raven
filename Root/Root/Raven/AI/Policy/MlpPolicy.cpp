#include "Raven/AI/Policy/MlpPolicy.h"

#include "Raven/AI/Numerics/StableMath.h"

#include <numeric>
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
    policy.m_CategoryCounts = schema.GetCategoryCounts();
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
        || weights->m_Config.m_OutputDimension != m_Schema.GetModelOutputDimension())
    {
        return AiStatus::ShapeMismatch;
    }
    m_Weights = std::move(weights);
    return AiStatus::Success;
}

PolicyResult MlpPolicy::Evaluate(const experiment::Observation& observation)
{
    return Evaluate(observation, {});
}

PolicyResult MlpPolicy::Evaluate(const experiment::Observation& observation, std::span<const bool> allowed)
{
    PolicyResult result;
    const std::size_t logitCount = std::accumulate(m_CategoryCounts.begin(), m_CategoryCounts.end(), std::size_t(0));
    if (allowed.empty() == false && allowed.size() != logitCount)
    {
        return result;
    }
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
    const std::size_t scalarDimension = output.size() - logitCount;
    result.m_Action.m_Values.assign(output.begin(), output.begin() + static_cast<std::ptrdiff_t>(scalarDimension));
    // PolicySchemaの検査により、Binaryは必ず連続値の後、Categoricalはその後に並びます。
    for (std::size_t index = m_Schema.GetContinuousDimension(); index < result.m_Action.m_Values.size(); ++index)
    {
        result.m_Action.m_Values[index] = result.m_Action.m_Values[index] > 0.0 ? 1.0 : 0.0;
    }
    std::size_t begin = 0;
    for (const std::size_t count : m_CategoryCounts)
    {
        std::size_t category = 0;
        const AiStatus status = SelectCategory(output.subspan(scalarDimension + begin, count),
            allowed.empty() ? allowed : allowed.subspan(begin, count), category);
        if (status != AiStatus::Success)
        {
            // 途中まで決めた行動を、有効な結果として使わせないためです。
            return { {}, ToExperimentStatus(status) };
        }
        result.m_Action.m_Values.push_back(static_cast<double>(category));
        begin += count;
    }
    return result;
}
}
