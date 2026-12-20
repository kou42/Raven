#pragma once
namespace Raven::math::control
{
template <std::floating_point T, std::size_t N, std::size_t M, std::size_t P>
ControlStatus PredictKalman(const KalmanModel<T, N, M, P>& model, KalmanState<T, N>& state, const DenseVector<T, M>& input)
{
    if (detail::ValidateSymmetric(state.Covariance, false) == false || detail::ValidateSymmetric(model.Q, false) == false)
    {
        return ControlStatus::InvalidInput;
    }
    const auto estimate = EvaluateState(model.Model, state.Estimate, input);
    const auto covariance = detail::Symmetric(detail::Add(DenseMultiply(DenseMultiply(model.Model.A, state.Covariance), DenseTranspose(model.Model.A)), model.Q));
    if (estimate.has_value() == false || detail::ValidateSymmetric(covariance, false) == false)
    {
        return ControlStatus::NumericalFailure;
    }
    state = {*estimate, covariance};
    return ControlStatus::Success;
}

template <std::floating_point T, std::size_t N, std::size_t M, std::size_t P>
KalmanCorrectionResult<T, P> CorrectKalman(const KalmanModel<T, N, M, P>& model, KalmanState<T, N>& state,
    const std::optional<DenseVector<T, P>>& measurement, const DenseVector<T, M>& input)
{
    if (detail::ValidateSymmetric(state.Covariance, false) == false || detail::ValidateSymmetric(model.R, true) == false)
    {
        return {};
    }
    if (measurement.has_value() == false)
    {
        return {ControlStatus::MissingMeasurement};
    }
    const auto observation = Observe(model.Model, state.Estimate, input);
    if (observation.has_value() == false || detail::IsFinite(*measurement) == false)
    {
        return {};
    }
    const auto innovation = detail::Subtract(*measurement, *observation);
    const auto pc = DenseMultiply(state.Covariance, DenseTranspose(model.Model.C));
    const auto s = detail::Symmetric(detail::Add(DenseMultiply(model.Model.C, pc), model.R));
    const auto solved = detail::SolveSPD(s, DenseTranspose(pc));
    const auto factor = Cholesky(s);
    if (solved.has_value() == false || factor.has_value() == false)
    {
        return {ControlStatus::NumericalFailure};
    }
    const auto whitened = CholeskySolve(*factor, innovation);
    if (whitened.has_value() == false)
    {
        return {ControlStatus::NumericalFailure};
    }
    const auto gain = DenseTranspose(*solved);
    const auto estimate = detail::Add(state.Estimate, DenseMultiply(gain, innovation));
    const auto identityMinusKC = detail::Subtract(DenseIdentity<T, N>(), DenseMultiply(gain, model.Model.C));
    // Joseph 形式は丸め誤差による共分散の正定値性の悪化を抑えます。
    const auto covariance = detail::Symmetric(detail::Add(DenseMultiply(DenseMultiply(identityMinusKC, state.Covariance), DenseTranspose(identityMinusKC)), DenseMultiply(DenseMultiply(gain, model.R), DenseTranspose(gain))));
    const T nis = DenseDot(innovation, *whitened);
    if (detail::IsFinite(estimate) == false || detail::ValidateSymmetric(covariance, false) == false || std::isfinite(nis) == false)
    {
        return {ControlStatus::NumericalFailure};
    }
    state = {estimate, covariance};
    return {ControlStatus::Success, innovation, s, nis};
}
}
