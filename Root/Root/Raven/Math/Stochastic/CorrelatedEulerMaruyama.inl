#pragma once
namespace Raven::math::stochastic
{
template <typename TModel, std::floating_point T, std::size_t N, std::size_t M>
    requires ItoModel<TModel, T, N, M>
StochasticResult<StochasticState<T, N>> CorrelatedEulerMaruyamaStep(const TModel& model, T time,
                                                                    const DenseVector<T, N>& state,
                                                                    const CovarianceFactor<T, M>& factor,
                                                                    const WienerIncrement<T, M>& independent)
{
    // 独立 Wiener の意味を維持するため、拡散係数を B L に変換します。
    struct EffectiveModel
    {
        const TModel& m_Model;
        const CovarianceFactor<T, M>& m_Factor;
        bool EvaluateDrift(T t, const DenseVector<T, N>& x, DenseVector<T, N>& drift) const
        {
            return m_Model.EvaluateDrift(t, x, drift);
        }
        bool EvaluateDiffusion(T t, const DenseVector<T, N>& x, DenseMatrixRect<T, N, M>& diffusion) const
        {
            if (m_Model.EvaluateDiffusion(t, x, diffusion) == false)
            {
                return false;
            }
            diffusion = DenseMultiply(diffusion, m_Factor.GetLower());
            return true;
        }
    };
    return EulerMaruyamaStep(EffectiveModel{model, factor}, time, state, independent);
}
} // namespace Raven::math::stochastic
