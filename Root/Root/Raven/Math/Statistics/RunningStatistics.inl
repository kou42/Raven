#pragma once
#include <algorithm>
#include <cmath>
namespace Raven::math
{
// ===== RunningStatistics =====
template<std::floating_point T>
void RunningStatistics<T>::Add(T value)
{
    if (m_Count == 0)
    {
        m_Min = value;
        m_Max = value;
    }
    else
    {
        m_Min = std::min(m_Min, value);
        m_Max = std::max(m_Max, value);
    }
    ++m_Count;
    const T delta = value - m_Mean;
    m_Mean += delta / static_cast<T>(m_Count);
    // 更新前の偏差 delta と更新後の偏差 (value - m_Mean) の積で、偏差二乗和を正確に更新します。
    m_SquaredDeviationSum += delta * (value - m_Mean);
}

template<std::floating_point T>
void RunningStatistics<T>::Merge(const RunningStatistics& other)
{
    if (other.m_Count == 0)
    {
        return;
    }
    if (m_Count == 0)
    {
        *this = other;
        return;
    }
    const T countA = static_cast<T>(m_Count);
    const T countB = static_cast<T>(other.m_Count);
    const T total = countA + countB;
    const T delta = other.m_Mean - m_Mean;
    m_Mean += delta * (countB / total);
    m_SquaredDeviationSum += other.m_SquaredDeviationSum + delta * delta * (countA * countB / total);
    m_Count += other.m_Count;
    m_Min = std::min(m_Min, other.m_Min);
    m_Max = std::max(m_Max, other.m_Max);
}

template<std::floating_point T>
void RunningStatistics<T>::Reset()
{
    *this = RunningStatistics();
}

template<std::floating_point T>
std::size_t RunningStatistics<T>::GetCount() const noexcept
{
    return m_Count;
}

template<std::floating_point T>
std::optional<T> RunningStatistics<T>::GetMean() const
{
    if (m_Count == 0)
    {
        return std::nullopt;
    }
    return m_Mean;
}

template<std::floating_point T>
std::optional<T> RunningStatistics<T>::GetVariance(VarianceKind kind) const
{
    return detail::DivideByDegreesOfFreedom(m_SquaredDeviationSum, m_Count, kind);
}

template<std::floating_point T>
std::optional<T> RunningStatistics<T>::GetStandardDeviation(VarianceKind kind) const
{
    const std::optional<T> variance = GetVariance(kind);
    if (variance.has_value() == false)
    {
        return std::nullopt;
    }
    return std::sqrt(variance.value());
}

template<std::floating_point T>
std::optional<T> RunningStatistics<T>::GetMin() const
{
    if (m_Count == 0)
    {
        return std::nullopt;
    }
    return m_Min;
}

template<std::floating_point T>
std::optional<T> RunningStatistics<T>::GetMax() const
{
    if (m_Count == 0)
    {
        return std::nullopt;
    }
    return m_Max;
}

// ===== MovingAverage =====
template<std::floating_point T>
MovingAverage<T>::MovingAverage(std::size_t windowSize)
    : m_Buffer(windowSize == 0 ? 1 : windowSize, T(0))
{
}

template<std::floating_point T>
T MovingAverage<T>::Add(T value)
{
    if (m_Count == m_Buffer.size())
    {
        m_Sum -= m_Buffer[m_Next];
    }
    else
    {
        ++m_Count;
    }
    m_Buffer[m_Next] = value;
    m_Sum += value;
    m_Next = (m_Next + 1) % m_Buffer.size();
    ++m_AddsSinceRecompute;
    if (m_AddsSinceRecompute >= m_Buffer.size())
    {
        // 加減算の丸め誤差が蓄積しないよう、定期的に現在のバッファから総和を取り直します。
        m_Sum = Sum(std::span<const T>(m_Buffer.data(), m_Buffer.size()));
        m_AddsSinceRecompute = 0;
    }
    return m_Sum / static_cast<T>(m_Count);
}

template<std::floating_point T>
void MovingAverage<T>::Reset()
{
    std::fill(m_Buffer.begin(), m_Buffer.end(), T(0));
    m_Next = 0;
    m_Count = 0;
    m_AddsSinceRecompute = 0;
    m_Sum = 0;
}

template<std::floating_point T>
std::optional<T> MovingAverage<T>::GetValue() const
{
    if (m_Count == 0)
    {
        return std::nullopt;
    }
    return m_Sum / static_cast<T>(m_Count);
}

template<std::floating_point T>
std::size_t MovingAverage<T>::GetWindowSize() const noexcept
{
    return m_Buffer.size();
}

template<std::floating_point T>
std::size_t MovingAverage<T>::GetCount() const noexcept
{
    return m_Count;
}

// ===== ExponentialMovingAverage =====
template<std::floating_point T>
ExponentialMovingAverage<T>::ExponentialMovingAverage(T alpha)
    : m_Alpha((alpha > 0 && alpha <= 1) ? alpha : T(1))
{
}

template<std::floating_point T>
ExponentialMovingAverage<T> ExponentialMovingAverage<T>::FromHalfLife(T halfLife)
{
    if ((halfLife > 0) == false)
    {
        return ExponentialMovingAverage(T(1));
    }
    // 1サンプルごとに (1 - α) 倍される古い値の重みが halfLife サンプルで 1/2 になる α です。
    return ExponentialMovingAverage(-std::expm1(-std::log(T(2)) / halfLife));
}

template<std::floating_point T>
T ExponentialMovingAverage<T>::Add(T value)
{
    if (m_HasValue == false)
    {
        m_Value = value;
        m_HasValue = true;
        return m_Value;
    }
    m_Value += m_Alpha * (value - m_Value);
    return m_Value;
}

template<std::floating_point T>
void ExponentialMovingAverage<T>::Reset()
{
    m_Value = 0;
    m_HasValue = false;
}

template<std::floating_point T>
std::optional<T> ExponentialMovingAverage<T>::GetValue() const
{
    if (m_HasValue == false)
    {
        return std::nullopt;
    }
    return m_Value;
}

template<std::floating_point T>
T ExponentialMovingAverage<T>::GetAlpha() const noexcept
{
    return m_Alpha;
}
}
