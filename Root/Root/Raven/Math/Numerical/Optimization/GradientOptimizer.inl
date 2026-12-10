#pragma once
namespace Raven::math
{
namespace detail
{
// 最適化の初期化です。初期点で f と ∇f を評価し、引数・値の妥当性を検査します。
// 失敗時は m_Status を設定して false を返します。
template<class F, class G, std::floating_point T, std::size_t N>
bool InitializeOptimization(OptimizationResult<T, N>& result, F& f, G& gradient, const DenseVector<T, N>& x, DenseVector<T, N>& g, T tolerance)
{
    result.m_Value = x;
    if (tolerance < 0 || std::isfinite(tolerance) == false || IsFiniteVector(x) == false)
    {
        result.m_Status = IterativeStatus::InvalidArgument;
        return false;
    }
    result.m_Objective = f(x);
    ++result.m_FunctionEvaluations;
    g = gradient(x);
    ++result.m_GradientEvaluations;
    result.m_GradientNorm = DenseNorm2(g);
    if (std::isfinite(result.m_Objective) == false || std::isfinite(result.m_GradientNorm) == false)
    {
        result.m_Status = IterativeStatus::NonFinite;
        return false;
    }
    return true;
}

// 反復の先頭で収束・反復上限を判定します。終了する場合は true を返します。
template<std::floating_point T, std::size_t N>
bool ShouldStopOptimization(OptimizationResult<T, N>& result, T tolerance, std::size_t limit)
{
    if (result.m_GradientNorm <= tolerance)
    {
        result.m_Status = IterativeStatus::Converged;
        return true;
    }
    if (result.m_Iterations >= limit)
    {
        result.m_Status = IterativeStatus::MaxIterations;
        return true;
    }
    return false;
}

// 受理した直線探索の結果で現在点を更新します。新しい勾配を返します。
template<class G, std::floating_point T, std::size_t N>
DenseVector<T, N> AcceptLineSearch(OptimizationResult<T, N>& result, G& gradient, const LineSearchResult<T, N>& search, const DenseVector<T, N>& direction, bool hasGradient)
{
    result.m_Value = AddScaled(result.m_Value, search.m_Step, direction);
    result.m_Objective = search.m_Value;
    result.m_FunctionEvaluations += search.m_FunctionEvaluations;
    result.m_GradientEvaluations += search.m_GradientEvaluations;
    DenseVector<T, N> g = search.m_Gradient;
    if (hasGradient == false)
    {
        g = gradient(result.m_Value);
        ++result.m_GradientEvaluations;
    }
    result.m_GradientNorm = DenseNorm2(g);
    ++result.m_Iterations;
    return g;
}
}

template<class F, class G, std::floating_point T, std::size_t N>
OptimizationResult<T, N> GradientDescent(F&& f, G&& gradient, const DenseVector<T, N>& x, T tolerance, std::size_t limit)
{
    OptimizationResult<T, N> result;
    DenseVector<T, N> g{};
    if (detail::InitializeOptimization(result, f, gradient, x, g, tolerance) == false)
    {
        return result;
    }
    T initialStep = 1;
    while (detail::ShouldStopOptimization(result, tolerance, limit) == false)
    {
        const DenseVector<T, N> direction = detail::Negate(g);
        const LineSearchResult<T, N> search = ArmijoLineSearch(f, result.m_Value, result.m_Objective, g, direction, initialStep);
        if (search.m_Succeeded == false)
        {
            result.m_FunctionEvaluations += search.m_FunctionEvaluations;
            result.m_Status = IterativeStatus::LineSearchFailed;
            return result;
        }
        g = detail::AcceptLineSearch(result, gradient, search, direction, false);
        if (std::isfinite(result.m_GradientNorm) == false)
        {
            result.m_Status = IterativeStatus::NonFinite;
            return result;
        }
        initialStep = T(2) * search.m_Step;
    }
    return result;
}

template<class F, class G, class H, std::floating_point T, std::size_t N>
OptimizationResult<T, N> NewtonMinimize(F&& f, G&& gradient, H&& hessian, const DenseVector<T, N>& x, T tolerance, std::size_t limit)
{
    // τ を2倍にしながら Cholesky を試す最大回数です。
    constexpr int MaxShiftAttempts = 64;
    OptimizationResult<T, N> result;
    DenseVector<T, N> g{};
    if (detail::InitializeOptimization(result, f, gradient, x, g, tolerance) == false)
    {
        return result;
    }
    while (detail::ShouldStopOptimization(result, tolerance, limit) == false)
    {
        DenseMatrix<T, N> h = hessian(result.m_Value);
        if (detail::IsFiniteMatrix(h) == false)
        {
            result.m_Status = IterativeStatus::NonFinite;
            return result;
        }
        // Cholesky は成分の完全一致で対称性を判定するため、数値的に作られた Hessian を (H+Hᵀ)/2 で対称化します。
        T minimumDiagonal = std::numeric_limits<T>::infinity();
        for (std::size_t i = 0; i < N; ++i)
        {
            for (std::size_t j = i + 1; j < N; ++j)
            {
                const T average = T(0.5) * (h[i][j] + h[j][i]);
                h[i][j] = average;
                h[j][i] = average;
            }
            minimumDiagonal = std::min(minimumDiagonal, h[i][i]);
        }
        // β は H の大きさに比例させた最小シフト量です。対角が正なら τ=0（純粋な Newton 方向）から試します。
        const T beta = T(1e-3) * std::max(T(1), FrobeniusNorm(h));
        T shift = (minimumDiagonal > 0) ? T(0) : beta - minimumDiagonal;
        std::optional<DenseMatrix<T, N>> factor;
        for (int attempt = 0; attempt < MaxShiftAttempts; ++attempt)
        {
            DenseMatrix<T, N> shifted = h;
            for (std::size_t i = 0; i < N; ++i)
            {
                shifted[i][i] += shift;
            }
            factor = Cholesky(shifted);
            if (factor.has_value() == true)
            {
                break;
            }
            shift = std::max(T(2) * shift, beta);
        }
        if (factor.has_value() == false)
        {
            result.m_Status = IterativeStatus::SingularMatrix;
            return result;
        }
        const std::optional<DenseVector<T, N>> direction = CholeskySolve(*factor, detail::Negate(g));
        if (direction.has_value() == false || detail::IsFiniteVector(*direction) == false)
        {
            result.m_Status = IterativeStatus::SingularMatrix;
            return result;
        }
        const LineSearchResult<T, N> search = ArmijoLineSearch(f, result.m_Value, result.m_Objective, g, *direction);
        if (search.m_Succeeded == false)
        {
            result.m_FunctionEvaluations += search.m_FunctionEvaluations;
            result.m_Status = IterativeStatus::LineSearchFailed;
            return result;
        }
        g = detail::AcceptLineSearch(result, gradient, search, *direction, false);
        if (std::isfinite(result.m_GradientNorm) == false)
        {
            result.m_Status = IterativeStatus::NonFinite;
            return result;
        }
    }
    return result;
}

template<class F, class G, std::floating_point T, std::size_t N>
OptimizationResult<T, N> BFGS(F&& f, G&& gradient, const DenseVector<T, N>& x, T tolerance, std::size_t limit)
{
    OptimizationResult<T, N> result;
    DenseVector<T, N> g{};
    if (detail::InitializeOptimization(result, f, gradient, x, g, tolerance) == false)
    {
        return result;
    }
    DenseMatrix<T, N> inverseHessian = DenseIdentity<T, N>();
    bool isScaled = false;
    while (detail::ShouldStopOptimization(result, tolerance, limit) == false)
    {
        const DenseVector<T, N> direction = detail::Negate(DenseMultiply(inverseHessian, g));
        const LineSearchResult<T, N> search = WolfeLineSearch(f, gradient, result.m_Value, result.m_Objective, g, direction);
        if (search.m_Succeeded == false)
        {
            result.m_FunctionEvaluations += search.m_FunctionEvaluations;
            result.m_GradientEvaluations += search.m_GradientEvaluations;
            result.m_Status = IterativeStatus::LineSearchFailed;
            return result;
        }
        const DenseVector<T, N> previousGradient = g;
        g = detail::AcceptLineSearch(result, gradient, search, direction, true);
        if (std::isfinite(result.m_GradientNorm) == false)
        {
            result.m_Status = IterativeStatus::NonFinite;
            return result;
        }
        DenseVector<T, N> s{};
        DenseVector<T, N> y{};
        for (std::size_t i = 0; i < N; ++i)
        {
            s[i] = search.m_Step * direction[i];
            y[i] = g[i] - previousGradient[i];
        }
        const T sy = DenseDot(s, y);
        // sᵀy が ‖s‖‖y‖ に対して丸め誤差程度なら、更新すると H が不定値・悪条件になるため省略します。
        if (sy <= std::numeric_limits<T>::epsilon() * DenseNorm2(s) * DenseNorm2(y))
        {
            continue;
        }
        if (isScaled == false)
        {
            const T scale = sy / DenseDot(y, y);
            for (std::size_t i = 0; i < N; ++i)
            {
                inverseHessian[i][i] = scale;
            }
            isScaled = true;
        }
        // H⁺ = (I - ρsyᵀ)H(I - ρysᵀ) + ρssᵀ を展開した形 H + ((sᵀy + yᵀHy)/(sᵀy)²)ssᵀ - (Hysᵀ + syᵀH)/(sᵀy) で更新します。
        const T rho = T(1) / sy;
        const DenseVector<T, N> hy = DenseMultiply(inverseHessian, y);
        const T yhy = DenseDot(y, hy);
        const T coefficient = (sy + yhy) * rho * rho;
        for (std::size_t i = 0; i < N; ++i)
        {
            for (std::size_t j = 0; j < N; ++j)
            {
                inverseHessian[i][j] += coefficient * s[i] * s[j] - rho * (hy[i] * s[j] + s[i] * hy[j]);
            }
        }
    }
    return result;
}

template<std::size_t History, class F, class G, std::floating_point T, std::size_t N>
requires (History >= 1)
OptimizationResult<T, N> LBFGS(F&& f, G&& gradient, const DenseVector<T, N>& x, T tolerance, std::size_t limit)
{
    OptimizationResult<T, N> result;
    DenseVector<T, N> g{};
    if (detail::InitializeOptimization(result, f, gradient, x, g, tolerance) == false)
    {
        return result;
    }
    // リングバッファ: 最新の組は (m_Head + m_Count - 1) % History 番目です。
    std::array<DenseVector<T, N>, History> sHistory{};
    std::array<DenseVector<T, N>, History> yHistory{};
    std::array<T, History> rhoHistory{};
    std::array<T, History> alpha{};
    std::size_t head = 0;
    std::size_t count = 0;
    T gamma = 1;
    while (detail::ShouldStopOptimization(result, tolerance, limit) == false)
    {
        // 二重ループ再帰で q = Hₖ·∇f を求めます。初期行列は γI（γ = sᵀy / yᵀy）です。
        DenseVector<T, N> q = g;
        for (std::size_t k = 0; k < count; ++k)
        {
            const std::size_t index = (head + count - 1 - k) % History;
            alpha[index] = rhoHistory[index] * DenseDot(sHistory[index], q);
            q = detail::AddScaled(q, -alpha[index], yHistory[index]);
        }
        for (T& value : q)
        {
            value *= gamma;
        }
        for (std::size_t k = 0; k < count; ++k)
        {
            const std::size_t index = (head + k) % History;
            const T beta = rhoHistory[index] * DenseDot(yHistory[index], q);
            q = detail::AddScaled(q, alpha[index] - beta, sHistory[index]);
        }
        const DenseVector<T, N> direction = detail::Negate(q);
        const LineSearchResult<T, N> search = WolfeLineSearch(f, gradient, result.m_Value, result.m_Objective, g, direction);
        if (search.m_Succeeded == false)
        {
            result.m_FunctionEvaluations += search.m_FunctionEvaluations;
            result.m_GradientEvaluations += search.m_GradientEvaluations;
            result.m_Status = IterativeStatus::LineSearchFailed;
            return result;
        }
        const DenseVector<T, N> previousGradient = g;
        g = detail::AcceptLineSearch(result, gradient, search, direction, true);
        if (std::isfinite(result.m_GradientNorm) == false)
        {
            result.m_Status = IterativeStatus::NonFinite;
            return result;
        }
        DenseVector<T, N> s{};
        DenseVector<T, N> y{};
        for (std::size_t i = 0; i < N; ++i)
        {
            s[i] = search.m_Step * direction[i];
            y[i] = g[i] - previousGradient[i];
        }
        const T sy = DenseDot(s, y);
        if (sy <= std::numeric_limits<T>::epsilon() * DenseNorm2(s) * DenseNorm2(y))
        {
            continue;
        }
        // 満杯なら最古の組を上書きします。
        std::size_t index = (head + count) % History;
        if (count == History)
        {
            index = head;
            head = (head + 1) % History;
        }
        else
        {
            ++count;
        }
        sHistory[index] = s;
        yHistory[index] = y;
        rhoHistory[index] = T(1) / sy;
        gamma = sy / DenseDot(y, y);
    }
    return result;
}

template<class F, class G, std::floating_point T, std::size_t N>
OptimizationResult<T, N> ProjectedGradient(F&& f, G&& gradient, const DenseVector<T, N>& x, const DenseVector<T, N>& lower, const DenseVector<T, N>& upper, T tolerance, std::size_t limit)
{
    // 後退直線探索の最大縮小回数と Armijo 定数です。
    constexpr int MaxHalvings = 60;
    constexpr T SufficientDecrease = T(1e-4);
    OptimizationResult<T, N> result;
    result.m_Value = x;
    for (std::size_t i = 0; i < N; ++i)
    {
        if (std::isfinite(lower[i]) == false || std::isfinite(upper[i]) == false || lower[i] > upper[i])
        {
            result.m_Status = IterativeStatus::InvalidArgument;
            return result;
        }
    }
    auto project = [&lower, &upper](const DenseVector<T, N>& point)
    {
        DenseVector<T, N> projected{};
        for (std::size_t i = 0; i < N; ++i)
        {
            projected[i] = std::clamp(point[i], lower[i], upper[i]);
        }
        return projected;
    };
    // 射影勾配 P(x - ∇f) - x のノルムです。制約が効いていない成分では -∇f、境界に張り付いた成分では外向き成分が0になります。
    auto projectedGradientNorm = [&project](const DenseVector<T, N>& point, const DenseVector<T, N>& g)
    {
        const DenseVector<T, N> moved = project(detail::AddScaled(point, T(-1), g));
        return DenseNorm2(detail::AddScaled(moved, T(-1), point));
    };
    DenseVector<T, N> g{};
    if (detail::InitializeOptimization(result, f, gradient, project(x), g, tolerance) == false)
    {
        return result;
    }
    result.m_GradientNorm = projectedGradientNorm(result.m_Value, g);
    T initialStep = 1;
    while (detail::ShouldStopOptimization(result, tolerance, limit) == false)
    {
        T step = initialStep;
        bool isAccepted = false;
        DenseVector<T, N> candidate{};
        T candidateValue = 0;
        for (int halving = 0; halving < MaxHalvings; ++halving)
        {
            candidate = project(detail::AddScaled(result.m_Value, -step, g));
            candidateValue = f(candidate);
            ++result.m_FunctionEvaluations;
            const T decrease = DenseDot(g, detail::AddScaled(candidate, T(-1), result.m_Value));
            if (std::isfinite(candidateValue) == true && candidateValue <= result.m_Objective + SufficientDecrease * decrease)
            {
                isAccepted = true;
                break;
            }
            step *= T(0.5);
        }
        if (isAccepted == false)
        {
            result.m_Status = IterativeStatus::LineSearchFailed;
            return result;
        }
        result.m_Value = candidate;
        result.m_Objective = candidateValue;
        g = gradient(candidate);
        ++result.m_GradientEvaluations;
        result.m_GradientNorm = projectedGradientNorm(candidate, g);
        ++result.m_Iterations;
        if (std::isfinite(result.m_GradientNorm) == false)
        {
            result.m_Status = IterativeStatus::NonFinite;
            return result;
        }
        initialStep = T(2) * step;
    }
    return result;
}
}
