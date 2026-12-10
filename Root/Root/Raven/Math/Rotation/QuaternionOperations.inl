#pragma once

#include <algorithm>
#include <cmath>
#include <limits>

namespace Raven::math
{
namespace detail
{
template<std::floating_point T>
std::optional<Quaternion<T>> UnitRotation(const Quaternion<T>& q)
{
    if (std::isfinite(q.x) == false || std::isfinite(q.y) == false ||
        std::isfinite(q.z) == false || std::isfinite(q.w) == false)
    {
        return std::nullopt;
    }
    const T scale = std::max({std::abs(q.x), std::abs(q.y), std::abs(q.z), std::abs(q.w)});
    if (scale == T{})
    {
        return std::nullopt;
    }
    // 先にスケールを除き、二乗によるオーバーフローと微小成分の消失を避けます。
    Quaternion<T> unit{q.x / scale, q.y / scale, q.z / scale, q.w / scale};
    const bool isNegativeHemisphere = unit.w < T{} ||
        (unit.w == T{} && (unit.x < T{} ||
            (unit.x == T{} && (unit.y < T{} || (unit.y == T{} && unit.z < T{})))));
    const T sign = isNegativeHemisphere ? T{-1} : T{1};
    return unit * (sign / unit.Length());
}
}

template<std::floating_point T>
std::optional<Quaternion<T>> QuaternionExp(const Vector<T, 3>& tangent)
{
    const T angle = std::hypot(tangent.x, tangent.y, tangent.z);
    if (std::isfinite(angle) == false)
    {
        return std::nullopt;
    }
    if (angle == T{})
    {
        return Quaternion<T>::Identity();
    }
    const auto vector = (tangent / angle) * std::sin(angle);
    return Quaternion<T>{vector.x, vector.y, vector.z, std::cos(angle)};
}

template<std::floating_point T>
std::optional<Vector<T, 3>> QuaternionLog(const Quaternion<T>& rotation)
{
    const auto unit = detail::UnitRotation(rotation);
    if (unit.has_value() == false)
    {
        return std::nullopt;
    }
    const Vector<T, 3> vector{unit->x, unit->y, unit->z};
    const T length = std::hypot(vector.x, vector.y, vector.z);
    if (length == T{})
    {
        return vector;
    }
    return (vector / length) * std::atan2(length, unit->w);
}

template<std::floating_point T>
std::optional<Quaternion<T>> SquadControl(
    const Quaternion<T>& previous, const Quaternion<T>& current, const Quaternion<T>& next)
{
    const auto previousUnit = detail::UnitRotation(previous);
    const auto currentUnit = detail::UnitRotation(current);
    const auto nextUnit = detail::UnitRotation(next);
    if (previousUnit.has_value() == false || currentUnit.has_value() == false || nextUnit.has_value() == false)
    {
        return std::nullopt;
    }
    const auto inverse = currentUnit->Conjugate();
    const auto before = QuaternionLog(inverse * *previousUnit);
    const auto after = QuaternionLog(inverse * *nextUnit);
    if (before.has_value() == false || after.has_value() == false)
    {
        return std::nullopt;
    }
    const auto offset = QuaternionExp((*before + *after) * T{-0.25});
    if (offset.has_value() == false)
    {
        return std::nullopt;
    }
    return detail::UnitRotation(*currentUnit * *offset);
}

template<std::floating_point T>
std::optional<Quaternion<T>> Squad(
    const Quaternion<T>& start, const Quaternion<T>& end, const Quaternion<T>& startControl,
    const Quaternion<T>& endControl, T t)
{
    if (std::isfinite(t) == false || t < T{} || t > T{1})
    {
        return std::nullopt;
    }
    const auto a = detail::UnitRotation(start);
    const auto b = detail::UnitRotation(end);
    const auto controlA = detail::UnitRotation(startControl);
    const auto controlB = detail::UnitRotation(endControl);
    if (a.has_value() == false || b.has_value() == false || controlA.has_value() == false || controlB.has_value() == false)
    {
        return std::nullopt;
    }
    const auto keys = Quaternion<T>::Slerp(*a, *b, t);
    const auto controls = Quaternion<T>::Slerp(*controlA, *controlB, t);
    return Quaternion<T>::Slerp(keys, controls, T{2} * t * (T{1} - t));
}

template<std::floating_point T>
std::optional<SwingTwistResult<T>> DecomposeSwingTwist(
    const Quaternion<T>& rotation, const Vector<T, 3>& twistAxis)
{
    const auto unit = detail::UnitRotation(rotation);
    if (unit.has_value() == false || std::isfinite(twistAxis.x) == false ||
        std::isfinite(twistAxis.y) == false || std::isfinite(twistAxis.z) == false)
    {
        return std::nullopt;
    }
    const T scale = std::max({std::abs(twistAxis.x), std::abs(twistAxis.y), std::abs(twistAxis.z)});
    if (scale == T{})
    {
        return std::nullopt;
    }
    // 軸の符号を維持することで、逆向きの軸では twist の符号付き角だけが反転します。
    const auto axis = (twistAxis / scale).Normalized(T{});
    const T projection = Vector<T, 3>::Dot(Vector<T, 3>{unit->x, unit->y, unit->z}, axis);
    if (std::hypot(projection, unit->w) <= T{8} * std::numeric_limits<T>::epsilon())
    {
        return SwingTwistResult<T>{*unit, Quaternion<T>::Identity(), T{}, false};
    }
    const auto vector = axis * projection;
    const auto twist = detail::UnitRotation(Quaternion<T>{vector.x, vector.y, vector.z, unit->w});
    if (twist.has_value() == false)
    {
        return std::nullopt;
    }
    const T signedSinHalf = Vector<T, 3>::Dot(Vector<T, 3>{twist->x, twist->y, twist->z}, axis);
    return SwingTwistResult<T>{*unit * twist->Conjugate(), *twist, T{2} * std::atan2(signedSinHalf, twist->w), true};
}
}
