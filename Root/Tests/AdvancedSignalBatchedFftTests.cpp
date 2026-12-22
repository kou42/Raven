#include "AdvancedSignalTestSupport.h"
#include "Raven/Math/Signal/BatchedFft.h"
namespace S = Raven::math::signal;
namespace M = Raven::math;
namespace T = SignalTests;
int main()
{
    T::Test test;
    for (std::size_t n : {1u, 127u, 256u, 1024u, 4096u})
    {
        const auto plan = M::FftPlan<float>::Create(n);
        const auto noise = T::Noise(n * 7, 861);
        std::vector<std::complex<float>> a(n * 7), scratch(plan->GetScratchSize());
        for (std::size_t i = 0; i < a.size(); ++i)
        {
            a[i] = {static_cast<float>(noise[i]), 0};
        }
        auto b = a, ref = a;
        test.Check(S::ExecuteBatchedFft<float>(*plan, a, 7, n, scratch) == S::SignalStatus::Success, "scalar");
        test.Check(S::ExecuteBatchedFft<float>(*plan, b, 7, n, scratch, M::FftDirection::Forward,
                                               M::FftExecution::Simd) == S::SignalStatus::Success,
                   "SIMD");
        double error = 0, power = 0;
        for (std::size_t i = 0; i < a.size(); ++i)
        {
            error += std::norm(a[i] - b[i]);
            power += std::norm(a[i]);
        }
        test.Check(std::sqrt(error / power) <= 2e-5, "scalar SIMD");
        test.Check(S::ExecuteBatchedFft<float>(*plan, b, 7, n, scratch, M::FftDirection::Inverse,
                                               M::FftExecution::Simd) == S::SignalStatus::Success,
                   "inverse");
        for (std::size_t i = 0; i < b.size(); ++i)
        {
            test.Check(std::abs(b[i] - ref[i]) <= 2e-5, "roundtrip");
        }
    }
    return test.Finish("AdvancedSignalBatchedFftTests");
}
