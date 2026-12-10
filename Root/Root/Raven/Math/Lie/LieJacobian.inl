#pragma once

namespace Raven::math::lie
{
namespace detail
{
template<std::floating_point T, std::size_t N, class TAlgebraAdjoint, class TGroupAdjoint>
std::optional<Matrix<T, N>> ComputeSELeftJacobian(
    const Vector<T, N>& tangent, T angle, TAlgebraAdjoint algebraAdjoint, TGroupAdjoint groupAdjoint)
{
    if (IsFinite(tangent) == false || std::isfinite(angle) == false)
    {
        return std::nullopt;
    }
    const int steps = angle > T{0.5} ? std::ilogb(angle) + 2 : 0;
    auto scaled = tangent * std::ldexp(T{1}, -steps);
    const auto ad = algebraAdjoint(scaled);
    const auto identity = Matrix<T, N>::Identity();
    auto term = identity;
    auto jacobian = identity;
    // J(x) = Σ ad(x)^k/(k+1)!。角度を 0.5 以下に縮小して級数を評価します。
    // 並進ブロックは各項で線形にしか現れないため、別途の角度スケーリングは不要です。
    constexpr int seriesTerms = 24;
    for (int k = 1; k <= seriesTerms; ++k)
    {
        term = term * (ad * (T{1} / static_cast<T>(k + 1)));
        jacobian = jacobian + term;
    }
    for (int step = 0; step < steps; ++step)
    {
        // 指数写像で Ad を求め、行列の繰り返し二乗による直交性の崩れを避けます。
        const auto adjoint = groupAdjoint(scaled);
        if (adjoint.has_value() == false)
        {
            return std::nullopt;
        }
        jacobian = (identity * T{0.5} + *adjoint * T{0.5}) * jacobian;
        scaled *= T{2};
    }
    if (IsFinite(jacobian) == false)
    {
        return std::nullopt;
    }
    return jacobian;
}

template<std::floating_point T>
constexpr Matrix<T, 6> RigidBlockMatrix(const Matrix<T, 3>& diagonal, const Matrix<T, 3>& upper)
{
    Matrix<T, 6> result;
    for (std::size_t row = 0; row < 3; ++row)
    {
        for (std::size_t column = 0; column < 3; ++column)
        {
            result[row][column] = diagonal[row][column];
            result[row][column + 3] = upper[row][column];
            result[row + 3][column + 3] = diagonal[row][column];
        }
    }
    return result;
}
}

template<std::floating_point T>
std::optional<T> SO2Jacobian(T angle)
{
    if (std::isfinite(angle) == false)
    {
        return std::nullopt;
    }
    return T{1};
}

template<std::floating_point T>
std::optional<Matrix<T, 3>> SO3LeftJacobian(const Vector<T, 3>& tangent)
{
    return detail::TranslationJacobian(tangent);
}

template<std::floating_point T>
std::optional<Matrix<T, 3>> SO3LeftJacobianInverse(const Vector<T, 3>& tangent)
{
    return detail::InverseTranslationJacobian(tangent);
}

template<std::floating_point T>
constexpr T SO2Adjoint(const Matrix<T, 2>&)
{
    return T{1};
}

template<std::floating_point T>
Matrix<T, 3> SO3Adjoint(const Quaternion<T>& rotation)
{
    return rotation.ToMat3();
}

template<std::floating_point T>
Matrix<T, 3> SE2Adjoint(const SE2<T>& transform)
{
    const auto& r = transform.m_Rotation;
    const auto& t = transform.m_Translation;
    return {r[0][0], r[0][1], t.y, r[1][0], r[1][1], -t.x, 0, 0, 1};
}

template<std::floating_point T>
Matrix<T, 6> SE3Adjoint(const SE3<T>& transform)
{
    const auto rotation = SO3Adjoint(transform.m_Rotation);
    return detail::RigidBlockMatrix(rotation, SO3Hat(transform.m_Translation) * rotation);
}

template<std::floating_point T>
std::optional<Matrix<T, 3>> SE2LeftJacobian(const Vector<T, 3>& tangent)
{
    return detail::ComputeSELeftJacobian(tangent, std::abs(tangent.z),
        [](const Vector<T, 3>& x)
        {
            return Matrix<T, 3>{0, -x.z, x.y, x.z, 0, -x.x, 0, 0, 0};
        },
        [](const Vector<T, 3>& x) -> std::optional<Matrix<T, 3>>
        {
            const auto transform = SE2Exp(x);
            if (transform.has_value() == false)
            {
                return std::nullopt;
            }
            return SE2Adjoint(*transform);
        });
}

template<std::floating_point T>
std::optional<Matrix<T, 6>> SE3LeftJacobian(const Vector<T, 6>& tangent)
{
    const auto angular = detail::AngularPart(tangent);
    return detail::ComputeSELeftJacobian(tangent, std::hypot(angular.x, angular.y, angular.z),
        [](const Vector<T, 6>& x)
        {
            return detail::RigidBlockMatrix(SO3Hat(detail::AngularPart(x)), SO3Hat(detail::LinearPart(x)));
        },
        [](const Vector<T, 6>& x) -> std::optional<Matrix<T, 6>>
        {
            const auto transform = SE3Exp(x);
            if (transform.has_value() == false)
            {
                return std::nullopt;
            }
            return SE3Adjoint(*transform);
        });
}

template<std::floating_point T>
std::optional<Matrix<T, 3>> SE2LeftJacobianInverse(const Vector<T, 3>& tangent)
{
    if (detail::IsFinite(tangent) == false)
    {
        return std::nullopt;
    }
    const auto inverse = detail::InverseTranslationJacobian(tangent.z);
    const auto jacobian = SE2LeftJacobian(tangent);
    if (inverse.has_value() == false || jacobian.has_value() == false)
    {
        return std::nullopt;
    }
    const auto upper = *inverse * Vector<T, 2>{-(*jacobian)[0][2], -(*jacobian)[1][2]};
    if (detail::IsFinite(upper) == false)
    {
        return std::nullopt;
    }
    return Matrix<T, 3>{(*inverse)[0][0], (*inverse)[0][1], upper.x,
        (*inverse)[1][0], (*inverse)[1][1], upper.y, 0, 0, 1};
}

template<std::floating_point T>
std::optional<Matrix<T, 6>> SE3LeftJacobianInverse(const Vector<T, 6>& tangent)
{
    const auto inverse = SO3LeftJacobianInverse(detail::AngularPart(tangent));
    const auto jacobian = SE3LeftJacobian(tangent);
    if (inverse.has_value() == false || jacobian.has_value() == false)
    {
        return std::nullopt;
    }
    Matrix<T, 3> upper;
    for (std::size_t row = 0; row < 3; ++row)
    {
        for (std::size_t column = 0; column < 3; ++column)
        {
            upper[row][column] = -(*jacobian)[row][column + 3];
        }
    }
    // 上三角ブロック行列の逆では、右上の結合項は -J⁻¹·Q·J⁻¹ です。
    const auto result = detail::RigidBlockMatrix(*inverse, *inverse * upper * *inverse);
    if (detail::IsFinite(result) == false)
    {
        return std::nullopt;
    }
    return result;
}

template<std::floating_point T>
std::optional<Matrix<T, 3>> SO3RightJacobian(const Vector<T, 3>& tangent)
{
    return SO3LeftJacobian(-tangent);
}

template<std::floating_point T>
std::optional<Matrix<T, 3>> SO3RightJacobianInverse(const Vector<T, 3>& tangent)
{
    return SO3LeftJacobianInverse(-tangent);
}

template<std::floating_point T>
std::optional<Matrix<T, 3>> SE2RightJacobian(const Vector<T, 3>& tangent)
{
    return SE2LeftJacobian(-tangent);
}

template<std::floating_point T>
std::optional<Matrix<T, 3>> SE2RightJacobianInverse(const Vector<T, 3>& tangent)
{
    return SE2LeftJacobianInverse(-tangent);
}

template<std::floating_point T>
std::optional<Matrix<T, 6>> SE3RightJacobian(const Vector<T, 6>& tangent)
{
    return SE3LeftJacobian(-tangent);
}

template<std::floating_point T>
std::optional<Matrix<T, 6>> SE3RightJacobianInverse(const Vector<T, 6>& tangent)
{
    return SE3LeftJacobianInverse(-tangent);
}
}
