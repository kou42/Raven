#pragma once

#include "Raven/AI/Learning/TrainConfig.h"
#include "Raven/AI/Learning/TrainMetrics.h"
#include "Raven/AI/Model/MlpModel.h"

#include <stop_token>

namespace Raven::ai
{
// 入力と正解の組です。行がsampleで、2つの行数は一致している必要があります。正解の列はLossConfigの規則に従います。参照先は学習が終わるまで変更できません。
struct TrainData
{
    ConstMatrixView<double> m_Inputs;
    ConstMatrixView<double> m_Targets;
};

// mini-batch学習を、呼び出したthreadで逐次実行します。
// 同じ実行環境、同じ初期の重み、同じ設定なら、同じ順序で更新します。
//
// 戻り値:
// - Success: 目標の損失に届いたか、目標を指定せずに最後まで学習した。
// - NotConverged / Overfitting / Cancelled: 学習は途中で終わったが、モデルとmetricsは使用できる。
// - それ以外: 入力の誤り、または発散。モデルは最後に成功した更新の時点の重みを保つ。
// validationが空のViewなら検証を行いません。検証データは重みの更新には使いません。
[[nodiscard]] AiStatus Train(const TrainConfig& config, const TrainData& training, const TrainData& validation,
    std::stop_token stopToken, MlpModel& model, TrainMetrics& metrics);
}
