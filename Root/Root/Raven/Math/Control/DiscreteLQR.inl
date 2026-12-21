#pragma once

namespace Raven::math::control
{
namespace detail
{
template <std::floating_point T, std::size_t N, std::size_t M>
bool RiccatiStep(const DenseMatrix<T, N>& a, const DenseMatrixRect<T, N, M>& b, const DenseMatrix<T, N>& q,
    const DenseMatrix<T, M>& r, const DenseMatrix<T, N>& next, DenseMatrix<T, N>& p, DenseMatrixRect<T, M, N>& gain)
{
    const auto btP = DenseMultiply(DenseTranspose(b), next);
    const auto btPa = DenseMultiply(btP, a);
    const auto solved = SolveSPD(Add(r, DenseMultiply(btP, b)), btPa);
    if (solved.has_value() == false)
    {
        return false;
    }
    gain = *solved;
    p = Symmetric(Subtract(Add(q, DenseMultiply(DenseMultiply(DenseTranspose(a), next), a)), DenseMultiply(DenseTranspose(btPa), gain)));
    return IsFinite(p);
}
}

template <std::floating_point T, std::size_t N, std::size_t M>
FiniteLQRResult<T, N, M> FiniteHorizonLQR(const DenseMatrix<T, N>& a, const DenseMatrixRect<T, N, M>& b,
    const DenseMatrix<T, N>& q, const DenseMatrix<T, M>& r, const DenseMatrix<T, N>& terminal, std::size_t horizon)
{
    FiniteLQRResult<T, N, M> result{};
    if (horizon == 0 || horizon > 256 || detail::IsFinite(a) == false || detail::IsFinite(b) == false ||
        detail::ValidateSymmetric(q, false) == false || detail::ValidateSymmetric(r, true) == false || detail::ValidateSymmetric(terminal, false) == false)
    {
        return result;
    }
    try
    {
        result.CostMatrices.resize(horizon + 1);
        result.Gains.resize(horizon);
    }
    catch (const std::bad_alloc&)
    {
        result.Status = ControlStatus::NumericalFailure;
        result.CostMatrices.clear();
        result.Gains.clear();
        return result;
    }
    result.CostMatrices.back() = detail::Symmetric(terminal);
    for (std::size_t k = horizon; k-- > 0;)
    {
        if (detail::RiccatiStep(a, b, q, r, result.CostMatrices[k + 1], result.CostMatrices[k], result.Gains[k]) == false)
        {
            result.Status = ControlStatus::NumericalFailure;
            result.Gains.clear();
            result.CostMatrices.clear();
            return result;
        }
    }
    result.Status = ControlStatus::Success;
    return result;
}

template <std::floating_point T, std::size_t N, std::size_t M>
LQRResult<T, N, M> InfiniteHorizonLQR(const DenseMatrix<T, N>& a, const DenseMatrixRect<T, N, M>& b,
    const DenseMatrix<T, N>& q, const DenseMatrix<T, M>& r, std::size_t limit)
{
    LQRResult<T, N, M> result{};
    if (limit == 0 || detail::IsFinite(a) == false || detail::IsFinite(b) == false || detail::ValidateSymmetric(q, false) == false || detail::ValidateSymmetric(r, true) == false)
    {
        return result;
    }
    result.CostMatrix = detail::Symmetric(q);
    const T tolerance = std::same_as<T, float> ? T(1e-5) : T(1e-10);
    const T residualTolerance = std::same_as<T, float> ? T(1e-3) : T(1e-8);
    for (std::size_t iteration = 0; iteration < limit; ++iteration)
    {
        DenseMatrix<T, N> next{};
        if (detail::RiccatiStep(a, b, q, r, result.CostMatrix, next, result.Gain) == false)
        {
            result.Status = ControlStatus::NumericalFailure;
            return result;
        }
        const T change = FrobeniusNorm(detail::Subtract(next, result.CostMatrix)) / std::max(T(1), FrobeniusNorm(next));
        result.CostMatrix = next;
        result.Iterations = iteration + 1;
        if (change <= tolerance)
        {
            DenseMatrix<T, N> mapped{};
            if (detail::RiccatiStep(a, b, q, r, next, mapped, result.Gain) == false)
            {
                result.Status = ControlStatus::NumericalFailure;
                return result;
            }
            result.Residual = FrobeniusNorm(detail::Subtract(mapped, next)) / std::max(T(1), FrobeniusNorm(next));
            if (result.Residual <= residualTolerance && CheckSchurStability(detail::Subtract(a, DenseMultiply(b, result.Gain))) == StabilityStatus::Stable)
            {
                result.Status = ControlStatus::Success;
                return result;
            }
        }
    }
    result.Status = ControlStatus::IterationLimit;
    return result;
}

template <std::floating_point T, std::size_t N, std::size_t M>
DenseVector<T, M> EvaluateLQRFeedback(const DenseMatrixRect<T, M, N>& gain, const DenseVector<T, N>& error)
{
    return detail::Scale(DenseMultiply(gain, error), T(-1));
}
}
