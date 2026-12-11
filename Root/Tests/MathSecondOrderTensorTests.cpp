// Geometry / Tensor ロードマップ T2（T06–T10 二階 Tensor）のテストです。
// ヘッダーのみで構成されるため、追加でリンクするソースはありません。
#include "Raven/Math/Tensor/TensorDecomposition.h"
#include "Raven/Math/Tensor/TensorInvariants.h"
#include "Raven/Math/Tensor/TensorTransform.h"
#include "Raven/Math/Tensor/TensorContraction.h"
#include "Raven/Math/AutomaticDifferentiation/Dual.h"
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <limits>
#include <random>
using namespace Raven::math;
using namespace Raven::math::tensor;

namespace
{
int g_FailureCount = 0;

// 条件が偽なら名前を出力して失敗数を数えます。全項目を実行してから終了コードで報告します。
void Check(bool condition, const char* name)
{
    if (condition == false)
    {
        std::printf("FAILED: %s\n", name);
        ++g_FailureCount;
    }
}

bool Near(double a, double b, double tolerance)
{
    return std::abs(a - b) <= tolerance * std::max(1.0, std::max(std::abs(a), std::abs(b)));
}

template<std::size_t N>
bool Near(const Matrix<double, N>& a, const Matrix<double, N>& b, double tolerance)
{
    for (std::size_t i = 0; i < N; ++i)
    {
        for (std::size_t j = 0; j < N; ++j)
        {
            if (Near(a[i][j], b[i][j], tolerance) == false)
            {
                return false;
            }
        }
    }
    return true;
}

template<std::size_t N>
bool Equal(const Matrix<double, N>& a, const Matrix<double, N>& b)
{
    return ToTensor(a) == ToTensor(b);
}

template<std::size_t N>
Matrix<double, N> RandomMatrix(std::mt19937_64& random, double scale = 2.0)
{
    std::uniform_real_distribution<double> uniform(-scale, scale);
    Matrix<double, N> result{};
    for (std::size_t i = 0; i < N; ++i)
    {
        for (std::size_t j = 0; j < N; ++j)
        {
            result[i][j] = uniform(random);
        }
    }
    return result;
}

// 一様ランダムな回転行列（det = +1）です。正規分布の 4 成分を正規化した四元数から作ります。
DMat3 RandomRotation(std::mt19937_64& random)
{
    std::normal_distribution<double> normal;
    std::array<double, 4> quaternion{normal(random), normal(random), normal(random), normal(random)};
    double length = 0;
    for (const double value : quaternion)
    {
        length += value * value;
    }
    length = std::sqrt(length);
    const double w = quaternion[0] / length;
    const double x = quaternion[1] / length;
    const double y = quaternion[2] / length;
    const double z = quaternion[3] / length;
    return DMat3{
        1 - 2 * (y * y + z * z), 2 * (x * y - w * z), 2 * (x * z + w * y),
        2 * (x * y + w * z), 1 - 2 * (x * x + z * z), 2 * (y * z - w * x),
        2 * (x * z - w * y), 2 * (y * z + w * x), 1 - 2 * (x * x + y * y)};
}

DMat3 Diagonal(double a, double b, double c)
{
    return DMat3{a, 0, 0, 0, b, 0, 0, 0, c};
}

// T06: 対称・反対称分解
void TestSymmetricSkew()
{
    std::mt19937_64 random(0x7206);
    bool isValid = true;
    for (int trial = 0; trial < 200; ++trial)
    {
        const DMat3 a = RandomMatrix<3>(random);
        const auto parts = DecomposeSymmetricSkew(a);
        isValid = isValid && Equal(parts.m_Symmetric, Symmetric(a)) && Equal(parts.m_Skew, Skew(a));
        isValid = isValid && Near(parts.m_Symmetric + parts.m_Skew, a, 1e-15);
        isValid = isValid && Equal(parts.m_Symmetric, parts.m_Symmetric.Transposed());
        isValid = isValid && Equal(parts.m_Skew.Transposed(), parts.m_Skew * -1.0);
        isValid = isValid && std::abs(FrobeniusInner(parts.m_Symmetric, parts.m_Skew)) <= 1e-15 * FrobeniusNorm(a) * FrobeniusNorm(a);
        isValid = isValid && IsSymmetric(parts.m_Symmetric) && IsSkew(parts.m_Skew);
        isValid = isValid && Equal(Symmetric(parts.m_Symmetric), parts.m_Symmetric) && Equal(Skew(parts.m_Skew), parts.m_Skew);
        // ‖A‖² = ‖sym‖² + ‖skew‖²（Frobenius 直交性からのピタゴラスの関係）
        isValid = isValid && Near(FrobeniusInner(a, a), FrobeniusInner(parts.m_Symmetric, parts.m_Symmetric) + FrobeniusInner(parts.m_Skew, parts.m_Skew), 1e-14);
    }
    Check(isValid, "sym + skew reconstruction, symmetry, Frobenius orthogonality (random)");

    const DMat3 known{1, 2, 3, 4, 5, 6, 7, 8, 9};
    Check(Equal(Symmetric(known), DMat3{1, 3, 5, 3, 5, 7, 5, 7, 9}) && Equal(Skew(known), DMat3{0, -1, -2, 1, 0, -1, 2, 1, 0}), "Known sym / skew");
    Check(IsSymmetric(known) == false && IsSkew(known) == false && IsSymmetric(DMat3{}) && IsSkew(DMat3{}), "IsSymmetric / IsSkew");
    Check(IsSymmetric(DMat3{1, 2 + 1e-15, 0, 2, 1, 0, 0, 0, 1}) && IsSymmetric(DMat3{1, 2 + 1e-12, 0, 2, 1, 0, 0, 0, 1}) == false, "IsSymmetric tolerance");
    Check(IsSkew(DMat3{1e-20, 0, 0, 0, 0, 0, 0, 0, 0}, 0.0) == false && IsSkew(DMat3{0, 1, 0, -1, 0, 0, 0, 0, 0}, 0.0), "IsSkew diagonal");
    const double nan = std::numeric_limits<double>::quiet_NaN();
    Check(IsSymmetric(DMat3{nan, 0, 0, 0, 1, 0, 0, 0, 1}) == false && IsSkew(DMat3{0, nan, 0, 0, 0, 0, 0, 0, 0}) == false, "Non-finite is neither symmetric nor skew");

    const Mat2 floatMatrix{1, 4, 2, 3};
    Check(Symmetric(floatMatrix)[0][1] == 3.0f && Skew(floatMatrix)[1][0] == -1.0f && IsSymmetric(Symmetric(floatMatrix)), "float 2x2");
}

// T07: 体積・偏差分解
void TestSphericalDeviatoric()
{
    std::mt19937_64 random(0x7207);
    bool isValid = true;
    for (int trial = 0; trial < 200; ++trial)
    {
        const DMat3 a = RandomMatrix<3>(random);
        const auto parts = DecomposeSphericalDeviatoric(a);
        isValid = isValid && Equal(parts.m_Deviatoric, Deviatoric(a)) && Equal(parts.m_Spherical, Spherical(a));
        isValid = isValid && Near(parts.m_Spherical + parts.m_Deviatoric, a, 1e-15);
        isValid = isValid && std::abs(parts.m_Deviatoric.Trace()) <= 1e-15 * FrobeniusNorm(a);
        isValid = isValid && Near(parts.m_Spherical.Trace(), a.Trace(), 1e-15);
        isValid = isValid && std::abs(FrobeniusInner(parts.m_Spherical, parts.m_Deviatoric)) <= 1e-15 * FrobeniusNorm(a) * FrobeniusNorm(a);
        isValid = isValid && Near(Deviatoric(parts.m_Deviatoric), parts.m_Deviatoric, 1e-15);
    }
    Check(isValid, "sph + dev reconstruction, tr(dev) = 0, orthogonality (random)");

    // 等方 Tensor（スカラー倍の単位行列）の偏差部分はゼロです。
    const DMat3 isotropic = DMat3::Identity() * 2.5;
    Check(Equal(Deviatoric(isotropic), DMat3{}) && Equal(Spherical(isotropic), isotropic), "Isotropic tensor has zero deviator");
    Check(Equal(Spherical(DMat3{3, 1, 2, 0, 6, 0, 0, 0, 9}), Diagonal(6, 6, 6)) && Equal(Deviatoric(DMat3{3, 1, 2, 0, 6, 0, 0, 0, 9}), DMat3{-3, 1, 2, 0, 0, 0, 0, 0, 3}), "Known sph / dev");
    const Matrix<double, 2> twoDimensional{1, 5, 7, 3};
    Check(ToTensor(Spherical(twoDimensional)) == ToTensor(Matrix<double, 2>{2, 0, 0, 2}) && Deviatoric(twoDimensional).Trace() == 0.0, "2D uses tr(A) I / 2");
}

// T08: 不変量
void TestInvariants()
{
    std::mt19937_64 random(0x7208);

    // 対角行列 diag(a, b, c): I1 = a + b + c、I2 = ab + bc + ca、I3 = abc。
    const auto known = PrincipalInvariants(Diagonal(2, 3, 5));
    Check(known.m_First == 10 && known.m_Second == 31 && known.m_Third == 30, "Diagonal invariants");
    const Matrix<int, 3> integerMatrix{1, 2, 3, 4, 5, 6, 7, 8, 10};
    Check(FirstInvariant(integerMatrix) == 16 && SecondInvariant(integerMatrix) == (16 * 16 - (integerMatrix * integerMatrix).Trace()) / 2 && ThirdInvariant(integerMatrix) == -3, "Integer invariants match ((trA)^2 - tr(A^2)) / 2 and det");
    Check(SecondInvariant(Matrix<double, 2>{1, 2, 3, 4}) == -2.0, "2D I2 = det");

    bool isRotationInvariant = true;
    bool isScaling = true;
    bool isCharacteristic = true;
    for (int trial = 0; trial < 200; ++trial)
    {
        const DMat3 a = RandomMatrix<3>(random);
        const DMat3 q = RandomRotation(random);
        const auto original = PrincipalInvariants(a);
        const auto rotated = PrincipalInvariants(RotateTensor(q, a));
        isRotationInvariant = isRotationInvariant && Near(original.m_First, rotated.m_First, 1e-13) && Near(original.m_Second, rotated.m_Second, 1e-13) && Near(original.m_Third, rotated.m_Third, 1e-13);
        isRotationInvariant = isRotationInvariant && Near(J2(a), J2(RotateTensor(q, a)), 1e-13) && Near(J3(a), J3(RotateTensor(q, a)), 1e-13);
        const double s = std::uniform_real_distribution<double>(-3.0, 3.0)(random);
        const auto scaled = PrincipalInvariants(a * s);
        isScaling = isScaling && Near(scaled.m_First, s * original.m_First, 1e-13) && Near(scaled.m_Second, s * s * original.m_Second, 1e-13) && Near(scaled.m_Third, s * s * s * original.m_Third, 1e-13);
        isScaling = isScaling && Near(J2(a * s), s * s * J2(a), 1e-13) && Near(J3(a * s), s * s * s * J3(a), 1e-13);
        isCharacteristic = isCharacteristic && Near(original.m_Third, a.Determinant(), 1e-13);
        // 偏差・球成分との関係: 対称 A では J2 = −I2(dev)、J2 は球成分を加えても変わりません。
        const DMat3 symmetric = Symmetric(a);
        isCharacteristic = isCharacteristic && Near(J2(symmetric), -SecondInvariant(Deviatoric(symmetric)), 1e-13);
        isCharacteristic = isCharacteristic && Near(J2(a + DMat3::Identity() * 4.0), J2(a), 1e-13) && Near(J3(a + DMat3::Identity() * 4.0), J3(a), 1e-12);
        // Cayley–Hamilton: A³ − I1 A² + I2 A − I3 I = 0。
        const DMat3 square = a * a;
        const DMat3 residual = square * a - square * original.m_First + a * original.m_Second - DMat3::Identity() * original.m_Third;
        isCharacteristic = isCharacteristic && FrobeniusNorm(residual) <= 1e-13 * std::max(1.0, FrobeniusNorm(square * a));
    }
    Check(isRotationInvariant, "Invariants and J2 / J3 are rotation invariant");
    Check(isScaling, "Invariants scale as s, s^2, s^3");
    Check(isCharacteristic, "I3 = det, J2 = -I2(dev), Cayley-Hamilton");

    // 既知値: 単軸 diag(σ, 0, 0) では J2 = σ²/3、J3 = 2σ³/27。
    Check(Near(J2(Diagonal(3, 0, 0)), 3.0, 1e-15) && Near(J3(Diagonal(3, 0, 0)), 2.0, 1e-15), "Uniaxial J2 / J3");

    // Dual で微分: d/dt I3(A + tB) at t = 0 は tr(adj(A) B)。A = diag(2, 3, 5)、B = I なら 3·5 + 2·5 + 2·3 = 31。
    Matrix<Dual<double>, 3> dualMatrix{};
    const DMat3 base = Diagonal(2, 3, 5);
    for (std::size_t i = 0; i < 3; ++i)
    {
        for (std::size_t j = 0; j < 3; ++j)
        {
            dualMatrix[i][j] = Dual<double>(base[i][j], i == j ? 1.0 : 0.0);
        }
    }
    const Dual<double> determinant = ThirdInvariant(dualMatrix);
    const Dual<double> j2 = J2(dualMatrix);
    Check(determinant.m_Value == 30.0 && determinant.m_Derivative == 31.0 && j2.m_Derivative == 0.0, "Dual derivative of I3 and J2 (J2 ignores spherical part)");
}

// T09: 主値・主方向
void TestPrincipalValues()
{
    std::mt19937_64 random(0x7209);

    bool isValid = true;
    double worstResidual = 0;
    for (int trial = 0; trial < 500; ++trial)
    {
        const DMat3 a = Symmetric(RandomMatrix<3>(random));
        const auto principal = PrincipalValues(a);
        if (principal.has_value() == false)
        {
            isValid = false;
            continue;
        }
        const DMat3& v = principal->m_Directions;
        const DMat3 lambda = Diagonal(principal->m_Values[0], principal->m_Values[1], principal->m_Values[2]);
        isValid = isValid && principal->m_Values[0] <= principal->m_Values[1] && principal->m_Values[1] <= principal->m_Values[2];
        isValid = isValid && Near(v * lambda * v.Transposed(), a, 1e-13) && IsOrthogonal(v, 1e-13) && v.Determinant() > 0;
        for (std::size_t k = 0; k < 3; ++k)
        {
            const DVec3 direction = v.Column(k);
            const double residual = (a * direction - direction * principal->m_Values[k]).Length() / std::max(1.0, FrobeniusNorm(a));
            worstResidual = std::max(worstResidual, residual);
        }
        isValid = isValid && Near(principal->m_Values[0] + principal->m_Values[1] + principal->m_Values[2], a.Trace(), 1e-13);
    }
    Check(isValid && worstResidual <= 1e-14, "Reconstruction V Λ Vᵀ, orthogonality, right-handed, residual (random symmetric)");

    // 重複固有値: 回転した diag(1, 1, 2) は第 0・1 主方向が非一意、diag(4, 4, 4) は全方向が非一意です。
    bool isRepeated = true;
    for (int trial = 0; trial < 200; ++trial)
    {
        const DMat3 q = RandomRotation(random);
        const auto doubleRoot = PrincipalValues(Symmetric(RotateTensor(q, Diagonal(1, 1, 2))));
        isRepeated = isRepeated && doubleRoot.has_value();
        if (doubleRoot.has_value())
        {
            isRepeated = isRepeated && doubleRoot->m_IsDirectionUnique == std::array<bool, 3>{false, false, true};
            // 一意な方向は ±(Q の第 2 列) です。
            isRepeated = isRepeated && Near(std::abs(DVec3::Dot(doubleRoot->m_Directions.Column(2), q.Column(2))), 1.0, 1e-13);
            isRepeated = isRepeated && Near(doubleRoot->m_Values[0], 1.0, 1e-14) && Near(doubleRoot->m_Values[1], 1.0, 1e-14) && Near(doubleRoot->m_Values[2], 2.0, 1e-14);
        }
        const auto tripleRoot = PrincipalValues(Symmetric(RotateTensor(q, Diagonal(4, 4, 4))));
        isRepeated = isRepeated && tripleRoot.has_value() && tripleRoot->m_IsDirectionUnique == std::array<bool, 3>{false, false, false};
        const auto distinct = PrincipalValues(Symmetric(RotateTensor(q, Diagonal(-1, 1, 2))));
        isRepeated = isRepeated && distinct.has_value() && distinct->m_IsDirectionUnique == std::array<bool, 3>{true, true, true};
    }
    Check(isRepeated, "Repeated eigenvalues flag non-unique directions");

    // ほぼ重複: 差 1e-15（許容値 64ε·max|λ| ≈ 2.8e-14 以下）は非一意、差 1e-12 は一意と判定し、主値自体は精度内で求まります。
    const auto nearlyRepeated = PrincipalValues(Diagonal(1.0, 1.0 + 1e-15, 3.0));
    const auto separated = PrincipalValues(Diagonal(1.0, 1.0 + 1e-12, 3.0));
    Check(nearlyRepeated.has_value() && nearlyRepeated->m_IsDirectionUnique == std::array<bool, 3>{false, false, true}, "Nearly repeated (1e-15) is non-unique");
    Check(separated.has_value() && separated->m_IsDirectionUnique == std::array<bool, 3>{true, true, true} && Near(separated->m_Values[1] - separated->m_Values[0], 1e-12, 1e-3), "Separated (1e-12) is unique");
    const auto strict = PrincipalValues(Diagonal(1.0, 1.0 + 1e-15, 3.0), 0.0);
    Check(strict.has_value() && strict->m_IsDirectionUnique == std::array<bool, 3>{true, true, true}, "Zero separation tolerance");

    // 失敗ケース: 非対称・非有限・負の許容値。零行列は成功し、全方向が非一意です。
    Check(PrincipalValues(DMat3{1, 2, 0, 2.0000001, 1, 0, 0, 0, 1}).has_value() == false, "Non-symmetric input is rejected");
    Check(PrincipalValues(DMat3{std::numeric_limits<double>::infinity(), 0, 0, 0, 1, 0, 0, 0, 1}).has_value() == false, "Non-finite input is rejected");
    Check(PrincipalValues(Diagonal(1, 2, 3), -1.0).has_value() == false, "Negative separation tolerance is rejected");
    const auto zero = PrincipalValues(DMat3{});
    Check(zero.has_value() && zero->m_IsDirectionUnique == std::array<bool, 3>{false, false, false} && IsOrthogonal(zero->m_Directions), "Zero matrix");

    // float と 2 次元。
    const auto floatPrincipal = PrincipalValues(Mat3{2, 1, 0, 1, 2, 0, 0, 0, 5});
    Check(floatPrincipal.has_value() && std::abs(floatPrincipal->m_Values[0] - 1.0f) <= 1e-6f && std::abs(floatPrincipal->m_Values[1] - 3.0f) <= 1e-6f && floatPrincipal->m_Values[2] == 5.0f, "float principal values");
    const auto twoDimensional = PrincipalValues(Matrix<double, 2>{0, 1, 1, 0});
    Check(twoDimensional.has_value() && Near(twoDimensional->m_Values[0], -1.0, 1e-15) && Near(twoDimensional->m_Values[1], 1.0, 1e-15), "2D principal values");
}

// T10: 座標変換
void TestCoordinateTransformation()
{
    std::mt19937_64 random(0x7210);

    bool isRoundTrip = true;
    bool isConsistent = true;
    for (int trial = 0; trial < 100; ++trial)
    {
        const DMat3 q = RandomRotation(random);
        const DMat3 a = RandomMatrix<3>(random);
        const DVec3 v{std::normal_distribution<double>()(random), std::normal_distribution<double>()(random), std::normal_distribution<double>()(random)};
        isRoundTrip = isRoundTrip && IsOrthogonal(q, 1e-14);
        isRoundTrip = isRoundTrip && Near(InverseRotateTensor(q, RotateTensor(q, a)), a, 1e-14) && Near(RotateTensor(q, InverseRotateTensor(q, a)), a, 1e-14);
        // (A′ v′) = Q (A v)：能動回転の定義どおり、ベクトルの回転と整合します。
        isConsistent = isConsistent && (RotateTensor(q, a) * (q * v) - q * (a * v)).Length() <= 1e-13 * std::max(1.0, (a * v).Length());
        // 二重縮約・Frobenius 内積・Trace は回転で保存されます。
        const DMat3 b = RandomMatrix<3>(random);
        isConsistent = isConsistent && Near(FrobeniusInner(RotateTensor(q, a), RotateTensor(q, b)), FrobeniusInner(a, b), 1e-13);
        isConsistent = isConsistent && Near(RotateTensor(q, a).Trace(), a.Trace(), 1e-13);
        isConsistent = isConsistent && Near(RotateTensor(q, Symmetric(a)), Symmetric(RotateTensor(q, a)), 1e-14) && Near(RotateTensor(q, Deviatoric(a)), Deviatoric(RotateTensor(q, a)), 1e-14);
    }
    Check(isRoundTrip, "Rotate / inverse rotate round trip");
    Check(isConsistent, "Rotation is consistent with vectors, inner product, trace, sym and dev");

    // 四階: 明示的な 4 重和との一致、C′:(Q X Qᵀ) = Q (C:X) Qᵀ、往復。
    const DMat3 q = RandomRotation(random);
    Tensor4<double> c;
    std::uniform_real_distribution<double> uniform(-1.0, 1.0);
    for (double& value : c.m_Values)
    {
        value = uniform(random);
    }
    const auto rotated = RotateTensor(q, c);
    bool isExplicit = true;
    for (std::size_t linear = 0; linear < rotated.Size; ++linear)
    {
        const auto index = rotated.MultiIndex(linear);
        double sum = 0;
        for (std::size_t p = 0; p < 3; ++p)
        {
            for (std::size_t qq = 0; qq < 3; ++qq)
            {
                for (std::size_t r = 0; r < 3; ++r)
                {
                    for (std::size_t s = 0; s < 3; ++s)
                    {
                        sum += q[index[0]][p] * q[index[1]][qq] * q[index[2]][r] * q[index[3]][s] * c(p, qq, r, s);
                    }
                }
            }
        }
        isExplicit = isExplicit && Near(rotated.m_Values[linear], sum, 1e-13);
    }
    Check(isExplicit, "Fourth-order rotation matches explicit sum");
    const DMat3 x = RandomMatrix<3>(random);
    Check(Near(DoubleContract(rotated, RotateTensor(q, x)), RotateTensor(q, DoubleContract(c, x)), 1e-13), "C':(Q X Q^T) = Q (C:X) Q^T");
    const auto roundTrip = InverseRotateTensor(q, rotated);
    bool isFourthRoundTrip = true;
    for (std::size_t linear = 0; linear < c.Size; ++linear)
    {
        isFourthRoundTrip = isFourthRoundTrip && Near(roundTrip.m_Values[linear], c.m_Values[linear], 1e-14);
    }
    Check(isFourthRoundTrip, "Fourth-order rotate / inverse rotate round trip");

    // 等方 Tensor（λδijδkl + μ(δikδjl + δilδjk)）は任意の回転で不変です。
    Tensor4<double> isotropic;
    for (std::size_t linear = 0; linear < isotropic.Size; ++linear)
    {
        const auto index = isotropic.MultiIndex(linear);
        const auto delta = [](std::size_t a, std::size_t b)
        {
            return a == b ? 1.0 : 0.0;
        };
        isotropic.m_Values[linear] = 2.0 * delta(index[0], index[1]) * delta(index[2], index[3]) + 0.5 * (delta(index[0], index[2]) * delta(index[1], index[3]) + delta(index[0], index[3]) * delta(index[1], index[2]));
    }
    const auto rotatedIsotropic = RotateTensor(q, isotropic);
    bool isIsotropic = true;
    for (std::size_t linear = 0; linear < isotropic.Size; ++linear)
    {
        isIsotropic = isIsotropic && std::abs(rotatedIsotropic.m_Values[linear] - isotropic.m_Values[linear]) <= 1e-14;
    }
    Check(isIsotropic, "Isotropic fourth-order tensor is rotation invariant");

    // 主値分解との整合: 対称 A の主方向 V で受動変換すると対角行列になります。
    const DMat3 symmetric = Symmetric(RandomMatrix<3>(random));
    const auto principal = PrincipalValues(symmetric);
    Check(principal.has_value() && Near(InverseRotateTensor(principal->m_Directions, symmetric), Diagonal(principal->m_Values[0], principal->m_Values[1], principal->m_Values[2]), 1e-13), "Passive transform by principal directions diagonalizes");

    // IsOrthogonal: 鏡映は直交、スケーリング・非有限は非直交。
    Check(IsOrthogonal(Diagonal(1, -1, 1)) && IsOrthogonal(Diagonal(1, 1, 1.001)) == false && IsOrthogonal(Diagonal(1, std::numeric_limits<double>::quiet_NaN(), 1)) == false, "IsOrthogonal");

    // Dual 成分の回転（回転角に関する微分ではなく、成分の微分が線形に運ばれることの確認）。
    Matrix<Dual<double>, 2> dualTensor{};
    dualTensor[0][0] = Dual<double>(1.0, 1.0);
    const Matrix<Dual<double>, 2> dualRotation{Dual<double>(0.0), Dual<double>(-1.0), Dual<double>(1.0), Dual<double>(0.0)};
    const auto dualRotated = RotateTensor(dualRotation, dualTensor);
    Check(dualRotated[1][1].m_Value == 1.0 && dualRotated[1][1].m_Derivative == 1.0 && dualRotated[0][0].m_Derivative == 0.0, "Dual rotation");
}
}

int main()
{
    TestSymmetricSkew();
    TestSphericalDeviatoric();
    TestInvariants();
    TestPrincipalValues();
    TestCoordinateTransformation();
    if (g_FailureCount != 0)
    {
        std::printf("MathSecondOrderTensor tests failed: %d\n", g_FailureCount);
        return 1;
    }
    std::printf("MathSecondOrderTensor tests passed\n");
    return 0;
}
