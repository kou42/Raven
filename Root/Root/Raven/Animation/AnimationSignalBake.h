#pragma once
#include "Raven/Animation/AnimationClip.h"
#include "Raven/Math/Signal/KaiserFIRDesign.h"
#include "Raven/Math/Signal/RationalResampler.h"
#include <optional>
namespace Raven
{
struct AnimationSignalBakeConfig
{
    std::size_t m_SourceRate = 120;
    std::size_t m_TargetRate = 30;
    std::size_t m_HalfWidth = 32;
    std::optional<math::signal::KaiserFIRConfig> m_Prefilter;
};
[[nodiscard]] math::signal::SignalResult<AnimationClip> BakeAnimationPosition(const AnimationClip& source,
                                                                              const AnimationSignalBakeConfig& config);
} // namespace Raven
