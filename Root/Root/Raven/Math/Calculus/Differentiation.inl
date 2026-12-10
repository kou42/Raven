#pragma once
namespace Raven::math
{
template<class F, std::floating_point T>
[[nodiscard]] T DifferentiateForward(F&& f, T x, T h)
{
    if (std::isfinite(x) == false || std::isfinite(h) == false || h <= 0 || x + h == x || x - h == x)
    {
        return std::numeric_limits<T>::quiet_NaN();
    }
    return (f(x + h) - f(x)) / h;
}

template<class F, std::floating_point T>
[[nodiscard]] T DifferentiateBackward(F&& f, T x, T h)
{
    if (std::isfinite(x) == false || std::isfinite(h) == false || h <= 0 || x + h == x || x - h == x)
    {
        return std::numeric_limits<T>::quiet_NaN();
    }
    return (f(x) - f(x - h)) / h;
}

template<class F, std::floating_point T>
[[nodiscard]] T DifferentiateCentral(F&& f, T x, T h)
{
    if (std::isfinite(x) == false || std::isfinite(h) == false || h <= 0 || x + h == x || x - h == x)
    {
        return std::numeric_limits<T>::quiet_NaN();
    }
    return (f(x + h) - f(x - h)) / (2 * h);
}

template<class F, std::floating_point T>
[[nodiscard]] T DifferentiateFivePoint(F&& f, T x, T h)
{
    if (std::isfinite(x) == false || std::isfinite(h) == false || h <= 0 || x + h == x || x - h == x)
    {
        return std::numeric_limits<T>::quiet_NaN();
    }
    return (f(x - 2 * h) - 8 * f(x - h) + 8 * f(x + h) - f(x + 2 * h)) / (12 * h);
}

template<class F, std::floating_point T>
[[nodiscard]] T DifferentiateSecond(F&& f, T x, T h)
{
    if (std::isfinite(x) == false || std::isfinite(h) == false || h <= 0 || x + h == x || x - h == x)
    {
        return std::numeric_limits<T>::quiet_NaN();
    }
    return ((f(x + h) - f(x)) + (f(x - h) - f(x))) / h / h;
}

template<class F, std::floating_point T>
[[nodiscard]] T DifferentiateSecondFivePoint(F&& f, T x, T h)
{
    if (std::isfinite(x) == false || std::isfinite(h) == false || h <= 0 || x + h == x || x - h == x)
    {
        return std::numeric_limits<T>::quiet_NaN();
    }
    return (-f(x - 2 * h) + 16 * f(x - h) - 30 * f(x) + 16 * f(x + h) - f(x + 2 * h)) / 12 / h / h;
}

template<class F, std::floating_point T>
T DifferentiateNth(F&& f, T x, T h, unsigned order)
{
    if (order == 0)
    {
        return f(x);
    }
    if (order > 16 || h <= 0 || std::isfinite(h) == false || std::isfinite(x) == false || x + h == x || x - h == x)
    {
        return std::numeric_limits<T>::quiet_NaN();
    }
    return (DifferentiateNth(f, x + h, h, order - 1) - DifferentiateNth(f, x - h, h, order - 1)) / (2 * h);
}
}
