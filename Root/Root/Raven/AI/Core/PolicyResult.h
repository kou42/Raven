#pragma once

#include "Raven/Experiment/Contracts/Action.h"

namespace Raven::ai
{
// 方策が要求した行動です。環境へ渡す前にActionValidatorを通します。
struct PolicyResult
{
    // m_StatusがSuccessの場合だけ使用できます。範囲の制限はまだ適用していません。
    experiment::Action m_Action;
    // 既定値を失敗にして、設定し忘れた結果が成功として扱われるのを防ぎます。
    experiment::ExperimentStatus m_Status = experiment::ExperimentStatus::InvalidInput;
};
}
