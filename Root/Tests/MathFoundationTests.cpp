#include "Raven/Math/MathMatrix.h"
#include "Raven/Math/MathQuatanion.h"
#include "Raven/Math/MathVector.h"
#include "Raven/Math/AutomaticDifferentiation/Dual.h"
#include "Raven/Math/AutomaticDifferentiation/HyperDual.h"
#include "Raven/Math/Deterministic/FixedPoint.h"

#include <cmath>
#include <cstddef>
#include <iostream>
#include <limits>
#include <type_traits>

namespace
{
using namespace Raven::math;

template<class T, std::size_t Count>
constexpr bool HasFloatLayout =
    std::is_standard_layout_v<T> && std::is_trivially_copyable_v<T> &&
    sizeof(T) == Count * sizeof(float) && alignof(T) == alignof(float);

static_assert(HasFloatLayout<Vec2, 2>);
static_assert(HasFloatLayout<Vec3, 3>);
static_assert(HasFloatLayout<Vec4, 4>);
static_assert(HasFloatLayout<Mat3, 9>);
static_assert(HasFloatLayout<Mat4, 16>);
static_assert(HasFloatLayout<Quat, 4>);
static_assert(offsetof(Vec2, x) == 0 && offsetof(Vec2, y) == sizeof(float));
static_assert(offsetof(Vec3, x) == 0 && offsetof(Vec3, y) == sizeof(float));
static_assert(offsetof(Vec3, z) == 2 * sizeof(float));
static_assert(offsetof(Vec4, x) == 0 && offsetof(Vec4, y) == sizeof(float));
static_assert(offsetof(Vec4, z) == 2 * sizeof(float) && offsetof(Vec4, w) == 3 * sizeof(float));
static_assert(offsetof(Quat, x) == 0 && offsetof(Quat, y) == sizeof(float));
static_assert(offsetof(Quat, z) == 2 * sizeof(float) && offsetof(Quat, w) == 3 * sizeof(float));
static_assert(offsetof(Mat3, m) == 0 && offsetof(Mat4, m) == 0);

template<class T>
concept CanNormalize = requires(T value) { value.Normalized(); };

template<class T>
concept HasInverse = requires(T value) { value.Inverse(); };

template<std::size_t N>
concept HasVector = requires { typename Vector<float, N>; };

static_assert(HasVector<0> == false);
static_assert(CanNormalize<Vector<int, 3>> == false);
static_assert(HasInverse<Matrix<double, 2, 3>> == false);
static_assert(Vector<int, 5>::Dot({1, 2, 3, 4, 5}, {1, 1, 1, 1, 1}) == 15);
static_assert(Vector<long double, 1>{1.25L}[0] == 1.25L);
static_assert(Vec3({2, 3}, 4) == Vec3(2, 3, 4));
static_assert(DVec2::Perpendicular({2, 3}) == DVec2{-3, 2});
static_assert(FromDense(ToDense(DVec3{0.125, 2, 3})) == DVec3{0.125, 2, 3});

constexpr Matrix<int, 2, 3> Rectangular{1, 2, 3, 4, 5, 6};
constexpr Vec3 SceneOrigin{50.0f, 4.0f, 50.0f};
constexpr Vec3 SceneOffset = SceneOrigin + Vec3{-0.5f, 0.0f, -0.5f};
static_assert(SceneOffset.x == 49.5f && SceneOffset[2] == 49.5f);
constexpr auto RectangularProduct = Rectangular * Rectangular.Transposed();
static_assert(RectangularProduct.m[0][1] == 32 && RectangularProduct.m[1][1] == 77);
static_assert(Rectangular * Vector<int, 3>{1, 0, 1} == Vector<int, 2>{4, 10});
static_assert(OuterProduct(DVec2{2, 3}, DVec3{4, 5, 6}).m[1][2] == 18);
static_assert(HadamardProduct(Rectangular, Rectangular).m[1][2] == 36);
static_assert(FromDense(ToDense(Matrix<double, 2, 3>{1, 2, 3, 4, 5, 6})).m[1][2] == 6);

constexpr Vector<Dual<double>, 2> DualInput{Dual<double>{2, 1}, Dual<double>{3, 0}};
constexpr Vector<HyperDual<double>, 2> HyperDualInput{HyperDual<double>{2, 1, 1, 0}, HyperDual<double>{3}};
static_assert(DualInput.LengthSq().m_Derivative == 4);
static_assert(HyperDualInput.LengthSq().m_E1E2 == 2);
static_assert(Matrix<Fixed16_16, 2>::Identity().m[0][0] == Fixed16_16::FromInt(1));
static_assert(Vector<Fixed16_16, 2>{Fixed16_16::FromInt(2)}.LengthSq() == Fixed16_16::FromInt(8));

bool Check(bool passes, const char* pDescription)
{
    if (passes == false)
    {
        std::cerr << pDescription << '\n';
    }
    return passes;
}
}

int main()
{
    using namespace Raven::math;
    bool passes = true;

    Vec3 vector{2.0f, 3.0f, 4.0f};
    vector[1] = 7.0f;
    passes &= Check(vector.y == 7.0f && vector[2] == 4.0f, "Vector indexing");
    passes &= Check(Vec3::Cross({1, 0, 0}, {0, 1, 0}) == Vec3{0, 0, 1}, "Cross product");
    passes &= Check(Vec3{}.Normalized() == Vec3{}, "Zero vector normalization");

    const Mat4 matrix = Mat4::Translation({1, 2, 3}) * Mat4::Scaling({2, 3, 4});
    passes &= Check(matrix.m[0][3] == 1.0f && matrix.m[3][0] == 0.0f, "Matrix storage order");
    passes &= Check(matrix * Vec4{1, 1, 1, 1} == Vec4{3, 5, 7, 1}, "Column vector convention");

    const Quat identity = Quat{0, 0, 0, 0}.Normalized();
    passes &= Check(identity.x == 0 && identity.y == 0 && identity.z == 0 && identity.w == 1,
                    "Zero quaternion normalization");
    const Quat rotation = Quat::FromAxisAngle({0, 0, 1}, Pi * 0.5f);
    const Vec3 rotated = rotation.Rotate({1, 0, 0});
    passes &= Check(std::abs(rotated.x) < 1e-6f && std::abs(rotated.y - 1.0f) < 1e-6f &&
                    std::abs(rotated.z) < 1e-6f, "Quaternion axis-angle convention");

    const DMat2 invertible{4, 2, 0, 8};
    const auto inverse = invertible.Inverse();
    passes &= Check(inverse.has_value() && (invertible * *inverse).Trace() == 2.0 &&
                    invertible.Determinant() == 32.0, "Double matrix inverse and determinant");
    passes &= Check(DMat2{1, 2, 2, 4}.Inverse().has_value() == false, "Singular matrix rejected");
    const double infinity = std::numeric_limits<double>::infinity();
    passes &= Check(DMat2{infinity, 0, 0, 1}.Inverse().has_value() == false, "Non-finite matrix rejected");

    const DQuat doubleRotation = DQuat::FromAxisAngle({0, 0, 1}, std::acos(0.0));
    const DVec3 doubleRotated = doubleRotation.Rotate({1, 0, 0});
    passes &= Check(std::abs(doubleRotated.x) < 1e-14 && std::abs(doubleRotated.y - 1.0) < 1e-14,
                    "Double quaternion rotation");
    return passes ? 0 : 1;
}
