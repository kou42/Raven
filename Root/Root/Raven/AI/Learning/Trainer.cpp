#include "Raven/AI/Learning/Trainer.h"

#include "Raven/AI/Numerics/AiKernels.h"
#include "Raven/Math/Random/Shuffle.h"

#include <algorithm>
#include <limits>
#include <numeric>

namespace Raven::ai
{
namespace
{
AiStatus ValidateData(const TrainData& data, const MlpConfig& config, const LossConfig& loss)
{
    if (data.m_Inputs.IsValid() == false || data.m_Targets.IsValid() == false)
    {
        return AiStatus::InvalidInput;
    }
    if (data.m_Inputs.GetRows() != data.m_Targets.GetRows() || data.m_Inputs.GetColumns() != config.m_InputDimension
        || data.m_Targets.GetColumns() != loss.GetTargetDimension(config.m_OutputDimension))
    {
        return AiStatus::ShapeMismatch;
    }
    return IsAllFinite(data.m_Inputs) && IsAllFinite(data.m_Targets) ? AiStatus::Success : AiStatus::NonFiniteInput;
}

AiStatus EvaluateLoss(const LossConfig& config, const TrainData& data, MlpModel& model, LossResult& result,
    BatchMatrix<double>& gradient)
{
    MlpModel::ForwardToken token;
    const AiStatus status = model.Forward(data.m_Inputs, token);
    return status == AiStatus::Success ? ComputeLoss(config, model.GetOutput(), data.m_Targets, result, gradient) : status;
}

AiStatus CopyRows(ConstMatrixView<double> source, std::span<const std::size_t> rows, BatchMatrix<double>& output)
{
    const AiStatus status = output.Resize(TensorShape{ rows.size(), source.GetColumns() });
    if (status != AiStatus::Success)
    {
        return status;
    }
    for (std::size_t row = 0; row < rows.size(); ++row)
    {
        for (std::size_t column = 0; column < source.GetColumns(); ++column)
        {
            output(row, column) = source(rows[row], column);
        }
    }
    return AiStatus::Success;
}
}

AiStatus Train(const TrainConfig& config, const TrainData& training, const TrainData& validation, std::stop_token stopToken,
    MlpModel& model, TrainMetrics& metrics)
{
    metrics = TrainMetrics{};
    AiStatus status = config.Validate(model.GetConfig().m_OutputDimension);
    if (status == AiStatus::Success)
    {
        status = ValidateData(training, model.GetConfig(), config.m_Loss);
    }
    const bool hasValidation = validation.m_Inputs.GetRows() != 0 || validation.m_Targets.GetRows() != 0;
    if (status == AiStatus::Success && hasValidation)
    {
        status = ValidateData(validation, model.GetConfig(), config.m_Loss);
    }
    // 検証データなしのpatienceは判定できないため、無視せず設定の誤りとして返します。
    if (status == AiStatus::Success && hasValidation == false && config.m_Patience > 0)
    {
        status = AiStatus::InvalidInput;
    }
    BatchMatrix<double> gradient;
    if (status == AiStatus::Success)
    {
        status = EvaluateLoss(config.m_Loss, training, model, metrics.m_InitialLoss, gradient);
    }
    if (status != AiStatus::Success)
    {
        return status;
    }

    std::vector<std::size_t> order(training.m_Inputs.GetRows());
    std::iota(order.begin(), order.end(), std::size_t(0));
    math::Xoshiro256StarStar engine(config.m_ShuffleSeed);
    SgdOptimizer optimizer;
    BatchMatrix<double> batchInputs;
    BatchMatrix<double> batchTargets;
    std::shared_ptr<const MlpWeights> bestWeights;
    double bestValidationLoss = std::numeric_limits<double>::infinity();

    for (std::size_t epoch = 0; epoch < config.m_MaxEpochs; ++epoch)
    {
        math::Shuffle(engine, std::span<std::size_t>(order));
        for (std::size_t begin = 0; begin < order.size();)
        {
            // 取消はbatchの境界で確認するため、更新の途中の重みは残りません。
            if (stopToken.stop_requested())
            {
                return AiStatus::Cancelled;
            }
            const std::size_t count = std::min(config.m_BatchSize, order.size() - begin);
            const auto rows = std::span<const std::size_t>(order).subspan(begin, count);
            begin += count;

            model.ZeroGradients();
            status = CopyRows(training.m_Inputs, rows, batchInputs);
            if (status == AiStatus::Success)
            {
                status = CopyRows(training.m_Targets, rows, batchTargets);
            }
            MlpModel::ForwardToken token;
            if (status == AiStatus::Success)
            {
                status = model.Forward(batchInputs.GetView(), token);
            }
            LossResult batchLoss;
            if (status == AiStatus::Success)
            {
                status = ComputeLoss(config.m_Loss, model.GetOutput(), batchTargets.GetView(), batchLoss, gradient);
            }
            if (status == AiStatus::Success)
            {
                status = model.Backward(token, gradient.GetView());
            }
            if (status == AiStatus::Success)
            {
                status = optimizer.Step(config.m_Optimizer, model.GetMutableParameters());
            }
            if (status != AiStatus::Success)
            {
                return status;
            }
            ++metrics.m_StepCount;
        }

        EpochMetrics epochMetrics;
        epochMetrics.m_GradientNorm = optimizer.GetLastGradientNorm();
        status = EvaluateLoss(config.m_Loss, training, model, epochMetrics.m_TrainLoss, gradient);
        if (status == AiStatus::Success && hasValidation)
        {
            LossResult validationLoss;
            status = EvaluateLoss(config.m_Loss, validation, model, validationLoss, gradient);
            epochMetrics.m_ValidationLoss = validationLoss;
        }
        if (status != AiStatus::Success)
        {
            return status;
        }
        metrics.m_Epochs.push_back(epochMetrics);

        if (hasValidation && epochMetrics.m_ValidationLoss->m_Total < bestValidationLoss)
        {
            bestValidationLoss = epochMetrics.m_ValidationLoss->m_Total;
            metrics.m_BestEpoch = epoch;
            if (config.m_Patience > 0)
            {
                bestWeights = model.CreateSnapshot();
            }
        }
        if (config.m_TargetLoss > 0.0 && epochMetrics.m_TrainLoss.m_Total <= config.m_TargetLoss)
        {
            return AiStatus::Success;
        }
        if (config.m_Patience > 0 && epoch - *metrics.m_BestEpoch >= config.m_Patience)
        {
            status = model.Restore(*bestWeights);
            return status == AiStatus::Success ? AiStatus::Overfitting : status;
        }
    }
    return config.m_TargetLoss > 0.0 ? AiStatus::NotConverged : AiStatus::Success;
}
}
