#pragma once

#include <algorithm>
#include <cmath>
#include <limits>
#include <type_traits>

namespace Raven::math
{
template<std::floating_point T>
void LbfgsWorkspace<T>::Reserve(std::size_t size, std::size_t history)
{
    // resize は容量が足りていれば再割当しないため、同じか小さい寸法の再利用では割当が発生しません。
    m_Steps.resize(size * history);
    m_GradientChanges.resize(size * history);
    m_Rho.resize(history);
    m_Alpha.resize(history);
    m_Gradient.resize(size);
    m_Direction.resize(size);
    m_Trial.resize(size);
    m_TrialGradient.resize(size);
}

template<std::floating_point T>
std::size_t LbfgsWorkspace<T>::GetStorageBytes() const
{
    const std::size_t count = m_Steps.capacity() + m_GradientChanges.capacity() + m_Rho.capacity() + m_Alpha.capacity() +
        m_Gradient.capacity() + m_Direction.capacity() + m_Trial.capacity() + m_TrialGradient.capacity();
    return count * sizeof(T);
}

namespace detail
{
// 強 Wolfe 直線探索の結果です。成功時、試行点と勾配は workspace の m_Trial / m_TrialGradient に残っています。
enum class LbfgsSearchStatus
{
    Accepted,
    Failed,
    EvaluationFailure,
};

template<std::floating_point T>
struct LbfgsSearchResult
{
    LbfgsSearchStatus m_Status = LbfgsSearchStatus::Failed;
    T m_Step = 0;
    T m_Value = 0;
    std::size_t m_Evaluations = 0;
};

template<std::floating_point T>
struct LbfgsAccess
{
    // 直線探索の定数です。既存 WolfeLineSearch の既定値と同じにしています（固定次元 LBFGS と同じ反復列を得るため）。
    static constexpr T InitialStep = T(1);
    static constexpr T SufficientDecrease = T(1e-4);
    static constexpr T Curvature = T(0.9);
    static constexpr std::size_t SearchLimit = 60;

    // 既存 WolfeLineSearch（LineSearch.inl）を span 版に移したものです。判定式・刻みの拡大・zoom の二分法・評価上限は同じです。
    // 既存版は試行ごとに勾配を DenseVector として保持しますが、受理されるのは常に直前に評価した試行点なので、
    // ここでは最新の試行点と勾配（m_Trial / m_TrialGradient）だけを保持し、他の試行は刻み・目的値・方向微分のスカラーだけを持ちます。
    template<DynamicObjective<T> TObjective>
    static LbfgsSearchResult<T> SearchWolfe(const TObjective& objective, std::span<const T> x, T value, T slope,
        LbfgsWorkspace<T>& workspace)
    {
        LbfgsSearchResult<T> result;
        if (std::isfinite(value) == false || std::isfinite(slope) == false || (slope < 0) == false)
        {
            return result;
        }
        // workspace は以前の大きな次元の容量を保持している場合があるため、必ず x と同じ長さに切り出します。
        const std::size_t size = x.size();
        const std::span<const T> direction(workspace.m_Direction.data(), size);
        const std::span<T> trial(workspace.m_Trial.data(), size);
        const std::span<T> trialGradient(workspace.m_TrialGradient.data(), size);
        struct Sample
        {
            T m_Step = 0;
            T m_Value = 0;
            T m_Slope = 0;
        };
        bool isEvaluationFailed = false;
        auto evaluate = [&](T step)
        {
            Sample sample;
            sample.m_Step = step;
            for (std::size_t i = 0; i < size; ++i)
            {
                trial[i] = std::fma(step, direction[i], x[i]);
            }
            ++result.m_Evaluations;
            if (objective.Evaluate(std::span<const T>(trial), sample.m_Value, trialGradient) == false)
            {
                isEvaluationFailed = true;
                return sample;
            }
            // 既存版は f が非有限なら勾配を評価せず、方向微分を NaN にします。同じ扱いにします。
            if (std::isfinite(sample.m_Value) == true)
            {
                sample.m_Slope = LargeScaleDot<T>(trialGradient, direction);
            }
            else
            {
                sample.m_Slope = std::numeric_limits<T>::quiet_NaN();
            }
            return sample;
        };
        auto accept = [&](const Sample& sample)
        {
            result.m_Status = LbfgsSearchStatus::Accepted;
            result.m_Step = sample.m_Step;
            result.m_Value = sample.m_Value;
            return result;
        };
        auto fail = [&]()
        {
            result.m_Status = isEvaluationFailed ? LbfgsSearchStatus::EvaluationFailure : LbfgsSearchStatus::Failed;
            return result;
        };
        auto isSufficient = [&](const Sample& sample)
        {
            return std::isfinite(sample.m_Value) == true && sample.m_Value <= value + SufficientDecrease * sample.m_Step * slope;
        };
        auto zoom = [&](Sample low, Sample high, std::size_t remaining)
        {
            for (std::size_t i = 0; i < remaining; ++i)
            {
                const Sample middle = evaluate(T(0.5) * (low.m_Step + high.m_Step));
                if (isEvaluationFailed == true)
                {
                    return fail();
                }
                if (isSufficient(middle) == false || middle.m_Value >= low.m_Value)
                {
                    high = middle;
                    continue;
                }
                if (std::abs(middle.m_Slope) <= -Curvature * slope)
                {
                    return accept(middle);
                }
                if (middle.m_Slope * (high.m_Step - low.m_Step) >= 0)
                {
                    high = low;
                }
                low = middle;
            }
            return fail();
        };
        Sample previous;
        previous.m_Step = 0;
        previous.m_Value = value;
        previous.m_Slope = slope;
        T step = InitialStep;
        for (std::size_t i = 0; i < SearchLimit; ++i)
        {
            const Sample current = evaluate(step);
            if (isEvaluationFailed == true)
            {
                return fail();
            }
            if (isSufficient(current) == false || (i > 0 && current.m_Value >= previous.m_Value))
            {
                return zoom(previous, current, SearchLimit - i);
            }
            if (std::abs(current.m_Slope) <= -Curvature * slope)
            {
                return accept(current);
            }
            if (current.m_Slope >= 0)
            {
                return zoom(current, previous, SearchLimit - i);
            }
            previous = current;
            // 条件を満たす区間に届くまで刻みを 2 倍に広げます。
            step *= 2;
            if (std::isfinite(step) == false)
            {
                break;
            }
        }
        return fail();
    }

