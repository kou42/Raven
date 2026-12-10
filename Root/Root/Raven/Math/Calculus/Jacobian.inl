#pragma once
namespace Raven::math
{
template<class F, std::floating_point T, std::size_t N>
DenseMatrixRect<T, JacobianRowCount<F, T, N>, N> Jacobian(F&& f, const DenseVector<T, N>& x, T h)
{
    constexpr std::size_t Rows = JacobianRowCount<F, T, N>;
    DenseMatrixRect<T, Rows, N> jacobian{};
    for (std::size_t j = 0; j < N; ++j)
    {
        if (detail::IsValidPartialStep(x, j, h) == false)
        {
            for (std::size_t i = 0; i < Rows; ++i)
            {
                jacobian[i][j] = std::numeric_limits<T>::quiet_NaN();
            }
            continue;
        }
        const DenseVector<T, N> plus = detail::OffsetPoint(x, j, h);
        const DenseVector<T, N> minus = detail::OffsetPoint(x, j, -h);
        const auto forward = f(plus);
        const auto backward = f(minus);
        const T width = plus[j] - minus[j];
        for (std::size_t i = 0; i < Rows; ++i)
        {
            jacobian[i][j] = (forward[i] - backward[i]) / width;
        }
    }
    return jacobian;
}
}
