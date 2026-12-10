#pragma once

namespace Raven::math::lie
{
namespace detail
{
template<std::floating_point T>
constexpr Vector<T, 3> LinearPart(const Vector<T, 6>& tangent)
{
    return {tangent[0], tangent[1], tangent[2]};
}

template<std::floating_point T>
constexpr Vector<T, 3> AngularPart(const Vector<T, 6>& tangent)
{
    return {tangent[3], tangent[4], tangent[5]};
}

template<std::floating_point T>
bool UseSmallAngleSeries(T angle)
{
    return std::abs(angle) <= std::sqrt(std::sqrt(std::numeric_limits<T>::epsilon()));
}

template<std::floating_point T>
bool IsNearNonzeroFullTurn(T halfAngle, T sine)
{
    return std::abs(halfAngle) >= std::numbers::pi_v<T> / T{2} &&
        std::abs(sine) <= T{8} * std::numeric_limits<T>::epsilon();
}

template<std::floating_point T>
Matrix<T, 2> TranslationJacobian(T angle)
{
    // (1-cos θ)/θ の桁落ちは半角、微小角は級数で回避します。
    if (UseSmallAngleSeries(angle) == true)
    {
        const T square = angle * angle;
        const T a = T{1} - square * (T{1} / T{6} - square / T{120});
        const T b = angle * (T{0.5} - square * (T{1} / T{24} - square / T{720}));
        return {a, -b, b, a};
    }
    const T halfSine = std::sin(angle * T{0.5});
    const T a = std::sin(angle) / angle;
    const T b = (T{2} * halfSine * halfSine) / angle;
    return {a, -b, b, a};
}

template<std::floating_point T>
std::optional<Matrix<T, 2>> InverseTranslationJacobian(T angle)
{
    const T half = angle * T{0.5};
    T a{};
    if (UseSmallAngleSeries(angle) == true)
    {
        const T square = angle * angle;
        a = T{1} - square * (T{1} / T{12} + square / T{720});
    }
    else
    {
        const T sine = std::sin(half);
        if (IsNearNonzeroFullTurn(half, sine) == true)
        {
            return std::nullopt;
        }
        a = half * (std::cos(half) / sine);
    }
    if (std::isfinite(a) == false)
    {
        return std::nullopt;
    }
    return Matrix<T, 2>{a, half, -half, a};
}

template<std::floating_point T>
std::optional<Matrix<T, 3>> TranslationJacobian(const Vector<T, 3>& angular)
{
    const T angle = std::hypot(angular.x, angular.y, angular.z);
    if (std::isfinite(angle) == false)
    {
        return std::nullopt;
    }
    const auto identity = Matrix<T, 3>::Identity();
    if (UseSmallAngleSeries(angle) == true)
    {
        const auto skew = SO3Hat(angular);
        const T square = angle * angle;
        const T a = T{0.5} - square * (T{1} / T{24} - square / T{720});
        const T b = T{1} / T{6} - square * (T{1} / T{120} - square / T{5040});
        return identity + skew * a + (skew * skew) * b;
    }
    // 単位軸を使い、角度が大きいときも歪対称行列の二乗があふれないようにします。
    const auto skew = SO3Hat(angular / angle);
    const T halfSine = std::sin(angle * T{0.5});
    const T a = (T{2} * halfSine * halfSine) / angle;
    const T b = T{1} - std::sin(angle) / angle;
    return identity + skew * a + (skew * skew) * b;
}

template<std::floating_point T>
std::optional<Matrix<T, 3>> InverseTranslationJacobian(const Vector<T, 3>& angular)
{
    const T angle = std::hypot(angular.x, angular.y, angular.z);
    if (std::isfinite(angle) == false)
    {
        return std::nullopt;
    }
    const auto identity = Matrix<T, 3>::Identity();
    if (UseSmallAngleSeries(angle) == true)
    {
        const auto skew = SO3Hat(angular);
        const T square = angle * angle;
        const T a = T{1} / T{12} + square * (T{1} / T{720} + square / T{30240});
        return identity - skew * T{0.5} + (skew * skew) * a;
    }
    const T half = angle * T{0.5};
    const T sine = std::sin(half);
    if (IsNearNonzeroFullTurn(half, sine) == true)
    {
        return std::nullopt;
    }
    const auto skew = SO3Hat(angular / angle);
    const auto result = identity - skew * half +
        (skew * skew) * (T{1} - half * (std::cos(half) / sine));
    if (IsFinite(result) == false)
    {
        return std::nullopt;
    }
    return result;
}
}

template<std::floating_point T>
Vector<T, 2> SE2<T>::TransformPoint(const Vector<T, 2>& point) const
{
    return m_Rotation * point + m_Translation;
}

template<std::floating_point T>
SE2<T> SE2<T>::operator*(const SE2& other) const
{
    return {m_Rotation * other.m_Rotation, TransformPoint(other.m_Translation)};
}

template<std::floating_point T>
SE2<T> SE2<T>::Inverse() const
{
    const auto rotation = m_Rotation.Transposed();
    return {rotation, rotation * -m_Translation};
}

template<std::floating_point T>
Matrix<T, 3> SE2<T>::ToMatrix() const
{
    return {
        m_Rotation[0][0], m_Rotation[0][1], m_Translation.x,
        m_Rotation[1][0], m_Rotation[1][1], m_Translation.y,
        0, 0, 1
    };
}

template<std::floating_point T>
Vector<T, 3> SE3<T>::TransformPoint(const Vector<T, 3>& point) const
{
    return m_Rotation.Rotate(point) + m_Translation;
}

template<std::floating_point T>
SE3<T> SE3<T>::operator*(const SE3& other) const
{
    return {m_Rotation * other.m_Rotation, TransformPoint(other.m_Translation)};
}

template<std::floating_point T>
SE3<T> SE3<T>::Inverse() const
{
    const auto rotation = m_Rotation.Conjugate();
    return {rotation, rotation.Rotate(-m_Translation)};
}

template<std::floating_point T>
Matrix<T, 4> SE3<T>::ToMatrix() const
{
    auto matrix = m_Rotation.ToMat4();
    matrix[0][3] = m_Translation.x;
    matrix[1][3] = m_Translation.y;
    matrix[2][3] = m_Translation.z;
    return matrix;
}

template<std::floating_point T>
constexpr Matrix<T, 3> SE2Hat(const Vector<T, 3>& tangent)
{
    return {0, -tangent.z, tangent.x, tangent.z, 0, tangent.y, 0, 0, 0};
}

template<std::floating_point T>
constexpr Vector<T, 3> SE2Vee(const Matrix<T, 3>& algebra)
{
    return {algebra[0][2], algebra[1][2], algebra[1][0]};
}

template<std::floating_point T>
constexpr Matrix<T, 4> SE3Hat(const Vector<T, 6>& tangent)
{
    const auto angular = detail::AngularPart(tangent);
    return {
        0, -angular.z, angular.y, tangent[0],
        angular.z, 0, -angular.x, tangent[1],
        -angular.y, angular.x, 0, tangent[2],
        0, 0, 0, 0
    };
}

template<std::floating_point T>
constexpr Vector<T, 6> SE3Vee(const Matrix<T, 4>& algebra)
{
    return {algebra[0][3], algebra[1][3], algebra[2][3], algebra[2][1], algebra[0][2], algebra[1][0]};
}

template<std::floating_point T>
std::optional<SE2<T>> SE2Exp(const Vector<T, 3>& tangent)
{
    const auto rotation = SO2Exp(tangent.z);
    if (rotation.has_value() == false || detail::IsFinite(tangent) == false)
    {
        return std::nullopt;
    }
    const auto translation = detail::TranslationJacobian(tangent.z) * Vector<T, 2>{tangent.x, tangent.y};
    if (detail::IsFinite(translation) == false)
    {
        return std::nullopt;
    }
    return SE2<T>{*rotation, translation};
}

template<std::floating_point T>
std::optional<Vector<T, 3>> SE2Log(const SE2<T>& transform)
{
    const auto angle = SO2Log(transform.m_Rotation);
    if (angle.has_value() == false || detail::IsFinite(transform.m_Translation) == false)
    {
        return std::nullopt;
    }
    const auto jacobian = detail::InverseTranslationJacobian(*angle);
    if (jacobian.has_value() == false)
    {
        return std::nullopt;
    }
    const auto linear = *jacobian * transform.m_Translation;
    if (detail::IsFinite(linear) == false)
    {
        return std::nullopt;
    }
    return Vector<T, 3>{linear, *angle};
}

template<std::floating_point T>
std::optional<SE3<T>> SE3Exp(const Vector<T, 6>& tangent)
{
    if (detail::IsFinite(tangent) == false)
    {
        return std::nullopt;
    }
    const auto angular = detail::AngularPart(tangent);
    const auto rotation = SO3Exp(angular);
    const auto jacobian = detail::TranslationJacobian(angular);
    if (rotation.has_value() == false || jacobian.has_value() == false)
    {
        return std::nullopt;
    }
    const auto translation = *jacobian * detail::LinearPart(tangent);
    if (detail::IsFinite(translation) == false)
    {
        return std::nullopt;
    }
    return SE3<T>{*rotation, translation};
}

template<std::floating_point T>
std::optional<Vector<T, 6>> SE3Log(const SE3<T>& transform)
{
    const auto angular = SO3Log(transform.m_Rotation);
    if (angular.has_value() == false || detail::IsFinite(transform.m_Translation) == false)
    {
        return std::nullopt;
    }
    const auto jacobian = detail::InverseTranslationJacobian(*angular);
    if (jacobian.has_value() == false)
    {
        return std::nullopt;
    }
    const auto linear = *jacobian * transform.m_Translation;
    if (detail::IsFinite(linear) == false)
    {
        return std::nullopt;
    }
    return Vector<T, 6>{linear.x, linear.y, linear.z, angular->x, angular->y, angular->z};
}
}
