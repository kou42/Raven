#pragma once
#include "Raven/Math/Stochastic/WienerProcess.h"
namespace Raven::math::stochastic
{
template <std::floating_point T, std::size_t N> struct MarkovStationary
{
    DenseVector<T, N> m_Distribution{};
    std::size_t m_Period = 0;
    bool m_IsIrreducible = false;
};

template <std::floating_point T, std::size_t N> class MarkovChain
{
    static_assert(N > 0);

  public:
    [[nodiscard]] static std::optional<MarkovChain> Prepare(const DenseMatrix<T, N>& probabilities);
    [[nodiscard]] StochasticResult<std::size_t> Step(std::size_t state, T uniform) const;
    template <RandomEngine E> [[nodiscard]] StochasticResult<std::size_t> Sample(E& engine, std::size_t state) const;
    [[nodiscard]] StochasticResult<DenseVector<T, N>> Advance(const DenseVector<T, N>& distribution) const;
    [[nodiscard]] StochasticResult<MarkovStationary<T, N>> Stationary() const;

  private:
    MarkovChain() = default;
    DenseMatrix<T, N> m_Probabilities{};
    DenseMatrix<T, N> m_Cdf{};
};
} // namespace Raven::math::stochastic
#include "Raven/Math/Stochastic/MarkovChain.inl"
