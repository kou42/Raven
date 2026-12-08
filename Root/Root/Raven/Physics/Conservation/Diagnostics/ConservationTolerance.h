#pragma once

#include "Raven/Physics/Conservation/Core/ConservationValidity.h"

#include <optional>

namespace Raven::ph::conservation
{
struct ConservationTolerance
{
    double m_Absolute; // 保存量と同じSI単位。
    double m_Relative; // 無次元。
};

struct ConservationThreshold
{
    ConservationValidity m_Validity = ConservationValidity::Missing;
    std::optional<double> m_Value;
};

// scaleは呼び出し側が指定する有限・非負の同単位値。
ConservationThreshold EvaluateConservationThreshold(ConservationTolerance tolerance, double scale);
}
