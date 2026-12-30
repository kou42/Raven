#pragma once

#include "Raven/AI/Learning/SgdOptimizer.h"
#include "Raven/AI/Model/Loss.h"

#include <cstddef>
#include <cstdint>

namespace Raven::ai
{
struct TrainConfig
{
    static constexpr std::size_t s_MaxEpochs = 1000000;

    SgdConfig m_Optimizer;
    LossConfig m_Loss;
    std::size_t m_MaxEpochs = 100;
    std::size_t m_BatchSize = 32;
    // sampleの順序を決めるseedです。重みの初期値と評価データのseedとは別に指定します。
    std::uint64_t m_ShuffleSeed = 0;
    // 学習データ全体の損失がこの値以下になったら終了します。0なら使わず、m_MaxEpochsまで学習して成功とします。
    double m_TargetLoss = 0.0;
    // 検証損失がこの回数のepoch続けて改善しなければ、過学習として終了します。0なら終了しません。
    std::size_t m_Patience = 0;

    [[nodiscard]] AiStatus Validate(std::size_t outputDimension) const;
};
}
