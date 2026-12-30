#include "Raven/AI/Learning/SgdOptimizer.h"

#include "Raven/AI/Numerics/AiKernels.h"

#include <cmath>
#include <utility>

namespace Raven::ai
{
AiStatus SgdConfig::Validate() const
{
    const bool isValid = std::isfinite(m_LearningRate) && m_LearningRate > 0.0 && std::isfinite(m_Momentum)
        && m_Momentum >= 0.0 && m_Momentum < 1.0 && std::isfinite(m_MaxGradientNorm) && m_MaxGradientNorm >= 0.0;
    return isValid ? AiStatus::Success : AiStatus::InvalidInput;
}

AiStatus SgdOptimizer::Step(const SgdConfig& config, std::span<Parameter> parameters)
{
    AiStatus status = config.Validate();
    if (status != AiStatus::Success)
    {
        return status;
    }
    if (parameters.empty())
    {
        return AiStatus::InvalidInput;
    }
    if (m_States.empty() == false && m_States.size() != parameters.size())
    {
        return AiStatus::ShapeMismatch;
    }

    double gradientNorm = 0.0;
    for (std::size_t index = 0; index < parameters.size(); ++index)
    {
        const Parameter& parameter = parameters[index];
        if ((parameter.m_Weights.GetShape() == parameter.m_Gradients.GetShape()) == false)
        {
            return AiStatus::ShapeMismatch;
        }
        if (m_States.empty() == false && (m_States[index].m_ParameterId != parameter.m_Id
            || (m_States[index].m_Velocity.GetShape() == parameter.m_Weights.GetShape()) == false))
        {
            return AiStatus::ShapeMismatch;
        }
        for (const double gradient : parameter.m_Gradients.GetValues())
        {
            if (std::isfinite(gradient) == false)
            {
                return AiStatus::NonFiniteInput;
            }
            // hypotで累積し、二乗の途中で桁あふれするのを防ぎます。
            gradientNorm = std::hypot(gradientNorm, gradient);
        }
    }
    if (std::isfinite(gradientNorm) == false)
    {
        return AiStatus::NumericalFailure;
    }
    const bool shouldClip = config.m_MaxGradientNorm > 0.0 && gradientNorm > config.m_MaxGradientNorm;
    const double gradientScale = shouldClip ? config.m_MaxGradientNorm / gradientNorm : 1.0;

    // 一部の行列だけが更新された状態を残さないよう、新しい値を別の領域で完成させます。
    std::vector<State> newStates;
    std::vector<BatchMatrix<double>> newWeights;
    newStates.reserve(parameters.size());
    newWeights.reserve(parameters.size());
    for (std::size_t index = 0; index < parameters.size(); ++index)
    {
        const Parameter& parameter = parameters[index];
        State state;
        state.m_ParameterId = parameter.m_Id;
        status = state.m_Velocity.Resize(parameter.m_Weights.GetShape());
        if (status == AiStatus::Success && m_States.empty() == false && config.m_Momentum > 0.0)
        {
            status = AddScaled(config.m_Momentum, std::as_const(m_States[index].m_Velocity).GetView(), state.m_Velocity.GetView());
        }
        if (status == AiStatus::Success)
        {
            status = AddScaled(gradientScale, parameter.m_Gradients.GetView(), state.m_Velocity.GetView());
        }
        BatchMatrix<double> weights = parameter.m_Weights;
        if (status == AiStatus::Success)
        {
            status = AddScaled(-config.m_LearningRate, std::as_const(state.m_Velocity).GetView(), weights.GetView());
        }
        if (status != AiStatus::Success)
        {
            return status;
        }
        newStates.push_back(std::move(state));
        newWeights.push_back(std::move(weights));
    }
    for (std::size_t index = 0; index < parameters.size(); ++index)
    {
        std::swap(parameters[index].m_Weights, newWeights[index]);
    }
    m_States = std::move(newStates);
    m_LastGradientNorm = gradientNorm;
    return AiStatus::Success;
}

double SgdOptimizer::GetLastGradientNorm() const
{
    return m_LastGradientNorm;
}

void SgdOptimizer::Reset()
{
    m_States.clear();
    m_LastGradientNorm = 0.0;
}
}
