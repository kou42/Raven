#pragma once
namespace Raven::math
{
template<std::floating_point T>
T DerivativeStep(T x)
{
    return std::cbrt(std::numeric_limits<T>::epsilon()) * std::max(T(1), std::abs(x));
}

template<std::floating_point T>
T RichardsonExtrapolation(T coarse, T fine, unsigned order)
{
    return fine + (fine - coarse) / (std::exp2(T(order)) - 1);
}

template<class F, std::floating_point T>
DerivativeResult<T> DifferentiateAdaptive(F&& f, T x, T tolerance, std::size_t limit)
{
    DerivativeResult<T> result;
    if (tolerance <= 0 || std::isfinite(tolerance) == false)
    {
        return result;
    }
    T h = DerivativeStep(x);
    T coarse = DifferentiateCentral(f, x, h);
    for (std::size_t i = 0; i < limit; ++i)
    {
        h /= 2;
        const T fine = DifferentiateCentral(f, x, h);
        const T value = RichardsonExtrapolation(coarse, fine, 2);
        const T error = std::abs(value - fine);
        // 誤差推定が悪化した場合は丸め誤差が打ち切り誤差を上回ったとみなし、直前の結果を保持します。
        if (std::isfinite(error) == false || error > result.m_Error)
        {
            break;
        }
        result = {value, error, i + 1, error <= tolerance};
        if (result.m_Converged)
        {
            break;
        }
        coarse = fine;
    }
    return result;
}

template<class F, std::floating_point T>
T DifferentiateComplexStep(F&& f, T x, T h)
{
    if (h <= 0 || std::isfinite(h) == false)
    {
        return std::numeric_limits<T>::quiet_NaN();
    }
    return std::imag(f(std::complex<T>(x, h))) / h;
}
}
