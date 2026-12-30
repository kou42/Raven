#pragma once

#include "Raven/AI/Numerics/TensorShape.h"

#include <concepts>
#include <cstddef>
#include <type_traits>

namespace Raven::ai
{
// 行優先の行列を参照する、所有権を持たないViewです。TValueがconstなら読み取り専用です。
//
// Lifetime: 参照先より長く保持できません。BatchMatrixのResizeと破棄で無効になります。
// strideは行の先頭から次の行の先頭までの要素数です。列数以上であれば、大きな行列の一部も参照できます。
template<class TValue>
requires std::floating_point<std::remove_const_t<TValue>>
class MatrixView
{
public:
    MatrixView() = default;
    MatrixView(TValue* pData, std::size_t rows, std::size_t columns);
    MatrixView(TValue* pData, std::size_t rows, std::size_t columns, std::size_t stride);

    // 書き込み可能なViewから読み取り専用のViewへの変換です。
    operator MatrixView<const TValue>() const requires (std::is_const_v<TValue> == false)
    {
        return MatrixView<const TValue>(m_pData, m_Rows, m_Columns, m_Stride);
    }

    // 範囲は検査しません。呼び出し側がIsValidと形状を確認します。
    [[nodiscard]] TValue& operator()(std::size_t row, std::size_t column) const;

    // 空、null、列数より小さいstride、アドレス計算の桁あふれがなければtrueです。
    [[nodiscard]] bool IsValid() const;

    [[nodiscard]] TValue* GetData() const;
    [[nodiscard]] TensorShape GetShape() const;
    [[nodiscard]] std::size_t GetRows() const;
    [[nodiscard]] std::size_t GetColumns() const;
    [[nodiscard]] std::size_t GetStride() const;

private:
    TValue* m_pData = nullptr;
    std::size_t m_Rows = 0;
    std::size_t m_Columns = 0;
    std::size_t m_Stride = 0;
};

template<std::floating_point T>
using ConstMatrixView = MatrixView<const T>;

// 2つのViewのアドレス範囲が重なるならtrueです。両方ともIsValidであることが前提です。
// strideの隙間だけを共有するViewも重なりとして扱います。計算の途中で入力を上書きしないための保守的な判定です。
template<class TLeft, class TRight>
[[nodiscard]] bool Overlaps(MatrixView<TLeft> left, MatrixView<TRight> right);
}
#include "Raven/AI/Numerics/MatrixView.inl"
