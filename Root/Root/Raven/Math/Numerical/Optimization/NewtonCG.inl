#pragma once

#include <algorithm>
#include <cmath>
#include <limits>
#include <type_traits>

namespace Raven::math
{
template<std::floating_point T>
void NewtonCgWorkspace<T>::Reserve(std::size_t size)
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
std::size_t NewtonCgWorkspace<T>::GetStorageBytes() const
{
    const std::size_t count = m_Gradient.capacity() + m_Step.capacity() + m_Residual.capacity() + m_CgDirection.capacity() +
        m_Product.capacity() + m_Trial.capacity() + m_TrialGradient.capacity();
    return count * sizeof(T);
}

namespace detail
{
template<std::floating_point T>
struct NewtonCgAccess
{
    // Armijo 後退直線探索の定数です。既存 ArmijoLineSearch の既定値と同じにしています。
    static constexpr T InitialStep = T(1);
    static constexpr T SufficientDecrease = T(1e-4);
    static constexpr T Shrink = T(0.5);
    static constexpr std::size_t SearchLimit = 60;

    // 内側 CG の結果です。
    enum class InnerStatus
    {
        Completed,
        EvaluationFailure,
        NonFinite,
    };

    // ∇²f·p = −∇f を打ち切り CG で解き、p を workspace.m_Step に書きます。
    // TPreconditioner が NoPreconditioner 以外なら前処理付き CG です（LA03）。前処理後の残差 y = M⁻¹r は、内側 CG の間は未使用の
    // m_Trial に置きます（直線探索はこの後なので衝突しません）。前処理なしでは y を r 自身とし、LA03 以前と同じ計算順にします。
    template<DynamicHessianProduct<T> THessian, class TPreconditioner>
    static InnerStatus SolveInner(const THessian& hessian, const TPreconditioner& preconditioner, std::span<const T> x, T gradientNorm,
        T maxForcing, NewtonCgWorkspace<T>& workspace, LargeScaleOptimizationResult<T>& result)
    {
        constexpr bool isPreconditioned = std::is_same_v<TPreconditioner, NoPreconditioner> == false;
        const std::size_t size = x.size();
        const std::span<const T> gradient(workspace.m_Gradient.data(), size);
        const std::span<T> step(workspace.m_Step.data(), size);
        const std::span<T> residual(workspace.m_Residual.data(), size);
        const std::span<T> direction(workspace.m_CgDirection.data(), size);
        const std::span<T> product(workspace.m_Product.data(), size);
        const std::span<T> preconditioned = isPreconditioned ? std::span<T>(workspace.m_Trial.data(), size) : residual;
        // 前処理を適用して y = M⁻¹r を書き、rᵀy を返します。失敗は status に書きます（前処理なしでは呼びません）。
        InnerStatus preconditionStatus = InnerStatus::Completed;
        auto precondition = [&]()
        {
            if constexpr (isPreconditioned == true)
            {
                if (preconditioner.Apply(x, std::span<const T>(residual), preconditioned) == false)
                {
                    preconditionStatus = InnerStatus::EvaluationFailure;
                    return T(0);
                }
                if (LargeScaleFinite<T>(std::span<const T>(preconditioned)) == false)
                {
                    preconditionStatus = InnerStatus::NonFinite;
                    return T(0);
                }
                const T value = LargeScaleDot<T>(std::span<const T>(residual), std::span<const T>(preconditioned));
                if (std::isfinite(value) == false)
                {
                    preconditionStatus = InnerStatus::NonFinite;
                    return T(0);
                }
                // r ≠ 0 で呼ぶため、M が正定値なら rᵀM⁻¹r > 0 です。0 以下は正定値でない前処理として失敗にします。
                if (value <= 0)
                {
                    preconditionStatus = InnerStatus::EvaluationFailure;
                }
                return value;
            }
            else
            {
                return T(0);
            }
        };
        // 強制項 ηₖ = min(maxForcing, √‖∇f‖)。解の近傍で ηₖ → 0 となり、外側反復は超一次収束します（Nocedal & Wright, Theorem 7.2）。
        const T forcing = std::min(maxForcing, std::sqrt(gradientNorm));
        const T threshold = forcing * gradientNorm;
        std::fill(step.begin(), step.end(), T(0));
        std::copy(gradient.begin(), gradient.end(), residual.begin());
        // 前処理なしでは residualSquared = rᵀr、前処理付きでは rᵀy（= rᵀM⁻¹r）です。
        T residualSquared = 0;
        if constexpr (isPreconditioned == true)
        {
            residualSquared = precondition();
            if (preconditionStatus != InnerStatus::Completed)
            {
                return preconditionStatus;
            }
        }
        for (std::size_t i = 0; i < size; ++i)
        {
            direction[i] = -preconditioned[i];
        }
        if constexpr (isPreconditioned == false)
        {
            residualSquared = LargeScaleDot<T>(std::span<const T>(residual), std::span<const T>(residual));
        }
        for (std::size_t iteration = 0; iteration < size; ++iteration)
        {
            ++result.m_HessianProducts;
            if (hessian.Apply(x, std::span<const T>(direction), product) == false)
            {
                return InnerStatus::EvaluationFailure;
            }
            if (LargeScaleFinite<T>(product) == false)
            {
                return InnerStatus::NonFinite;
            }
            const T curvature = LargeScaleDot<T>(std::span<const T>(direction), std::span<const T>(product));
            if (std::isfinite(curvature) == false)
            {
                return InnerStatus::NonFinite;
            }
            // 負または零の曲率: これ以上 CG を進めると上昇方向や無限大の刻みになるため打ち切ります。
            // 1 反復目では z = 0 なので −∇f（最急降下方向）を使います。それ以降の z は降下方向であることが保証されます。
            // 前処理付きでは 1 反復目の方向 d = −M⁻¹∇f（前処理付きの最急降下方向）を使います。
            if (curvature <= 0)
            {
                ++result.m_NegativeCurvatureSteps;
                if (iteration == 0)
                {
                    for (std::size_t i = 0; i < size; ++i)
                    {
                        if constexpr (isPreconditioned == true)
                        {
                            step[i] = direction[i];
                        }
                        else
                        {
                            step[i] = -gradient[i];
                        }
                    }
                }
                return InnerStatus::Completed;
            }
            const T alpha = residualSquared / curvature;
            for (std::size_t i = 0; i < size; ++i)
            {
                step[i] = std::fma(alpha, direction[i], step[i]);
                residual[i] = std::fma(alpha, product[i], residual[i]);
            }
            T nextSquared = LargeScaleDot<T>(std::span<const T>(residual), std::span<const T>(residual));
            // 等号を含めます。maxForcing = 0 で残差がちょうど 0 になった場合に、零ベクトルの方向で曲率 0 と誤判定しないためです。
            // 打ち切りは前処理付きでも前処理前の残差の 2 ノルムで判定します（LA02 と同じ。恒等の前処理で前処理なしと同じ反復にするため）。
            if (std::sqrt(nextSquared) <= threshold)
            {
                return InnerStatus::Completed;
            }
            if constexpr (isPreconditioned == true)
            {
                nextSquared = precondition();
                if (preconditionStatus != InnerStatus::Completed)
                {
                    return preconditionStatus;
                }
            }
            const T beta = nextSquared / residualSquared;
            for (std::size_t i = 0; i < size; ++i)
            {
                direction[i] = std::fma(beta, direction[i], -preconditioned[i]);
            }
            residualSquared = nextSquared;
        }
        return InnerStatus::Completed;
    }

