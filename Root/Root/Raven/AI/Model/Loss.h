#pragma once

#include "Raven/AI/Numerics/BatchMatrix.h"

#include <cstddef>
#include <vector>

namespace Raven::ai
{
// モデルの出力は、連続値、二値のlogit、選択ごとのlogitの順に並びます。
// 先頭のm_ContinuousDimension列を二乗誤差、末尾の選択の列をsoftmaxの交差エントロピー、間の列を二値交差エントロピーで評価します。
struct LossConfig
{
    std::size_t m_ContinuousDimension = 0;
    double m_ContinuousWeight = 1.0;
    double m_BinaryWeight = 1.0;
    // 選択ごとの選択肢の数です。正解の行列では、選択ごとに選択肢の番号を入れた1列になります。
    std::vector<std::size_t> m_CategoryCounts = {};
    double m_CategoricalWeight = 1.0;

    [[nodiscard]] AiStatus Validate(std::size_t outputDimension) const;
    // 正解の行列の列数です。ValidateがSuccessの設定で使います。
    [[nodiscard]] std::size_t GetTargetDimension(std::size_t outputDimension) const;
};

struct LossResult
{
    // m_ContinuousWeight·m_Continuous + m_BinaryWeight·m_Binary + m_CategoricalWeight·m_Categorical
    double m_Total = 0.0;
    // 重みを掛ける前の値です。sampleごとに列を合計し、batchで平均します。
    double m_Continuous = 0.0;
    double m_Binary = 0.0;
    double m_Categorical = 0.0;
};

// 損失と、predictionに関するm_Totalの勾配を計算します。
// batchの平均はここで1回だけ行い、勾配にも1/Bを含めます。逆伝播とOptimizerでは平均化しません。
// 二値の正解は[0, 1]、選択の正解は0から始まる選択肢の番号です。失敗した場合はresultとgradientを変更しません。
[[nodiscard]] AiStatus ComputeLoss(const LossConfig& config, ConstMatrixView<double> prediction,
    ConstMatrixView<double> target, LossResult& result, BatchMatrix<double>& gradient);
}
