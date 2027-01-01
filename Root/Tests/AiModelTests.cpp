#include "AiTestSupport.h"
#include "Raven/AI/Learning/Trainer.h"
#include "Raven/AI/Model/DenseLayer.h"
#include "Raven/AI/Model/Loss.h"
#include "Raven/AI/Model/MlpModel.h"
#include "Raven/AI/Numerics/AiKernels.h"
#include "Raven/Math/AutomaticDifferentiation/Reverse/ReverseGradient.h"
#include "Raven/Math/Random/RandomDistribution.h"

#include <algorithm>
#include <array>
#include <limits>
#include <utility>

namespace
{
namespace Ai = Raven::ai;
namespace Math = Raven::math;
using AiTest::Check;
using AiTest::CheckStatus;
using AiTest::Near;
using AiStatus = Ai::AiStatus;
using TensorShape = Ai::TensorShape;
using Matrix = Ai::BatchMatrix<double>;

Matrix Make(std::size_t rows, std::size_t columns, std::initializer_list<double> values)
{
    Matrix matrix;
    CheckStatus(matrix.Assign(TensorShape{ rows, columns }, std::span<const double>(values.begin(), values.size())),
        AiStatus::Success, "matrix fixture");
    return matrix;
}

Ai::MlpModel MakeModel(const Ai::MlpConfig& config, std::uint64_t seed)
{
    AiStatus status = AiStatus::InvalidInput;
    auto model = Ai::MlpModel::Create(config, seed, status);
    CheckStatus(status, AiStatus::Success, "model fixture");
    return std::move(*model);
}

bool HasSameWeights(const Ai::MlpModel& left, const Ai::MlpModel& right)
{
    for (std::size_t index = 0; index < left.GetParameters().size(); ++index)
    {
        const auto a = left.GetParameters()[index].m_Weights.GetValues();
        const auto b = right.GetParameters()[index].m_Weights.GetValues();
        if (std::equal(a.begin(), a.end(), b.begin(), b.end()) == false)
        {
            return false;
        }
    }
    return true;
}

bool IsGradientClose(double actual, double expected)
{
    // ゼロ付近では相対誤差が意味を持たないため、絶対誤差と相対誤差のどちらかを満たせば合格とします。
    const double difference = std::abs(actual - expected);
    return difference <= 1e-7 || difference <= 1e-5 * std::max(std::abs(actual), std::abs(expected));
}

void TestConfigAndCreation()
{
    AiStatus status = AiStatus::Success;
    Check(Ai::MlpModel::Create({ 0, {}, 1 }, 1, status).has_value() == false && status == AiStatus::InvalidInput, "zero input");
    Check(Ai::MlpModel::Create({ 1, { 0 }, 1 }, 1, status).has_value() == false && status == AiStatus::InvalidInput, "zero hidden");
    Check(Ai::MlpModel::Create({ 1, { 4097 }, 1 }, 1, status).has_value() == false && status == AiStatus::LimitReached, "wide hidden");
    Check(Ai::MlpModel::Create({ 1, std::vector<std::size_t>(9, 1), 1 }, 1, status).has_value() == false
        && status == AiStatus::LimitReached, "deep model");
    Check(Ai::MlpModel::Create({ 1, {}, 1, static_cast<Ai::Activation>(99) }, 1, status).has_value() == false
        && status == AiStatus::InvalidInput, "unknown activation");

    const Ai::MlpConfig config{ 3, { 5, 4 }, 2, Ai::Activation::Tanh };
    const auto model = MakeModel(config, 11);
    Check(HasSameWeights(model, MakeModel(config, 11)), "same seed");
    Check(HasSameWeights(model, MakeModel(config, 12)) == false, "different seed");
    Check(model.GetParameters().size() == 6, "parameter count");
    Check(model.GetParameters()[2].m_Name == "layer1.weight" && model.GetParameters()[2].m_Id == 2, "parameter identity");
    Check(model.GetParameters()[2].m_Weights.GetShape() == TensorShape{ 4, 5 }, "weight shape");
}

void TestDenseForward()
{
    const auto input = Make(2, 2, { 1, 2, 3, 4 });
    const auto weight = Make(3, 2, { 1, 0, 0, 1, 2, -1 });
    const auto bias = Make(1, 3, { 10, 20, 30 });
    auto output = Make(2, 3, { 0, 0, 0, 0, 0, 0 });
    CheckStatus(Ai::DenseForward(input.GetView(), weight.GetView(), bias.GetView(), output.GetView()), AiStatus::Success, "dense");
    const std::array<double, 6> expected{ 11, 22, 30, 13, 24, 32 };
    Check(std::ranges::equal(output.GetValues(), expected), "dense hand calculation");
    const auto badBias = Make(1, 3, { 1, std::nan(""), 1 });
    CheckStatus(Ai::DenseForward(input.GetView(), weight.GetView(), badBias.GetView(), output.GetView()), AiStatus::NonFiniteInput, "bad bias");
    Check(std::ranges::equal(output.GetValues(), expected), "bad bias keeps output");
}

void TestLoss()
{
    const auto prediction = Make(2, 2, { 1, 2, 3, -2 });
    const auto target = Make(2, 2, { 0, 1, 1, 1 });
    const Ai::LossConfig config{ 1, 2.0, 3.0 };
    Ai::LossResult result;
    Matrix gradient;
    CheckStatus(Ai::ComputeLoss(config, prediction.GetView(), target.GetView(), result, gradient), AiStatus::Success, "loss");
    // (1² + 2²)/2 と、(log(1+e^-2) + log(1+e^2))/2 です。
    Check(Near(result.m_Continuous, 2.5, 1e-15), "continuous loss");
    Check(Near(result.m_Binary, (0.12692801104297250 + 2.1269280110429727) / 2, 1e-15), "binary loss");
    Check(Near(result.m_Total, 2.0 * result.m_Continuous + 3.0 * result.m_Binary, 1e-15), "weighted loss");
    Check(Near(gradient(0, 0), 2.0, 1e-15) && Near(gradient(1, 0), 4.0, 1e-15), "continuous gradient");
    Check(Near(gradient(0, 1), 1.5 * (0.88079707797788243 - 1.0), 1e-15), "binary gradient");

    const auto before = result;
    CheckStatus(Ai::ComputeLoss(config, prediction.GetView(), Make(2, 2, { 0, 1, 1, 1.5 }).GetView(), result, gradient),
        AiStatus::InvalidInput, "binary target range");
    CheckStatus(Ai::ComputeLoss({ 3 }, prediction.GetView(), target.GetView(), result, gradient), AiStatus::ShapeMismatch, "continuous dimension");
    CheckStatus(Ai::ComputeLoss({ 1, -1.0, 1.0 }, prediction.GetView(), target.GetView(), result, gradient), AiStatus::InvalidInput, "negative weight");
    CheckStatus(Ai::ComputeLoss({ 2 }, Make(1, 2, { 1e200, 0 }).GetView(), Make(1, 2, { 0, 0 }).GetView(), result, gradient),
        AiStatus::NumericalFailure, "loss overflow");
    Check(result.m_Total == before.m_Total && Near(gradient(0, 0), 2.0, 1e-15), "rejected loss keeps output");
    const auto extreme = Make(1, 2, { 1000, -1000 });
    CheckStatus(Ai::ComputeLoss({ 0 }, extreme.GetView(), Make(1, 2, { 0, 1 }).GetView(), result, gradient), AiStatus::Success, "extreme logits");
    Check(result.m_Binary == 2000.0, "extreme logits value");
}

void TestCategoricalLoss()
{
    // 出力は連続値1、二値1、3択、2択の順です。正解の行列では、選択ごとに番号を1列で持ちます。
    const Ai::LossConfig config{ 1, 1.0, 1.0, { 3, 2 }, 2.0 };
    Check(config.GetTargetDimension(7) == 4, "target dimension");
    const auto prediction = Make(2, 7, { 1, 0, 1, 2, 3, 0, 0, 0, 0, 0, 0, 0, 2, -1 });
    const auto target = Make(2, 4, { 0, 1, 1, 0, 0, 1, 2, 1 });
    Ai::LossResult result;
    Matrix gradient;
    CheckStatus(Ai::ComputeLoss(config, prediction.GetView(), target.GetView(), result, gradient), AiStatus::Success, "categorical loss");
    // 1行目は1.40760596...とlog 2、2行目はlog 3とlog(1+e^3)です。
    const double expected = (1.4076059644443804 + std::log(2.0) + std::log(3.0) + 3.0485873515737421) / 2;
    Check(Near(result.m_Categorical, expected, 1e-14), "categorical loss value");
    Check(Near(result.m_Total, result.m_Continuous + result.m_Binary + 2.0 * expected, 1e-14), "categorical weight");
    Check(Near(gradient(0, 3), 0.24472847105479764 - 1.0, 1e-15) && Near(gradient(0, 5), -0.5, 1e-15), "categorical gradient");

    const auto logits = Make(1, 7, { 1, 0, 1, 2, 3, 0.5, -0.5 });
    const auto labels = Make(1, 4, { 0, 1, 1, 0 });
    CheckStatus(Ai::ComputeLoss(config, logits.GetView(), labels.GetView(), result, gradient), AiStatus::Success, "tape fixture");
    const auto tape = Math::ReverseGradient([](const auto& z)
    {
        return (Log(Exp(z[0]) + Exp(z[1]) + Exp(z[2])) - z[1] + Log(Exp(z[3]) + Exp(z[4])) - z[3]) * 2.0;
    }, std::array<double, 5>{ 1, 2, 3, 0.5, -0.5 });
    Check(tape.m_IsValid && Near(tape.m_Value, 2.0 * result.m_Categorical, 1e-13), "categorical loss matches tape");
    for (std::size_t index = 0; index < 5; ++index)
    {
        Check(IsGradientClose(gradient(0, 2 + index), tape.m_Gradient[index]), "categorical gradient matches tape");
    }

    const double before = result.m_Total;
    for (const double invalid : { -1.0, 3.0, 0.5 })
    {
        CheckStatus(Ai::ComputeLoss(config, logits.GetView(), Make(1, 4, { 0, 1, invalid, 0 }).GetView(), result, gradient),
            AiStatus::InvalidInput, "invalid category");
    }
    CheckStatus(Ai::ComputeLoss(config, logits.GetView(), logits.GetView(), result, gradient), AiStatus::ShapeMismatch, "one-hot target");
    CheckStatus(Ai::ComputeLoss({ 1, 1.0, 1.0, { 1 } }, logits.GetView(), labels.GetView(), result, gradient), AiStatus::InvalidInput, "single category");
    CheckStatus(Ai::ComputeLoss({ 1, 1.0, 1.0, { 7 } }, logits.GetView(), labels.GetView(), result, gradient), AiStatus::ShapeMismatch, "too many categories");
    CheckStatus(Ai::ComputeLoss({ 1, 1.0, 1.0, { 3, 2 }, -1.0 }, logits.GetView(), labels.GetView(), result, gradient), AiStatus::InvalidInput,
        "categorical weight sign");
    Check(result.m_Total == before, "rejected categorical loss keeps output");
}

void TestCategoricalBackward()
{
    auto model = MakeModel({ 2, { 3 }, 5, Ai::Activation::Tanh }, 5);
    const auto inputs = Make(3, 2, { 0.3, -0.7, 1.1, 0.4, -0.9, 0.8 });
    const auto targets = Make(3, 3, { 0.5, 1, 2, -0.2, 0, 0, 0.8, 1, 1 });
    const Ai::LossConfig config{ 1, 1.5, 0.7, { 3 }, 1.3 };
    Ai::LossResult loss;
    Matrix gradient;
    Ai::MlpModel::ForwardToken token;
    const auto compute = [&]()
    {
        CheckStatus(model.Forward(inputs.GetView(), token), AiStatus::Success, "categorical forward");
        CheckStatus(Ai::ComputeLoss(config, model.GetOutput(), targets.GetView(), loss, gradient), AiStatus::Success, "categorical model loss");
        return loss.m_Total;
    };
    compute();
    CheckStatus(model.Backward(token, gradient.GetView()), AiStatus::Success, "categorical backward");
    for (std::size_t parameter = 0; parameter < model.GetParameters().size(); ++parameter)
    {
        for (std::size_t index = 0; index < model.GetParameters()[parameter].m_Weights.GetValues().size(); ++index)
        {
            constexpr double step = 1e-5;
            const double value = model.GetParameters()[parameter].m_Weights.GetValues()[index];
            model.GetMutableParameters()[parameter].m_Weights.GetValues()[index] = value + step;
            const double plus = compute();
            model.GetMutableParameters()[parameter].m_Weights.GetValues()[index] = value - step;
            const double minus = compute();
            model.GetMutableParameters()[parameter].m_Weights.GetValues()[index] = value;
            Check(IsGradientClose(model.GetParameters()[parameter].m_Gradients.GetValues()[index], (plus - minus) / (2.0 * step)),
                "categorical gradient matches difference");
        }
    }
}

// 入力2、隠れ層3、出力2（連続値1、logit 1）、sample 4件のモデルです。
constexpr std::size_t s_ParameterCount = 3 * 2 + 3 + 2 * 3 + 2;
constexpr std::array<std::array<double, 2>, 4> s_Inputs{ { { 0.3, -0.7 }, { 1.1, 0.4 }, { -0.9, 0.8 }, { 0.2, 1.3 } } };
constexpr std::array<std::array<double, 2>, 4> s_Targets{ { { 0.5, 1.0 }, { -0.2, 0.0 }, { 0.8, 1.0 }, { 0.1, 0.0 } } };

// 手動の逆伝播とは独立に、同じ損失をスカラーの式で書いたものです。ReverseTapeの参照値に使います。
template<class TValue>
TValue ScalarLoss(const std::array<TValue, s_ParameterCount>& p, Ai::Activation activation)
{
    TValue total = p[0] * 0.0;
    for (std::size_t sample = 0; sample < 4; ++sample)
    {
        std::array<TValue, 3> hidden{};
        for (std::size_t unit = 0; unit < 3; ++unit)
        {
            const TValue sum = p[unit * 2] * s_Inputs[sample][0] + p[unit * 2 + 1] * s_Inputs[sample][1] + p[6 + unit];
            if (activation == Ai::Activation::Tanh)
            {
                hidden[unit] = 1.0 - 2.0 / (Exp(sum * 2.0) + 1.0);
            }
            else if (activation == Ai::Activation::ReLU)
            {
                hidden[unit] = sum > 0.0 ? sum : sum * 0.0;
            }
            else
            {
                hidden[unit] = sum;
            }
        }
        std::array<TValue, 2> output{};
        for (std::size_t unit = 0; unit < 2; ++unit)
        {
            output[unit] = p[9 + unit * 3] * hidden[0] + p[10 + unit * 3] * hidden[1] + p[11 + unit * 3] * hidden[2] + p[15 + unit];
        }
        const TValue difference = output[0] - s_Targets[sample][0];
        total = total + difference * difference * 1.5 + (Log(Exp(output[1]) + 1.0) - output[1] * s_Targets[sample][1]) * 0.7;
    }
    return total / 4.0;
}

void TestGradients(Ai::Activation activation)
{
    auto model = MakeModel({ 2, { 3 }, 2, activation }, 5);
    Matrix inputs;
    Matrix targets;
    CheckStatus(inputs.Assign({ 4, 2 }, std::span<const double>(&s_Inputs[0][0], 8)), AiStatus::Success, "inputs");
    CheckStatus(targets.Assign({ 4, 2 }, std::span<const double>(&s_Targets[0][0], 8)), AiStatus::Success, "targets");
    const Ai::LossConfig lossConfig{ 1, 1.5, 0.7 };

    // ReLUの微分できない点から離れるよう、バイアスも0以外にします。
    {
        const auto parameters = model.GetMutableParameters();
        for (std::size_t index = 1; index < parameters.size(); index += 2)
        {
            double value = 0.11;
            for (double& bias : parameters[index].m_Weights.GetValues())
            {
                bias = value;
                value = -value * 1.7;
            }
        }
    }
    const auto computeLoss = [&](Ai::LossResult& loss, Matrix& gradient, Ai::MlpModel::ForwardToken& token)
    {
        CheckStatus(model.Forward(inputs.GetView(), token), AiStatus::Success, "forward");
        CheckStatus(Ai::ComputeLoss(lossConfig, model.GetOutput(), targets.GetView(), loss, gradient), AiStatus::Success, "loss");
    };
    Ai::LossResult loss;
    Matrix gradient;
    Ai::MlpModel::ForwardToken token;
    computeLoss(loss, gradient, token);
    CheckStatus(model.Backward(token, gradient.GetView()), AiStatus::Success, "backward");

    std::array<double, s_ParameterCount> flat{};
    std::array<double, s_ParameterCount> manual{};
    std::size_t flatIndex = 0;
    for (const Ai::Parameter& parameter : model.GetParameters())
    {
        for (std::size_t index = 0; index < parameter.m_Weights.GetValues().size(); ++index)
        {
            flat[flatIndex] = parameter.m_Weights.GetValues()[index];
            manual[flatIndex] = parameter.m_Gradients.GetValues()[index];
            ++flatIndex;
        }
    }
    Check(flatIndex == s_ParameterCount, "flat parameter count");

    const auto tape = Math::ReverseGradient([activation](const auto& p) { return ScalarLoss(p, activation); }, flat);
    Check(tape.m_IsValid && Near(tape.m_Value, loss.m_Total, 1e-12), "forward matches tape");
    double maxTapeError = 0.0;
    double maxDifferenceError = 0.0;
    flatIndex = 0;
    for (std::size_t parameterIndex = 0; parameterIndex < 4; ++parameterIndex)
    {
        const std::size_t count = model.GetParameters()[parameterIndex].m_Weights.GetValues().size();
        for (std::size_t index = 0; index < count; ++index)
        {
            constexpr double step = 1e-5;
            Ai::LossResult plus;
            Ai::LossResult minus;
            model.GetMutableParameters()[parameterIndex].m_Weights.GetValues()[index] = flat[flatIndex] + step;
            computeLoss(plus, gradient, token);
            model.GetMutableParameters()[parameterIndex].m_Weights.GetValues()[index] = flat[flatIndex] - step;
            computeLoss(minus, gradient, token);
            model.GetMutableParameters()[parameterIndex].m_Weights.GetValues()[index] = flat[flatIndex];
            const double difference = (plus.m_Total - minus.m_Total) / (2.0 * step);
            Check(IsGradientClose(manual[flatIndex], difference), "manual gradient matches central difference");
            Check(IsGradientClose(manual[flatIndex], tape.m_Gradient[flatIndex]), "manual gradient matches tape");
            maxDifferenceError = std::max(maxDifferenceError, std::abs(manual[flatIndex] - difference));
            maxTapeError = std::max(maxTapeError, std::abs(manual[flatIndex] - tape.m_Gradient[flatIndex]));
            ++flatIndex;
        }
    }
    std::printf("gradient activation=%d max abs error: central difference %.3g, tape %.3g\n", static_cast<int>(activation),
        maxDifferenceError, maxTapeError);

    // 2回の逆伝播で勾配が加算され、ZeroGradientsで0へ戻ることを確認します。
    model.ZeroGradients();
    computeLoss(loss, gradient, token);
    CheckStatus(model.Backward(token, gradient.GetView()), AiStatus::Success, "first accumulation");
    CheckStatus(model.Backward(token, gradient.GetView()), AiStatus::Success, "second accumulation");
    Check(Near(model.GetParameters()[0].m_Gradients.GetValues()[0], 2.0 * manual[0], 1e-14), "gradient accumulation");
    model.ZeroGradients();
    Check(model.GetParameters()[0].m_Gradients.GetValues()[0] == 0.0, "zero gradients");
}

void TestCacheLifetime()
{
    auto model = MakeModel({ 2, { 3 }, 1 }, 1);
    const auto inputs = Make(2, 2, { 1, 2, 3, 4 });
    const auto gradient = Make(2, 1, { 1, 1 });
    Ai::MlpModel::ForwardToken token;
    CheckStatus(model.Backward(token, gradient.GetView()), AiStatus::StaleCache, "backward before forward");
    CheckStatus(model.Forward(inputs.GetView(), token), AiStatus::Success, "forward");
    CheckStatus(model.Backward(token, Make(1, 1, { 1 }).GetView()), AiStatus::ShapeMismatch, "batch mismatch");
    CheckStatus(model.Backward(token, Make(2, 1, { 1, std::nan("") }).GetView()), AiStatus::NonFiniteInput, "nonfinite gradient");
    Check(std::ranges::all_of(model.GetParameters()[2].m_Gradients.GetValues(), [](double x) { return x == 0.0; }),
        "failed backward keeps gradients");
    const auto oldToken = token;
    CheckStatus(model.Forward(inputs.GetView(), token), AiStatus::Success, "second forward");
    CheckStatus(model.Backward(oldToken, gradient.GetView()), AiStatus::StaleCache, "old token");
    static_cast<void>(model.GetMutableParameters());
    CheckStatus(model.Backward(token, gradient.GetView()), AiStatus::StaleCache, "changed parameters");
    Check(model.GetOutput().IsValid() == false, "output invalid after parameter access");
    CheckStatus(model.Forward(Make(1, 3, { 1, 2, 3 }).GetView(), token), AiStatus::ShapeMismatch, "input width");
    CheckStatus(model.Forward({}, token), AiStatus::InvalidInput, "empty input");
}

void TestSnapshot()
{
    auto model = MakeModel({ 2, { 8, 8 }, 2, Ai::Activation::Tanh }, 3);
    const auto inputs = Make(2, 2, { 1, 2, -3, 0.5 });
    const auto snapshot = model.CreateSnapshot();
    CheckStatus(snapshot->Validate(), AiStatus::Success, "snapshot");
    Ai::MlpModel::ForwardToken token;
    CheckStatus(model.Forward(inputs.GetView(), token), AiStatus::Success, "forward");
    Ai::MlpInferenceScratch scratch;
    Matrix output;
    CheckStatus(Ai::EvaluateMlp(*snapshot, inputs.GetView(), scratch, output), AiStatus::Success, "evaluate");
    const std::vector<double> first(output.GetValues().begin(), output.GetValues().end());
    Check(std::equal(first.begin(), first.end(), model.GetOutput().GetData()), "snapshot matches model");
    model.GetMutableParameters()[0].m_Weights.Fill(9.0);
    CheckStatus(Ai::EvaluateMlp(*snapshot, inputs.GetView(), scratch, output), AiStatus::Success, "evaluate again");
    Check(std::ranges::equal(output.GetValues(), first), "snapshot is independent and repeatable");
    CheckStatus(model.Restore(*snapshot), AiStatus::Success, "restore");
    Check(HasSameWeights(model, MakeModel({ 2, { 8, 8 }, 2, Ai::Activation::Tanh }, 3)), "restored weights");

    Ai::MlpWeights broken = *snapshot;
    broken.m_Layers.pop_back();
    CheckStatus(broken.Validate(), AiStatus::ShapeMismatch, "missing layer");
    CheckStatus(Ai::EvaluateMlp(broken, inputs.GetView(), scratch, output), AiStatus::ShapeMismatch, "evaluate missing layer");
    broken = *snapshot;
    broken.m_Layers[1].m_Weight = Make(1, 1, { 1 });
    CheckStatus(broken.Validate(), AiStatus::ShapeMismatch, "wrong weight shape");
    CheckStatus(Ai::EvaluateMlp(broken, inputs.GetView(), scratch, output), AiStatus::ShapeMismatch, "evaluate wrong shape");
    broken = *snapshot;
    broken.m_Layers[2].m_Bias.Fill(std::nan(""));
    CheckStatus(broken.Validate(), AiStatus::NonFiniteInput, "nonfinite weight");
    CheckStatus(Ai::EvaluateMlp(broken, inputs.GetView(), scratch, output), AiStatus::NonFiniteInput, "evaluate nonfinite");
    CheckStatus(model.Restore(broken), AiStatus::NonFiniteInput, "restore nonfinite");
    Check(std::ranges::equal(output.GetValues(), first), "failed evaluate keeps output");
    CheckStatus(MakeModel({ 2, { 8 }, 2 }, 1).Restore(*snapshot), AiStatus::ShapeMismatch, "restore other config");
}

void TestOptimizer()
{
    std::vector<Ai::Parameter> parameters(2);
    parameters[0] = { 0, "a", Make(1, 2, { 1, 2 }), Make(1, 2, { 3, 0 }) };
    parameters[1] = { 1, "b", Make(1, 1, { 5 }), Make(1, 1, { 4 }) };
    Ai::SgdOptimizer optimizer;
    CheckStatus(optimizer.Step({ 0.1, 0.5 }, parameters), AiStatus::Success, "sgd step");
    Check(Near(parameters[0].m_Weights(0, 0), 0.7, 1e-15) && parameters[0].m_Weights(0, 1) == 2.0, "sgd values");
    Check(Near(optimizer.GetLastGradientNorm(), 5.0, 1e-15), "gradient norm");
    CheckStatus(optimizer.Step({ 0.1, 0.5 }, parameters), AiStatus::Success, "momentum step");
    Check(Near(parameters[0].m_Weights(0, 0), 0.7 - 0.1 * 4.5, 1e-15), "momentum values");

    const double before = parameters[0].m_Weights(0, 0);
    parameters[1].m_Gradients(0, 0) = std::nan("");
    CheckStatus(optimizer.Step({ 0.1 }, parameters), AiStatus::NonFiniteInput, "nonfinite gradient");
    parameters[1].m_Gradients(0, 0) = 1e300;
    CheckStatus(optimizer.Step({ 1e300 }, parameters), AiStatus::NumericalFailure, "overflow update");
    Check(parameters[0].m_Weights(0, 0) == before, "failed step changes nothing");
    parameters[1].m_Gradients(0, 0) = 4.0;
    parameters[1].m_Id = 7;
    CheckStatus(optimizer.Step({ 0.1 }, parameters), AiStatus::ShapeMismatch, "parameter identity");
    CheckStatus(optimizer.Step({ 0.1 }, std::span(parameters).first(1)), AiStatus::ShapeMismatch, "parameter count");
    for (const double invalid : { 0.0, -0.1, std::nan(""), std::numeric_limits<double>::infinity() })
    {
        CheckStatus(optimizer.Step({ invalid }, parameters), AiStatus::InvalidInput, "learning rate");
    }
    CheckStatus(optimizer.Step({ 0.1, 1.0 }, parameters), AiStatus::InvalidInput, "momentum range");

    optimizer.Reset();
    parameters[0].m_Weights = Make(1, 2, { 1, 2 });
    parameters[1].m_Weights = Make(1, 1, { 5 });
    CheckStatus(optimizer.Step({ 0.1, 0.0, 1.0 }, parameters), AiStatus::Success, "clipped step");
    Check(Near(parameters[0].m_Weights(0, 0), 1 - 0.1 * 0.6, 1e-15) && Near(parameters[1].m_Weights(0, 0), 5 - 0.1 * 0.8, 1e-15),
        "clipped values");
}

void TestLinearRegression()
{
    // y0 = 2a - 3b + 0.5、y1 = -a + 0.25b - 1 を復元します。
    Math::Xoshiro256StarStar engine(100);
    Matrix inputs;
    Matrix targets;
    CheckStatus(inputs.Resize({ 64, 2 }), AiStatus::Success, "regression inputs");
    CheckStatus(targets.Resize({ 64, 2 }), AiStatus::Success, "regression targets");
    for (std::size_t row = 0; row < 64; ++row)
    {
        const double a = Math::SampleUniform(engine, -1.0, 1.0);
        const double b = Math::SampleUniform(engine, -1.0, 1.0);
        inputs(row, 0) = a;
        inputs(row, 1) = b;
        targets(row, 0) = 2.0 * a - 3.0 * b + 0.5;
        targets(row, 1) = -a + 0.25 * b - 1.0;
    }
    Ai::TrainConfig config;
    config.m_Optimizer.m_LearningRate = 0.1;
    config.m_Loss.m_ContinuousDimension = 2;
    config.m_MaxEpochs = 500;
    config.m_BatchSize = 16;
    config.m_TargetLoss = 1e-20;
    auto model = MakeModel({ 2, {}, 2 }, 1);
    Ai::TrainMetrics metrics;
    CheckStatus(Ai::Train(config, { inputs.GetView(), targets.GetView() }, {}, {}, model, metrics), AiStatus::Success, "linear regression");
    const auto weight = model.GetParameters()[0].m_Weights.GetValues();
    const auto bias = model.GetParameters()[1].m_Weights.GetValues();
    Check(Near(weight[0], 2.0, 1e-9) && Near(weight[1], -3.0, 1e-9) && Near(weight[2], -1.0, 1e-9) && Near(weight[3], 0.25, 1e-9),
        "regression weights");
    Check(Near(bias[0], 0.5, 1e-9) && Near(bias[1], -1.0, 1e-9), "regression bias");
    std::printf("linear regression epochs=%zu\n", metrics.m_Epochs.size());

    auto repeated = MakeModel({ 2, {}, 2 }, 1);
    CheckStatus(Ai::Train(config, { inputs.GetView(), targets.GetView() }, {}, {}, repeated, metrics), AiStatus::Success, "repeat");
    Check(HasSameWeights(model, repeated), "training is repeatable");

    config.m_MaxEpochs = 2;
    auto unfinished = MakeModel({ 2, {}, 2 }, 1);
    CheckStatus(Ai::Train(config, { inputs.GetView(), targets.GetView() }, {}, {}, unfinished, metrics), AiStatus::NotConverged, "not converged");
    Check(metrics.m_Epochs.size() == 2 && metrics.m_StepCount == 8, "epoch and step count");
    Check(metrics.m_Epochs.back().m_TrainLoss.m_Total < metrics.m_InitialLoss.m_Total, "loss decreases");

    config.m_Optimizer.m_LearningRate = 1e6;
    config.m_MaxEpochs = 1000;
    auto diverging = MakeModel({ 2, {}, 2 }, 1);
    CheckStatus(Ai::Train(config, { inputs.GetView(), targets.GetView() }, {}, {}, diverging, metrics), AiStatus::NumericalFailure, "divergence");
    CheckStatus(diverging.CreateSnapshot()->Validate(), AiStatus::Success, "diverged weights are finite");
}

void TestXor()
{
    const auto inputs = Make(4, 2, { 0, 0, 0, 1, 1, 0, 1, 1 });
    const auto targets = Make(4, 1, { 0, 1, 1, 0 });
    Ai::TrainConfig config;
    config.m_Optimizer = { 0.5, 0.9 };
    config.m_MaxEpochs = 2000;
    config.m_BatchSize = 4;
    config.m_TargetLoss = 0.01;
    auto model = MakeModel({ 2, { 8 }, 1, Ai::Activation::Tanh }, 7);
    Ai::TrainMetrics metrics;
    CheckStatus(Ai::Train(config, { inputs.GetView(), targets.GetView() }, {}, {}, model, metrics), AiStatus::Success, "xor training");
    Ai::MlpInferenceScratch scratch;
    Matrix output;
    CheckStatus(Ai::EvaluateMlp(*model.CreateSnapshot(), inputs.GetView(), scratch, output), AiStatus::Success, "xor inference");
    for (std::size_t row = 0; row < 4; ++row)
    {
        Check((output(row, 0) > 0.0) == (targets(row, 0) == 1.0), "xor classification");
    }
    std::printf("xor epochs=%zu loss=%.6g\n", metrics.m_Epochs.size(), metrics.m_Epochs.back().m_TrainLoss.m_Total);
}

void TestTrainerStatus()
{
    const auto inputs = Make(4, 1, { -1, -0.5, 0.5, 1 });
    const auto targets = Make(4, 1, { 1, -1, 1, -1 });
    const Ai::TrainData data{ inputs.GetView(), targets.GetView() };
    Ai::TrainConfig config;
    config.m_Loss.m_ContinuousDimension = 1;
    auto model = MakeModel({ 1, { 16 }, 1, Ai::Activation::Tanh }, 2);
    const auto initial = model.CreateSnapshot();
    Ai::TrainMetrics metrics;

    std::stop_source stop;
    stop.request_stop();
    CheckStatus(Ai::Train(config, data, {}, stop.get_token(), model, metrics), AiStatus::Cancelled, "cancel");
    Check(metrics.m_StepCount == 0, "cancel before first step");
    auto invalid = config;
    invalid.m_Optimizer.m_LearningRate = -1.0;
    CheckStatus(Ai::Train(invalid, data, {}, {}, model, metrics), AiStatus::InvalidInput, "invalid learning rate");
    invalid = config;
    invalid.m_BatchSize = 0;
    CheckStatus(Ai::Train(invalid, data, {}, {}, model, metrics), AiStatus::InvalidInput, "zero batch");
    invalid = config;
    invalid.m_Patience = 1;
    CheckStatus(Ai::Train(invalid, data, {}, {}, model, metrics), AiStatus::InvalidInput, "patience without validation");
    CheckStatus(Ai::Train(config, { inputs.GetView(), Make(3, 1, { 1, 2, 3 }).GetView() }, {}, {}, model, metrics),
        AiStatus::ShapeMismatch, "row mismatch");
    CheckStatus(Ai::Train(config, {}, {}, {}, model, metrics), AiStatus::InvalidInput, "empty data");
    const auto bad = Make(4, 1, { 1, std::nan(""), 1, 1 });
    CheckStatus(Ai::Train(config, { bad.GetView(), targets.GetView() }, {}, {}, model, metrics), AiStatus::NonFiniteInput, "nonfinite data");
    auto unchanged = MakeModel({ 1, { 16 }, 1, Ai::Activation::Tanh }, 2);
    Check(HasSameWeights(model, unchanged), "rejected training keeps weights");

    // 検証の正解の符号を逆にし、学習が進むほど検証損失が増える状況を作ります。
    const auto opposite = Make(4, 1, { -1, 1, -1, 1 });
    config.m_Optimizer.m_LearningRate = 0.05;
    config.m_MaxEpochs = 500;
    config.m_BatchSize = 4;
    config.m_Patience = 3;
    CheckStatus(Ai::Train(config, data, { inputs.GetView(), opposite.GetView() }, {}, model, metrics), AiStatus::Overfitting, "overfitting");
    Check(metrics.m_BestEpoch.has_value() && metrics.m_Epochs.size() == *metrics.m_BestEpoch + 4, "patience length");
    Ai::MlpModel::ForwardToken token;
    Ai::LossResult loss;
    Matrix gradient;
    CheckStatus(model.Forward(inputs.GetView(), token), AiStatus::Success, "restored forward");
    CheckStatus(Ai::ComputeLoss(config.m_Loss, model.GetOutput(), opposite.GetView(), loss, gradient), AiStatus::Success, "restored loss");
    Check(loss.m_Total == metrics.m_Epochs[*metrics.m_BestEpoch].m_ValidationLoss->m_Total, "best weights restored");
}
}

int main()
{
    TestConfigAndCreation();
    TestDenseForward();
    TestLoss();
    TestCategoricalLoss();
    TestCategoricalBackward();
    TestGradients(Ai::Activation::Linear);
    TestGradients(Ai::Activation::ReLU);
    TestGradients(Ai::Activation::Tanh);
    TestCacheLifetime();
    TestSnapshot();
    TestOptimizer();
    TestLinearRegression();
    TestXor();
    TestTrainerStatus();
    return AiTest::Report("AiModelTests");
}