    template<DynamicObjective<T> TObjective, DynamicHessianProduct<T> THessian, class TPreconditioner>
    static LargeScaleOptimizationResult<T> Minimize(const TObjective& objective, const THessian& hessian, const TPreconditioner& preconditioner,
        std::span<T> solution, NewtonCgWorkspace<T>& workspace, const NewtonCgOptions<T>& options)
    {
        LargeScaleOptimizationResult<T> result;
        const std::size_t size = objective.GetSize();
        const T tolerance = options.m_Base.m_Tolerance;
        const T maxForcing = options.m_MaxForcing;
        if (size == 0 || solution.size() != size || tolerance < 0 || std::isfinite(tolerance) == false ||
            (maxForcing >= 0 && maxForcing < 1) == false || LargeScaleFinite<T>(solution) == false)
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
            const InnerStatus inner = SolveInner(hessian, preconditioner, std::span<const T>(solution), result.m_GradientNorm, maxForcing,
                workspace, result);
            if (inner == InnerStatus::EvaluationFailure)
            {
                result.m_Status = LargeScaleOptimizationStatus::EvaluationFailure;
                return result;
            }
            if (inner == InnerStatus::NonFinite)
            {
                result.m_Status = LargeScaleOptimizationStatus::NonFinite;
                return result;
            }

            // Armijo 後退直線探索（既存 ArmijoLineSearch と同じ判定）。
            const T slope = LargeScaleDot<T>(std::span<const T>(gradient), std::span<const T>(step));
            if (std::isfinite(slope) == false || (slope < 0) == false)
            {
                result.m_Status = LargeScaleOptimizationStatus::LineSearchFailed;
                return result;
            }
            T alpha = InitialStep;
            T trialValue = 0;
            bool isAccepted = false;
            for (std::size_t attempt = 0; attempt < SearchLimit; ++attempt)
            {
                for (std::size_t i = 0; i < size; ++i)
                {
                    trial[i] = std::fma(alpha, step[i], solution[i]);
                }
                ++result.m_Evaluations;
                if (objective.Evaluate(std::span<const T>(trial), trialValue, trialGradient) == false)
                {
                    result.m_Status = LargeScaleOptimizationStatus::EvaluationFailure;
                    return result;
                }
                // 非有限値は「減少しなかった」とみなして刻みを縮めます（定義域外へ出た場合の退避）。
                if (std::isfinite(trialValue) == true && trialValue <= result.m_Objective + SufficientDecrease * alpha * slope)
                {
                    isAccepted = true;
                    break;
                }
                alpha *= Shrink;
            }
            if (isAccepted == false)
            {
                result.m_Status = LargeScaleOptimizationStatus::LineSearchFailed;
                return result;
            }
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
};
}

template<std::floating_point T, DynamicObjective<T> TObjective, DynamicHessianProduct<T> THessian>
LargeScaleOptimizationResult<T> MinimizeNewtonCG(
    const TObjective& objective, const THessian& hessian, std::span<T> solution,
    NewtonCgWorkspace<T>& workspace, const NewtonCgOptions<T>& options)
{
    return detail::NewtonCgAccess<T>::Minimize(objective, hessian, detail::NoPreconditioner{}, solution, workspace, options);
}

template<std::floating_point T, DynamicObjective<T> TObjective, DynamicHessianProduct<T> THessian, DynamicPreconditioner<T> TPreconditioner>
LargeScaleOptimizationResult<T> MinimizePreconditionedNewtonCG(
    const TObjective& objective, const THessian& hessian, const TPreconditioner& preconditioner, std::span<T> solution,
    NewtonCgWorkspace<T>& workspace, const NewtonCgOptions<T>& options)
{
    return detail::NewtonCgAccess<T>::Minimize(objective, hessian, preconditioner, solution, workspace, options);
}
}
