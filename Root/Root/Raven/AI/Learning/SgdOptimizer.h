#pragma once

#include "Raven/AI/Model/Parameter.h"

#include <span>
#include <vector>

namespace Raven::ai
{
struct SgdConfig
{
    double m_LearningRate = 0.01;
    // [0, 1)。0ならMomentumを使いません。
    double m_Momentum = 0.0;
    // 全パラメータの勾配をまとめたノルムの上限です。0なら制限しません。
    // 発散を抑えるための設定で、学習結果の精度を保証するものではありません。
    double m_MaxGradientNorm = 0.0;

    [[nodiscard]] AiStatus Validate() const;
};

// v ← momentum·v + g、θ ← θ - learningRate·v で更新します。
class SgdOptimizer
{
public:
    // 勾配と更新後の値がすべて有限であることを確認してから、全パラメータへまとめて反映します。
    // 失敗した場合は重みとMomentumを変更しません。勾配は0へ戻しません。
    // 2回目以降は、番号と形状が前回と同じparametersを渡す必要があります。
    [[nodiscard]] AiStatus Step(const SgdConfig& config, std::span<Parameter> parameters);

    // 直前に成功したStepの、制限する前の勾配のノルムです。
    [[nodiscard]] double GetLastGradientNorm() const;

    void Reset();

private:
    struct State
    {
        std::uint32_t m_ParameterId = 0;
        BatchMatrix<double> m_Velocity;
    };

    std::vector<State> m_States;
    double m_LastGradientNorm = 0.0;
};
}
