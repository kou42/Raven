#pragma once
namespace Raven::math
{
template<class F, std::floating_point T, std::size_t N>
DenseMatrix<T, N> Hessian(F&& f, const DenseVector<T, N>& x, T h)
{
    DenseMatrix<T, N> hessian{};
    for (std::size_t i = 0; i < N; ++i)
    {
        for (std::size_t j = i; j < N; ++j)
        {
            const T value = MixedPartialDerivative(f, x, i, j, h);
            hessian[i][j] = value;
            hessian[j][i] = value;
        }
    }
    return hessian;
}
}
