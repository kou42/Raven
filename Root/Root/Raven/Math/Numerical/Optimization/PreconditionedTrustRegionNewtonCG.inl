#pragma once

#include <algorithm>
#include <cmath>
#include <limits>

namespace Raven::math
{
template<std::floating_point T>
void PreconditionedTrustRegionWorkspace<T>::Reserve(std::size_t size)
{
    // resize は容量が足りていれば再割当しないため、同じか小さい寸法の再利用では割当が発生しません。
    m_Gradient.resize(size);
    m_Step.resize(size);
    m_Residual.resize(size);
    m_Preconditioned.resize(size);
    m_CgDirection.resize(size);
    m_Product.resize(size);
    m_Trial.resize(size);
    m_TrialGradient.resize(size);
}

template<std::floating_point T>
std::size_t PreconditionedTrustRegionWorkspace<T>::GetStorageBytes() const
{
    const std::size_t count = m_Gradient.capacity() + m_Step.capacity() + m_Residual.capacity() + m_Preconditioned.capacity() +
        m_CgDirection.capacity() + m_Product.capacity() + m_Trial.capacity() + m_TrialGradient.capacity();
    return count * sizeof(T);
}

namespace detail
{
template<std::floating_point T>
struct PreconditionedTrustRegionAccess
{
    // 半径更新の閾値と倍率は LA01（TrustRegionAccess）と同じ値を使います（Nocedal & Wright, Algorithm 4.1）。
    static constexpr T ShrinkThreshold = TrustRegionAccess<T>::ShrinkThreshold;
    static constexpr T ExpandThreshold = TrustRegionAccess<T>::ExpandThreshold;
    static constexpr T ShrinkFactor = TrustRegionAccess<T>::ShrinkFactor;
    static constexpr T ExpandFactor = TrustRegionAccess<T>::ExpandFactor;

    // 内側 CG の結果です。
    enum class InnerStatus
    {
        Completed,
        // Hessian 作用または前処理の Apply が false、または rᵀM⁻¹r <= 0 でした。
        EvaluationFailure,
        NonFinite,
    };

    struct InnerResult
    {
        InnerStatus m_Status = InnerStatus::Completed;
        // 二次モデルの減少量 m(0) − m(p)（予測減少）です。
        T m_PredictedReduction = 0;
        // 刻み p の M ノルム ‖p‖_M です。境界上なら Δ、内側なら漸化式で更新した √(pᵀMp) です。
        T m_StepNorm = 0;
        // p が信頼領域の境界上にあるか（負曲率または境界越えで打ち切った場合）。
        bool m_IsOnBoundary = false;
    };

    // ‖z + τd‖²_M = zMz + 2τ·zMd + τ²·dMd = radius² となる τ を返します。‖z‖_M < radius なので 2 根は異符号で、
    // upper = true なら正の根、false なら負の根です。桁落ちを避けるため、b の符号に応じて解の公式と根の積 c/a を使い分けます
    // （LA01 の TrustRegionAccess::BoundaryStep と同じ式を、M ノルムの内積で書いたものです）。
    static T BoundaryStep(T zMz, T zMd, T dMd, T radius, bool upper)
    {
        const T a = dMd;
        const T b = T(2) * zMd;
        const T c = zMz - radius * radius;
        const T root = std::sqrt(std::max(T(0), b * b - T(4) * a * c));
        const T q = (b >= 0) ? -(b + root) : -(b - root);
        T first = q / (T(2) * a);
        T second = (q != 0) ? (T(2) * c) / q : T(0);
        if (first < second)
        {
            std::swap(first, second);
        }
        return upper ? first : second;
    }

    // 前処理を適用して y = M⁻¹·residual を output に書き、rᵀy を返します。失敗は status に書きます。
    template<DynamicPreconditioner<T> TPreconditioner>
    static T Precondition(const TPreconditioner& preconditioner, std::span<const T> x, std::span<const T> residual, std::span<T> output,
        InnerStatus& status)
    {
        if (preconditioner.Apply(x, residual, output) == false)
        {
            status = InnerStatus::EvaluationFailure;
            return 0;
        }
        if (LargeScaleFinite<T>(std::span<const T>(output)) == false)
        {
            status = InnerStatus::NonFinite;
            return 0;
        }
        const T product = LargeScaleDot<T>(residual, std::span<const T>(output));
        if (std::isfinite(product) == false)
        {
            status = InnerStatus::NonFinite;
            return 0;
        }
        // r ≠ 0 で呼ぶため、M が正定値なら rᵀM⁻¹r > 0 です。0 以下は正定値でない前処理として失敗にします
        // （続けると α・β の符号が崩れ、M ノルムが負になって境界の判定ができなくなるため）。
        if (product <= 0)
        {
            status = InnerStatus::EvaluationFailure;
            return 0;
        }
        return product;
    }

