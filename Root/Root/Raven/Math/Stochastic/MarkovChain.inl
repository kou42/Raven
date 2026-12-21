#pragma once
#include <numeric>
namespace Raven::math::stochastic
{
template <std::floating_point T, std::size_t N>
std::optional<MarkovChain<T, N>> MarkovChain<T, N>::Prepare(const DenseMatrix<T, N>& probabilities)
{
    MarkovChain result;
    const T tolerance = std::same_as<T, float> ? T(1e-5) : T(1e-12);
    for (std::size_t i = 0; i < N; ++i)
    {
        T sum = 0;
        for (T p : probabilities[i])
        {
            if (std::isfinite(p) == false || p < 0 || p > 1)
            {
                return std::nullopt;
            }
            sum += p;
        }
        if (std::abs(sum - 1) > tolerance)
        {
            return std::nullopt;
        }
        T cumulative = 0;
        std::size_t last = 0;
        for (std::size_t j = 0; j < N; ++j)
        {
            result.m_Probabilities[i][j] = probabilities[i][j] / sum;
            cumulative += result.m_Probabilities[i][j];
            result.m_Cdf[i][j] = std::min(cumulative, T(1));
            if (probabilities[i][j] > 0)
            {
                last = j;
            }
        }
        for (std::size_t j = last; j < N; ++j)
        {
            result.m_Cdf[i][j] = 1;
        }
    }
    return result;
}

template <std::floating_point T, std::size_t N>
StochasticResult<std::size_t> MarkovChain<T, N>::Step(std::size_t state, T uniform) const
{
    if (state >= N || std::isfinite(uniform) == false || uniform < 0 || uniform >= 1)
    {
        return {};
    }
    const auto& row = m_Cdf[state];
    return {StochasticStatus::Success,
            static_cast<std::size_t>(std::upper_bound(row.begin(), row.end(), uniform) - row.begin())};
}

template <std::floating_point T, std::size_t N>
template <RandomEngine E>
StochasticResult<std::size_t> MarkovChain<T, N>::Sample(E& engine, std::size_t state) const
{
    if (state >= N)
    {
        return {};
    }
    return Step(state, Random01<T>(engine));
}

template <std::floating_point T, std::size_t N>
StochasticResult<DenseVector<T, N>> MarkovChain<T, N>::Advance(const DenseVector<T, N>& distribution) const
{
    T sum = 0;
    for (T p : distribution)
    {
        if (std::isfinite(p) == false || p < 0 || p > 1)
        {
            return {};
        }
        sum += p;
    }
    const T tolerance = std::same_as<T, float> ? T(1e-5) : T(1e-12);
    if (std::abs(sum - 1) > tolerance)
    {
        return {};
    }
    auto value = DenseMultiply(DenseTranspose(m_Probabilities), distribution);
    for (T& component : value)
    {
        component /= sum;
    }
    return {StochasticStatus::Success, value};
}

template <std::floating_point T, std::size_t N>
StochasticResult<MarkovStationary<T, N>> MarkovChain<T, N>::Stationary() const
{
    // 到達性は全頂点から確認し、周期は DFS 距離差の最大公約数で求めます。
    std::array<std::array<bool, N>, N> reachable{};
    for (std::size_t i = 0; i < N; ++i)
    {
        reachable[i][i] = true;
        for (std::size_t j = 0; j < N; ++j)
        {
            reachable[i][j] = reachable[i][j] || m_Probabilities[i][j] > 0;
        }
    }
    for (std::size_t k = 0; k < N; ++k)
    {
        for (std::size_t i = 0; i < N; ++i)
        {
            for (std::size_t j = 0; j < N; ++j)
            {
                reachable[i][j] = reachable[i][j] || (reachable[i][k] && reachable[k][j]);
            }
        }
    }
    for (const auto& row : reachable)
    {
        if (std::find(row.begin(), row.end(), false) != row.end())
        {
            return {StochasticStatus::EvaluationFailure};
        }
    }
    std::array<std::ptrdiff_t, N> depth{};
    depth.fill(-1);
    depth[0] = 0;
    std::array<std::size_t, N> queue{};
    std::size_t end = 1;
    for (std::size_t k = 0; k < end; ++k)
    {
        const auto i = queue[k];
        for (std::size_t j = 0; j < N; ++j)
        {
            if (m_Probabilities[i][j] > 0 && depth[j] < 0)
            {
                depth[j] = depth[i] + 1;
                queue[end++] = j;
            }
        }
    }
    std::ptrdiff_t period = 0;
    for (std::size_t i = 0; i < N; ++i)
    {
        for (std::size_t j = 0; j < N; ++j)
        {
            if (m_Probabilities[i][j] > 0)
            {
                period = std::gcd(period, depth[i] + 1 - depth[j]);
            }
        }
    }
    auto matrix = DenseTranspose(m_Probabilities);
    for (std::size_t i = 0; i < N; ++i)
    {
        matrix[i][i] -= 1;
    }
    matrix[N - 1].fill(1);
    DenseVector<T, N> rhs{};
    rhs[N - 1] = 1;
    const auto solution = GaussianElimination(matrix, rhs);
    if (solution.has_value() == false || detail::IsFinite(*solution) == false)
    {
        return {StochasticStatus::EvaluationFailure};
    }
    const auto next = Advance(*solution);
    const T tolerance = std::same_as<T, float> ? T(1e-5) : T(1e-12);
    if (next.m_Status != StochasticStatus::Success)
    {
        return {StochasticStatus::EvaluationFailure};
    }
    for (std::size_t i = 0; i < N; ++i)
    {
        if (std::abs(next.m_Value[i] - (*solution)[i]) > tolerance)
        {
            return {StochasticStatus::EvaluationFailure};
        }
    }
    return {StochasticStatus::Success, {*solution, static_cast<std::size_t>(period), true}};
}
} // namespace Raven::math::stochastic
