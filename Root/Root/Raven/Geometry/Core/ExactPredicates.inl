#pragma once
#include "Raven/Math/Precision/RobustPredicate.h"

namespace Raven::geometry
{
template<std::floating_point T>
int ExactOrient2D(const Raven::math::Vector<T, 2>& a, const Raven::math::Vector<T, 2>& b, const Raven::math::Vector<T, 2>& c)
{
    using Point = Raven::math::DenseVector<double, 2>;
    return Raven::math::Orient2DSign(
        Point{static_cast<double>(a[0]), static_cast<double>(a[1])},
        Point{static_cast<double>(b[0]), static_cast<double>(b[1])},
        Point{static_cast<double>(c[0]), static_cast<double>(c[1])});
}

template<std::floating_point T>
int ExactOrient3D(const Raven::math::Vector<T, 3>& a, const Raven::math::Vector<T, 3>& b, const Raven::math::Vector<T, 3>& c, const Raven::math::Vector<T, 3>& d)
{
    using Point = Raven::math::DenseVector<double, 3>;
    return Raven::math::Orient3DSign(
        Point{static_cast<double>(a[0]), static_cast<double>(a[1]), static_cast<double>(a[2])},
        Point{static_cast<double>(b[0]), static_cast<double>(b[1]), static_cast<double>(b[2])},
        Point{static_cast<double>(c[0]), static_cast<double>(c[1]), static_cast<double>(c[2])},
        Point{static_cast<double>(d[0]), static_cast<double>(d[1]), static_cast<double>(d[2])});
}

template<std::floating_point T>
bool AreCollinear3D(const Raven::math::Vector<T, 3>& a, const Raven::math::Vector<T, 3>& b, const Raven::math::Vector<T, 3>& c)
{
    using Point = Raven::math::DenseVector<double, 3>;
    const auto result = Raven::math::AreCollinearExact(
        Point{static_cast<double>(a[0]), static_cast<double>(a[1]), static_cast<double>(a[2])},
        Point{static_cast<double>(b[0]), static_cast<double>(b[1]), static_cast<double>(b[2])},
        Point{static_cast<double>(c[0]), static_cast<double>(c[1]), static_cast<double>(c[2])});
    // 非有限入力（前提違反）では nullopt です。退化側（true）に倒して、後続の構築処理が非退化を仮定しないようにします。
    return result.value_or(true);
}
}