    // TPreconditioner が NoPreconditioner なら既存の L-BFGS（初期行列 γI）、それ以外なら初期行列 γ·M⁻¹ の前処理付き L-BFGS です（LA03）。
    // 前処理なしでは if constexpr で前処理の処理をすべて除くため、LA03 以前と同じ計算順・同じ結果になります。
    template<DynamicObjective<T> TObjective, class TPreconditioner>
    static LargeScaleOptimizationResult<T> Minimize(const TObjective& objective, const TPreconditioner& preconditioner, std::span<T> solution,
        LbfgsWorkspace<T>& workspace, const LbfgsOptions<T>& options)
    {
        constexpr bool isPreconditioned = std::is_same_v<TPreconditioner, NoPreconditioner> == false;
        LargeScaleOptimizationResult<T> result;
        const std::size_t size = objective.GetSize();
        const std::size_t history = options.m_History;
        const T tolerance = options.m_Base.m_Tolerance;
        // size·history の積があふれる指定は確保できないため、InvalidInput として扱います。
        if (size == 0 || solution.size() != size || history == 0 || history > std::numeric_limits<std::size_t>::max() / size ||
            tolerance < 0 || std::isfinite(tolerance) == false ||
            LargeScaleFinite<T>(solution) == false)
        {
            return result;
        }
        workspace.Reserve(size, history);
        const std::span<T> gradient(workspace.m_Gradient.data(), size);
        const std::span<T> direction(workspace.m_Direction.data(), size);
        const std::span<T> trial(workspace.m_Trial.data(), size);
        const std::span<T> trialGradient(workspace.m_TrialGradient.data(), size);
        auto pair = [&](std::vector<T>& storage, std::size_t index)
        {
            return std::span<T>(storage.data() + index * size, size);
        };

        ++result.m_Evaluations;
        if (objective.Evaluate(std::span<const T>(solution), result.m_Objective, gradient) == false)
        {
            result.m_Objective = std::numeric_limits<T>::infinity();
            result.m_Status = LargeScaleOptimizationStatus::EvaluationFailure;
            return result;
        }
        result.m_GradientNorm = LargeScaleNorm2<T>(gradient);
        if (std::isfinite(result.m_Objective) == false || std::isfinite(result.m_GradientNorm) == false)
        {
            result.m_Status = LargeScaleOptimizationStatus::NonFinite;
            return result;
        }

        // リングバッファ: 最新の組は (head + count − 1) % history 番目です（既存 LBFGS と同じ並び）。
        std::size_t head = 0;
        std::size_t count = 0;
        T gamma = 1;
        while (true)
        {
            if (result.m_GradientNorm <= tolerance)
            {
                result.m_Status = LargeScaleOptimizationStatus::Converged;
                return result;
            }
            if (result.m_Iterations >= options.m_Base.m_MaxIterations)
            {
                result.m_Status = LargeScaleOptimizationStatus::IterationLimit;
                return result;
            }
            // 二重ループ再帰で q = H·∇f を direction に作り、最後に符号を反転して d = −q とします。
            std::copy(gradient.begin(), gradient.end(), direction.begin());
            for (std::size_t k = 0; k < count; ++k)
            {
                const std::size_t index = (head + count - 1 - k) % history;
                workspace.m_Alpha[index] = workspace.m_Rho[index] * LargeScaleDot<T>(pair(workspace.m_Steps, index), direction);
                const std::span<const T> change = pair(workspace.m_GradientChanges, index);
                for (std::size_t i = 0; i < size; ++i)
                {
                    direction[i] = std::fma(-workspace.m_Alpha[index], change[i], direction[i]);
                }
            }
            if constexpr (isPreconditioned == true)
            {
                // 初期行列 H₀ = γ·M⁻¹ を q に掛けます。Apply の出力は入力と別領域が必要なため、直線探索の前で未使用の trial に受けます。
                if (preconditioner.Apply(std::span<const T>(solution), std::span<const T>(direction), trial) == false)
                {
                    result.m_Status = LargeScaleOptimizationStatus::EvaluationFailure;
                    return result;
                }
                if (LargeScaleFinite<T>(std::span<const T>(trial)) == false)
                {
                    result.m_Status = LargeScaleOptimizationStatus::NonFinite;
                    return result;
                }
                // M が正定値なら qᵀM⁻¹q >= 0 です。負は正定値でない前処理として失敗にします（続けると上昇方向になり得るため）。
                if (LargeScaleDot<T>(std::span<const T>(direction), std::span<const T>(trial)) < 0)
                {
                    result.m_Status = LargeScaleOptimizationStatus::EvaluationFailure;
                    return result;
                }
                for (std::size_t i = 0; i < size; ++i)
                {
                    direction[i] = gamma * trial[i];
                }
            }
            else
            {
                for (T& value : direction)
                {
                    value *= gamma;
                }
            }
            for (std::size_t k = 0; k < count; ++k)
            {
                const std::size_t index = (head + k) % history;
                const T beta = workspace.m_Rho[index] * LargeScaleDot<T>(pair(workspace.m_GradientChanges, index), direction);
                const std::span<const T> step = pair(workspace.m_Steps, index);
                for (std::size_t i = 0; i < size; ++i)
                {
                    direction[i] = std::fma(workspace.m_Alpha[index] - beta, step[i], direction[i]);
                }
            }
            for (T& value : direction)
            {
                value = -value;
            }

            const T slope = LargeScaleDot<T>(gradient, direction);
            const LbfgsSearchResult<T> search = SearchWolfe(objective, std::span<const T>(solution), result.m_Objective, slope, workspace);
            result.m_Evaluations += search.m_Evaluations;
            if (search.m_Status == LbfgsSearchStatus::EvaluationFailure)
            {
                result.m_Status = LargeScaleOptimizationStatus::EvaluationFailure;
                return result;
            }
            if (search.m_Status == LbfgsSearchStatus::Failed)
            {
                result.m_Status = LargeScaleOptimizationStatus::LineSearchFailed;
                return result;
            }

            // 受理: 解を試行点で更新します。既存版の x + α·d（fma）と同じ値は trial に既に入っています。
            std::copy(trial.begin(), trial.end(), solution.begin());
            result.m_Objective = search.m_Value;
            result.m_GradientNorm = LargeScaleNorm2<T>(trialGradient);
            ++result.m_Iterations;
            if (std::isfinite(result.m_GradientNorm) == false)
            {
                std::copy(trialGradient.begin(), trialGradient.end(), gradient.begin());
                result.m_Status = LargeScaleOptimizationStatus::NonFinite;
                return result;
            }

            // s = α·d、y = ∇f_new − ∇f_old。新しい組を書く前に sᵀy と ‖s‖、‖y‖ を求め、採用しない組で最古の組を壊さないようにします。
            // trial は解へ写した後なので、s を一時的に置く領域として再利用します。
            for (std::size_t i = 0; i < size; ++i)
            {
                trial[i] = search.m_Step * direction[i];
                gradient[i] = trialGradient[i] - gradient[i];
            }
            const T sy = LargeScaleDot<T>(trial, gradient);
            const bool isAccepted = (sy <= std::numeric_limits<T>::epsilon() * LargeScaleNorm2<T>(trial) * LargeScaleNorm2<T>(gradient)) == false;
            if (isAccepted == true)
            {
                // 満杯なら最古の組を上書きします。
                std::size_t index = (head + count) % history;
                if (count == history)
                {
                    index = head;
                    head = (head + 1) % history;
                }
                else
                {
                    ++count;
                }
                const std::span<T> step = pair(workspace.m_Steps, index);
                const std::span<T> change = pair(workspace.m_GradientChanges, index);
                std::copy(trial.begin(), trial.end(), step.begin());
                std::copy(gradient.begin(), gradient.end(), change.begin());
                workspace.m_Rho[index] = T(1) / sy;
                if constexpr (isPreconditioned == true)
                {
                    // γ = sᵀy / (yᵀM⁻¹y)。変数変換 u = M^{1/2}x の上で γ = sᵀy / yᵀy を取ることと同じです（M は新しい点で評価します）。
                    // direction は s を作った後で未使用のため、M⁻¹y の受け皿に使います。
                    if (preconditioner.Apply(std::span<const T>(solution), std::span<const T>(gradient), direction) == false)
                    {
                        std::copy(trialGradient.begin(), trialGradient.end(), gradient.begin());
                        result.m_Status = LargeScaleOptimizationStatus::EvaluationFailure;
                        return result;
                    }
                    const T scaledSquared = LargeScaleDot<T>(std::span<const T>(gradient), std::span<const T>(direction));
                    if (std::isfinite(scaledSquared) == false)
                    {
                        std::copy(trialGradient.begin(), trialGradient.end(), gradient.begin());
                        result.m_Status = LargeScaleOptimizationStatus::NonFinite;
                        return result;
                    }
                    // sᵀy > 0 で採用した組なので y ≠ 0 であり、M が正定値なら yᵀM⁻¹y > 0 です。
                    if (scaledSquared <= 0)
                    {
                        std::copy(trialGradient.begin(), trialGradient.end(), gradient.begin());
                        result.m_Status = LargeScaleOptimizationStatus::EvaluationFailure;
                        return result;
                    }
                    gamma = sy / scaledSquared;
                }
                else
                {
                    gamma = sy / LargeScaleDot<T>(gradient, gradient);
                }
            }
            std::copy(trialGradient.begin(), trialGradient.end(), gradient.begin());
        }
    }
};
}

template<std::floating_point T, DynamicObjective<T> TObjective>
LargeScaleOptimizationResult<T> MinimizeLBFGS(
    const TObjective& objective, std::span<T> solution, LbfgsWorkspace<T>& workspace, const LbfgsOptions<T>& options)
{
    return detail::LbfgsAccess<T>::Minimize(objective, detail::NoPreconditioner{}, solution, workspace, options);
}

template<std::floating_point T, DynamicObjective<T> TObjective, DynamicPreconditioner<T> TPreconditioner>
LargeScaleOptimizationResult<T> MinimizePreconditionedLBFGS(
    const TObjective& objective, const TPreconditioner& preconditioner, std::span<T> solution, LbfgsWorkspace<T>& workspace,
    const LbfgsOptions<T>& options)
{
    return detail::LbfgsAccess<T>::Minimize(objective, preconditioner, solution, workspace, options);
}
}
