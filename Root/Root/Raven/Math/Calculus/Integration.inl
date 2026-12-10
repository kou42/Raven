#pragma once
namespace Raven::math
{
template<class F, std::floating_point T>
[[nodiscard]] T IntegrateRectangle(F&& f, T a, T b, std::size_t n)
{
    if (n == 0 || n % 1 != 0 || std::isfinite(a) == false || std::isfinite(b) == false)
    {
        return std::numeric_limits<T>::quiet_NaN();
    }
    if (a == b)
    {
        return T{0};
    }
    const T h = (b - a) / T(n);
    T sum = 0;
    for (std::size_t i = 0; i < n; i += 1)
    {
        sum += f(a + h * T(i));
    }
    return h * sum;
}

template<class F, std::floating_point T>
[[nodiscard]] T IntegrateMidpoint(F&& f, T a, T b, std::size_t n)
{
    if (n == 0 || n % 1 != 0 || std::isfinite(a) == false || std::isfinite(b) == false)
    {
        return std::numeric_limits<T>::quiet_NaN();
    }
    if (a == b)
    {
        return T{0};
    }
    const T h = (b - a) / T(n);
    T sum = 0;
    for (std::size_t i = 0; i < n; i += 1)
    {
        sum += f(a + h * (T(i) + T(0.5)));
    }
    return h * sum;
}

template<class F, std::floating_point T>
[[nodiscard]] T IntegrateTrapezoidal(F&& f, T a, T b, std::size_t n)
{
    if (n == 0 || n % 1 != 0 || std::isfinite(a) == false || std::isfinite(b) == false)
    {
        return std::numeric_limits<T>::quiet_NaN();
    }
    if (a == b)
    {
        return T{0};
    }
    const T h = (b - a) / T(n);
    T sum = 0;
    for (std::size_t i = 0; i < n; i += 1)
    {
        sum += (f(a + h * T(i)) + f(a + h * T(i + 1))) / 2;
    }
    return h * sum;
}

template<class F, std::floating_point T>
[[nodiscard]] T IntegrateSimpson(F&& f, T a, T b, std::size_t n)
{
    if (n == 0 || n % 2 != 0 || std::isfinite(a) == false || std::isfinite(b) == false)
    {
        return std::numeric_limits<T>::quiet_NaN();
    }
    if (a == b)
    {
        return T{0};
    }
    const T h = (b - a) / T(n);
    T sum = 0;
    for (std::size_t i = 0; i < n; i += 2)
    {
        sum += (f(a + h * T(i)) + 4 * f(a + h * T(i + 1)) + f(a + h * T(i + 2))) / 3;
    }
    return h * sum;
}

template<class F, std::floating_point T>
[[nodiscard]] T IntegrateSimpson38(F&& f, T a, T b, std::size_t n)
{
    if (n == 0 || n % 3 != 0 || std::isfinite(a) == false || std::isfinite(b) == false)
    {
        return std::numeric_limits<T>::quiet_NaN();
    }
    if (a == b)
    {
        return T{0};
    }
    const T h = (b - a) / T(n);
    T sum = 0;
    for (std::size_t i = 0; i < n; i += 3)
    {
        sum += T(3) / 8 * (f(a + h * T(i)) + 3 * f(a + h * T(i + 1)) + 3 * f(a + h * T(i + 2)) + f(a + h * T(i + 3)));
    }
    return h * sum;
}

template<class F, std::floating_point T>
[[nodiscard]] T IntegrateBoole(F&& f, T a, T b, std::size_t n)
{
    if (n == 0 || n % 4 != 0 || std::isfinite(a) == false || std::isfinite(b) == false)
    {
        return std::numeric_limits<T>::quiet_NaN();
    }
    if (a == b)
    {
        return T{0};
    }
    const T h = (b - a) / T(n);
    T sum = 0;
    for (std::size_t i = 0; i < n; i += 4)
    {
        sum += T(2) / 45 * (7 * f(a + h * T(i)) + 32 * f(a + h * T(i + 1)) + 12 * f(a + h * T(i + 2)) + 32 * f(a + h * T(i + 3)) + 7 * f(a + h * T(i + 4)));
    }
    return h * sum;
}
}
