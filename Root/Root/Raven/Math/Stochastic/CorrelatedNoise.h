#pragma once
#include "Raven/Math/Stochastic/WienerProcess.h"
#include <numeric>
namespace Raven::math::stochastic
{
template <std::floating_point T, std::size_t M> struct CorrelatedIncrement
{
    T m_DeltaTime = 0;
    DenseVector<T, M> m_DeltaQ{};
};

template <std::floating_point T, std::size_t M> class CovarianceFactor
{
  public:
    [[nodiscard]] static std::optional<CovarianceFactor> Prepare(DenseMatrix<T, M> covariance,
                                                                 bool isCorrelation = false);
    [[nodiscard]] StochasticResult<CorrelatedIncrement<T, M>> Transform(const WienerIncrement<T, M>& increment) const;
    [[nodiscard]] const DenseMatrix<T, M>& GetLower() const;
    [[nodiscard]] bool WasSymmetrized() const;

  private:
    CovarianceFactor() = default;
    DenseMatrix<T, M> m_Lower{};
    bool m_WasSymmetrized = false;
};
} // namespace Raven::math::stochastic
#include "Raven/Math/Stochastic/CorrelatedNoise.inl"
