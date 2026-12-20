#pragma once
namespace Raven::math::control
{
template <std::floating_point T>
OrientationControlResult<T> EvaluateOrientationPD(const OrientationControllerConfig<T>& config,
    Quaternion<T> current, Quaternion<T> target, const Vector<T, 3>& velocity, const Vector<T, 3>& targetVelocity)
{
    const auto normalize = [](Quaternion<T>& q) {
        if (detail::IsFinite(DenseVector<T, 4>{q.x, q.y, q.z, q.w}) == false)
        {
            return false;
        }
        const T scale = std::max({std::abs(q.x), std::abs(q.y), std::abs(q.z), std::abs(q.w)});
        if (scale == 0)
        {
            return false;
        }
        q = Quaternion<T>{q.x / scale, q.y / scale, q.z / scale, q.w / scale}.Normalized();
        return true;
    };
    if (std::isfinite(config.Kp) == false || std::isfinite(config.Kd) == false || std::isfinite(config.MaximumTorque) == false ||
        config.Kp < 0 || config.Kd < 0 || config.MaximumTorque < 0 || normalize(current) == false || normalize(target) == false ||
        detail::IsFinite(DenseVector<T, 3>{velocity.x, velocity.y, velocity.z}) == false ||
        detail::IsFinite(DenseVector<T, 3>{targetVelocity.x, targetVelocity.y, targetVelocity.z}) == false)
    {
        return {};
    }
    const auto error = lie::SO3Log(target * current.Conjugate());
    if (error.has_value() == false)
    {
        return {ControlStatus::NumericalFailure};
    }
    const auto raw = *error * config.Kp + (targetVelocity - velocity) * config.Kd;
    const T norm = std::hypot(raw.x, raw.y, raw.z);
    if (std::isfinite(norm) == false)
    {
        return {ControlStatus::NumericalFailure};
    }
    const bool saturated = norm > config.MaximumTorque;
    const auto applied = saturated ? raw * (config.MaximumTorque / norm) : raw;
    return {ControlStatus::Success, *error, raw, applied, saturated};
}
}
