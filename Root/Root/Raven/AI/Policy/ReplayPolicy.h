#pragma once

#include "Raven/AI/Core/Policy.h"

#include <cstddef>
#include <vector>

namespace Raven::ai
{
// 記録した行動を、観測に関係なく順番に返します。同じ初期条件での比較の基準に使います。
class ReplayPolicy
{
public:
    explicit ReplayPolicy(std::vector<experiment::Action> actions);

    // 記録の終わりを過ぎるとLimitReachedを返します。最後の行動は繰り返しません。
    [[nodiscard]] PolicyResult Evaluate(const experiment::Observation& observation);

    // 先頭の行動へ戻します。
    void Reset();

private:
    std::vector<experiment::Action> m_Actions;
    std::size_t m_NextIndex = 0;
};
}
