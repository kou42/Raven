#include "Raven/Math/SIMD/SimdLayout.h"
#include <algorithm>
namespace Raven::math::simd
{
std::size_t SoAVector3View::GetCount() const noexcept
{
    return std::min({m_X.size(), m_Y.size(), m_Z.size()});
}

bool SoAVector3View::HasConsistentSize() const noexcept
{
    return m_X.size() == m_Y.size() && m_Y.size() == m_Z.size();
}

std::size_t SoAVector3Span::GetCount() const noexcept
{
    return std::min({m_X.size(), m_Y.size(), m_Z.size()});
}

bool SoAVector3Span::HasConsistentSize() const noexcept
{
    return m_X.size() == m_Y.size() && m_Y.size() == m_Z.size();
}

SoAVector3View SoAVector3Span::AsView() const noexcept
{
    return SoAVector3View{m_X, m_Y, m_Z};
}

std::size_t SoAVector3Array::GetCount() const noexcept
{
    return std::min({m_X.size(), m_Y.size(), m_Z.size()});
}

SoAVector3View SoAVector3Array::AsView() const noexcept
{
    return SoAVector3View{m_X, m_Y, m_Z};
}

SoAVector3Span SoAVector3Array::AsSpan() noexcept
{
    return SoAVector3Span{m_X, m_Y, m_Z};
}

SoAVector3Array ToSoA(std::span<const DenseVector<float, 3>> source)
{
    SoAVector3Array result;
    result.m_X.resize(source.size());
    result.m_Y.resize(source.size());
    result.m_Z.resize(source.size());
    for (std::size_t i = 0; i < source.size(); ++i)
    {
        result.m_X[i] = source[i][0];
        result.m_Y[i] = source[i][1];
        result.m_Z[i] = source[i][2];
    }
    return result;
}

std::vector<DenseVector<float, 3>> ToAoS(const SoAVector3View& source)
{
    const std::size_t count = source.GetCount();
    std::vector<DenseVector<float, 3>> result(count);
    for (std::size_t i = 0; i < count; ++i)
    {
        result[i] = DenseVector<float, 3>{source.m_X[i], source.m_Y[i], source.m_Z[i]};
    }
    return result;
}
}
