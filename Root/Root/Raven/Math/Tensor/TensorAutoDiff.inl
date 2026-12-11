#pragma once
namespace Raven::math::tensor
{
namespace detail
{
// 9 自由度の配列を 3×3 Matrix に並べ直して psi を呼びます（既存 AutoGradient / AutoHessian は std::array を渡すため）。
template<class TEnergy>
struct NineDofEnergy
{
    TEnergy& m_Psi;

    template<class TScalar>
    TScalar operator()(const std::array<TScalar, 9>& values) const
    {
        Matrix<TScalar, 3> deformation{};
        for (std::size_t i = 0; i < 3; ++i)
        {
            for (std::size_t j = 0; j < 3; ++j)
            {
                deformation[i][j] = values[3 * i + j];
            }
        }
        return m_Psi(deformation);
    }
};
}

template<std::floating_point T, class TEnergy>
EnergyGradientResult<T> EnergyGradient(TEnergy&& psi, const Matrix<T, 3>& deformation)
{
    const auto gradient = AutoGradient(detail::NineDofEnergy<std::remove_reference_t<TEnergy>>{psi}, FlattenNine(deformation));
    return EnergyGradientResult<T>{gradient.m_Value, UnflattenNine(gradient.m_Gradient)};
}

template<std::floating_point T, class TEnergy>
DenseMatrix<T, 9> EnergyHessianMatrix(TEnergy&& psi, const Matrix<T, 3>& deformation)
{
    return AutoHessian(detail::NineDofEnergy<std::remove_reference_t<TEnergy>>{psi}, FlattenNine(deformation));
}

template<std::floating_point T, class TEnergy>
Tensor4<T> EnergyHessian(TEnergy&& psi, const Matrix<T, 3>& deformation)
{
    return FromNineByNine(EnergyHessianMatrix(psi, deformation));
}

template<std::floating_point T, class TEnergy>
Matrix<T, 3> EnergyHessianAction(TEnergy&& psi, const Matrix<T, 3>& deformation, const Matrix<T, 3>& direction)
{
    return UnflattenNine(AutoHessianVectorProduct(detail::NineDofEnergy<std::remove_reference_t<TEnergy>>{psi}, FlattenNine(deformation), FlattenNine(direction)));
}
}
