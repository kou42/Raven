#pragma once

#include "Raven/Math/Rotation/QuaternionOperations.h"

#include <algorithm>
#include <cmath>

namespace Raven::math
{
namespace detail
{
template<std::floating_point T>
bool IsFiniteQuaternion(const Quaternion<T>& value)
{
    return std::isfinite(value.x) && std::isfinite(value.y) &&
        std::isfinite(value.z) && std::isfinite(value.w);
}

template<std::floating_point T>
Quaternion<T> DivideQuaternion(const Quaternion<T>& value, T divisor)
{
    return {value.x / divisor, value.y / divisor, value.z / divisor, value.w / divisor};
}
}

template<std::floating_point T>
DualQuaternion<T> DualQuaternion<T>::operator*(const DualQuaternion& other) const
{
    return {m_Real * other.m_Real, m_Real * other.m_Dual + m_Dual * other.m_Real};
}

template<std::floating_point T>
std::optional<DualQuaternion<T>> NormalizeDualQuaternion(const DualQuaternion<T>& value)
{
    const auto unit = detail::UnitRotation(value.m_Real);
    if (unit.has_value() == false || detail::IsFiniteQuaternion(value.m_Dual) == false)
    {
        return std::nullopt;
    }
    const auto& real = value.m_Real;
    const T scale = std::max({std::abs(real.x), std::abs(real.y), std::abs(real.z), std::abs(real.w)});
    const auto scaledReal = detail::DivideQuaternion(real, scale);
    const T sign = Quaternion<T>::Dot(*unit, scaledReal) < T{} ? T{-1} : T{1};
    // 実部の正規化と半球選択を双対部にも適用してから、単位条件を再投影します。
    const auto scaledDual = detail::DivideQuaternion(value.m_Dual, scale) * (sign / scaledReal.Length());
    const auto dual = scaledDual + *unit * -Quaternion<T>::Dot(*unit, scaledDual);
    if (detail::IsFiniteQuaternion(dual) == false)
    {
        return std::nullopt;
    }
    return DualQuaternion<T>{*unit, dual};
}

template<std::floating_point T>
std::optional<DualQuaternion<T>> MakeDualQuaternion(const lie::SE3<T>& transform)
{
    const auto real = detail::UnitRotation(transform.m_Rotation);
    if (real.has_value() == false || lie::detail::IsFinite(transform.m_Translation) == false)
    {
        return std::nullopt;
    }
    const auto half = transform.m_Translation * T{0.5};
    const auto dual = Quaternion<T>{half.x, half.y, half.z, T{}} * *real;
    if (detail::IsFiniteQuaternion(dual) == false)
    {
        return std::nullopt;
    }
    return DualQuaternion<T>{*real, dual};
}

template<std::floating_point T>
std::optional<lie::SE3<T>> ToRigidTransform(const DualQuaternion<T>& value)
{
    const auto normalized = NormalizeDualQuaternion(value);
    if (normalized.has_value() == false)
    {
        return std::nullopt;
    }
    const auto half = normalized->m_Dual * normalized->m_Real.Conjugate();
    const auto translation = Vector<T, 3>{half.x, half.y, half.z} * T{2};
    if (lie::detail::IsFinite(translation) == false)
    {
        return std::nullopt;
    }
    return lie::SE3<T>{normalized->m_Real, translation};
}

template<std::floating_point T>
std::optional<Vector<T, 3>> TransformPoint(const DualQuaternion<T>& value, const Vector<T, 3>& point)
{
    const auto transform = ToRigidTransform(value);
    if (transform.has_value() == false || lie::detail::IsFinite(point) == false)
    {
        return std::nullopt;
    }
    const auto result = transform->TransformPoint(point);
    if (lie::detail::IsFinite(result) == false)
    {
        return std::nullopt;
    }
    return result;
}

template<std::floating_point T>
std::optional<DualQuaternion<T>> BlendDualQuaternions(
    std::span<const DualQuaternion<T>> values, std::span<const T> weights)
{
    if (values.size() != weights.size())
    {
        return std::nullopt;
    }
    T largest{};
    for (const T weight : weights)
    {
        if (std::isfinite(weight) == false || weight < T{})
        {
            return std::nullopt;
        }
        largest = std::max(largest, weight);
    }
    if (largest == T{})
    {
        return std::nullopt;
    }
    T total{};
    for (const T weight : weights)
    {
        total += weight / largest;
    }
    std::optional<Quaternion<T>> reference;
    Quaternion<T> realSum{T{}, T{}, T{}, T{}};
    Quaternion<T> dualSum{T{}, T{}, T{}, T{}};
    for (std::size_t index = 0; index < values.size(); ++index)
    {
        if (weights[index] == T{})
        {
            continue;
        }
        const auto unit = NormalizeDualQuaternion(values[index]);
        if (unit.has_value() == false)
        {
            return std::nullopt;
        }
        if (reference.has_value() == false)
        {
            reference = unit->m_Real;
        }
        const T sign = Quaternion<T>::Dot(*reference, unit->m_Real) < T{} ? T{-1} : T{1};
        const T weight = ((weights[index] / largest) / total) * sign;
        realSum = realSum + unit->m_Real * weight;
        dualSum = dualSum + unit->m_Dual * weight;
    }
    return NormalizeDualQuaternion(DualQuaternion<T>{realSum, dualSum});
}

template<std::floating_point T>
std::optional<DualQuaternion<T>> ScLERP(const DualQuaternion<T>& a, const DualQuaternion<T>& b, T t)
{
    if (std::isfinite(t) == false || t < T{} || t > T{1})
    {
        return std::nullopt;
    }
    const auto start = ToRigidTransform(a);
    const auto end = ToRigidTransform(b);
    if (start.has_value() == false || end.has_value() == false)
    {
        return std::nullopt;
    }
    if (t == T{} || t == T{1})
    {
        return MakeDualQuaternion(t == T{} ? *start : *end);
    }
    const auto tangent = lie::SE3Log(start->Inverse() * *end);
    if (tangent.has_value() == false)
    {
        return std::nullopt;
    }
    const auto delta = lie::SE3Exp(*tangent * t);
    if (delta.has_value() == false)
    {
        return std::nullopt;
    }
    return MakeDualQuaternion(*start * *delta);
}
}
