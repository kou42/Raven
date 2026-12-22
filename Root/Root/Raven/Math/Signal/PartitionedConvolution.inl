#pragma once
namespace Raven::math::signal
{
template <std::floating_point T>
SignalStatus StreamingFFTConvolution<T>::Prepare(std::span<const T> kernel, std::size_t block, FFTConvolutionMode mode)
{
    if (kernel.empty() || kernel.size() > 65536 || block < 32 || block > 4096 || detail::IsFinite(kernel) == false ||
        mode < FFTConvolutionMode::OverlapAdd || mode > FFTConvolutionMode::Partitioned ||
        (mode == FFTConvolutionMode::Partitioned && std::has_single_bit(block) == false))
    {
        return SignalStatus::InvalidInput;
    }
    const auto fftSize = mode == FFTConvolutionMode::Partitioned ? 2 * block : std::bit_ceil(block + kernel.size() - 1);
    if (mode == FFTConvolutionMode::OverlapSave)
    {
        block = fftSize - kernel.size() + 1;
    }
    const auto bins = fftSize / 2 + 1;
    const auto partitions = mode == FFTConvolutionMode::Partitioned ? (kernel.size() + block - 1) / block : 1;
    auto plan = FftPlan<T>::Create(fftSize);
    if (!plan)
    {
        return SignalStatus::NumericalFailure;
    }
    StreamingFFTConvolution result;
    result.m_Plan = std::move(plan);
    result.m_Mode = mode;
    result.m_KernelSize = kernel.size();
    result.m_Block = block;
    result.m_Partitions = partitions;
    result.m_Kernel.resize(partitions * bins);
    result.m_History.resize(partitions * bins);
    result.m_Scratch.resize(fftSize + result.m_Plan->GetScratchSize());
    result.m_Spectrum.resize(bins);
    result.m_NewSpectrum.resize(bins);
    result.m_Time.resize(fftSize);
    result.m_Input.resize(block);
    result.m_Pending.resize(block);
    result.m_Overlap.resize(mode == FFTConvolutionMode::Partitioned ? block : kernel.size() - 1);
    result.m_NewOverlap.resize(result.m_Overlap.size());
    for (std::size_t p = 0; p < partitions; ++p)
    {
        std::fill(result.m_Time.begin(), result.m_Time.end(), T(0));
        const auto offset = mode == FFTConvolutionMode::Partitioned ? p * block : 0;
        const auto count =
            mode == FFTConvolutionMode::Partitioned ? std::min(block, kernel.size() - offset) : kernel.size();
        std::copy_n(kernel.begin() + offset, count, result.m_Time.begin());
        if (result.m_Plan->ExecuteReal(result.m_Time,
                                       std::span<std::complex<T>>(result.m_Kernel).subspan(p * bins, bins),
                                       result.m_Scratch) == false)
        {
            return SignalStatus::NumericalFailure;
        }
    }
    result.Reset();
    *this = std::move(result);
    return SignalStatus::Success;
}
template <std::floating_point T> bool StreamingFFTConvolution<T>::ProcessBlock()
{
    const auto bins = m_Spectrum.size();
    const auto fftSize = m_Time.size();
    std::fill(m_Time.begin(), m_Time.end(), T(0));
    if (m_Mode == FFTConvolutionMode::OverlapSave)
    {
        std::copy(m_Overlap.begin(), m_Overlap.end(), m_Time.begin());
        std::copy(m_Input.begin(), m_Input.end(), m_Time.begin() + m_Overlap.size());
    }
    else
    {
        std::copy(m_Input.begin(), m_Input.end(), m_Time.begin());
    }
    if (m_Plan->ExecuteReal(m_Time, m_NewSpectrum, m_Scratch) == false)
    {
        return false;
    }
    if (m_Mode == FFTConvolutionMode::OverlapSave)
    {
        // 逆変換で上書きされるため、次の入力に必要な履歴を先に保存します。
        std::copy(m_Time.end() - m_Overlap.size(), m_Time.end(), m_NewOverlap.begin());
    }
    std::fill(m_Spectrum.begin(), m_Spectrum.end(), std::complex<T>{});
    for (std::size_t p = 0; p < m_Partitions; ++p)
    {
        const auto history = (m_Head + m_Partitions - p) % m_Partitions;
        for (std::size_t k = 0; k < bins; ++k)
        {
            m_Spectrum[k] += m_Kernel[p * bins + k] * (p == 0 ? m_NewSpectrum[k] : m_History[history * bins + k]);
        }
    }
    m_Spectrum.front().imag(0);
    m_Spectrum.back().imag(0);
    if (m_Plan->ExecuteInverseReal(m_Spectrum, m_Time, m_Scratch) == false)
    {
        return false;
    }
    if (m_Mode == FFTConvolutionMode::OverlapSave)
    {
        std::copy_n(m_Time.begin() + m_Overlap.size(), m_Block, m_Pending.begin());
    }
    else
    {
        for (std::size_t i = 0; i < m_Overlap.size(); ++i)
        {
            m_Time[i] += m_Overlap[i];
        }
        std::copy_n(m_Time.begin(), m_Block, m_Pending.begin());
        std::copy_n(m_Time.begin() + m_Block, std::min(m_Overlap.size(), fftSize - m_Block), m_NewOverlap.begin());
    }
    if (detail::IsFinite<T>(m_Pending) == false || detail::IsFinite<T>(m_NewOverlap) == false)
    {
        return false;
    }
    // 計算途中の失敗で前回の history と overlap を破壊しないよう、成功後に確定する。
    std::copy(m_NewSpectrum.begin(), m_NewSpectrum.end(), m_History.begin() + m_Head * bins);
    m_Overlap.swap(m_NewOverlap);
    m_Head = (m_Head + 1) % m_Partitions;
    m_PendingBegin = 0;
    m_PendingEnd = m_Block;
    m_Filled = 0;
    return true;
}
template <std::floating_point T>
SignalProcessResult StreamingFFTConvolution<T>::Write(std::span<const T> input, std::span<T> output)
{
    if (!m_Plan || m_IsFinished)
    {
        return {SignalStatus::InvalidState};
    }
    if (input.size() > 4096 || input.size() > std::numeric_limits<std::size_t>::max() - m_KernelSize - m_Received ||
        detail::IsFinite(input) == false || detail::Overlaps(input, output))
    {
        return {};
    }
    return Pump(input, output);
}
template <std::floating_point T>
SignalProcessResult StreamingFFTConvolution<T>::Pump(std::span<const T> input, std::span<T> output)
{
    SignalProcessResult result{SignalStatus::Success};
    const auto total = m_IsFinished && m_Received > 0 ? m_Received + m_KernelSize - 1 : 0;
    for (;;)
    {
        if (m_IsFinished && m_Produced == total)
        {
            m_PendingBegin = m_PendingEnd;
            result.m_Status = SignalStatus::Completed;
            return result;
        }
        if (m_PendingBegin < m_PendingEnd)
        {
            if (result.m_ProducedFrames == output.size())
            {
                result.m_Status = SignalStatus::NeedOutput;
                return result;
            }
            output[result.m_ProducedFrames++] = m_Pending[m_PendingBegin++];
            ++m_Produced;
        }
        else if (m_Filled == m_Block)
        {
            if (ProcessBlock() == false)
            {
                result.m_Status = SignalStatus::NumericalFailure;
                return result;
            }
        }
        else if (result.m_ConsumedFrames < input.size())
        {
            m_Input[m_Filled++] = input[result.m_ConsumedFrames++];
            ++m_Received;
        }
        else if (m_IsFinished)
        {
            std::fill(m_Input.begin() + m_Filled, m_Input.end(), T(0));
            m_Filled = m_Block;
        }
        else
        {
            return result;
        }
    }
}
template <std::floating_point T> SignalStatus StreamingFFTConvolution<T>::Finish()
{
    if (!m_Plan)
    {
        return SignalStatus::InvalidState;
    }
    m_IsFinished = true;
    return SignalStatus::Success;
}
template <std::floating_point T> SignalProcessResult StreamingFFTConvolution<T>::Drain(std::span<T> output)
{
    return m_IsFinished ? Pump({}, output) : SignalProcessResult{SignalStatus::InvalidState};
}
template <std::floating_point T> void StreamingFFTConvolution<T>::Reset()
{
    std::fill(m_History.begin(), m_History.end(), std::complex<T>{});
    std::fill(m_Overlap.begin(), m_Overlap.end(), T(0));
    m_Head = m_Filled = m_PendingBegin = m_PendingEnd = m_Received = m_Produced = 0;
    m_IsFinished = false;
}
template <std::floating_point T> std::size_t StreamingFFTConvolution<T>::GetBlockSize() const
{
    return m_Block;
}
template <std::floating_point T> std::size_t StreamingFFTConvolution<T>::GetStorageBytes() const
{
    return (m_Kernel.capacity() + m_History.capacity() + m_Scratch.capacity() + m_Spectrum.capacity() +
            m_NewSpectrum.capacity()) *
               sizeof(std::complex<T>) +
           (m_Time.capacity() + m_Input.capacity() + m_Overlap.capacity() + m_NewOverlap.capacity() +
            m_Pending.capacity()) *
               sizeof(T);
}
} // namespace Raven::math::signal
