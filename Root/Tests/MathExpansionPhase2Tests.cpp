#include "Raven/Math/Lie/LieJacobian.h"
#include "Raven/Math/Rotation/DualQuaternion.h"

#include <array>
#include <cmath>
#include <cstdio>
#include <limits>
#include <numbers>

namespace
{
using namespace Raven::math;
using namespace Raven::math::lie;
int g_Failures = 0;

void Check(bool isValid, const char* pDescription)
{
    if (isValid == false)
    {
        std::fprintf(stderr, "Math expansion phase 2 failed: %s\n", pDescription);
        ++g_Failures;
    }
}

template<std::floating_point T, std::size_t N>
bool Near(const Vector<T, N>& a, const Vector<T, N>& b, T tolerance)
{
    for (std::size_t axis = 0; axis < N; ++axis)
    {
        if ((std::abs(a[axis] - b[axis]) <= tolerance) == false)
        {
            return false;
        }
    }
    return true;
}

template<std::floating_point T, std::size_t N>
bool Near(const Matrix<T, N>& a, const Matrix<T, N>& b, T tolerance)
{
    for (std::size_t row = 0; row < N; ++row)
    {
        if (Near(a.Row(row), b.Row(row), tolerance) == false)
        {
            return false;
        }
    }
    return true;
}

template<std::floating_point T, std::size_t N, class TDifference>
bool MatchesJacobian(const Matrix<T, N>& expected, TDifference difference)
{
    const T step = std::cbrt(std::numeric_limits<T>::epsilon());
    const T tolerance = T{32} * step * step;
    for (std::size_t column = 0; column < N; ++column)
    {
        Vector<T, N> delta;
        delta[column] = step;
        const auto plus = difference(delta);
        const auto minus = difference(-delta);
        if (plus.has_value() == false || minus.has_value() == false ||
            Near((*plus - *minus) / (T{2} * step), expected.Column(column), tolerance) == false)
        {
            return false;
        }
    }
    return true;
}

template<std::floating_point T>
void TestRotation()
{
    using V = Vector<T, 3>;
    using M = Matrix<T, 3>;
    using Q = Quaternion<T>;
    constexpr T pi = std::numbers::pi_v<T>;
    constexpr T tolerance = T{128} * std::numeric_limits<T>::epsilon();
    constexpr V x{1, -2, 3};
    static_assert(SO3Vee(SO3Hat(x)) == x);
    static_assert(SO2Vee(SO2Hat(T{-1})) == T{-1});
    const auto planar = SO2Exp(T(0.785));
    const auto angle = planar.has_value() ? SO2Log(*planar) : std::nullopt;
    Check(angle.has_value() && std::abs(*angle - T(0.785)) <= tolerance, "SO(2) exp/log");
    const auto half = SO2Log(Matrix<T, 2>{-1, T{-0.0}, T{-0.0}, -1});
    Check(half.has_value() && *half == pi && SO2Jacobian(pi) == T{1} &&
          planar.has_value() && SO2Adjoint(*planar) == T{1}, "SO(2) branch, Jacobian and adjoint");
    Check(SO2Log(Matrix<T, 2>{1, 0, 0, -1}).has_value() == false, "SO(2) rejects reflection");

    const V tangent{T(0.4), T(-0.8), T(0.25)};
    const auto rotation = SO3Exp(tangent);
    if (rotation.has_value() == false)
    {
        Check(false, "SO(3) exp");
        return;
    }
    const auto log = SO3Log(*rotation);
    Check(log.has_value() && Near(*log, tangent, tolerance), "SO(3) exp/log");
    Check(Near(SO3Hat(tangent) * x, V::Cross(tangent, x), tolerance), "SO(3) hat is cross product");
    const auto left = SO3LeftJacobian(tangent);
    const auto right = SO3RightJacobian(tangent);
    const auto inverse = SO3LeftJacobianInverse(tangent);
    const auto rightInverse = SO3RightJacobianInverse(tangent);
    Check(left.has_value() && right.has_value() && inverse.has_value() && rightInverse.has_value() &&
          Near(*left * *inverse, M::Identity(), tolerance) &&
          Near(*right * *rightInverse, M::Identity(), tolerance) &&
          Near(*left, SO3Adjoint(*rotation) * *right, tolerance), "SO(3) inverse and trivialization change");
    Check(left.has_value() && MatchesJacobian(*left, [&](const V& delta) -> std::optional<V>
    {
        const auto shifted = SO3Exp(tangent + delta);
        return shifted.has_value() ? SO3Log(*shifted * rotation->Conjugate()) : std::nullopt;
    }), "SO(3) left finite differences");
    Check(right.has_value() && MatchesJacobian(*right, [&](const V& delta) -> std::optional<V>
    {
        const auto shifted = SO3Exp(tangent + delta);
        return shifted.has_value() ? SO3Log(rotation->Conjugate() * *shifted) : std::nullopt;
    }), "SO(3) right finite differences");
    const auto halfLog = SO3Log(Q{0, -1, 0, 0});
    const auto signedHalfLog = SO3Log(Q{0, 1, 0, 0});
    const auto halfInverse = SO3LeftJacobianInverse(V{0, pi, 0});
    Check(halfLog.has_value() && signedHalfLog.has_value() && Near(*halfLog, V{0, pi, 0}, tolerance) &&
          Near(*halfLog, *signedHalfLog, tolerance) && halfInverse.has_value(), "SO(3) at half turn");
    const V small{T{2} * std::numeric_limits<T>::epsilon(), 0, 0};
    const auto smallRotation = SO3Exp(small);
    const auto smallLog = smallRotation.has_value() ? SO3Log(*smallRotation) : std::nullopt;
    const auto smallJacobian = SO3LeftJacobian(small);
    Check(smallLog.has_value() && smallLog->x > T{} && std::abs(smallLog->x / small.x - T{1}) <= tolerance &&
          smallJacobian.has_value() && (*smallJacobian)[2][1] > T{}, "SO(3) small-angle stability");
    Check(SO3LeftJacobianInverse(V{0, 0, T{2} * pi}).has_value() == false &&
          SO3Log(Q{0, 0, 0, 0}).has_value() == false, "SO(3) singular or invalid input");
}

template<std::floating_point T>
void TestRigidTransforms()
{
    using V2 = Vector<T, 2>;
    using V3 = Vector<T, 3>;
    using V6 = Vector<T, 6>;
    constexpr T tolerance = T{256} * std::numeric_limits<T>::epsilon();
    constexpr V3 planarTangent{T{1}, T{-2}, T{0.5}};
    constexpr V6 spatialTangent{1, -2, 3, T{0.5}, T{-0.75}, T{0.25}};
    static_assert(SE2Vee(SE2Hat(planarTangent)) == planarTangent);
    static_assert(SE3Vee(SE3Hat(spatialTangent)) == spatialTangent);
    const auto planar = SE2Exp(planarTangent);
    const auto spatial = SE3Exp(spatialTangent);
    if (planar.has_value() == false || spatial.has_value() == false)
    {
        Check(false, "SE exp");
        return;
    }
    const auto planarLog = SE2Log(*planar);
    const auto spatialLog = SE3Log(*spatial);
    Check(planarLog.has_value() && Near(*planarLog, planarTangent, tolerance), "SE(2) exp/log");
    Check(spatialLog.has_value() && Near(*spatialLog, spatialTangent, tolerance), "SE(3) exp/log");
    const auto planarPoint = planar->TransformPoint(V2{2, 4});
    const auto spatialPoint = spatial->TransformPoint(V3{2, 4, -3});
    Check(Near(V3{planarPoint, 1}, planar->ToMatrix() * V3{2, 4, 1}, tolerance) &&
          Near((planar->Inverse() * *planar).ToMatrix(), Matrix<T, 3>::Identity(), tolerance), "SE(2) matrix and inverse");
    Check(Near(Vector<T, 4>{spatialPoint, 1}, spatial->ToMatrix() * Vector<T, 4>{2, 4, -3, 1}, tolerance) &&
          Near((*spatial * spatial->Inverse()).ToMatrix(), Matrix<T, 4>::Identity(), tolerance), "SE(3) matrix and inverse");

    const auto planarLeft = SE2LeftJacobian(planarTangent);
    const auto planarRight = SE2RightJacobian(planarTangent);
    const auto planarInverse = SE2LeftJacobianInverse(planarTangent);
    const auto planarRightInverse = SE2RightJacobianInverse(planarTangent);
    Check(planarLeft.has_value() && planarRight.has_value() && planarInverse.has_value() && planarRightInverse.has_value() &&
          Near(*planarLeft * *planarInverse, Matrix<T, 3>::Identity(), tolerance) &&
          Near(*planarRight * *planarRightInverse, Matrix<T, 3>::Identity(), tolerance) &&
          Near(*planarLeft, SE2Adjoint(*planar) * *planarRight, tolerance), "SE(2) Jacobian and adjoint");
    Check(planarLeft.has_value() && MatchesJacobian(*planarLeft, [&](const V3& delta) -> std::optional<V3>
    {
        const auto shifted = SE2Exp(planarTangent + delta);
        return shifted.has_value() ? SE2Log(*shifted * planar->Inverse()) : std::nullopt;
    }), "SE(2) left finite differences");
    Check(planarRight.has_value() && MatchesJacobian(*planarRight, [&](const V3& delta) -> std::optional<V3>
    {
        const auto shifted = SE2Exp(planarTangent + delta);
        return shifted.has_value() ? SE2Log(planar->Inverse() * *shifted) : std::nullopt;
    }), "SE(2) right finite differences");
    const auto spatialLeft = SE3LeftJacobian(spatialTangent);
    const auto spatialRight = SE3RightJacobian(spatialTangent);
    const auto spatialInverse = SE3LeftJacobianInverse(spatialTangent);
    const auto spatialRightInverse = SE3RightJacobianInverse(spatialTangent);
    Check(spatialLeft.has_value() && spatialRight.has_value() && spatialInverse.has_value() && spatialRightInverse.has_value() &&
          Near(*spatialLeft * *spatialInverse, Matrix<T, 6>::Identity(), tolerance) &&
          Near(*spatialRight * *spatialRightInverse, Matrix<T, 6>::Identity(), tolerance) &&
          Near(*spatialLeft, SE3Adjoint(*spatial) * *spatialRight, tolerance), "SE(3) Jacobian and adjoint");
    Check(spatialLeft.has_value() && MatchesJacobian(*spatialLeft, [&](const V6& delta) -> std::optional<V6>
    {
        const auto shifted = SE3Exp(spatialTangent + delta);
        return shifted.has_value() ? SE3Log(*shifted * spatial->Inverse()) : std::nullopt;
    }), "SE(3) left finite differences");
    Check(spatialRight.has_value() && MatchesJacobian(*spatialRight, [&](const V6& delta) -> std::optional<V6>
    {
        const auto shifted = SE3Exp(spatialTangent + delta);
        return shifted.has_value() ? SE3Log(spatial->Inverse() * *shifted) : std::nullopt;
    }), "SE(3) right finite differences");
    const V3 planarProbe{T{-2}, T{1}, T{0.2}};
    const auto planarPerturbation = SE2Exp(planarProbe);
    const auto planarAdjointExp = SE2Exp(SE2Adjoint(*planar) * planarProbe);
    Check(planarPerturbation.has_value() && planarAdjointExp.has_value() &&
          Near((*planar * *planarPerturbation * planar->Inverse()).ToMatrix(), planarAdjointExp->ToMatrix(), tolerance),
          "SE(2) adjoint conjugation");
    const V6 probe{T{-1}, T{0.5}, T{2}, T{-0.25}, T{0.5}, T{0.125}};
    const auto perturbation = SE3Exp(probe);
    const auto adjointExp = SE3Exp(SE3Adjoint(*spatial) * probe);
    Check(perturbation.has_value() && adjointExp.has_value() &&
          Near((*spatial * *perturbation * spatial->Inverse()).ToMatrix(), adjointExp->ToMatrix(), tolerance),
          "SE(3) adjoint conjugation");
    constexpr T pi = std::numbers::pi_v<T>;
    const auto nearHalf = SE3Exp(V6{1, 2, 3, 0, pi * (T{1} - T{16} * std::numeric_limits<T>::epsilon()), 0});
    const auto halfLog = nearHalf.has_value() ? SE3Log(*nearHalf) : std::nullopt;
    const auto halfRoundTrip = halfLog.has_value() ? SE3Exp(*halfLog) : std::nullopt;
    Check(halfRoundTrip.has_value() && Near(halfRoundTrip->ToMatrix(), nearHalf->ToMatrix(), tolerance),
          "SE(3) near half turn");
    Check(SE2LeftJacobianInverse(V3{1, 2, T{2} * pi}).has_value() == false &&
          SE3RightJacobianInverse(V6{1, 2, 3, 0, 0, T{2} * pi}).has_value() == false,
          "SE Jacobian full-turn singularities");
}

template<std::floating_point T>
void TestDualQuaternion()
{
    using Q = Quaternion<T>;
    using DQ = DualQuaternion<T>;
    using V = Vector<T, 3>;
    constexpr T tolerance = T{256} * std::numeric_limits<T>::epsilon();
    constexpr T pi = std::numbers::pi_v<T>;
    const SE3<T> a{Q::FromEulerXYZ(T(0.2), T(-0.3), T(0.4)), V{1, 2, 3}};
    const SE3<T> b{Q::FromAxisAngle({0, 0, 1}, pi / T{2}), V{0, 0, 2}};
    const auto qa = MakeDualQuaternion(a);
    const auto qb = MakeDualQuaternion(b);
    if (qa.has_value() == false || qb.has_value() == false)
    {
        Check(false, "dual quaternion construction");
        return;
    }
    const auto product = ToRigidTransform(*qa * *qb);
    const auto point = TransformPoint(*qa, V{1, 0, 2});
    Check(product.has_value() && Near(product->ToMatrix(), (a * b).ToMatrix(), tolerance),
          "dual quaternion composition");
    Check(point.has_value() && Near(*point, a.TransformPoint(V{1, 0, 2}), tolerance), "dual quaternion point");
    const DQ opposite{qa->m_Real * T{-1}, qa->m_Dual * T{-1}};
    const auto normalized = NormalizeDualQuaternion(DQ{qa->m_Real * T{3}, qa->m_Dual * T{3} + qa->m_Real});
    Check(normalized.has_value() && std::abs(normalized->m_Real.LengthSq() - T{1}) <= tolerance &&
          std::abs(Q::Dot(normalized->m_Real, normalized->m_Dual)) <= tolerance, "dual quaternion unit conditions");
    const std::array values{*qa, opposite, DQ{Q{0, 0, 0, 0}, {}}};
    const std::array weights{std::numeric_limits<T>::max(), std::numeric_limits<T>::max(), T{}};
    const auto blended = BlendDualQuaternions<T>(values, weights);
    const auto blendedRigid = blended.has_value() ? ToRigidTransform(*blended) : std::nullopt;
    Check(blendedRigid.has_value() && Near(blendedRigid->ToMatrix(), a.ToMatrix(), tolerance), "antipodal blend");
    const auto nearHalf = MakeDualQuaternion(SE3<T>{Q::FromAxisAngle({0, 0, 1}, T{0.95f} * pi), {}});
    const auto pastHalf = MakeDualQuaternion(SE3<T>{Q::FromAxisAngle({0, 0, 1}, T{-0.95f} * pi), {}});
    if (nearHalf.has_value() && pastHalf.has_value())
    {
        const auto combined = BlendDualQuaternions<T>(std::array{*nearHalf, *pastHalf}, std::array<T, 2>{1, 1});
        const auto rotated = combined.has_value() ? TransformPoint(*combined, V{1, 0, 0}) : std::nullopt;
        Check(rotated.has_value() && Near(*rotated, V{-1, 0, 0}, tolerance), "blend stays in the reference hemisphere");
    }
    else
    {
        Check(false, "blend near-half-turn inputs");
    }
    Check(BlendDualQuaternions<T>(values, std::array<T, 3>{}).has_value() == false &&
          BlendDualQuaternions<T>(values, std::array<T, 3>{1, -1, 0}).has_value() == false &&
          ToRigidTransform(values[2]).has_value() == false, "invalid dual quaternion blend");
    for (const T t : {T{}, T{0.5}, T{1}})
    {
        const auto sample = ScLERP(DQ{}, *qb, t);
        const auto rigid = sample.has_value() ? ToRigidTransform(*sample) : std::nullopt;
        const SE3<T> reference{Q::FromAxisAngle({0, 0, 1}, t * pi / T{2}), V{0, 0, t * T{2}}};
        Check(rigid.has_value() && Near(rigid->ToMatrix(), reference.ToMatrix(), tolerance),
              "ScLERP constant screw and endpoints");
    }
    const auto half = ScLERP(*qa, *qb, T{0.5});
    const auto middle = half.has_value() ? ToRigidTransform(*half) : std::nullopt;
    Check(middle.has_value() &&
          Near((a.Inverse() * *middle).ToMatrix(), (middle->Inverse() * b).ToMatrix(), tolerance) &&
          ScLERP(*qa, *qb, T{-1}).has_value() == false, "ScLERP equal relative increments and domain");
}
}

int main()
{
    TestRotation<float>();
    TestRotation<double>();
    TestRigidTransforms<float>();
    TestRigidTransforms<double>();
    TestDualQuaternion<float>();
    TestDualQuaternion<double>();
    if (g_Failures == 0)
    {
        std::puts("Math expansion phase 2 tests passed");
    }
    return g_Failures == 0 ? 0 : 1;
}
