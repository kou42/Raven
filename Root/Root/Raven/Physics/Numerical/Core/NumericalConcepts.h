#pragma once

#include <concepts>

namespace Raven::ph::numerical
{

template <typename TValue>
concept GridFieldValue = std::same_as<TValue, float> || std::same_as<TValue, const float> ||
    std::same_as<TValue, double> || std::same_as<TValue, const double>;

} // namespace Raven::ph::numerical
