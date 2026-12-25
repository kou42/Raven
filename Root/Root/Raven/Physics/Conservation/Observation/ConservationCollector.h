#pragma once

#include "Raven/Physics/Conservation/Observation/ConservationSnapshot.h"

#include <vector>

namespace Raven::ph::conservation
{
// 収集ごとに入力を借用する。作業領域は呼び出し側が所有し、同時実行では別々に用意する。
class ConservationCollector
{
public:
    explicit ConservationCollector(std::size_t capacity);
    ConservationSnapshot Collect(const ConservationSelection& selection,
        std::span<const ConservationContribution> contributions);

private:
    std::size_t m_Capacity;
    std::vector<std::size_t> m_ExpectedOrder;
    std::vector<std::size_t> m_InputOrder;
};
}
