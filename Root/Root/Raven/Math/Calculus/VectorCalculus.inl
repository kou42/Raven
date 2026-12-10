#pragma once
namespace Raven::math
{
namespace detail
{
// ベクトル場 field の成分 component に関する偏微分 ∂F_component/∂x_index を中心差分で求めます。
template<class F, std::floating_point T, std::size_t N>
T FieldPartialDerivative(F&& field, const DenseVector<T, N>& x, std::size_t component, std::size_t index, T h)
{
    if (detail::IsValidPartialStep(x, index, h) == false)
    {
        return std::numeric_limits<T>::quiet_NaN();
    }
    const DenseVector<T, N> plus = detail::OffsetPoint(x, index, h);
    const DenseVector<T, N> minus = detail::OffsetPoint(x, index, -h);
    return (field(plus)[component] - field(minus)[component]) / (plus[index] - minus[index]);
}

// 入れ子積分の状態です。m_Evaluations は最内側の被積分関数（場の評価）の回数です。
// 内側の誤差推定は外側の求積重みで合成されないため加算せず、収束フラグだけを集約します。
struct NestedQuadratureState
{
    std::size_t m_Evaluations = 0;
    bool m_IsConverged = true;
};

// 内側の積分結果の収束状態を記録し、値を返します。
template<std::floating_point T>
T AccumulateNested(const QuadratureResult<T>& inner, NestedQuadratureState& state)
{
    if (inner.m_Converged == false)
    {
        state.m_IsConverged = false;
    }
    return inner.m_Value;
}

// 外側の結果と内側の集約状態を1つの結果にまとめます。
template<std::floating_point T>
QuadratureResult<T> FinalizeNested(const QuadratureResult<T>& outer, const NestedQuadratureState& state)
{
    QuadratureResult<T> result = outer;
    result.m_Evaluations = state.m_Evaluations;
    result.m_Converged = outer.m_Converged && state.m_IsConverged;
    return result;
}
}

template<class F, std::floating_point T, std::size_t N>
T Divergence(F&& field, const DenseVector<T, N>& x, T h)
{
    T sum = 0;
    for (std::size_t i = 0; i < N; ++i)
    {
        sum += detail::FieldPartialDerivative(field, x, i, i, h);
    }
    return sum;
}

template<class F, std::floating_point T>
DenseVector<T, 3> Curl(F&& field, const DenseVector<T, 3>& x, T h)
{
    const T dzdy = detail::FieldPartialDerivative(field, x, 2, 1, h);
    const T dydz = detail::FieldPartialDerivative(field, x, 1, 2, h);
    const T dxdz = detail::FieldPartialDerivative(field, x, 0, 2, h);
    const T dzdx = detail::FieldPartialDerivative(field, x, 2, 0, h);
    const T dydx = detail::FieldPartialDerivative(field, x, 1, 0, h);
    const T dxdy = detail::FieldPartialDerivative(field, x, 0, 1, h);
    return {dzdy - dydz, dxdz - dzdx, dydx - dxdy};
}

template<class F, std::floating_point T, std::size_t N>
T Laplacian(F&& f, const DenseVector<T, N>& x, T h)
{
    const T center = f(x);
    T sum = 0;
    for (std::size_t i = 0; i < N; ++i)
    {
        if (detail::IsValidPartialStep(x, i, h) == false)
        {
            return std::numeric_limits<T>::quiet_NaN();
        }
        const T plus = f(detail::OffsetPoint(x, i, h));
        const T minus = f(detail::OffsetPoint(x, i, -h));
        sum += ((plus - center) + (minus - center)) / h / h;
    }
    return sum;
}

template<class F, std::floating_point T, std::size_t N>
DenseVector<T, N> VectorLaplacian(F&& field, const DenseVector<T, N>& x, T h)
{
    DenseVector<T, N> result{};
    const DenseVector<T, N> center = field(x);
    for (std::size_t i = 0; i < N; ++i)
    {
        if (detail::IsValidPartialStep(x, i, h) == false)
        {
            result.fill(std::numeric_limits<T>::quiet_NaN());
            return result;
        }
        const DenseVector<T, N> plus = field(detail::OffsetPoint(x, i, h));
        const DenseVector<T, N> minus = field(detail::OffsetPoint(x, i, -h));
        for (std::size_t k = 0; k < N; ++k)
        {
            result[k] += ((plus[k] - center[k]) + (minus[k] - center[k])) / h / h;
        }
    }
    return result;
}

template<class F, class C, std::floating_point T>
auto LineIntegral(F&& field, C&& curve, T t0, T t1, T tolerance, std::size_t maxSubintervals)
{
    const auto integrand = [&](T t)
    {
        const auto point = curve(t);
        return DenseDot(field(point.m_Position), point.m_Tangent);
    };
    return IntegrateAdaptiveGaussKronrod(integrand, t0, t1, tolerance, maxSubintervals);
}

template<class F, class S, std::floating_point T>
QuadratureResult<T> SurfaceIntegral(F&& field, S&& surface, T u0, T u1, T v0, T v1, T tolerance, std::size_t maxSubintervals)
{
    detail::NestedQuadratureState state;
    // 内側の許容値は外側の被積分関数の精度に効くため、パラメータ幅で割って配分します。
    const T width = std::abs(u1 - u0);
    const T innerTolerance = width > 0 ? tolerance / width : tolerance;
    const auto outer = [&](T u)
    {
        const auto inner = [&](T v)
        {
            ++state.m_Evaluations;
            const SurfacePoint<T> point = surface(u, v);
            const DenseVector<T, 3>& a = point.m_TangentU;
            const DenseVector<T, 3>& b = point.m_TangentV;
            const DenseVector<T, 3> normal{a[1] * b[2] - a[2] * b[1], a[2] * b[0] - a[0] * b[2], a[0] * b[1] - a[1] * b[0]};
            return DenseDot(field(point.m_Position), normal);
        };
        return detail::AccumulateNested(IntegrateAdaptiveGaussKronrod(inner, v0, v1, innerTolerance, maxSubintervals), state);
    };
    const QuadratureResult<T> result = IntegrateAdaptiveGaussKronrod(outer, u0, u1, tolerance, maxSubintervals);
    return detail::FinalizeNested(result, state);
}

template<class F, std::floating_point T>
QuadratureResult<T> VolumeIntegral(F&& f, const DenseVector<T, 3>& lower, const DenseVector<T, 3>& upper, T tolerance, std::size_t maxSubintervals)
{
    detail::NestedQuadratureState state;
    const T widthX = std::abs(upper[0] - lower[0]);
    const T widthY = std::abs(upper[1] - lower[1]);
    const T toleranceY = widthX > 0 ? tolerance / widthX : tolerance;
    const T toleranceZ = widthY > 0 ? toleranceY / widthY : toleranceY;
    const auto outer = [&](T x)
    {
        const auto middle = [&](T y)
        {
            const auto inner = [&](T z)
            {
                ++state.m_Evaluations;
                return f(DenseVector<T, 3>{x, y, z});
            };
            return detail::AccumulateNested(IntegrateAdaptiveGaussKronrod(inner, lower[2], upper[2], toleranceZ, maxSubintervals), state);
        };
        return detail::AccumulateNested(IntegrateAdaptiveGaussKronrod(middle, lower[1], upper[1], toleranceY, maxSubintervals), state);
    };
    const QuadratureResult<T> result = IntegrateAdaptiveGaussKronrod(outer, lower[0], upper[0], tolerance, maxSubintervals);
    return detail::FinalizeNested(result, state);
}
}
