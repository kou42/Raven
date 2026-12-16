#pragma once

#include <algorithm>
#include <cmath>
#include <limits>

namespace Raven::math
{
template<std::floating_point T>
void TrustRegionWorkspace<T>::Reserve(std::size_t size)
{
    // resize は容量が足りていれば再割当しないため、同じか小さい寸法の再利用では割当が発生しません。
    m_Gradient.resize(size);
    m_Step.resize(size);
    m_Residual.resize(size);
    m_CgDirection.resize(size);
    m_Product.resize(size);
    m_Trial.resize(size);
    m_TrialGradient.resize(size);
}

template<std::floating_point T>
std::size_t TrustRegionWorkspace<T>::GetStorageBytes() const
{
    const std::size_t count = m_Gradient.capacity() + m_Step.capacity() + m_Residual.capacity() + m_CgDirection.capacity() +
        m_Product.capacity() + m_Trial.capacity() + m_TrialGradient.capacity();
    return count * sizeof(T);
}

namespace detail
{
template<std::floating_point T>
struct TrustRegionAccess
{
    // 半径更新の閾値と倍率です（Nocedal & Wright, Algorithm 4.1）。
    static constexpr T ShrinkThreshold = T(0.25);
    static constexpr T ExpandThreshold = T(0.75);
    static constexpr T ShrinkFactor = T(0.25);
    static constexpr T ExpandFactor = T(2);

    // 内側 CG の結果です。
    enum class InnerStatus
    {
        Completed,
        EvaluationFailure,
        NonFinite,
    };

    struct InnerResult
    {
        InnerStatus m_Status = InnerStatus::Completed;
        // 二次モデルの減少量 m(0) − m(p)（予測減少）です。
        T m_PredictedReduction = 0;
        // p が信頼領域の境界上にあるか（負曲率または境界越えで打ち切った場合）。
        bool m_IsOnBoundary = false;
    };

    // ‖z + τd‖₂ = radius となる τ を返します。‖z‖ < radius なので 2 根は異符号で、upper = true なら正の根、false なら負の根です。
    // 桁落ちを避けるため、b の符号に応じて解の公式と根の積 c/a を使い分けます。
    static T BoundaryStep(std::span<const T> z, std::span<const T> d, T radius, bool upper)
    {
        const T a = LargeScaleDot<T>(d, d);
        const T b = T(2) * LargeScaleDot<T>(z, d);
        const T c = LargeScaleDot<T>(z, z) - radius * radius;
        const T root = std::sqrt(std::max(T(0), b * b - T(4) * a * c));
        // q は |q| が大きくなる側の根の分子です。2 根は q / (2a) と 2c / q です。
        const T q = (b >= 0) ? -(b + root) : -(b - root);
        T first = q / (T(2) * a);
        T second = (q != 0) ? (T(2) * c) / q : T(0);
        if (first < second)
        {
            std::swap(first, second);
        }
        return upper ? first : second;
    }

