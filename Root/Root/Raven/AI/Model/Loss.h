#pragma once

#include "Raven/AI/Numerics/BatchMatrix.h"

namespace Raven::ai
{
// モデルの出力のうち、先頭のm_ContinuousDimension列を二乗誤差、残りの列をlogitの二値交差エントロピーで評価します。
struct LossConfig
{
    std::size_t m_ContinuousDimension = 0;
    double m_ContinuousWeight = 1.0;
    double m_BinaryWeight = 1.0;

    [[nodiscard]] AiStatus Validate(std::size_t outputDimension) const;
};

struct LossResult
{
    // m_ContinuousWeight·m_Continuous + m_BinaryWeight·m_Binary
    double m_Total = 0.0;
    // 重みを掛ける前の値です。sampleごとに列を合計し、batchで平均します。
    double m_Continuous = 0.0;
    double m_Binary = 0.0;
};

// 損失と、predictionに関するm_Totalの勾配を計算します。
// batchの平均はここで1回だけ行い、勾配にも1/Bを含めます。逆伝播とOptimizerでは平均化しません。
// 二値の正解は[0, 1]です。失敗した場合はresultとgradientを変更しません。
[[nodiscard]] AiStatus ComputeLoss(const LossConfig& config, ConstMatrixView<double> prediction,
    ConstMatrixView<double> target, LossResult& result, BatchMatrix<double>& gradient);
}
