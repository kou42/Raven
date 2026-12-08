#include "Raven/Physics/Conservation/MassProperties/InertiaTensor.h"

#include <algorithm>
#include <cmath>
#include <limits>

namespace Raven::ph::conservation
{
namespace
{
using Validity = ConservationValidity;
using Matrix = std::array<std::array<double, 3>, 3>;

InertiaTensorResult MakeResult(const SymmetricInertiaTensor& inertia)
{
    if (ValidateInertiaTensor(inertia) != Validity::Valid)
    {
        return { Validity::ArithmeticOverflow, std::nullopt };
    }
    return { Validity::Valid, inertia };
}
}

ConservationValidity ValidateRotation(const Rotation3& rotation, double tolerance)
{
    const Matrix& r = rotation.m_Rows;
    for (const auto& row : r)
    {
        for (double value : row)
        {
            if (std::isfinite(value) == false)
            {
                return Validity::NonFinite;
            }
        }
    }
    if (std::isfinite(tolerance) == false)
    {
        return Validity::NonFinite;
    }

    // 大きな許容値でscaleを回転として受理しないよう上限を固定する。
    constexpr double MaxTolerance = 1e-8;
    if (tolerance < 0.0 || tolerance > MaxTolerance)
    {
        return Validity::InvalidInput;
    }
    for (std::size_t i = 0; i < r.size(); ++i)
    {
        for (std::size_t j = i; j < r.size(); ++j)
        {
            const double dot = r[0][i] * r[0][j] + r[1][i] * r[1][j] + r[2][i] * r[2][j];
            const double expected = i == j ? 1.0 : 0.0;
            if (std::isfinite(dot) == false || std::abs(dot - expected) > tolerance)
            {
                return Validity::InvalidInput;
            }
        }
    }
    const double determinant = r[0][0] * (r[1][1] * r[2][2] - r[1][2] * r[2][1])
        - r[0][1] * (r[1][0] * r[2][2] - r[1][2] * r[2][0])
        + r[0][2] * (r[1][0] * r[2][1] - r[1][1] * r[2][0]);
    return std::abs(determinant - 1.0) <= tolerance ? Validity::Valid : Validity::InvalidInput;
}

ConservationValidity ValidateInertiaTensor(const SymmetricInertiaTensor& inertia)
{
    for (double value : { inertia.m_XX, inertia.m_YY, inertia.m_ZZ, inertia.m_XY, inertia.m_XZ, inertia.m_YZ })
    {
        if (std::isfinite(value) == false)
        {
            return Validity::NonFinite;
        }
    }
    if (inertia.m_XX <= 0.0 || inertia.m_YY <= 0.0 || inertia.m_ZZ <= 0.0)
    {
        return Validity::InvalidInput;
    }

    // I = trace(S)Id - S。二次モーメントSの半正定値性で、Iの半正定値性と
    // 主慣性の三角不等式を確認する。尺度で正規化し、判定にだけ丸め余裕を設ける。
    const double scale = std::max({ inertia.m_XX, inertia.m_YY, inertia.m_ZZ,
        std::abs(inertia.m_XY), std::abs(inertia.m_XZ), std::abs(inertia.m_YZ) });
    const double xx = inertia.m_XX / scale;
    const double yy = inertia.m_YY / scale;
    const double zz = inertia.m_ZZ / scale;
    constexpr double Roundoff = 64.0 * std::numeric_limits<double>::epsilon();
    const double a = 0.5 * (yy + zz - xx) + Roundoff;
    const double b = 0.5 * (xx + zz - yy) + Roundoff;
    const double c = 0.5 * (xx + yy - zz) + Roundoff;
    const double d = -inertia.m_XY / scale;
    const double e = -inertia.m_XZ / scale;
    const double f = -inertia.m_YZ / scale;

    // Schur補行列で判定する。許容幅を足した後、最大対角をpivotにして
    // ほぼ特異なテンソルでも3次行列式の大きな項同士を直接引かない。
    Matrix s{{ { a, d, e }, { d, b, f }, { e, f, c } }};
    std::size_t pivot = 0;
    for (std::size_t i = 1; i < s.size(); ++i)
    {
        if (s[i][i] > s[pivot][pivot])
        {
            pivot = i;
        }
    }
    if (s[pivot][pivot] <= 0.0)
    {
        return Validity::InvalidInput;
    }

    const std::size_t i = (pivot + 1) % s.size();
    const std::size_t j = (pivot + 2) % s.size();
    const double pii = s[pivot][i] / s[pivot][pivot];
    const double pjj = s[pivot][j] / s[pivot][pivot];
    const double u = std::fma(-pii, s[pivot][i], s[i][i]);
    const double v = std::fma(-pjj, s[pivot][j], s[j][j]);
    const double w = std::fma(-pii, s[pivot][j], s[i][j]);
    return u >= 0.0 && v >= 0.0 && u * v >= w * w ? Validity::Valid : Validity::InvalidInput;
}

InertiaTensorResult RotateInertia(
    const SymmetricInertiaTensor& local, const Rotation3& rotation, double tolerance)
{
    const Validity tensorValidity = ValidateInertiaTensor(local);
    if (tensorValidity != Validity::Valid)
    {
        return { tensorValidity, std::nullopt };
    }
    const Validity rotationValidity = ValidateRotation(rotation, tolerance);
    if (rotationValidity != Validity::Valid)
    {
        return { rotationValidity, std::nullopt };
    }

    // R I R^T を上三角だけ計算し、丸めで上下の成分が異なることを避ける。
    const Matrix inertia{{ { local.m_XX, local.m_XY, local.m_XZ },
        { local.m_XY, local.m_YY, local.m_YZ }, { local.m_XZ, local.m_YZ, local.m_ZZ } }};
    const Matrix& r = rotation.m_Rows;
    Matrix result{};
    for (std::size_t i = 0; i < r.size(); ++i)
    {
        std::array<double, 3> row{};
        for (std::size_t k = 0; k < row.size(); ++k)
        {
            row[k] = r[i][0] * inertia[0][k] + r[i][1] * inertia[1][k] + r[i][2] * inertia[2][k];
        }
        for (std::size_t j = i; j < r.size(); ++j)
        {
            result[i][j] = row[0] * r[j][0] + row[1] * r[j][1] + row[2] * r[j][2];
        }
    }
    return MakeResult({ result[0][0], result[1][1], result[2][2],
        result[0][1], result[0][2], result[1][2] });
}

InertiaTensorResult ShiftInertiaFromCenter(
    const SymmetricInertiaTensor& atCenter, double mass, ConservationVector3 displacement)
{
    if (std::isfinite(mass) == false || std::isfinite(displacement.m_X) == false
        || std::isfinite(displacement.m_Y) == false || std::isfinite(displacement.m_Z) == false)
    {
        return { Validity::NonFinite, std::nullopt };
    }
    if (mass <= 0.0)
    {
        return { Validity::InvalidInput, std::nullopt };
    }
    const Validity tensorValidity = ValidateInertiaTensor(atCenter);
    if (tensorValidity != Validity::Valid)
    {
        return { tensorValidity, std::nullopt };
    }

    // sqrt(M)で先に尺度を合わせ、d²だけが範囲外になるケースを減らす。
    const double rootMass = std::sqrt(mass);
    const double x = rootMass * displacement.m_X;
    const double y = rootMass * displacement.m_Y;
    const double z = rootMass * displacement.m_Z;
    return MakeResult({
        atCenter.m_XX + y * y + z * z, atCenter.m_YY + x * x + z * z,
        atCenter.m_ZZ + x * x + y * y, atCenter.m_XY - x * y,
        atCenter.m_XZ - x * z, atCenter.m_YZ - y * z
    });
}
}
