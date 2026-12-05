#pragma once

#include "Raven/Physics/Numerical/Grid/FieldView.h"

namespace Raven::ph::numerical
{

// X 最速で連続した CPU バッファを参照する。所有元はビュー利用中の生存とアドレスを保証する。
template <GridFieldValue TValue>
class DenseGridView
{
public:
    using ValueType = TValue;

    static std::optional<DenseGridView> Create(std::span<TValue> storage, const GridLayout& layout);

    const GridLayout& GetLayout() const { return m_View.GetLayout(); }
    const GridStrides& GetStrides() const { return m_View.GetStrides(); }
    TValue* TryGet(const GridIndex& index) const { return m_View.TryGet(index); }

private:
    explicit DenseGridView(FieldView<TValue> view);

    FieldView<TValue> m_View;
};

} // namespace Raven::ph::numerical

#include "Raven/Physics/Numerical/Grid/DenseGridView.inl"