    // Steihaug-CG で ‖p‖ <= radius の範囲の二次モデルの近似最小点 p を workspace.m_Step に書きます。
    template<DynamicHessianProduct<T> THessian>
    static InnerResult SolveInner(const THessian& hessian, std::span<const T> x, T gradientNorm, T radius, T maxForcing,
        TrustRegionWorkspace<T>& workspace, LargeScaleOptimizationResult<T>& result)
    {
        InnerResult inner;
        const std::size_t size = x.size();
        const std::span<const T> gradient(workspace.m_Gradient.data(), size);
        const std::span<T> step(workspace.m_Step.data(), size);
        const std::span<T> residual(workspace.m_Residual.data(), size);
        const std::span<T> direction(workspace.m_CgDirection.data(), size);
        const std::span<T> product(workspace.m_Product.data(), size);
        // 強制項は LO03 の line search 型と同じ規則です。
        const T forcing = std::min(maxForcing, std::sqrt(gradientNorm));
        const T threshold = forcing * gradientNorm;
        std::fill(step.begin(), step.end(), T(0));
        std::copy(gradient.begin(), gradient.end(), residual.begin());
        for (std::size_t i = 0; i < size; ++i)
        {
            direction[i] = -residual[i];
        }
        T residualSquared = LargeScaleDot<T>(std::span<const T>(residual), std::span<const T>(residual));
        // モデル値 m(z) − m(0) です。z = 0 から始めます。
        T model = 0;
        // 境界まで進めて終える処理です。isNegativeCurvature = true（負曲率）ではモデル値の小さい方の根、false（境界越え）では正の根を使います。
        auto moveToBoundary = [&](T curvature, bool isNegativeCurvature)
        {
            const std::span<const T> z(step.data(), size);
            const std::span<const T> d(direction.data(), size);
            const T slope = LargeScaleDot<T>(std::span<const T>(residual), d);
            auto modelChange = [&](T tau)
            {
                return tau * slope + T(0.5) * tau * tau * curvature;
            };
            T tau = BoundaryStep(z, d, radius, true);
            if (isNegativeCurvature == true)
            {
                const T lower = BoundaryStep(z, d, radius, false);
                if (modelChange(lower) < modelChange(tau))
                {
                    tau = lower;
                }
            }
            model += modelChange(tau);
            for (std::size_t i = 0; i < size; ++i)
            {
                step[i] = std::fma(tau, direction[i], step[i]);
            }
            inner.m_IsOnBoundary = true;
        };
        for (std::size_t iteration = 0; iteration < size; ++iteration)
        {
            ++result.m_HessianProducts;
            if (hessian.Apply(x, std::span<const T>(direction), product) == false)
            {
                inner.m_Status = InnerStatus::EvaluationFailure;
                return inner;
            }
            if (LargeScaleFinite<T>(product) == false)
            {
                inner.m_Status = InnerStatus::NonFinite;
                return inner;
            }
            const T curvature = LargeScaleDot<T>(std::span<const T>(direction), std::span<const T>(product));
            if (std::isfinite(curvature) == false)
            {
                inner.m_Status = InnerStatus::NonFinite;
                return inner;
            }
            // 負または零の曲率: モデルは d 方向に下に有界でないため、境界まで進めます（line search 型と違い、方向の情報を捨てません）。
            if (curvature <= 0)
            {
                ++result.m_NegativeCurvatureSteps;
                moveToBoundary(curvature, true);
                break;
            }
            const T alpha = residualSquared / curvature;
            // z + αd が境界を越えるかを、z を書き換える前に判定します。
            T nextNormSquared = 0;
            for (std::size_t i = 0; i < size; ++i)
            {
                const T value = std::fma(alpha, direction[i], step[i]);
                nextNormSquared = std::fma(value, value, nextNormSquared);
            }
            if (nextNormSquared >= radius * radius)
            {
                moveToBoundary(curvature, false);
                break;
            }
            // CG の 1 反復でのモデルの変化は −½α‖r‖² です（α = ‖r‖² / dᵀHd、rᵀd = −‖r‖²）。
            model -= T(0.5) * alpha * residualSquared;
            for (std::size_t i = 0; i < size; ++i)
            {
                step[i] = std::fma(alpha, direction[i], step[i]);
                residual[i] = std::fma(alpha, product[i], residual[i]);
            }
            const T nextSquared = LargeScaleDot<T>(std::span<const T>(residual), std::span<const T>(residual));
            if (std::sqrt(nextSquared) <= threshold)
            {
                break;
            }
            const T beta = nextSquared / residualSquared;
            for (std::size_t i = 0; i < size; ++i)
            {
                direction[i] = std::fma(beta, direction[i], -residual[i]);
            }
            residualSquared = nextSquared;
        }
        inner.m_PredictedReduction = -model;
        return inner;
    }

