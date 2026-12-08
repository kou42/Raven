#pragma once

#include "Raven/Physics/Conservation/Core/ConservationValidity.h"
#include "Raven/Physics/Conservation/Core/ConservationVector3.h"

#include <array>
#include <optional>

namespace Raven::ph::conservation
{
struct SymmetricInertiaTensor
{
    double m_XX = 0.0;
    double m_YY = 0.0;
    double m_ZZ = 0.0;
    // テンソル上の成分。例えばXYは積慣性の負符号を含む。
    double m_XY = 0.0;
    double m_XZ = 0.0;
    double m_YZ = 0.0;
};

struct Rotation3
{
    // row-major。右手系の列ベクトルを R * v でlocalからparentへ変換する。
    std::array<std::array<double, 3>, 3> m_Rows{{
        { 1.0, 0.0, 0.0 },
        { 0.0, 1.0, 0.0 },
        { 0.0, 0.0, 1.0 }
    }};
};

struct InertiaTensorResult
{
    ConservationValidity m_Validity = ConservationValidity::Missing;
    std::optional<SymmetricInertiaTensor> m_Value;
};

// 直交性とdet=+1に共通の無次元絶対許容値。範囲は[0, 1e-8]。
ConservationValidity ValidateRotation(const Rotation3& rotation, double tolerance);
ConservationValidity ValidateInertiaTensor(const SymmetricInertiaTensor& inertia);

InertiaTensorResult RotateInertia(
    const SymmetricInertiaTensor& local, const Rotation3& rotation, double tolerance);

// d = 重心 - 指定点 [m]。重心まわりから指定点まわりへ移す。
InertiaTensorResult ShiftInertiaFromCenter(
    const SymmetricInertiaTensor& atCenter, double mass, ConservationVector3 displacement);
}
