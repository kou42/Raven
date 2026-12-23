#include "Raven/Animation/AnimationSignalBake.h"
namespace Raven
{
namespace
{
namespace S = math::signal;
bool FinitePosition(const math::Vec3& value)
{
    return std::isfinite(value.x) && std::isfinite(value.y) && std::isfinite(value.z);
}
} // namespace
math::signal::SignalResult<AnimationClip> BakeAnimationPosition(const AnimationClip& source,
                                                                const AnimationSignalBakeConfig& config)
{
    const double duration = source.GetDuration();
    const auto& track = source.GetTransformTrack();
    if (!std::isfinite(duration) || duration < 0 || config.m_SourceRate == 0 || config.m_TargetRate == 0 ||
        source.GetBoneTrackCount() != 0 || source.GetPropertyTrackCount() != 0 ||
        track.PositionKeys.GetInterpolation() != AnimationInterpolation::Linear)
    {
        return {};
    }
    double previous = -1;
    for (const auto& key : track.PositionKeys.GetKeys())
    {
        if (!std::isfinite(key.Time) || key.Time < 0 || key.Time > duration || key.Time <= previous ||
            !FinitePosition(key.Value))
        {
            return {};
        }
        previous = key.Time;
    }
    const double sourceIntervals = duration * config.m_SourceRate;
    const double targetIntervals = duration * config.m_TargetRate;
    if (sourceIntervals > 1000000 || targetIntervals > 1000000 ||
        std::abs(sourceIntervals - std::round(sourceIntervals)) > 1e-6 * config.m_SourceRate ||
        std::abs(targetIntervals - std::round(targetIntervals)) > 1e-6 * config.m_TargetRate)
    {
        return {};
    }
    const auto plan =
        S::RationalResamplerPlan<double>::Create({config.m_SourceRate, config.m_TargetRate, config.m_HalfWidth});
    if (plan.m_Status != S::SignalStatus::Success)
    {
        return {plan.m_Status};
    }
    const auto n = static_cast<std::size_t>(std::round(sourceIntervals)) + 1;
    const auto count = static_cast<std::size_t>(std::round(targetIntervals)) + 1;
    std::vector<double> prefilter;
    std::size_t filterRadius = 0;
    if (config.m_Prefilter)
    {
        if (config.m_Prefilter->m_SampleRate != static_cast<double>(config.m_SourceRate))
        {
            return {};
        }
        auto designed = S::DesignKaiserFIR<double>(*config.m_Prefilter);
        if (designed.m_Status != S::SignalStatus::Success)
        {
            return {designed.m_Status};
        }
        prefilter = std::move(designed.m_Value.m_Coefficients.m_Taps);
        filterRadius = prefilter.size() / 2;
    }
    const auto m = plan.m_Value.GetM();
    const auto padding = ((plan.m_Value.GetLookahead() + filterRadius + m - 1) / m) * m;
    const auto offset = padding * plan.m_Value.GetL() / m;
    const auto length = n + 2 * padding;
    std::vector<math::Vec3> sampled(length);
    std::vector<double> input(length), filtered(length), output(plan.m_Value.GetOutputCount(length).m_Value);
    for (std::size_t i = 0; i < length; ++i)
    {
        const auto index = i < padding ? 0 : std::min(i - padding, n - 1);
        sampled[i] = source.Sample(static_cast<float>(static_cast<double>(index) / config.m_SourceRate)).Position;
    }
    AnimationClip result = source;
    auto& keys = result.GetTransformTrack().PositionKeys.GetKeys();
    keys.assign(count, {});
    for (std::size_t i = 0; i < count; ++i)
    {
        keys[i].Time = static_cast<float>(static_cast<double>(i) / config.m_TargetRate);
    }
    for (std::size_t axis = 0; axis < 3; ++axis)
    {
        for (std::size_t i = 0; i < length; ++i)
        {
            input[i] = sampled[i][axis];
        }
        if (!prefilter.empty())
        {
            for (std::size_t i = 0; i < length; ++i)
            {
                double value = 0;
                for (std::size_t k = 0; k < prefilter.size(); ++k)
                {
                    const auto index = k < filterRadius && i < filterRadius - k ? 0
                                       : k < filterRadius ? i - (filterRadius - k)
                                                          : std::min(length - 1, i + k - filterRadius);
                    value += prefilter[k] * input[index];
                }
                filtered[i] = value;
            }
        }
        const auto samples = prefilter.empty() ? std::span<const double>(input) : std::span<const double>(filtered);
        const auto processed = S::ResampleOffline<double>(plan.m_Value, samples, output);
        if (processed.m_Status != S::SignalStatus::Success || offset + count > output.size())
        {
            return {S::SignalStatus::NumericalFailure};
        }
        for (std::size_t i = 0; i < count; ++i)
        {
            const auto value = static_cast<float>(output[offset + i]);
            if (!std::isfinite(value))
            {
                return {S::SignalStatus::NumericalFailure};
            }
            keys[i].Value[axis] = value;
        }
    }
    return {S::SignalStatus::Success, std::move(result)};
}
} // namespace Raven