    template<DynamicObjective<T> TObjective, DynamicHessianProduct<T> THessian>
    static LargeScaleOptimizationResult<T> Minimize(const TObjective& objective, const THessian& hessian, std::span<T> solution,
        TrustRegionWorkspace<T>& workspace, const TrustRegionOptions<T>& options)
    {
        LargeScaleOptimizationResult<T> result;
        const std::size_t size = objective.GetSize();
        const T tolerance = options.m_Base.m_Tolerance;
        const T maxForcing = options.m_MaxForcing;
        const T maxRadius = options.m_MaxRadius;
        const T acceptance = options.m_AcceptanceRatio;
        T radius = options.m_InitialRadius;
        if (size == 0 || solution.size() != size || tolerance < 0 || std::isfinite(tolerance) == false ||
            (maxForcing >= 0 && maxForcing < 1) == false || (acceptance >= 0 && acceptance < ShrinkThreshold) == false ||
            std::isfinite(maxRadius) == false || (radius > 0 && radius <= maxRadius) == false ||
            LargeScaleFinite<T>(solution) == false)
        {
            return result;
        }
        workspace.Reserve(size);
        const std::span<T> gradient(workspace.m_Gradient.data(), size);
        const std::span<T> step(workspace.m_Step.data(), size);
        const std::span<T> trial(workspace.m_Trial.data(), size);
        const std::span<T> trialGradient(workspace.m_TrialGradient.data(), size);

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
            // 半径の下限です。これより小さい刻みでは x + p が x と区別できなくなるため、受理できる刻みがないものとして終えます。
            const T minimumRadius = std::numeric_limits<T>::epsilon() * std::max(T(1), LargeScaleNorm2<T>(std::span<const T>(solution)));
            if (radius < minimumRadius)
            {
                result.m_Status = LargeScaleOptimizationStatus::LineSearchFailed;
                return result;
            }
            const InnerResult inner = SolveInner(hessian, std::span<const T>(solution), result.m_GradientNorm, radius, maxForcing, workspace, result);
            if (inner.m_Status == InnerStatus::EvaluationFailure)
            {
                result.m_Status = LargeScaleOptimizationStatus::EvaluationFailure;
                return result;
            }
            if (inner.m_Status == InnerStatus::NonFinite)
            {
                result.m_Status = LargeScaleOptimizationStatus::NonFinite;
                return result;
            }
            for (std::size_t i = 0; i < size; ++i)
            {
                trial[i] = solution[i] + step[i];
            }
            T trialValue = 0;
            ++result.m_Evaluations;
            if (objective.Evaluate(std::span<const T>(trial), trialValue, trialGradient) == false)
            {
                result.m_Status = LargeScaleOptimizationStatus::EvaluationFailure;
                return result;
            }
            // 実減少／予測減少。予測減少が正でない場合（丸めで 0 になった場合など）と試行点の目的値が非有限の場合は、
            // 「モデルが当たらなかった」として受理せず半径を縮めます。
            T ratio = -std::numeric_limits<T>::infinity();
            if (std::isfinite(trialValue) == true && inner.m_PredictedReduction > 0)
            {
                ratio = (result.m_Objective - trialValue) / inner.m_PredictedReduction;
            }
            const T stepNorm = LargeScaleNorm2<T>(std::span<const T>(step));
            if (ratio < ShrinkThreshold)
            {
                radius = ShrinkFactor * stepNorm;
            }
            else if (ratio > ExpandThreshold && inner.m_IsOnBoundary == true)
            {
                radius = std::min(ExpandFactor * radius, maxRadius);
            }
            if (ratio > acceptance)
            {
                std::copy(trial.begin(), trial.end(), solution.begin());
                std::copy(trialGradient.begin(), trialGradient.end(), gradient.begin());
                result.m_Objective = trialValue;
                result.m_GradientNorm = LargeScaleNorm2<T>(gradient);
                ++result.m_Iterations;
                if (std::isfinite(result.m_GradientNorm) == false)
                {
                    result.m_Status = LargeScaleOptimizationStatus::NonFinite;
                    return result;
                }
            }
        }
    }
};
}

template<std::floating_point T, DynamicObjective<T> TObjective, DynamicHessianProduct<T> THessian>
LargeScaleOptimizationResult<T> MinimizeTrustRegionNewtonCG(
    const TObjective& objective, const THessian& hessian, std::span<T> solution,
    TrustRegionWorkspace<T>& workspace, const TrustRegionOptions<T>& options)
{
    return detail::TrustRegionAccess<T>::Minimize(objective, hessian, solution, workspace, options);
}
}
