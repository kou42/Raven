#pragma once
namespace Raven::math
{
template<class F, std::floating_point T>
AutoDerivativeResult<T> AutoDifferentiate(F&& f, T x)
{
    const Dual<T> result = f(Dual<T>(x, T(1)));
    return {result.m_Value, result.m_Derivative};
}

template<class F, std::floating_point T>
AutoSecondDerivativeResult<T> AutoSecondDerivative(F&& f, T x)
{
    // 内側・外側の両方の ε にシード1を与えると、外側の微分成分の微分成分が2階微分になります。
    const Dual<Dual<T>> seed(Dual<T>(x, T(1)), Dual<T>(T(1), T(0)));
    const Dual<Dual<T>> result = f(seed);
    return {result.m_Value.m_Value, result.m_Value.m_Derivative, result.m_Derivative.m_Derivative};
}

template<class F, std::floating_point T, std::size_t N>
AutoGradientResult<T, N> AutoGradient(F&& f, const DenseVector<T, N>& x)
{
    AutoGradientResult<T, N> result{};
    std::array<Dual<T>, N> input{};
    for (std::size_t i = 0; i < N; ++i)
    {
        input[i] = Dual<T>(x[i], T(0));
    }
    for (std::size_t i = 0; i < N; ++i)
    {
        input[i].m_Derivative = 1;
        const Dual<T> output = f(input);
        result.m_Value = output.m_Value;
        result.m_Gradient[i] = output.m_Derivative;
        input[i].m_Derivative = 0;
    }
    if constexpr (N == 0)
    {
        result.m_Value = f(input).m_Value;
    }
    return result;
}

template<class F, std::floating_point T, std::size_t N>
DenseMatrixRect<T, AutoJacobianRowCount<F, T, N>, N> AutoJacobian(F&& f, const DenseVector<T, N>& x)
{
    constexpr std::size_t Rows = AutoJacobianRowCount<F, T, N>;
    DenseMatrixRect<T, Rows, N> jacobian{};
    std::array<Dual<T>, N> input{};
    for (std::size_t i = 0; i < N; ++i)
    {
        input[i] = Dual<T>(x[i], T(0));
    }
    for (std::size_t j = 0; j < N; ++j)
    {
        input[j].m_Derivative = 1;
        const auto output = f(input);
        for (std::size_t i = 0; i < Rows; ++i)
        {
            jacobian[i][j] = output[i].m_Derivative;
        }
        input[j].m_Derivative = 0;
    }
    return jacobian;
}

template<class F, std::floating_point T, std::size_t N>
DenseMatrix<T, N> AutoHessian(F&& f, const DenseVector<T, N>& x)
{
    DenseMatrix<T, N> hessian{};
    std::array<HyperDual<T>, N> input{};
    for (std::size_t i = 0; i < N; ++i)
    {
        input[i] = HyperDual<T>(x[i]);
    }
    for (std::size_t i = 0; i < N; ++i)
    {
        for (std::size_t j = i; j < N; ++j)
        {
            // x + ε₁·e_i + ε₂·e_j で評価すると ε₁ε₂ 成分が ∂²f/∂x_i∂x_j になります。
            input[i].m_E1 = 1;
            input[j].m_E2 = 1;
            const HyperDual<T> output = f(input);
            hessian[i][j] = output.m_E1E2;
            hessian[j][i] = output.m_E1E2;
            input[i].m_E1 = 0;
            input[j].m_E2 = 0;
        }
    }
    return hessian;
}

template<class F, std::floating_point T, std::size_t N>
DenseVector<T, N> AutoHessianVectorProduct(F&& f, const DenseVector<T, N>& x, const DenseVector<T, N>& direction)
{
    DenseVector<T, N> result{};
    std::array<HyperDual<T>, N> input{};
    for (std::size_t i = 0; i < N; ++i)
    {
        input[i] = HyperDual<T>{x[i], T{}, direction[i], T{}};
    }
    for (std::size_t i = 0; i < N; ++i)
    {
        input[i].m_E1 = T{1};
        const HyperDual<T> output = f(input);
        result[i] = output.m_E1E2;
        input[i].m_E1 = T{};
    }
    return result;
}
}
