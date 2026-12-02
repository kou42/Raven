#pragma once

#include "Raven/Physics/Numerical/Grid/GridLayout.h"

#include <concepts>
#include <span>

namespace Raven::ph::numerical
{

template <typename TValue>
concept GridFieldValue = std::same_as<TValue, float> || std::same_as<TValue, const float> ||
    std::same_as<TValue, double> || std::same_as<TValue, const double>;

// SoA は成分ごとに配置と span を渡す。参照先の破棄・再配置でビューは無効になる。
template <GridFieldValue TValue>
class FieldView
{
public:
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
