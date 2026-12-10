#pragma once
namespace Raven::math
{
namespace detail
{
// y + h·k を返します。
template<std::floating_point T, std::size_t N>
DenseVector<T, N> ODEAdvance(const DenseVector<T, N>& y, T h, const DenseVector<T, N>& k)
{
    DenseVector<T, N> result{};
    for (std::size_t i = 0; i < N; ++i)
    {
        result[i] = y[i] + h * k[i];
    }
    return result;
}
}

template<class F, std::floating_point T, std::size_t N>
DenseVector<T, N> ExplicitEulerStep(F&& f, T t, const DenseVector<T, N>& y, T h)
{
    return detail::ODEAdvance(y, h, DenseVector<T, N>(f(t, y)));
}

template<class F, std::floating_point T, std::size_t N>
DenseVector<T, N> MidpointStep(F&& f, T t, const DenseVector<T, N>& y, T h)
{
    const DenseVector<T, N> k1 = f(t, y);
    const DenseVector<T, N> k2 = f(t + T(0.5) * h, detail::ODEAdvance(y, T(0.5) * h, k1));
    return detail::ODEAdvance(y, h, k2);
}

template<class F, std::floating_point T, std::size_t N>
DenseVector<T, N> HeunStep(F&& f, T t, const DenseVector<T, N>& y, T h)
{
    const DenseVector<T, N> k1 = f(t, y);
    const DenseVector<T, N> k2 = f(t + h, detail::ODEAdvance(y, h, k1));
    DenseVector<T, N> result{};
    for (std::size_t i = 0; i < N; ++i)
    {
        result[i] = y[i] + T(0.5) * h * (k1[i] + k2[i]);
    }
    return result;
}

template<class F, std::floating_point T, std::size_t N>
DenseVector<T, N> RK4Step(F&& f, T t, const DenseVector<T, N>& y, T h)
{
    const T half = T(0.5) * h;
    const DenseVector<T, N> k1 = f(t, y);
    const DenseVector<T, N> k2 = f(t + half, detail::ODEAdvance(y, half, k1));
    const DenseVector<T, N> k3 = f(t + half, detail::ODEAdvance(y, half, k2));
    const DenseVector<T, N> k4 = f(t + h, detail::ODEAdvance(y, h, k3));
    DenseVector<T, N> result{};
    for (std::size_t i = 0; i < N; ++i)
    {
        result[i] = y[i] + h / T(6) * (k1[i] + T(2) * (k2[i] + k3[i]) + k4[i]);
    }
    return result;
}

template<class F, std::floating_point T, std::size_t N>
DenseVector<T, N> IntegrateExplicit(ExplicitODEMethod method, F&& f, T t0, const DenseVector<T, N>& y0, T t1, std::size_t stepCount)
{
    DenseVector<T, N> y = y0;
    if (stepCount == 0)
    {
        return y;
    }
    const T h = (t1 - t0) / T(stepCount);
    for (std::size_t k = 0; k < stepCount; ++k)
    {
        const T t = t0 + T(k) * h;
        switch (method)
        {
        case ExplicitODEMethod::Euler:
            y = ExplicitEulerStep(f, t, y, h);
            break;
        case ExplicitODEMethod::Midpoint:
            y = MidpointStep(f, t, y, h);
            break;
        case ExplicitODEMethod::Heun:
            y = HeunStep(f, t, y, h);
            break;
        case ExplicitODEMethod::RK4:
            y = RK4Step(f, t, y, h);
            break;
        }
    }
    return y;
}
}
