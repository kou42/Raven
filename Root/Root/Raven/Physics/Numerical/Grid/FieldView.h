#pragma once

#include "Raven/Physics/Numerical/Core/NumericalConcepts.h"
#include "Raven/Physics/Numerical/Grid/GridLayout.h"

#include <span>

namespace Raven::ph::numerical
{

// SoA は成分ごとに配置と span を渡す。配置と stride は値として保持する。
// 呼び出し側が参照元の寿命を保証する。破棄や再確保でビューと取得済みポインタは無効になる。
// 読み取り専用のバッファには FieldView<const T> を使う。
template <GridFieldValue TValue>
class FieldView
{
public:
    using ValueType = TValue;

    // stride の単位は要素。X 最速の順序を保ち、行・面や要素の間に余白を許容する。
    static std::optional<FieldView> Create(std::span<TValue> storage, const GridLayout& layout);
    static std::optional<FieldView> Create(std::span<TValue> storage, const GridLayout& layout, GridStrides strides);

    const GridLayout& GetLayout() const;
    const GridStrides& GetStrides() const;
    TValue* TryGet(const GridIndex& index) const;

private:
    FieldView(std::span<TValue> storage, const GridLayout& layout, GridStrides strides);

    std::span<TValue> m_Storage;
    GridLayout m_Layout;
    GridStrides m_Strides;
};

} // namespace Raven::ph::numerical

#include "Raven/Physics/Numerical/Grid/FieldView.inl"
