#pragma once

#include "Raven/Physics/Numerical/Core/NumericalConcepts.h"
#include "Raven/Physics/Numerical/Grid/GridLayout.h"

#include <type_traits>

namespace Raven::ph::numerical
{

// 配置と境界検査付きのセル参照を要求する。所有権や連続配置は要求しない。
template <typename TGrid>
concept ReadableGrid = requires(const TGrid& grid, const GridIndex& index)
{
    requires GridFieldValue<typename TGrid::ValueType>;
    { grid.GetLayout() } -> std::same_as<const GridLayout&>;
    { grid.TryGet(index) } -> std::same_as<typename TGrid::ValueType*>;
};

template <typename TGrid>
concept WritableGrid = ReadableGrid<TGrid> && (std::is_const_v<typename TGrid::ValueType> == false);

} // namespace Raven::ph::numerical
