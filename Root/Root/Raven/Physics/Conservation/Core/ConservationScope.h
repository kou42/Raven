#pragma once

#include <cstdint>

namespace Raven::ph::conservation
{
enum class ConservationBoundary
{
    Unknown,
    Closed, // 物質交換がない場合も外部仕事や熱交換はあり得る。
    Open
};

struct ConservationScope
{
    // 呼び出し側が発行する非ゼロID。同じ組は同じ所有者と物理自由度集合を表す。
    std::uint64_t m_SystemId = 0;
    std::uint64_t m_SelectionId = 0;
    ConservationBoundary m_Boundary = ConservationBoundary::Unknown;

    bool operator==(const ConservationScope&) const = default;
};
}
