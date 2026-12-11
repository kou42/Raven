#pragma once
namespace Raven::math::tensor
{
template<Raven::math::detail::VectorElement T, TangentAction<T> TAction>
DenseMatrix<T, 9> AssembleTangentMatrix(TAction&& action)
{
    DenseMatrix<T, 9> result{};
    for (std::size_t k = 0; k < 3; ++k)
    {
        for (std::size_t l = 0; l < 3; ++l)
        {
            Matrix<T, 3> basis{};
            basis[k][l] = T(1);
            const DenseVector<T, 9> column = FlattenNine(Matrix<T, 3>(action(basis)));
            // (A:Ekl)ij = Aijkl なので、基底 Ekl への作用が 9×9 行列の第 (3k + l) 列になります。
            for (std::size_t row = 0; row < 9; ++row)
            {
                result[row][3 * k + l] = column[row];
            }
        }
    }
    return result;
}

template<Raven::math::detail::VectorElement T, TangentAction<T> TAction>
Tensor4<T> AssembleTangentTensor(TAction&& action)
{
    return FromNineByNine(AssembleTangentMatrix<T>(action));
}

template<Raven::math::detail::VectorElement T>
constexpr Matrix<T, 3> ApplyTangentMatrix(const DenseMatrix<T, 9>& matrix, const Matrix<T, 3>& value)
{
    const DenseVector<T, 9> flat = FlattenNine(value);
    DenseVector<T, 9> product{};
    for (std::size_t row = 0; row < 9; ++row)
    {
        T sum{};
        for (std::size_t column = 0; column < 9; ++column)
        {
            sum = sum + matrix[row][column] * flat[column];
        }
        product[row] = sum;
    }
    return UnflattenNine(product);
}
}
