namespace Raven::ph::numerical
{

template <GridFieldValue TValue>
DenseGridView<TValue>::DenseGridView(FieldView<TValue> view)
    : m_View(view)
{
}

template <GridFieldValue TValue>
std::optional<DenseGridView<TValue>> DenseGridView<TValue>::Create(std::span<TValue> storage, const GridLayout& layout)
{
    const auto view = FieldView<TValue>::Create(storage, layout);
    if (view.has_value() == false)
    {
        return std::nullopt;
    }
    return DenseGridView(*view);
}

} // namespace Raven::ph::numerical
