#include "Raven/AI/Numerics/TensorShape.h"

namespace Raven::ai
{
AiStatus TensorShape::ComputeElementCount(std::size_t elementBytes, std::size_t& elementCount) const
{
    if (m_Rows == 0 || m_Columns == 0 || elementBytes == 0)
    {
        return AiStatus::InvalidInput;
    }
    // 乗算の前に除算で比べるため、桁あふれした値を判定に使うことはありません。
    const std::size_t maxElements = s_MaxBytes / elementBytes;
    if (m_Columns > maxElements || m_Rows > maxElements / m_Columns)
    {
        return AiStatus::LimitReached;
    }
    elementCount = m_Rows * m_Columns;
    return AiStatus::Success;
}
}