    // 前処理付き Steihaug-CG で ‖p‖_M <= radius の範囲の二次モデルの近似最小点 p を workspace.m_Step に書きます。
    // 記号は Gould, Lucidi, Roma, Toint (1999) の Algorithm 4.1 と (5.11)〜(5.13) に合わせ、z（= s）、r（= g）、y（= v）、d（= p）です。
    template<DynamicHessianProduct<T> THessian, DynamicPreconditioner<T> TPreconditioner>
    static InnerResult SolveInner(const THessian& hessian, const TPreconditioner& preconditioner, std::span<const T> x, T gradientNorm,
        T radius, T maxForcing, PreconditionedTrustRegionWorkspace<T>& workspace, LargeScaleOptimizationResult<T>& result)
    {
        InnerResult inner;
        const std::size_t size = x.size();
        const std::span<const T> gradient(workspace.m_Gradient.data(), size);
        const std::span<T> step(workspace.m_Step.data(), size);
        const std::span<T> residual(workspace.m_Residual.data(), size);
        const std::span<T> preconditioned(workspace.m_Preconditioned.data(), size);
        const std::span<T> direction(workspace.m_CgDirection.data(), size);
        const std::span<T> product(workspace.m_Product.data(), size);
        // 強制項と打ち切りは LA01 と同じく前処理前の残差の 2 ノルムで判定します（M = I で LA01 と同じ反復にするため）。
        const T forcing = std::min(maxForcing, std::sqrt(gradientNorm));
        const T threshold = forcing * gradientNorm;
        std::fill(step.begin(), step.end(), T(0));
        std::copy(gradient.begin(), gradient.end(), residual.begin());
        T residualDotPreconditioned = Precondition(preconditioner, x, std::span<const T>(residual), preconditioned, inner.m_Status);
        if (inner.m_Status != InnerStatus::Completed)
        {
            return inner;
        }
        for (std::size_t i = 0; i < size; ++i)
        {
            direction[i] = -preconditioned[i];
        }
        // M ノルムの量です。z = 0 なので ‖z‖²_M = zᵀMd = 0、‖d‖²_M = yᵀMy = rᵀy から始めます。
        T stepNormSquared = 0;
        T stepDotDirection = 0;
        T directionNormSquared = residualDotPreconditioned;
        // モデル値 m(z) − m(0) です。z = 0 から始めます。
        T model = 0;
        // 境界まで進めて終える処理です。isNegativeCurvature = true（負曲率）ではモデル値の小さい方の根、false（境界越え）では正の根を使います。
        auto moveToBoundary = [&](T curvature, bool isNegativeCurvature)
        {
            const T slope = LargeScaleDot<T>(std::span<const T>(residual), std::span<const T>(direction));
            auto modelChange = [&](T tau)
            {
                return tau * slope + T(0.5) * tau * tau * curvature;
            };
            T tau = BoundaryStep(stepNormSquared, stepDotDirection, directionNormSquared, radius, true);
            if (isNegativeCurvature == true)
            {
                const T lower = BoundaryStep(stepNormSquared, stepDotDirection, directionNormSquared, radius, false);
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
            inner.m_StepNorm = radius;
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
            // 負または零の曲率: モデルは d 方向に下に有界でないため、M ノルムの境界まで進めます。
            if (curvature <= 0)
            {
                ++result.m_NegativeCurvatureSteps;
                moveToBoundary(curvature, true);
                break;
            }
            const T alpha = residualDotPreconditioned / curvature;
            // ‖z + αd‖²_M = ‖z‖²_M + 2α·zᵀMd + α²·‖d‖²_M（(5.11)）。M を作用させずに境界越えを判定します。
            const T nextNormSquared = stepNormSquared + T(2) * alpha * stepDotDirection + alpha * alpha * directionNormSquared;
            if (nextNormSquared >= radius * radius)
            {
                moveToBoundary(curvature, false);
                break;
            }
            // CG の 1 反復でのモデルの変化は −½α·rᵀy です（α = rᵀy / dᵀHd、rᵀd = −rᵀy）。
            model -= T(0.5) * alpha * residualDotPreconditioned;
            for (std::size_t i = 0; i < size; ++i)
            {
                step[i] = std::fma(alpha, direction[i], step[i]);
                residual[i] = std::fma(alpha, product[i], residual[i]);
            }
            stepNormSquared = nextNormSquared;
            const T nextSquared = LargeScaleDot<T>(std::span<const T>(residual), std::span<const T>(residual));
            if (std::sqrt(nextSquared) <= threshold)
            {
                break;
            }
            const T nextDotPreconditioned = Precondition(preconditioner, x, std::span<const T>(residual), preconditioned, inner.m_Status);
            if (inner.m_Status != InnerStatus::Completed)
            {
                return inner;
            }
            const T beta = nextDotPreconditioned / residualDotPreconditioned;
            // zᵀMd と ‖d‖²_M の更新（(5.12)、(5.13)）。z₊ᵀMd = zᵀMd + α‖d‖²_M を β 倍し、‖d₊‖²_M = r₊ᵀy₊ + β²‖d‖²_M です。
            // どちらも CG の直交性 r₊ᵀd = 0 から導かれます。
            stepDotDirection = beta * (stepDotDirection + alpha * directionNormSquared);
            directionNormSquared = nextDotPreconditioned + beta * beta * directionNormSquared;
            for (std::size_t i = 0; i < size; ++i)
            {
                direction[i] = std::fma(beta, direction[i], -preconditioned[i]);
            }
            residualDotPreconditioned = nextDotPreconditioned;
        }
        if (inner.m_IsOnBoundary == false)
        {
            inner.m_StepNorm = std::sqrt(stepNormSquared);
        }
        inner.m_PredictedReduction = -model;
        return inner;
    }

    template<DynamicObjective<T> TObjective, DynamicHessianProduct<T> THessian, DynamicPreconditioner<T> TPreconditioner>
    static LargeScaleOptimizationResult<T> Minimize(const TObjective& objective, const THessian& hessian,
        const TPreconditioner& preconditioner, std::span<T> solution, PreconditionedTrustRegionWorkspace<T>& workspace,
        const TrustRegionOptions<T>& options)
    {
        LargeScaleOptimizationResult<T> result;
        const std::size_t size = objective.GetSize();
        const T tolerance = options.m_Base.m_Tolerance;
        const T maxForcing = options.m_MaxForcing;
        const T maxRadius = options.m_MaxRadius;
        const T acceptance = options.m_AcceptanceRatio;
        T radius = options.m_InitialRadius;
        // 引数の検査は LA01 と同じです。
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
            // 半径の下限は LA01 と同じ式です。Δ は M ノルムの量なので、M のスケールが 1 から大きく離れると意味が変わります
            // （その場合も、下の「試行点が現在点と等しい」判定で終了します）。
            const T minimumRadius = std::numeric_limits<T>::epsilon() * std::max(T(1), LargeScaleNorm2<T>(std::span<const T>(solution)));
            if (radius < minimumRadius)
            {
                result.m_Status = LargeScaleOptimizationStatus::LineSearchFailed;
                return result;
            }
            const InnerResult inner = SolveInner(hessian, preconditioner, std::span<const T>(solution), result.m_GradientNorm, radius,
                maxForcing, workspace, result);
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
            bool isSamePoint = true;
            for (std::size_t i = 0; i < size; ++i)
            {
                trial[i] = solution[i] + step[i];
                if (trial[i] != solution[i])
                {
                    isSamePoint = false;
                }
            }
            T trialValue = 0;
            ++result.m_Evaluations;
            if (objective.Evaluate(std::span<const T>(trial), trialValue, trialGradient) == false)
            {
                result.m_Status = LargeScaleOptimizationStatus::EvaluationFailure;
                return result;
            }
            // 実減少／予測減少。予測減少が正でない場合と試行点の目的値が非有限の場合は、受理せず半径を縮めます（LA01 と同じ）。
            T ratio = -std::numeric_limits<T>::infinity();
            if (std::isfinite(trialValue) == true && inner.m_PredictedReduction > 0)
            {
                ratio = (result.m_Objective - trialValue) / inner.m_PredictedReduction;
            }
            if (ratio < ShrinkThreshold)
            {
                radius = ShrinkFactor * inner.m_StepNorm;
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
            else if (isSamePoint == true)
            {
                // 刻みが丸めで消え、x + p が x と全成分で等しい試行を棄却しました。半径をさらに縮めても同じ点しか試せないため、
                // 受理できる刻みがないものとして終えます（M のスケールによって上の半径の下限が働かない場合の終了を保証します）。
                result.m_Status = LargeScaleOptimizationStatus::LineSearchFailed;
                return result;
            }
        }
    }
};
}

template<std::floating_point T, DynamicObjective<T> TObjective, DynamicHessianProduct<T> THessian, DynamicPreconditioner<T> TPreconditioner>
LargeScaleOptimizationResult<T> MinimizePreconditionedTrustRegionNewtonCG(
    const TObjective& objective, const THessian& hessian, const TPreconditioner& preconditioner, std::span<T> solution,
    PreconditionedTrustRegionWorkspace<T>& workspace, const TrustRegionOptions<T>& options)
{
    return detail::PreconditionedTrustRegionAccess<T>::Minimize(objective, hessian, preconditioner, solution, workspace, options);
}
}
