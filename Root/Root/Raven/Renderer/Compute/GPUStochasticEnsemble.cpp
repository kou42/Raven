#include "Raven/Renderer/Compute/GPUStochasticEnsemble.h"
#include <bit>
#include <numbers>

namespace Raven
{
namespace
{
constexpr std::uint32_t LocalSize = 128;
constexpr std::uint32_t StepCount = 64;
constexpr std::uint32_t MaxPaths = 1u << 20;
constexpr std::size_t ParameterWords = 8;
float Uniform(std::uint32_t word)
{
    return (static_cast<float>(word >> 9) + .5f) * (1.f / 8388608);
}
} // namespace
GPUStochasticEnsemble::GPUStochasticEnsemble(Ref<GPUComputeResources> resources,
                                             const RHIComputeCapabilities& capabilities)
    : m_Resources(std::move(resources)), m_Capabilities(capabilities)
{
}
std::uint32_t GPUStochasticEnsemble::CounterWord(std::uint32_t counter, std::uint32_t stream)
{
    std::uint32_t value = counter ^ (0x01352D0Eu ^ stream);
    value ^= value >> 16;
    value *= 0x7feb352du;
    value ^= value >> 15;
    value *= 0x846ca68bu;
    value ^= value >> 16;
    return value;
}
float GPUStochasticEnsemble::ReferenceTerminal(const GPUStochasticConfig& config, std::uint32_t path)
{
    const auto transition = math::stochastic::EvaluateOUTransition(config.m_Process, config.m_DeltaTime);
    if (transition.m_Status != math::stochastic::StochasticStatus::Success)
    {
        return std::numeric_limits<float>::quiet_NaN();
    }
    const float decay = static_cast<float>(transition.m_Value.m_Decay);
    const float offset = static_cast<float>(transition.m_Value.m_OneMinusDecay * config.m_Process.m_Mean);
    const float deviation = static_cast<float>(transition.m_Value.m_StandardDeviation);
    float value = static_cast<float>(config.m_Initial);
    for (std::uint32_t step = 0; step < StepCount; ++step)
    {
        const auto counter = path * (2 * StepCount) + 2 * step;
        const float u = Uniform(CounterWord(counter, config.m_Stream));
        const float v = Uniform(CounterWord(counter + 1, config.m_Stream));
        const float z = config.m_Output == GPUStochasticOutput::FixedNormal
                            ? .25f
                            : std::sqrt(-2.f * std::log(u)) * std::cos(2.f * std::numbers::pi_v<float> * v);
        value = decay * value + offset + deviation * z;
    }
    return value;
}
bool GPUStochasticEnsemble::Prepare(RHIComputePipelineSpecification shader, const GPUStochasticConfig& config)
{
    if (m_State != State::Empty || m_Resources == nullptr || m_Capabilities.Supported == false ||
        m_Capabilities.MaxLocalSize[0] < LocalSize || m_Capabilities.MaxInvocations < LocalSize ||
        m_Capabilities.MaxStorageBufferSlots < 2 || m_Capabilities.MaxGroups[0] == 0 || config.m_PathCount == 0 ||
        config.m_PathCount > MaxPaths || config.m_Output > GPUStochasticOutput::FixedNormal ||
        m_Resources->QueryScratchBytes(config.m_PathCount, sizeof(float)) == 0)
    {
        return false;
    }
    const auto transition = math::stochastic::EvaluateOUTransition(config.m_Process, config.m_DeltaTime);
    if (transition.m_Status != math::stochastic::StochasticStatus::Success)
    {
        return false;
    }
    const float decay = static_cast<float>(transition.m_Value.m_Decay);
    const float offset = static_cast<float>(transition.m_Value.m_OneMinusDecay * config.m_Process.m_Mean);
    const float deviation = static_cast<float>(transition.m_Value.m_StandardDeviation);
    const float initial = static_cast<float>(config.m_Initial);
    if (std::isfinite(decay) == false || std::isfinite(offset) == false || std::isfinite(deviation) == false ||
        std::isfinite(initial) == false)
    {
        return false;
    }
    // Box-Muller の最小一様値は 2^-24。有限の係数であっても GPU の途中結果が
    // FP32 の範囲を超えないよう、64 step の保守的な上界を準備時に確認します。
    const double bound =
        std::abs(static_cast<double>(initial)) +
        StepCount * (std::abs(static_cast<double>(offset)) + 6 * std::abs(static_cast<double>(deviation)));
    if (bound > std::numeric_limits<float>::max())
    {
        return false;
    }
    shader.LocalSize = {LocalSize, 1, 1};
    shader.Layout = {{0, RHIComputeBindingType::StorageBuffer, RHIComputeAccess::Write},
                     {1, RHIComputeBindingType::StorageBuffer, RHIComputeAccess::Read}};
    auto pipeline = m_Resources->AcquirePipeline(shader);
    const auto& encoder = m_Resources->GetEncoder();
    auto buffer = encoder->CreateStorageBuffer(config.m_PathCount * sizeof(float), nullptr);
    if (pipeline == nullptr || buffer == nullptr)
    {
        return false;
    }
    std::vector<Pass> passes;
    for (std::uint32_t base = 0; base < config.m_PathCount;)
    {
        const auto groups = std::min(1 + (config.m_PathCount - base - 1) / LocalSize, m_Capabilities.MaxGroups[0]);
        const auto count = std::min(config.m_PathCount - base, groups * LocalSize);
        const std::array<std::uint32_t, ParameterWords> parameters{base,
                                                                   count,
                                                                   config.m_Stream,
                                                                   static_cast<std::uint32_t>(config.m_Output),
                                                                   std::bit_cast<std::uint32_t>(decay),
                                                                   std::bit_cast<std::uint32_t>(offset),
                                                                   std::bit_cast<std::uint32_t>(deviation),
                                                                   std::bit_cast<std::uint32_t>(initial)};
        static_assert(sizeof(parameters) == 32);
        auto params = encoder->CreateStorageBuffer(sizeof(parameters), parameters.data());
        if (params == nullptr)
        {
            return false;
        }
        passes.push_back({groups, std::move(params)});
        base += count;
    }
    m_Pipeline = std::move(pipeline);
    m_Buffer = std::move(buffer);
    m_Passes = std::move(passes);
    m_State = State::Prepared;
    return true;
}
bool GPUStochasticEnsemble::Record(RHIComputeCommandEncoder& encoder)
{
    if (m_State != State::Prepared || m_Resources->GetEncoder().get() != &encoder)
    {
        return false;
    }
    m_State = State::Failed;
    for (const auto& pass : m_Passes)
    {
        const RHIComputeBinding bindings[] = {{0, m_Buffer}, {1, pass.m_Parameters}};
        if (encoder.Dispatch(m_Pipeline, bindings, {pass.m_Groups, 1, 1}) == false ||
            encoder.Barrier(RHIComputeConsumer::Storage) == false)
        {
            return false;
        }
    }
    m_Result = m_Buffer;
    m_State = State::Recorded;
    return true;
}
const Ref<RHIComputeResource>& GPUStochasticEnsemble::GetResult() const
{
    return m_Result;
}
std::size_t GPUStochasticEnsemble::GetUploadBytes() const
{
    return m_Passes.size() * ParameterWords * sizeof(std::uint32_t);
}
} // namespace Raven
