#include <limits>

namespace Raven::ph::numerical
{

template <GridFieldValue TValue>
FieldView<TValue>::FieldView(std::span<TValue> storage, const GridLayout& layout, GridStrides strides)
    : m_Storage(storage), m_Layout(layout), m_Strides(strides)
{
}

template <GridFieldValue TValue>
std::optional<FieldView<TValue>> FieldView<TValue>::Create(std::span<TValue> storage, const GridLayout& layout)
{
    return Create(storage, layout, layout.GetContiguousStrides());
}

template <GridFieldValue TValue>
std::optional<FieldView<TValue>> FieldView<TValue>::Create(std::span<TValue> storage, const GridLayout& layout,
    GridStrides strides)
{
    std::size_t needed = 1;
    const auto& extent = layout.GetExtent();
    for (std::size_t axis = 0; axis < strides.size(); ++axis)
    {
        const std::size_t steps = extent[axis] - 1;
        // 次の軸は下位軸の全要素の後ろから始まり、同一領域への重複書き込みを防ぐ。
        if (strides[axis] < needed || steps > ((std::numeric_limits<std::size_t>::max)() - needed) / strides[axis])
        {
            return std::nullopt;
        }
        needed += steps * strides[axis];
    }
    if (storage.size() < needed)
    {
        return std::nullopt;
    }
    return FieldView(storage, layout, strides);
}

template <GridFieldValue TValue>
const GridLayout& FieldView<TValue>::GetLayout() const { return m_Layout; }

template <GridFieldValue TValue>
const GridStrides& FieldView<TValue>::GetStrides() const { return m_Strides; }

template <GridFieldValue TValue>
TValue* FieldView<TValue>::TryGet(const GridIndex& index) const
{
    const auto& extent = m_Layout.GetExtent();
    std::size_t linear = 0;
    for (std::size_t axis = 0; axis < index.size(); ++axis)
    {
        if (index[axis] >= extent[axis])
        {
            return nullptr;
        }
        linear += index[axis] * m_Strides[axis];
    }
    return &m_Storage[linear];
}

} // namespace Raven::ph::numerical
