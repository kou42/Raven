#pragma once

#include "Raven/AI/Model/Loss.h"

#include <cstdint>
#include <optional>
#include <vector>

namespace Raven::ai
{
// 1 epochの更新が終わった後に、データ全体で計算し直した損失です。
struct EpochMetrics
{
    LossResult m_TrainLoss;
    // 検証データを渡した場合だけ値があります。
    std::optional<LossResult> m_ValidationLoss;
    // epochの最後のbatchの、制限する前の勾配のノルムです。
    double m_GradientNorm = 0.0;
};

struct TrainMetrics
{
    // 学習を始める前の損失です。
    LossResult m_InitialLoss;
    std::vector<EpochMetrics> m_Epochs;
    // 重みを更新した回数です。
    std::uint64_t m_StepCount = 0;
    // 検証損失が最小だったepochの番号です。検証データがなければ値はありません。
    std::optional<std::size_t> m_BestEpoch;
};
}
