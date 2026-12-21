#pragma once

namespace Raven::math::control
{
namespace detail
{
template <std::floating_point T, std::size_t N>
bool IsFinite(const DenseVector<T, N>& a)
{
    return std::all_of(a.begin(), a.end(), [](T v) { return std::isfinite(v); });
}

template <std::floating_point T, std::size_t R, std::size_t C>
bool IsFinite(const DenseMatrixRect<T, R, C>& a)
{
    return std::all_of(a.begin(), a.end(), [](const auto& row) { return IsFinite(row); });
}

template <typename TArray>
TArray Add(const TArray& a, const TArray& b)
{
    TArray result{};
    for (std::size_t i = 0; i < a.size(); ++i)
    {
        if constexpr (std::floating_point<typename TArray::value_type>)
        {
            result[i] = a[i] + b[i];
        }
        else
        {
            result[i] = Add(a[i], b[i]);
        }
    }
    return result;
}

template <typename TArray, std::floating_point T>
TArray Scale(const TArray& a, T factor)
{
    TArray result{};
    for (std::size_t i = 0; i < a.size(); ++i)
    {
        if constexpr (std::floating_point<typename TArray::value_type>)
        {
            result[i] = a[i] * factor;
        }
        else
        {
            result[i] = Scale(a[i], factor);
        }
    }
    return result;
}

template <typename TArray>
TArray Subtract(const TArray& a, const TArray& b)
{
    TArray result{};
    for (std::size_t i = 0; i < a.size(); ++i)
    {
        if constexpr (std::floating_point<typename TArray::value_type>)
        {
            result[i] = a[i] - b[i];
        }
        else
        {
            result[i] = Subtract(a[i], b[i]);
        }
    }
    return result;
}

template <std::floating_point T, std::size_t N>
DenseMatrix<T, N> Symmetric(const DenseMatrix<T, N>& a)
{
    return Add(Scale(a, T(.5)), Scale(DenseTranspose(a), T(.5)));
}

template <std::floating_point T, std::size_t N>
bool ValidateSymmetric(const DenseMatrix<T, N>& a, bool positiveDefinite)
{
    const T norm = FrobeniusNorm(a);
    const T symmetryTolerance = std::same_as<T, float> ? T(2e-6) + T(2e-5) * std::max(T(1), norm)
        : T(1e-10) + T(1e-9) * std::max(T(1), norm);
    if (IsFinite(a) == false || std::isfinite(norm) == false || FrobeniusNorm(Subtract(a, DenseTranspose(a))) >
        symmetryTolerance)
    {
        return false;
    }
    const auto symmetric = Symmetric(a);
    if (positiveDefinite == true)
    {
        return Cholesky(symmetric).has_value();
    }
    const auto eigen = JacobiEigenvalue(symmetric, T(16) * std::numeric_limits<T>::epsilon());
    return eigen.has_value() && eigen->m_Converged && eigen->m_Values[0] >=
        -T(10) * std::numeric_limits<T>::epsilon() * std::max(T(1), Norm1(a));
}

template <std::floating_point T, std::size_t N, std::size_t C>
std::optional<DenseMatrixRect<T, N, C>> SolveSPD(const DenseMatrix<T, N>& a, const DenseMatrixRect<T, N, C>& b)
{
    const auto factor = Cholesky(Symmetric(a));
    if (factor.has_value() == false)
    {
        return std::nullopt;
    }
    DenseMatrixRect<T, N, C> result{};
    for (std::size_t j = 0; j < C; ++j)
    {
        DenseVector<T, N> rhs{};
        for (std::size_t i = 0; i < N; ++i)
        {
            rhs[i] = b[i][j];
        }
        const auto solved = CholeskySolve(*factor, rhs);
        if (solved.has_value() == false || IsFinite(*solved) == false)
        {
            return std::nullopt;
        }
        for (std::size_t i = 0; i < N; ++i)
        {
            result[i][j] = (*solved)[i];
        }
    }
    return result;
}

template <std::floating_point T, std::size_t N>
std::optional<DenseMatrix<T, N>> MatrixExp(DenseMatrix<T, N> a)
{
    if (IsFinite(a) == false)
    {
        return std::nullopt;
    }
    unsigned int squares = 0;
    while (Norm1(a) > T(.5) && squares < 64)
    {
        a = Scale(a, T(.5));
        ++squares;
    }
    if (Norm1(a) > T(.5))
    {
        return std::nullopt;
    }
    auto term = DenseIdentity<T, N>();
    auto sum = term;
    bool converged = false;
    for (unsigned int k = 1; k <= 128; ++k)
    {
        term = Scale(DenseMultiply(term, a), T(1) / T(k));
        sum = Add(sum, term);
        if (Norm1(term) <= T(8) * std::numeric_limits<T>::epsilon() * Norm1(sum))
        {
            converged = true;
            break;
        }
    }
    if (converged == false)
    {
        return std::nullopt;
    }
    for (unsigned int k = 0; k < squares; ++k)
    {
        sum = DenseMultiply(sum, sum);
        if (IsFinite(sum) == false)
        {
            return std::nullopt;
        }
    }
    return sum;
}

template <std::floating_point T, std::size_t R, std::size_t C>
std::optional<ControlRankResult<T>> RankResult(const DenseMatrixRect<T, R, C>& a, T tolerance)
{
    if (std::isfinite(tolerance) == false)
    {
        return std::nullopt;
    }
    if constexpr (R < C)
    {
        return RankResult(DenseTranspose(a), tolerance);
    }
    else
    {
        const auto svd = SingularValueDecompose(a);
        if (svd.has_value() == false || svd->m_Converged == false)
        {
            return std::nullopt;
        }
        const T maximum = svd->m_Singular[0];
        const T threshold = tolerance < 0 ? T(std::max(R, C)) * std::numeric_limits<T>::epsilon() * maximum : tolerance;
        return ControlRankResult<T>{static_cast<std::size_t>(std::count_if(svd->m_Singular.begin(), svd->m_Singular.end(), [&](T s) { return s > threshold; })), maximum, threshold};
    }
}
}

template <typename Model, std::floating_point T, std::size_t N, std::size_t M>
std::optional<DenseVector<T, N>> EvaluateState(const Model& model, const DenseVector<T, N>& state, const DenseVector<T, M>& input)
{
    auto next = detail::Add(DenseMultiply(model.A, state), DenseMultiply(model.B, input));
    return detail::IsFinite(next) ? std::optional{next} : std::nullopt;
}

template <typename Model, std::floating_point T, std::size_t N, std::size_t M>
auto Observe(const Model& model, const DenseVector<T, N>& state, const DenseVector<T, M>& input)
{
    auto next = detail::Add(DenseMultiply(model.C, state), DenseMultiply(model.D, input));
    return detail::IsFinite(next) ? std::optional{next} : std::optional<decltype(next)>{};
}

template <std::floating_point T, std::size_t N, std::size_t M, std::size_t P>
std::optional<DiscreteStateSpace<T, N, M, P>> DiscretizeEuler(const ContinuousStateSpace<T, N, M, P>& model, T h)
{
    if (std::isfinite(h) == false || h < 0 || detail::IsFinite(model.A) == false || detail::IsFinite(model.B) == false || detail::IsFinite(model.C) == false || detail::IsFinite(model.D) == false)
    {
        return std::nullopt;
    }
    DiscreteStateSpace<T, N, M, P> result{detail::Add(DenseIdentity<T, N>(), detail::Scale(model.A, h)), detail::Scale(model.B, h), model.C, model.D};
    return detail::IsFinite(result.A) && detail::IsFinite(result.B) ? std::optional{result} : std::nullopt;
}

template <std::floating_point T, std::size_t N, std::size_t M, std::size_t P>
std::optional<DiscreteStateSpace<T, N, M, P>> DiscretizeZOH(const ContinuousStateSpace<T, N, M, P>& model, T h)
{
    if (DiscretizeEuler(model, h).has_value() == false)
    {
        return std::nullopt;
    }
    // A が特異でも積分できるよう、B を含む拡大行列の指数を求めます。
    DenseMatrix<T, N + M> augmented{};
    for (std::size_t i = 0; i < N; ++i)
    {
        for (std::size_t j = 0; j < N; ++j) { augmented[i][j] = h * model.A[i][j]; }
        for (std::size_t j = 0; j < M; ++j) { augmented[i][N + j] = h * model.B[i][j]; }
    }
    const auto exponential = detail::MatrixExp(augmented);
    if (exponential.has_value() == false)
    {
        return std::nullopt;
    }
    DiscreteStateSpace<T, N, M, P> result{};
    result.C = model.C;
    result.D = model.D;
    for (std::size_t i = 0; i < N; ++i)
    {
        for (std::size_t j = 0; j < N; ++j) { result.A[i][j] = (*exponential)[i][j]; }
        for (std::size_t j = 0; j < M; ++j) { result.B[i][j] = (*exponential)[i][N + j]; }
    }
    return result;
}

template <std::floating_point T, std::size_t N, std::size_t M, std::size_t P>
std::optional<ControlRankResult<T>> Controllability(const DiscreteStateSpace<T, N, M, P>& model, T threshold)
{
    DenseMatrixRect<T, N, N * M> matrix{};
    auto block = model.B;
    for (std::size_t k = 0; k < N; ++k)
    {
        for (std::size_t i = 0; i < N; ++i)
        {
            for (std::size_t j = 0; j < M; ++j) { matrix[i][k * M + j] = block[i][j]; }
        }
        if (k + 1 < N) { block = DenseMultiply(model.A, block); }
    }
    return detail::RankResult(matrix, threshold);
}

template <std::floating_point T, std::size_t N, std::size_t M, std::size_t P>
std::optional<ControlRankResult<T>> Observability(const DiscreteStateSpace<T, N, M, P>& model, T threshold)
{
    DenseMatrixRect<T, N * P, N> matrix{};
    auto block = model.C;
    for (std::size_t k = 0; k < N; ++k)
    {
        for (std::size_t i = 0; i < P; ++i) { matrix[k * P + i] = block[i]; }
        if (k + 1 < N) { block = DenseMultiply(block, model.A); }
    }
    return detail::RankResult(matrix, threshold);
}

template <std::floating_point T, std::size_t N>
StabilityStatus CheckSchurStability(const DenseMatrix<T, N>& a)
{
    // 行優先 vec で P - A^T P A = I を解き、正定値性を直接確認します。
    DenseMatrix<T, N * N> system{};
    DenseVector<T, N * N> rhs{};
    for (std::size_t i = 0; i < N; ++i)
    {
        for (std::size_t j = 0; j < N; ++j)
        {
            rhs[i * N + j] = i == j ? T(1) : T(0);
            for (std::size_t p = 0; p < N; ++p)
            {
                for (std::size_t q = 0; q < N; ++q)
                {
                    system[i * N + j][p * N + q] = (i == p && j == q ? T(1) : T(0)) - a[p][i] * a[q][j];
                }
            }
        }
    }
    const auto solution = GaussianElimination(system, rhs);
    if (solution.has_value() == false || detail::IsFinite(*solution) == false)
    {
        return StabilityStatus::Indeterminate;
    }
    DenseMatrix<T, N> p{};
    for (std::size_t i = 0; i < N; ++i)
    {
        for (std::size_t j = 0; j < N; ++j) { p[i][j] = (*solution)[i * N + j]; }
    }
    p = detail::Symmetric(p);
    const auto difference = detail::Symmetric(detail::Subtract(p, DenseMultiply(DenseMultiply(DenseTranspose(a), p), a)));
    const T threshold = std::same_as<T, float> ? T(1e-3) : T(1e-8);
    if (detail::IsFinite(difference) == false || FrobeniusNorm(detail::Subtract(difference, DenseIdentity<T, N>())) > threshold * std::sqrt(T(N)))
    {
        return StabilityStatus::Indeterminate;
    }
    if (Cholesky(p).has_value() && Cholesky(difference).has_value())
    {
        return StabilityStatus::Stable;
    }
    const auto eigen = JacobiEigenvalue(p, T(16) * std::numeric_limits<T>::epsilon());
    return eigen.has_value() && eigen->m_Converged && eigen->m_Values[0] < -threshold * std::max(T(1), Norm1(p))
        ? StabilityStatus::NotSchurStable : StabilityStatus::Indeterminate;
}
}
