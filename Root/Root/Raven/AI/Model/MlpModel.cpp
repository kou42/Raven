#include "Raven/AI/Model/MlpModel.h"

#include "Raven/AI/Model/DenseLayer.h"
#include "Raven/AI/Numerics/AiKernels.h"
#include "Raven/Math/Random/RandomDistribution.h"

#include <cmath>
#include <utility>

namespace Raven::ai
{
AiStatus MlpConfig::Validate() const
{
    if (IsSupportedActivation(m_HiddenActivation) == false || m_InputDimension == 0 || m_OutputDimension == 0)
    {
        return AiStatus::InvalidInput;
    }
    if (m_InputDimension > s_MaxWidth || m_OutputDimension > s_MaxWidth || m_HiddenDimensions.size() > s_MaxHiddenLayers)
    {
        return AiStatus::LimitReached;
    }
    for (const std::size_t width : m_HiddenDimensions)
    {
        if (width == 0)
        {
            return AiStatus::InvalidInput;
        }
        if (width > s_MaxWidth)
        {
            return AiStatus::LimitReached;
        }
    }
    return AiStatus::Success;
}

std::size_t MlpConfig::GetLayerCount() const
{
    return m_HiddenDimensions.size() + 1;
}

TensorShape MlpConfig::GetWeightShape(std::size_t layer) const
{
    const std::size_t input = layer == 0 ? m_InputDimension : m_HiddenDimensions[layer - 1];
    const std::size_t output = layer == m_HiddenDimensions.size() ? m_OutputDimension : m_HiddenDimensions[layer];
    return TensorShape{ output, input };
}

AiStatus MlpWeights::Validate() const
{
    const AiStatus status = m_Config.Validate();
    if (status != AiStatus::Success)
    {
        return status;
    }
    if (m_Layers.size() != m_Config.GetLayerCount())
    {
        return AiStatus::ShapeMismatch;
    }
    for (std::size_t index = 0; index < m_Layers.size(); ++index)
    {
        const Layer& layer = m_Layers[index];
        const TensorShape shape = m_Config.GetWeightShape(index);
        if ((layer.m_Weight.GetShape() == shape) == false
            || (layer.m_Bias.GetShape() == TensorShape{ 1, shape.m_Rows }) == false)
        {
            return AiStatus::ShapeMismatch;
        }
        if (IsAllFinite(layer.m_Weight.GetView()) == false || IsAllFinite(layer.m_Bias.GetView()) == false)
        {
            return AiStatus::NonFiniteInput;
        }
    }
    return AiStatus::Success;
}

AiStatus EvaluateMlp(const MlpWeights& weights, ConstMatrixView<double> input, MlpInferenceScratch& scratch,
    BatchMatrix<double>& output)
{
    const AiStatus configStatus = weights.m_Config.Validate();
    if (configStatus != AiStatus::Success)
    {
        return configStatus;
    }
    // 各行列の形状と値はDenseForwardが検査します。ここでは層の個数だけを確認します。
    if (weights.m_Layers.size() != weights.m_Config.GetLayerCount())
    {
        return AiStatus::ShapeMismatch;
    }
    const std::size_t layerCount = weights.m_Layers.size();
    scratch.m_LayerOutputs.resize(layerCount);
    ConstMatrixView<double> current = input;
    for (std::size_t index = 0; index < layerCount; ++index)
    {
        BatchMatrix<double>& layerOutput = scratch.m_LayerOutputs[index];
        AiStatus status = layerOutput.Resize(TensorShape{ input.GetRows(), weights.m_Config.GetWeightShape(index).m_Rows });
        if (status != AiStatus::Success)
        {
            return status;
        }
        const MlpWeights::Layer& layer = weights.m_Layers[index];
        status = DenseForward(current, layer.m_Weight.GetView(), layer.m_Bias.GetView(), layerOutput.GetView());
        if (status == AiStatus::Success && index + 1 < layerCount)
        {
            status = ActivationForward(weights.m_Config.m_HiddenActivation, layerOutput.GetView(), layerOutput.GetView());
        }
        if (status != AiStatus::Success)
        {
            return status;
        }
        current = std::as_const(layerOutput).GetView();
    }
    // 交換することでコピーを省き、以前のoutputの領域を次回の作業領域として再利用します。
    std::swap(output, scratch.m_LayerOutputs.back());
    return AiStatus::Success;
}

std::optional<MlpModel> MlpModel::Create(const MlpConfig& config, std::uint64_t seed, AiStatus& status)
{
    status = config.Validate();
    if (status != AiStatus::Success)
    {
        return std::nullopt;
    }
    MlpModel model;
    model.m_Config = config;
    math::Xoshiro256StarStar engine(seed);
    for (std::size_t layer = 0; layer < config.GetLayerCount(); ++layer)
    {
        const TensorShape shape = config.GetWeightShape(layer);
        const TensorShape shapes[] = { shape, TensorShape{ 1, shape.m_Rows } };
        const char* const pSuffixes[] = { "weight", "bias" };
        for (std::size_t kind = 0; kind < 2; ++kind)
        {
            Parameter parameter;
            parameter.m_Id = static_cast<std::uint32_t>(model.m_Parameters.size());
            parameter.m_Name = "layer" + std::to_string(layer) + "." + pSuffixes[kind];
            status = parameter.m_Weights.Resize(shapes[kind]);
            if (status == AiStatus::Success)
            {
                status = parameter.m_Gradients.Resize(shapes[kind]);
            }
            if (status != AiStatus::Success)
            {
                return std::nullopt;
            }
            model.m_Parameters.push_back(std::move(parameter));
        }
        // 層を通るたびに値の分散が大きく変わるのを防ぐ初期値です。バイアスは0のままにします。
        // ReLUを通る層はHeの一様分布 sqrt(6/入力数)、それ以外はGlorotの一様分布 sqrt(6/(入力数+出力数)) を使います。
        const bool isReLU = config.m_HiddenActivation == Activation::ReLU && layer + 1 < config.GetLayerCount();
        const double fan = static_cast<double>(isReLU ? shape.m_Columns : shape.m_Columns + shape.m_Rows);
        const double limit = std::sqrt(6.0 / fan);
        BatchMatrix<double>& weights = model.m_Parameters[layer * 2].m_Weights;
        for (double& value : weights.GetValues())
        {
            value = math::SampleUniform(engine, -limit, limit);
        }
    }
    model.m_Activations.resize(config.GetLayerCount() + 1);
    model.m_NewGradients.resize(model.m_Parameters.size());
    return model;
}

AiStatus MlpModel::Forward(ConstMatrixView<double> input, ForwardToken& token)
{
    m_HasForward = false;
    ++m_Generation;
    if (input.IsValid() == false)
    {
        return AiStatus::InvalidInput;
    }
    if (input.GetColumns() != m_Config.m_InputDimension)
    {
        return AiStatus::ShapeMismatch;
    }
    // 呼び出し側がbatchの領域を再利用しても逆伝播できるよう、入力もコピーします。
    AiStatus status = m_Activations[0].Resize(input.GetShape());
    if (status == AiStatus::Success)
    {
        status = ActivationForward(Activation::Linear, input, m_Activations[0].GetView());
    }
    for (std::size_t layer = 0; status == AiStatus::Success && layer < m_Config.GetLayerCount(); ++layer)
    {
        BatchMatrix<double>& output = m_Activations[layer + 1];
        status = output.Resize(TensorShape{ input.GetRows(), m_Config.GetWeightShape(layer).m_Rows });
        if (status == AiStatus::Success)
        {
            status = DenseForward(m_Activations[layer].GetView(), m_Parameters[layer * 2].m_Weights.GetView(),
                m_Parameters[layer * 2 + 1].m_Weights.GetView(), output.GetView());
        }
        if (status == AiStatus::Success && layer + 1 < m_Config.GetLayerCount())
        {
            status = ActivationForward(m_Config.m_HiddenActivation, output.GetView(), output.GetView());
        }
    }
    if (status != AiStatus::Success)
    {
        return status;
    }
    m_HasForward = true;
    token = ForwardToken{ m_Generation, input.GetRows() };
    return AiStatus::Success;
}

ConstMatrixView<double> MlpModel::GetOutput() const
{
    return m_HasForward ? m_Activations.back().GetView() : ConstMatrixView<double>();
}

AiStatus MlpModel::Backward(const ForwardToken& token, ConstMatrixView<double> outputGradient)
{
    if (m_HasForward == false || token.m_Generation != m_Generation)
    {
        return AiStatus::StaleCache;
    }
    if (outputGradient.IsValid() == false)
    {
        return AiStatus::InvalidInput;
    }
    if (token.m_BatchSize != outputGradient.GetRows() || outputGradient.GetColumns() != m_Config.m_OutputDimension)
    {
        return AiStatus::ShapeMismatch;
    }

    // 途中の層で失敗しても一部の層だけに加算しないよう、すべて計算してから反映します。
    BatchMatrix<double> current;
    AiStatus status = current.Resize(outputGradient.GetShape());
    if (status == AiStatus::Success)
    {
        status = ActivationForward(Activation::Linear, outputGradient, current.GetView());
    }
    for (std::size_t remaining = m_Config.GetLayerCount(); status == AiStatus::Success && remaining > 0; --remaining)
    {
        const std::size_t layer = remaining - 1;
        if (remaining < m_Config.GetLayerCount())
        {
            status = ActivationBackward(m_Config.m_HiddenActivation, m_Activations[layer + 1].GetView(), current.GetView());
            if (status != AiStatus::Success)
            {
                break;
            }
        }
        BatchMatrix<double>& weightGradient = m_NewGradients[layer * 2];
        BatchMatrix<double>& biasGradient = m_NewGradients[layer * 2 + 1];
        const TensorShape shape = m_Config.GetWeightShape(layer);
        status = weightGradient.Resize(shape);
        if (status == AiStatus::Success)
        {
            status = biasGradient.Resize(TensorShape{ 1, shape.m_Rows });
        }
        if (status == AiStatus::Success)
        {
            status = DenseParameterGradient(m_Activations[layer].GetView(), current.GetView(), weightGradient.GetView(),
                biasGradient.GetView());
        }
        if (status == AiStatus::Success && layer > 0)
        {
            BatchMatrix<double> previous;
            status = previous.Resize(TensorShape{ token.m_BatchSize, shape.m_Columns });
            if (status == AiStatus::Success)
            {
                status = DenseInputGradient(m_Parameters[layer * 2].m_Weights.GetView(), current.GetView(), previous.GetView());
            }
            std::swap(current, previous);
        }
    }
    // 以前の勾配との合計も、反映する前に有限であることを確認します。
    for (std::size_t index = 0; status == AiStatus::Success && index < m_Parameters.size(); ++index)
    {
        status = AddScaled(1.0, m_Parameters[index].m_Gradients.GetView(), m_NewGradients[index].GetView());
    }
    if (status != AiStatus::Success)
    {
        return status;
    }
    for (std::size_t index = 0; index < m_Parameters.size(); ++index)
    {
        std::swap(m_Parameters[index].m_Gradients, m_NewGradients[index]);
    }
    return AiStatus::Success;
}

void MlpModel::ZeroGradients()
{
    for (Parameter& parameter : m_Parameters)
    {
        parameter.m_Gradients.Fill(0.0);
    }
}

const MlpConfig& MlpModel::GetConfig() const
{
    return m_Config;
}

std::span<const Parameter> MlpModel::GetParameters() const
{
    return m_Parameters;
}

std::span<Parameter> MlpModel::GetMutableParameters()
{
    m_HasForward = false;
    return m_Parameters;
}

std::shared_ptr<const MlpWeights> MlpModel::CreateSnapshot() const
{
    auto weights = std::make_shared<MlpWeights>();
    weights->m_Config = m_Config;
    for (std::size_t layer = 0; layer < m_Config.GetLayerCount(); ++layer)
    {
        weights->m_Layers.push_back({ m_Parameters[layer * 2].m_Weights, m_Parameters[layer * 2 + 1].m_Weights });
    }
    return weights;
}

AiStatus MlpModel::Restore(const MlpWeights& weights)
{
    const AiStatus status = weights.Validate();
    if (status != AiStatus::Success)
    {
        return status;
    }
    if ((weights.m_Config == m_Config) == false)
    {
        return AiStatus::ShapeMismatch;
    }
    m_HasForward = false;
    for (std::size_t layer = 0; layer < m_Config.GetLayerCount(); ++layer)
    {
        m_Parameters[layer * 2].m_Weights = weights.m_Layers[layer].m_Weight;
        m_Parameters[layer * 2 + 1].m_Weights = weights.m_Layers[layer].m_Bias;
    }
    return AiStatus::Success;
}
}
