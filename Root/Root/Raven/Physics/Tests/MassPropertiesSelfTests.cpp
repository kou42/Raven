#include "Raven/Physics/Tests/MassPropertiesSelfTests.h"

#include "Raven/Physics/Conservation/MassProperties/CompositeMassProperties.h"
#include "Raven/Physics/Conservation/MassProperties/PrimitiveMassProperties.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <iostream>
#include <limits>
#include <numbers>

namespace Raven::ph::tests
{
namespace
{
using namespace conservation;
using Validity = ConservationValidity;
constexpr double RotationTolerance = 1e-12;
constexpr MassInput UnitMass{ MassInputKind::Mass, 1.0 };

bool Near(double actual, double expected)
{
    constexpr double AbsTolerance = 1e-12;
    constexpr double RelTolerance = 1e-12;
    return std::isfinite(actual) && std::abs(actual - expected) <= AbsTolerance
        + RelTolerance * std::max(std::abs(actual), std::abs(expected));
}

bool NearVector(ConservationVector3 actual, ConservationVector3 expected)
{
    return Near(actual.m_X, expected.m_X) && Near(actual.m_Y, expected.m_Y) && Near(actual.m_Z, expected.m_Z);
}

bool NearTensor(const SymmetricInertiaTensor& actual, const SymmetricInertiaTensor& expected)
{
    return Near(actual.m_XX, expected.m_XX) && Near(actual.m_YY, expected.m_YY) && Near(actual.m_ZZ, expected.m_ZZ)
        && Near(actual.m_XY, expected.m_XY) && Near(actual.m_XZ, expected.m_XZ) && Near(actual.m_YZ, expected.m_YZ);
}

Rotation3 RotationZ(double cosine, double sine)
{
    return Rotation3{{{ { cosine, -sine, 0.0 }, { sine, cosine, 0.0 }, { 0.0, 0.0, 1.0 } }}};
}

bool Unavailable(const MassPropertiesResult& result, Validity expected)
{
    return result.m_Validity == expected && result.m_Value.has_value() == false;
}

bool Unavailable(const InertiaTensorResult& result, Validity expected)
{
    return result.m_Validity == expected && result.m_Value.has_value() == false;
}
}

bool RunMassPropertiesSelfTests()
{
    int failures = 0;
    const auto check = [&failures](bool passed, const char* pCase)
    {
        if (passed == false)
        {
            ++failures;
            std::cerr << "Mass Properties failed: " << pCase << '\n';
        }
    };

    constexpr MassInput BoxMass{ MassInputKind::Mass, 12.0 };
    constexpr SymmetricInertiaTensor BoxInertia{ 52.0, 40.0, 20.0 };
    const auto box = ComputeBoxMassProperties({ 1.0, 2.0, 3.0 }, BoxMass);
    const auto sphere = ComputeSphereMassProperties(2.0, { MassInputKind::Mass, 5.0 });
    check(box.m_Validity == Validity::Valid && box.m_Value && Near(box.m_Value->m_Volume, 48.0)
        && Near(box.m_Value->m_Mass, 12.0) && NearVector(box.m_Value->m_CenterOfMass, {})
        && NearTensor(box.m_Value->m_InertiaAtCenter, BoxInertia), "MP01-T01 Box");
    check(sphere.m_Validity == Validity::Valid && sphere.m_Value && Near(sphere.m_Value->m_Volume, 32.0 * std::numbers::pi / 3.0)
        && Near(sphere.m_Value->m_Mass, 5.0) && NearVector(sphere.m_Value->m_CenterOfMass, {})
        && NearTensor(sphere.m_Value->m_InertiaAtCenter, { 8.0, 8.0, 8.0 }), "MP01-T02 Sphere");

    constexpr MassInput BoxDensity{ MassInputKind::Density, 0.25 };
    const auto equalDensity = ComputeBoxMassProperties({ 1.0, 2.0, 3.0 }, BoxDensity);
    const auto scaledMass = ComputeBoxMassProperties({ 2.0, 4.0, 6.0 }, BoxMass);
    const auto scaledDensity = ComputeBoxMassProperties({ 2.0, 4.0, 6.0 }, BoxDensity);
    check(equalDensity.m_Value && scaledMass.m_Value && scaledDensity.m_Value
        && Near(equalDensity.m_Value->m_Mass, 12.0) && NearTensor(equalDensity.m_Value->m_InertiaAtCenter, BoxInertia)
        && Near(scaledMass.m_Value->m_Volume, 384.0) && Near(scaledMass.m_Value->m_Mass, 12.0)
        && NearTensor(scaledMass.m_Value->m_InertiaAtCenter, { 208.0, 160.0, 80.0 })
        && Near(scaledDensity.m_Value->m_Volume, 384.0) && Near(scaledDensity.m_Value->m_Mass, 96.0)
        && NearTensor(scaledDensity.m_Value->m_InertiaAtCenter, { 1664.0, 1280.0, 640.0 }),
        "MP01-T03 density equivalence and scaling");

    const auto capsuleLimit = ComputeCapsuleMassProperties(2.0, 0.0, { MassInputKind::Mass, 5.0 });
    const auto capsule = ComputeCapsuleMassProperties(1.0, 1.0, { MassInputKind::Mass, 10.0 });
    check(capsuleLimit.m_Value && Near(capsuleLimit.m_Value->m_Volume, 32.0 * std::numbers::pi / 3.0)
        && NearTensor(capsuleLimit.m_Value->m_InertiaAtCenter, { 8.0, 8.0, 8.0 })
        && capsule.m_Validity == Validity::Valid && capsule.m_Value
        && Near(capsule.m_Value->m_Volume, 10.0 * std::numbers::pi / 3.0)
        && NearVector(capsule.m_Value->m_CenterOfMass, {})
        && NearTensor(capsule.m_Value->m_InertiaAtCenter, { 12.1, 4.6, 12.1 }), "MP01-T04 exact Capsule");

    const auto shifted = ShiftInertiaFromCenter(BoxInertia, 2.0, { 1.0, 2.0, 3.0 });
    check(shifted.m_Value && NearTensor(*shifted.m_Value, { 78.0, 60.0, 30.0, -4.0, -6.0, -12.0 }),
        "MP01-T05 parallel axis and products of inertia");

    const Rotation3 quarterTurn = RotationZ(0.0, 1.0);
    const double cosine45 = std::sqrt(0.5);
    const auto rotated90 = RotateInertia(BoxInertia, quarterTurn, 0.0);
    const auto rotated45 = RotateInertia(BoxInertia, RotationZ(cosine45, cosine45), RotationTolerance);
    check(rotated90.m_Value && NearTensor(*rotated90.m_Value, { 40.0, 52.0, 20.0 })
        && rotated45.m_Value && NearTensor(*rotated45.m_Value, { 46.0, 46.0, 20.0, 6.0 })
        && Near(rotated45.m_Value->m_XX + rotated45.m_Value->m_YY + rotated45.m_Value->m_ZZ, 112.0),
        "MP01-T06 rotation and trace");

    // 半径1の球を独立した解析値で組み立て、複合計算をプリミティブ実装から分離して検証する。
    constexpr double BallVolume = 4.0 * std::numbers::pi / 3.0;
    const CompositePart left{ { BallVolume, 1.0, {}, { 0.4, 0.4, 0.4 } }, {}, {} };
    const CompositePart right{ { BallVolume, 3.0, {}, { 1.2, 1.2, 1.2 } }, {}, { 4.0, 0.0, 0.0 } };
    const std::array pair{ left, right };
    const auto combined = ComputeCompositeMassProperties(pair, RotationTolerance);
    constexpr SymmetricInertiaTensor CombinedInertia{ 1.6, 13.6, 13.6 };
    check(combined.m_Value && Near(combined.m_Value->m_Volume, 8.0 * std::numbers::pi / 3.0)
        && Near(combined.m_Value->m_Mass, 4.0) && NearVector(combined.m_Value->m_CenterOfMass, { 3.0, 0.0, 0.0 })
        && NearTensor(combined.m_Value->m_InertiaAtCenter, CombinedInertia), "MP01-T07 composite analytic solution");

    const std::array reversed{ right, left };
    const auto reversedResult = ComputeCompositeMassProperties(reversed, 0.0);
    const CompositePart transformPart{ { 48.0, 12.0, { 1.0, 2.0, 3.0 }, BoxInertia }, quarterTurn, { 10.0, 20.0, 30.0 } };
    const std::array single{ transformPart };
    const auto transformed = ComputeCompositeMassProperties(single, 0.0);
    auto translatedPair = pair;
    translatedPair[0].m_Translation = { 100.0, 200.0, -300.0 };
    translatedPair[1].m_Translation = { 104.0, 200.0, -300.0 };
    const auto translated = ComputeCompositeMassProperties(translatedPair, 0.0);
    check(reversedResult.m_Value && NearVector(reversedResult.m_Value->m_CenterOfMass, { 3.0, 0.0, 0.0 })
        && NearTensor(reversedResult.m_Value->m_InertiaAtCenter, CombinedInertia)
        && transformed.m_Value && NearVector(transformed.m_Value->m_CenterOfMass, { 8.0, 21.0, 33.0 })
        && NearTensor(transformed.m_Value->m_InertiaAtCenter, { 40.0, 52.0, 20.0 })
        && translated.m_Value && NearVector(translated.m_Value->m_CenterOfMass, { 103.0, 200.0, -300.0 })
        && NearTensor(translated.m_Value->m_InertiaAtCenter, CombinedInertia), "MP01-T08 transforms and order");

    const double infinity = std::numeric_limits<double>::infinity();
    const double nan = std::numeric_limits<double>::quiet_NaN();
    Rotation3 reflection;
    reflection.m_Rows[0][0] = -1.0;
    Rotation3 scaledRotation;
    scaledRotation.m_Rows[1][1] = 1.001;
    Rotation3 nonFiniteRotation;
    nonFiniteRotation.m_Rows[2][2] = nan;
    auto invalidPart = pair;
    invalidPart[1].m_Properties.m_InertiaAtCenter = { 1.0, 1.0, 3.0 };
    check(Unavailable(ComputeBoxMassProperties({ 1.0, 0.0, 1.0 }, UnitMass), Validity::InvalidInput)
        && Unavailable(ComputeSphereMassProperties(-1.0, UnitMass), Validity::InvalidInput)
        && Unavailable(ComputeCapsuleMassProperties(1.0, -1.0, UnitMass), Validity::InvalidInput)
        && Unavailable(ComputeSphereMassProperties(1.0, { MassInputKind::Mass, 0.0 }), Validity::InvalidInput)
        && Unavailable(ComputeSphereMassProperties(1.0, { MassInputKind::Density, -1.0 }), Validity::InvalidInput)
        && Unavailable(ComputeSphereMassProperties(1.0, { static_cast<MassInputKind>(99), 1.0 }), Validity::InvalidInput)
        && Unavailable(ComputeSphereMassProperties(1.0, { MassInputKind::Mass, infinity }), Validity::NonFinite)
        && Unavailable(ComputeCapsuleMassProperties(1.0, nan, UnitMass), Validity::NonFinite)
        && Unavailable(ComputeBoxMassProperties({ infinity, 1.0, 1.0 }, UnitMass), Validity::NonFinite),
        "MP01-T09 primitive invalid inputs");
    check(Unavailable(RotateInertia(BoxInertia, reflection, RotationTolerance), Validity::InvalidInput)
        && Unavailable(RotateInertia(BoxInertia, scaledRotation, 1.0), Validity::InvalidInput)
        && Unavailable(RotateInertia(BoxInertia, scaledRotation, RotationTolerance), Validity::InvalidInput)
        && Unavailable(RotateInertia(BoxInertia, nonFiniteRotation, RotationTolerance), Validity::NonFinite)
        && Unavailable(RotateInertia(BoxInertia, {}, infinity), Validity::NonFinite)
        && Unavailable(ShiftInertiaFromCenter(BoxInertia, 0.0, {}), Validity::InvalidInput)
        && Unavailable(ComputeCompositeMassProperties({}, RotationTolerance), Validity::InvalidInput)
        && Unavailable(ComputeCompositeMassProperties(invalidPart, RotationTolerance), Validity::InvalidInput)
        && ValidateInertiaTensor({ 1.0, 1.0, 1.0, 2.0 }) == Validity::InvalidInput,
        "MP01-T09 tensor, rotation and composite invalid inputs");

    const double max = std::numeric_limits<double>::max();
    const auto tiny = ComputeSphereMassProperties(1e-60, { MassInputKind::Density, 1.0 });
    auto farPair = pair;
    farPair[0].m_Translation.m_X = 1e150;
    farPair[1].m_Translation.m_X = 1e150;
    farPair[1].m_Properties.m_CenterOfMass.m_X = 4.0;
    const auto far = ComputeCompositeMassProperties(farPair, 0.0);
    auto overflowingPair = pair;
    overflowingPair[0].m_Translation.m_X = -max;
    overflowingPair[1].m_Translation.m_X = max;
    check(Unavailable(ComputeSphereMassProperties(max, UnitMass), Validity::ArithmeticOverflow)
        && Unavailable(ComputeSphereMassProperties(1e-120, UnitMass), Validity::ArithmeticOverflow)
        && Unavailable(ComputeSphereMassProperties(1.0, { MassInputKind::Density, max }), Validity::ArithmeticOverflow)
        && Unavailable(ShiftInertiaFromCenter(BoxInertia, 2.0, { max, 0.0, 0.0 }), Validity::ArithmeticOverflow)
        && Unavailable(ComputeCompositeMassProperties(overflowingPair, 0.0), Validity::ArithmeticOverflow)
        && tiny.m_Value && tiny.m_Value->m_Volume > 0.0 && tiny.m_Value->m_Mass > 0.0
        && tiny.m_Value->m_InertiaAtCenter.m_XX > 0.0
        && far.m_Value && far.m_Value->m_CenterOfMass.m_X == 1e150
        && NearTensor(far.m_Value->m_InertiaAtCenter, CombinedInertia), "MP01-T10 numerical range");

    if (failures == 0)
    {
        std::cout << "Mass Properties self-tests passed (MP01-T01 through MP01-T10).\n";
    }
    return failures == 0;
}
}
