#pragma once

#include <cmath>

namespace Raven::ai
{
namespace detail
{
// 行列積に共通する事前検査です。形状は呼び出し側が転置を考慮して渡します。
template<std::floating_point T>
AiStatus ValidateProduct(ConstMatrixView<T> left, ConstMatrixView<T> right, MatrixView<T> output,
    std::size_t leftInner, std::size_t rightInner, TensorShape expectedOutput)
{
    if (left.IsValid() == false || right.IsValid() == false || output.IsValid() == false)
    {
        return AiStatus::InvalidInput;
    }
    if (leftInner != rightInner || (output.GetShape() == expectedOutput) == false)
    {
        return AiStatus::ShapeMismatch;
    }
    if (Overlaps(left, output) || Overlaps(right, output))
    {
        return AiStatus::AliasedOutput;
    }
    if (IsAllFinite(left) == false || IsAllFinite(right) == false)
    {
        return AiStatus::NonFiniteInput;
    }
    return AiStatus::Success;
}

template<std::floating_point T>
AiStatus CheckOutput(MatrixView<T> output)
{
    return IsAllFinite(ConstMatrixView<T>(output)) ? AiStatus::Success : AiStatus::NumericalFailure;
}
}

template<std::floating_point T>
bool IsAllFinite(ConstMatrixView<T> values)
{
    for (std::size_t row = 0; row < values.GetRows(); ++row)
    {
        for (std::size_t column = 0; column < values.GetColumns(); ++column)
        {
            if (std::isfinite(values(row, column)) == false)
            {
                return false;
            }
        }
    }
    return true;
}

template<std::floating_point T>
AiStatus MatMul(ConstMatrixArgument<T> left, ConstMatrixArgument<T> right, MatrixView<T> output)
{
    const AiStatus status = detail::ValidateProduct<T>(left, right, output, left.GetColumns(), right.GetRows(),
        TensorShape{ left.GetRows(), right.GetColumns() });
    if (status != AiStatus::Success)
    {
        return status;
    }
    for (std::size_t row = 0; row < output.GetRows(); ++row)
    {
        for (std::size_t column = 0; column < output.GetColumns(); ++column)
        {
            output(row, column) = T(0);
        }
        // rightを行の順に読むことで、連続したメモリを参照します。
        for (std::size_t inner = 0; inner < right.GetRows(); ++inner)
        {
            const T factor = left(row, inner);
            for (std::size_t column = 0; column < output.GetColumns(); ++column)
            {
                output(row, column) += factor * right(inner, column);
            }
        }
    }
    return detail::CheckOutput(output);
}

template<std::floating_point T>
AiStatus MatMulTransposeRight(ConstMatrixArgument<T> left, ConstMatrixArgument<T> right, MatrixView<T> output)
{
    const AiStatus status = detail::ValidateProduct<T>(left, right, output, left.GetColumns(), right.GetColumns(),
        TensorShape{ left.GetRows(), right.GetRows() });
    if (status != AiStatus::Success)
    {
        return status;
    }
    for (std::size_t row = 0; row < output.GetRows(); ++row)
    {
        for (std::size_t column = 0; column < output.GetColumns(); ++column)
        {
            T sum = 0;
            for (std::size_t inner = 0; inner < left.GetColumns(); ++inner)
            {
                sum += left(row, inner) * right(column, inner);
            }
            output(row, column) = sum;
        }
    }
    return detail::CheckOutput(output);
}

template<std::floating_point T>
AiStatus MatMulTransposeLeft(ConstMatrixArgument<T> left, ConstMatrixArgument<T> right, MatrixView<T> output)
{
    const AiStatus status = detail::ValidateProduct<T>(left, right, output, left.GetRows(), right.GetRows(),
        TensorShape{ left.GetColumns(), right.GetColumns() });
    if (status != AiStatus::Success)
    {
        return status;
    }
    for (std::size_t row = 0; row < output.GetRows(); ++row)
    {
        for (std::size_t column = 0; column < output.GetColumns(); ++column)
        {
            output(row, column) = T(0);
        }
    }
    for (std::size_t inner = 0; inner < left.GetRows(); ++inner)
    {
        for (std::size_t row = 0; row < output.GetRows(); ++row)
        {
            const T factor = left(inner, row);
            for (std::size_t column = 0; column < output.GetColumns(); ++column)
            {
                output(row, column) += factor * right(inner, column);
            }
        }
    }
    return detail::CheckOutput(output);
}

template<std::floating_point T>
AiStatus Transpose(ConstMatrixArgument<T> input, MatrixView<T> output)
{
    if (input.IsValid() == false || output.IsValid() == false)
    {
        return AiStatus::InvalidInput;
    }
    if (input.GetRows() != output.GetColumns() || input.GetColumns() != output.GetRows())
    {
        return AiStatus::ShapeMismatch;
    }
    if (Overlaps(input, output))
    {
        return AiStatus::AliasedOutput;
    }
    if (IsAllFinite<T>(input) == false)
    {
        return AiStatus::NonFiniteInput;
    }
    for (std::size_t row = 0; row < input.GetRows(); ++row)
    {
        for (std::size_t column = 0; column < input.GetColumns(); ++column)
        {
            output(column, row) = input(row, column);
        }
    }
    return AiStatus::Success;
}

template<std::floating_point T>
AiStatus AddBias(ConstMatrixArgument<T> bias, MatrixView<T> values)
{
    if (bias.IsValid() == false || values.IsValid() == false)
    {
        return AiStatus::InvalidInput;
    }
    if (bias.GetRows() != 1 || bias.GetColumns() != values.GetColumns())
    {
        return AiStatus::ShapeMismatch;
    }
    if (Overlaps(bias, values))
    {
        return AiStatus::AliasedOutput;
    }
    if (IsAllFinite<T>(bias) == false || IsAllFinite(ConstMatrixView<T>(values)) == false)
    {
        return AiStatus::NonFiniteInput;
    }
    for (std::size_t row = 0; row < values.GetRows(); ++row)
    {
        for (std::size_t column = 0; column < values.GetColumns(); ++column)
        {
            values(row, column) += bias(0, column);
        }
    }
    return detail::CheckOutput(values);
}

template<std::floating_point T>
AiStatus AddScaled(std::type_identity_t<T> scale, ConstMatrixArgument<T> source, MatrixView<T> target)
{
    if (source.IsValid() == false || target.IsValid() == false)
    {
        return AiStatus::InvalidInput;
    }
    if ((source.GetShape() == target.GetShape()) == false)
    {
        return AiStatus::ShapeMismatch;
    }
    if (Overlaps(source, target))
    {
        return AiStatus::AliasedOutput;
    }
    if (std::isfinite(scale) == false || IsAllFinite<T>(source) == false || IsAllFinite(ConstMatrixView<T>(target)) == false)
    {
        return AiStatus::NonFiniteInput;
    }
    for (std::size_t row = 0; row < target.GetRows(); ++row)
    {
        for (std::size_t column = 0; column < target.GetColumns(); ++column)
        {
            target(row, column) += scale * source(row, column);
        }
    }
    return detail::CheckOutput(target);
}

template<std::floating_point T>
AiStatus SumRows(ConstMatrixArgument<T> input, MatrixView<T> output)
{
    if (input.IsValid() == false || output.IsValid() == false)
    {
        return AiStatus::InvalidInput;
    }
    if (output.GetRows() != 1 || input.GetColumns() != output.GetColumns())
    {
        return AiStatus::ShapeMismatch;
    }
    if (Overlaps(input, output))
    {
        return AiStatus::AliasedOutput;
    }
    if (IsAllFinite<T>(input) == false)
    {
        return AiStatus::NonFiniteInput;
    }
    for (std::size_t column = 0; column < output.GetColumns(); ++column)
    {
        output(0, column) = T(0);
    }
    for (std::size_t row = 0; row < input.GetRows(); ++row)
    {
        for (std::size_t column = 0; column < input.GetColumns(); ++column)
        {
            output(0, column) += input(row, column);
        }
    }
    return detail::CheckOutput(output);
}

template<std::floating_point T, class TFunction>
AiStatus Transform(ConstMatrixArgument<T> input, TFunction function, MatrixView<T> output)
{
    if (input.IsValid() == false || output.IsValid() == false)
    {
        return AiStatus::InvalidInput;
    }
    if ((input.GetShape() == output.GetShape()) == false)
    {
        return AiStatus::ShapeMismatch;
    }
    // 完全に同じ配置なら、各要素を読んだ直後に同じ位置へ書くため、未読の入力を壊しません。
    const bool isInPlace = input.GetData() == output.GetData() && input.GetStride() == output.GetStride();
    if (isInPlace == false && Overlaps(input, output))
    {
        return AiStatus::AliasedOutput;
    }
    if (IsAllFinite<T>(input) == false)
    {
        return AiStatus::NonFiniteInput;
    }
    for (std::size_t row = 0; row < input.GetRows(); ++row)
    {
        for (std::size_t column = 0; column < input.GetColumns(); ++column)
        {
            output(row, column) = function(input(row, column));
        }
    }
    return detail::CheckOutput(output);
}

template<std::floating_point T>
AiStatus Dot(ConstMatrixArgument<T> left, ConstMatrixArgument<T> right, T& result)
{
    if (left.IsValid() == false || right.IsValid() == false)
    {
        return AiStatus::InvalidInput;
    }
    if ((left.GetShape() == right.GetShape()) == false)
    {
        return AiStatus::ShapeMismatch;
    }
    if (IsAllFinite<T>(left) == false || IsAllFinite<T>(right) == false)
    {
        return AiStatus::NonFiniteInput;
    }
    T sum = 0;
    for (std::size_t row = 0; row < left.GetRows(); ++row)
    {
        for (std::size_t column = 0; column < left.GetColumns(); ++column)
        {
            sum += left(row, column) * right(row, column);
        }
    }
    if (std::isfinite(sum) == false)
    {
        return AiStatus::NumericalFailure;
    }
    result = sum;
    return AiStatus::Success;
}

template<std::floating_point T>
AiStatus MeanSquaredError(ConstMatrixArgument<T> prediction, ConstMatrixArgument<T> target, T& result)
{
    if (prediction.IsValid() == false || target.IsValid() == false)
    {
        return AiStatus::InvalidInput;
    }
    if ((prediction.GetShape() == target.GetShape()) == false)
    {
        return AiStatus::ShapeMismatch;
    }
    if (IsAllFinite<T>(prediction) == false || IsAllFinite<T>(target) == false)
    {
        return AiStatus::NonFiniteInput;
    }
    T sum = 0;
    for (std::size_t row = 0; row < prediction.GetRows(); ++row)
    {
        for (std::size_t column = 0; column < prediction.GetColumns(); ++column)
        {
            const T difference = prediction(row, column) - target(row, column);
            sum += difference * difference;
        }
    }
    sum /= static_cast<T>(prediction.GetRows());
    if (std::isfinite(sum) == false)
    {
        return AiStatus::NumericalFailure;
    }
    result = sum;
    return AiStatus::Success;
}
}
