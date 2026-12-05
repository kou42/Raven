namespace Raven::ph::numerical::stencil
{

template <bool IsContiguous>
std::size_t GridSamples::Offset(const GridIndex& index) const
{
    if constexpr (IsContiguous)
    {
        return index[0] + index[1] * m_Strides[1] + index[2] * m_Strides[2];
    }
    else
    {
        return index[0] * m_Strides[0] + index[1] * m_Strides[1] + index[2] * m_Strides[2];
    }
}

template <typename TSamples>
double Difference(const TSamples& values, const GridIndex& lower, const GridIndex& upper, double spacing)
{
    return (values.Read(upper) - values.Read(lower)) / spacing;
}

template <typename TSamples>
double GradientInterior(const TSamples& cells, std::size_t axis, GridIndex face, double spacing)
{
    auto lower = face;
    --lower[axis];
    return Difference(cells, lower, face, spacing);
}

template <typename TSamples>
double Divergence(const std::array<TSamples, 3>& faces, GridIndex cell, const GridPosition& spacing)
{
    double divergence = 0.0;
    for (std::size_t axis = 0; axis < spacing.size(); ++axis)
    {
        auto upper = cell;
        ++upper[axis];
        divergence += Difference(faces[axis], cell, upper, spacing[axis]);
    }
    return divergence;
}

template <GridPlacement Input, typename TSamples>
double Curl(const TSamples& firstValues, const TSamples& secondValues, GridIndex index,
    std::size_t first, std::size_t second, const GridPosition& spacing)
{
    static_assert(Input == GridPlacement::EdgeCentered || Input == GridPlacement::FaceCentered);
    auto firstLower = index;
    auto firstUpper = index;
    auto secondLower = index;
    auto secondUpper = index;
    if constexpr (Input == GridPlacement::EdgeCentered)
    {
        ++firstUpper[first];
        ++secondUpper[second];
    }
    else
    {
        --firstLower[first];
        --secondLower[second];
    }
    return Difference(firstValues, firstLower, firstUpper, spacing[first]) -
        Difference(secondValues, secondLower, secondUpper, spacing[second]);
}

template <bool IsContiguous, typename TSamples>
double LaplacianInterior(const TSamples& cells, GridIndex cell, const GridPosition& spacing)
{
    const auto offset = cells.template Offset<IsContiguous>(cell);
    const double center = cells.m_pData[offset];
    double laplacian = 0.0;
    for (std::size_t axis = 0; axis < spacing.size(); ++axis)
    {
        const auto stride = cells.m_Strides[axis];
        // 境界経路と同じ div(grad) の演算順で打ち切り誤差と丸めの比較を維持する。
        const double low = (center - cells.m_pData[offset - stride]) / spacing[axis];
        const double high = (cells.m_pData[offset + stride] - center) / spacing[axis];
        laplacian += (high - low) / spacing[axis];
    }
    return laplacian;
}

} // namespace Raven::ph::numerical::stencil
