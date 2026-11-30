#pragma once

#include <array>
#include <cstdint>
#include <numeric>

namespace Raven::ComputeSmoke
{
// Workgroup の端数を含む固定入力を、全 Backend で同じ CPU 参照結果と比較する。
using Values = std::array<std::uint32_t, 19>;

inline Values MakeInput()
{
    Values values{};
    std::iota(values.begin(), values.end(), 0u);
    return values;
}

inline void ApplyReference(Values& values, unsigned dispatches)
{
    for (unsigned pass = 0; pass < dispatches; ++pass)
    {
        for (auto& value : values)
        {
            value = value * 3u + 7u;
        }
    }
}
} // namespace Raven::ComputeSmoke
