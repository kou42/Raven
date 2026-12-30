#pragma once

#include "Raven/AI/Numerics/MatrixView.h"

#include <span>
#include <vector>

namespace Raven::ai
{
// 実行時に形状が決まる、行優先で連続した2次元の行列です。領域を所有します。
// 固定サイズの行列にはRaven/Math/Numerical/LinearAlgebra/DenseMatrix.hを使います。
template<std::floating_point T>
class BatchMatrix
{
public:
    // 形状を変え、全要素を0にします。確保済みの容量で足りる場合は動的確保を行いません。
    // 失敗した場合は以前の形状と値を保ちます。
    [[nodiscard]] AiStatus Resize(TensorShape shape);

    // valuesを行優先の値として読み込みます。要素数が形状と一致しなければ変更しません。
    [[nodiscard]] AiStatus Assign(TensorShape shape, std::span<const T> values);

    void Fill(T value);

    [[nodiscard]] T& operator()(std::size_t row, std::size_t column);
    [[nodiscard]] const T& operator()(std::size_t row, std::size_t column) const;

    [[nodiscard]] TensorShape GetShape() const;
    [[nodiscard]] std::span<T> GetValues();
    [[nodiscard]] std::span<const T> GetValues() const;
    [[nodiscard]] MatrixView<T> GetView();
    [[nodiscard]] ConstMatrixView<T> GetView() const;

private:
    TensorShape m_Shape;
    std::vector<T> m_Values;
};
}
#include "Raven/AI/Numerics/BatchMatrix.inl"
