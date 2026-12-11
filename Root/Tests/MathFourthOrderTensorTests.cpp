// Geometry / Tensor ロードマップ T3（T11–T14 四階 Tensor / FEM 基盤）のテストです。
// ヘッダーのみで構成されるため、追加でリンクするソースはありません。
#include "Raven/Math/Tensor/FourthOrderTensor.h"
#include "Raven/Math/Tensor/TensorNotation.h"
#include "Raven/Math/Tensor/TangentOperator.h"
#include "Raven/Math/Tensor/TensorAutoDiff.h"
#include "Raven/Math/Tensor/TensorContraction.h"
#include "Raven/Math/Tensor/TensorInvariants.h"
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

bool Near(const DMat3& a, const DMat3& b, double tolerance)
{
    for (std::size_t i = 0; i < 3; ++i)
    {
        for (std::size_t j = 0; j < 3; ++j)
        {
            if (Near(a[i][j], b[i][j], tolerance) == false)
            {
                return false;
            }
        }
    }
    return true;
}

template<std::size_t... Extents>
bool Near(const Tensor<double, Extents...>& a, const Tensor<double, Extents...>& b, double tolerance)
{
    for (std::size_t i = 0; i < Tensor<double, Extents...>::Size; ++i)
    {
        if (Near(a.m_Values[i], b.m_Values[i], tolerance) == false)
        {
            return false;
        }
    }
    return true;
}

template<std::size_t N>
bool Near(const DenseVector<double, N>& a, const DenseVector<double, N>& b, double tolerance)
{
    for (std::size_t i = 0; i < N; ++i)
    {
        if (Near(a[i], b[i], tolerance) == false)
        {
            return false;
        }
    }
    return true;
}

template<std::size_t N>
double Dot(const DenseVector<double, N>& a, const DenseVector<double, N>& b)
{
    double sum = 0;
    for (std::size_t i = 0; i < N; ++i)
    {
        sum += a[i] * b[i];
    }
    return sum;
}

template<std::size_t N>
DenseVector<double, N> Multiply(const DenseMatrix<double, N>& m, const DenseVector<double, N>& v)
{
    DenseVector<double, N> result{};
    for (std::size_t row = 0; row < N; ++row)
    {
        for (std::size_t column = 0; column < N; ++column)
        {
            result[row] += m[row][column] * v[column];
        }
    }
    return result;
}

DMat3 RandomMatrix(std::mt19937_64& random, double scale = 1.0)
{
    std::uniform_real_distribution<double> uniform(-scale, scale);
    DMat3 result{};
    for (std::size_t i = 0; i < 3; ++i)
    {
        for (std::size_t j = 0; j < 3; ++j)
        {
            result[i][j] = uniform(random);
        }
    }
    return result;
}

Tensor4<double> RandomFourth(std::mt19937_64& random)
{
    std::uniform_real_distribution<double> uniform(-1.0, 1.0);
    Tensor4<double> result;
    for (double& value : result.m_Values)
    {
        value = uniform(random);
    }
    return result;
}

// minor symmetry を持つランダムな四階 Tensor です（major symmetry は持ちません）。
Tensor4<double> RandomMinorSymmetric(std::mt19937_64& random)
{
    return SymmetrizeAxes<2, 3>(SymmetrizeAxes<0, 1>(RandomFourth(random)));
}

double Delta(std::size_t a, std::size_t b)
{
    return a == b ? 1.0 : 0.0;
}

// 等方弾性 Cijkl = λ δij δkl + μ (δik δjl + δil δjk) です（材料構成則のテスト用の例。実材料は Physics 側）。
Tensor4<double> IsotropicElasticity(double lambda, double mu)
{
    Tensor4<double> result;
    for (std::size_t linear = 0; linear < result.Size; ++linear)
    {
        const auto index = result.MultiIndex(linear);
        result.m_Values[linear] = lambda * Delta(index[0], index[1]) * Delta(index[2], index[3]) + mu * (Delta(index[0], index[2]) * Delta(index[1], index[3]) + Delta(index[0], index[3]) * Delta(index[1], index[2]));
    }
    return result;
}

// T11: 四階 Tensor
void TestFourthOrder()
{
    std::mt19937_64 random(0x7311);
    const auto identity = IdentityFourth<double, 3>();
    const auto transposer = TransposerFourth<double, 3>();
    const auto symmetricIdentity = SymmetricIdentityFourth<double, 3>();

    bool isAction = true;
    for (int trial = 0; trial < 100; ++trial)
    {
        const DMat3 x = RandomMatrix(random);
        isAction = isAction && ToTensor(DoubleContract(identity, x)) == ToTensor(x);
        isAction = isAction && ToTensor(DoubleContract(transposer, x)) == ToTensor(x.Transposed());
        isAction = isAction && Near(DoubleContract(symmetricIdentity, x), Symmetric(x), 1e-15);
        isAction = isAction && Near(DoubleContract(x, symmetricIdentity), Symmetric(x), 1e-15);
    }
    Check(isAction, "I:X = X, T:X = X^T, S:X = X:S = sym(X)");
    Check(DoubleContract(identity, identity) == identity && DoubleContract(transposer, transposer) == identity && DoubleContract(identity, transposer) == transposer, "I:I = I, T:T = I");
    Check(Near(DoubleContract(symmetricIdentity, symmetricIdentity), symmetricIdentity, 1e-15) && Near(symmetricIdentity, (identity + transposer) * 0.5, 1e-15), "S:S = S, S = (I + T) / 2");
    Check(IdentityFourth<int, 2>()(1, 0, 1, 0) == 1 && IdentityFourth<int, 2>()(1, 0, 0, 1) == 0 && TransposerFourth<float, 2>()(1, 0, 0, 1) == 1.0f, "Other dimensions and element types");

    // 対称性判定: I と T は major のみ、S と等方弾性は minor と major、ランダムはどちらも持ちません。
    const auto isotropic = IsotropicElasticity(1.25, 0.75);
    Check(HasMajorSymmetry(identity) && HasMinorSymmetry(identity) == false, "Identity: major only");
    Check(HasMajorSymmetry(transposer) && HasMinorSymmetry(transposer) == false, "Transposer: major only");
    Check(HasMajorSymmetry(symmetricIdentity) && HasMinorSymmetry(symmetricIdentity), "Symmetric identity: minor and major");
    Check(HasMajorSymmetry(isotropic) && HasMinorSymmetry(isotropic), "Isotropic elasticity: minor and major");
    const auto randomFourth = RandomFourth(random);
    const auto minorOnly = RandomMinorSymmetric(random);
    Check(HasMajorSymmetry(randomFourth) == false && HasMinorSymmetry(randomFourth) == false, "Random: neither");
    Check(HasMinorSymmetry(minorOnly) && HasMajorSymmetry(minorOnly) == false, "Symmetrized random: minor only");
    Check(HasMajorSymmetry(Permute<2, 3, 0, 1>(randomFourth) + randomFourth), "C + C^major is major symmetric");
    auto perturbed = isotropic;
    perturbed(0, 1, 2, 2) += 1e-15;
    Check(HasMinorSymmetry(perturbed) && HasMinorSymmetry(perturbed, 0.0) == false, "Tolerance of symmetry check");
    perturbed(0, 1, 2, 2) = std::numeric_limits<double>::quiet_NaN();
    Check(HasMinorSymmetry(perturbed) == false && HasMajorSymmetry(perturbed) == false, "Non-finite is not symmetric");

    // 既知の縮約: 対称 ε では C:ε = λ tr(ε) I + 2μ ε、反対称 W では C:W = 0。
    bool isKnown = true;
    for (int trial = 0; trial < 50; ++trial)
    {
        const DMat3 x = RandomMatrix(random);
        const DMat3 strain = Symmetric(x);
        isKnown = isKnown && Near(DoubleContract(isotropic, strain), DMat3::Identity() * (1.25 * strain.Trace()) + strain * 1.5, 1e-15);
        isKnown = isKnown && FrobeniusNorm(DoubleContract(isotropic, Skew(x))) <= 1e-15;
    }
    Check(isKnown, "Isotropic elasticity contractions");
}

// T12: Voigt / Mandel / 9 成分表記
void TestNotation()
{
    std::mt19937_64 random(0x7312);
    const DMat3 known{1, 6, 5, 6, 2, 4, 5, 4, 3};
    const auto voigtStress = ToVoigtStress(known);
    const auto voigtStrain = ToVoigtStrain(known);
    const auto mandel = ToMandel(known);
    Check(voigtStress == DenseVector<double, 6>{1, 2, 3, 4, 5, 6}, "Voigt order xx, yy, zz, yz, xz, xy");
    Check(voigtStrain == DenseVector<double, 6>{1, 2, 3, 8, 10, 12}, "Voigt strain doubles shear");
    Check(mandel.has_value() && Near(*mandel, DenseVector<double, 6>{1, 2, 3, 4 * std::sqrt(2.0), 5 * std::sqrt(2.0), 6 * std::sqrt(2.0)}, 1e-15), "Mandel scales shear by sqrt(2)");

    bool isRoundTrip = true;
    bool isEnergy = true;
    bool isAction = true;
    const auto isotropic = IsotropicElasticity(2.0, 0.5);
    for (int trial = 0; trial < 200; ++trial)
    {
        const DMat3 stress = Symmetric(RandomMatrix(random));
        const DMat3 strain = Symmetric(RandomMatrix(random));
        isRoundTrip = isRoundTrip && Near(FromVoigtStress(*ToVoigtStress(stress)), stress, 1e-15) && Near(FromVoigtStrain(*ToVoigtStrain(strain)), strain, 1e-15) && Near(FromMandel(*ToMandel(stress)), stress, 1e-15);
        // エネルギー σ:ε は Voigt 応力 · 工学ひずみ、Mandel 同士の内積で保存されます。
        isEnergy = isEnergy && Near(Dot(*ToVoigtStress(stress), *ToVoigtStrain(strain)), FrobeniusInner(stress, strain), 1e-14);
        isEnergy = isEnergy && Near(Dot(*ToMandel(stress), *ToMandel(strain)), FrobeniusInner(stress, strain), 1e-14);
        // 作用 σ = C:ε は Voigt では CV εV、Mandel では CM εM です（major symmetry を持たない C でも成り立ちます）。
        for (const Tensor4<double>& stiffness : {isotropic, RandomMinorSymmetric(random)})
        {
            const auto voigtStiffness = ToVoigtStiffness(stiffness);
            const auto mandelStiffness = ToMandelStiffness(stiffness);
            isAction = isAction && voigtStiffness.has_value() && mandelStiffness.has_value();
            if (voigtStiffness.has_value() && mandelStiffness.has_value())
            {
                const DMat3 action = DoubleContract(stiffness, strain);
                isAction = isAction && Near(Multiply(*voigtStiffness, *ToVoigtStrain(strain)), *ToVoigtStress(action, 1e-12), 1e-14);
                isAction = isAction && Near(Multiply(*mandelStiffness, *ToMandel(strain)), *ToMandel(action, 1e-12), 1e-14);
                isRoundTrip = isRoundTrip && Near(FromVoigtStiffness(*voigtStiffness), stiffness, 1e-15) && Near(FromMandelStiffness(*mandelStiffness), stiffness, 1e-15);
                isEnergy = isEnergy && Near(Dot(*ToVoigtStrain(strain), Multiply(*voigtStiffness, *ToVoigtStrain(strain))), FrobeniusInner(strain, action), 1e-13);
            }
        }
    }
    Check(isRoundTrip, "Voigt / Mandel round trips");
    Check(isEnergy, "Energy (inner product) preserved");
    Check(isAction, "Action C:eps preserved in Voigt and Mandel");

    // 等方弾性の既知の Voigt 6×6 と、Mandel 6×6 の対称性。
    const auto isotropicVoigt = ToVoigtStiffness(isotropic);
    Check(isotropicVoigt.has_value() && (*isotropicVoigt)[0][0] == 3.0 && (*isotropicVoigt)[0][1] == 2.0 && (*isotropicVoigt)[3][3] == 0.5 && (*isotropicVoigt)[0][3] == 0.0, "Isotropic Voigt stiffness entries");
    const auto isotropicMandel = ToMandelStiffness(isotropic);
    bool isMandelSymmetric = isotropicMandel.has_value();
    for (std::size_t row = 0; row < 6 && isMandelSymmetric; ++row)
    {
        for (std::size_t column = 0; column < 6; ++column)
        {
            isMandelSymmetric = isMandelSymmetric && Near((*isotropicMandel)[row][column], (*isotropicMandel)[column][row], 1e-15);
        }
    }
    Check(isMandelSymmetric && Near((*isotropicMandel)[3][3], 1.0, 1e-15), "Isotropic Mandel stiffness is symmetric with 2 mu on shear");

    // 非対称入力の拒否。
    const DMat3 nonSymmetric{1, 2, 0, 0, 1, 0, 0, 0, 1};
    Check(ToVoigtStress(nonSymmetric).has_value() == false && ToVoigtStrain(nonSymmetric).has_value() == false && ToMandel(nonSymmetric).has_value() == false, "Non-symmetric second-order tensor is rejected");
    Check(ToVoigtStiffness(RandomFourth(random)).has_value() == false && ToMandelStiffness(IdentityFourth<double, 3>()).has_value() == false, "Tensor without minor symmetry is rejected");
    Check(ToVoigtStress(DMat3{1, std::numeric_limits<double>::quiet_NaN(), 0, 0, 1, 0, 0, 0, 1}).has_value() == false, "Non-finite is rejected");

    // 9 成分表記: 一般の Tensor を対称性なしで扱い、K · flatten(X) = flatten(C:X)。
    bool isNine = true;
    for (int trial = 0; trial < 50; ++trial)
    {
        const auto general = RandomFourth(random);
        const DMat3 x = RandomMatrix(random);
        isNine = isNine && ToTensor(UnflattenNine(FlattenNine(x))) == ToTensor(x) && FlattenNine(x)[5] == x[1][2];
        isNine = isNine && FromNineByNine(ToNineByNine(general)) == general && ToNineByNine(general)[3 * 2 + 1][3 * 0 + 2] == general(2, 1, 0, 2);
        isNine = isNine && Near(Multiply(ToNineByNine(general), FlattenNine(x)), FlattenNine(DoubleContract(general, x)), 1e-14);
    }
    const auto identityNine = ToNineByNine(IdentityFourth<double, 3>());
    bool isIdentityNine = true;
    for (std::size_t row = 0; row < 9; ++row)
    {
        for (std::size_t column = 0; column < 9; ++column)
        {
            isIdentityNine = isIdentityNine && identityNine[row][column] == Delta(row, column);
        }
    }
    Check(isNine && isIdentityNine, "Nine-component notation (index = 3i + j)");
}

// T13: 接線作用素
void TestTangentOperator()
{
    std::mt19937_64 random(0x7313);
    const double lambda = 1.5;
    const double mu = 0.25;
    const auto isotropic = IsotropicElasticity(lambda, mu);
    // 行列非構築型の作用（成分を保持しない）です。
    const auto matrixFree = [&](const DMat3& x)
    {
        return DMat3::Identity() * (lambda * x.Trace()) + (x + x.Transposed()) * mu;
    };
    const auto matrix = AssembleTangentMatrix<double>(matrixFree);
    const auto assembled = AssembleTangentTensor<double>(matrixFree);
    Check(Near(assembled, isotropic, 1e-15) && ToNineByNine(assembled) == matrix, "Assembled tangent equals component definition");
    bool isConsistent = true;
    for (int trial = 0; trial < 100; ++trial)
    {
        const DMat3 x = RandomMatrix(random);
        const DMat3 fromTensor = DoubleContract(isotropic, x);
        isConsistent = isConsistent && Near(fromTensor, matrixFree(x), 1e-15) && Near(fromTensor, ApplyTangentMatrix(matrix, x), 1e-15);
    }
    Check(isConsistent, "Tensor, 9x9 matrix and matrix-free actions agree");

    // 一般（対称性なし）の作用を組み立てると元の Tensor を再現します。
    const auto general = RandomFourth(random);
    const auto reassembled = AssembleTangentTensor<double>([&](const DMat3& x)
    {
        return DoubleContract(general, x);
    });
    Check(Near(reassembled, general, 1e-15), "Assembling a general action reproduces the tensor");

    // 対称性と正定値性は別の性質です: −C は major symmetry を持ちますが X:(−C):X < 0 です。
    const auto negative = isotropic * -1.0;
    const DMat3 strain = Symmetric(RandomMatrix(random));
    Check(HasMajorSymmetry(negative) && FrobeniusInner(strain, DoubleContract(negative, strain)) < 0, "Major symmetry does not imply positive definiteness");
}

// 解析的な neo-Hookean 型エネルギー Ψ = μ/2 (F:F − 3) − μ ln J + λ/2 (ln J)²（テスト用の滑らかな関数）です。
struct NeoHookeanReference
{
    double m_Mu = 0.7;
    double m_Lambda = 1.9;

    template<class TMatrix>
    auto operator()(const TMatrix& f) const
    {
        const auto logJ = Log(ThirdInvariant(f));
        return FrobeniusInner(f, f) * (m_Mu / 2) - m_Mu * 1.5 - logJ * m_Mu + logJ * logJ * (m_Lambda / 2);
    }

    double Value(const DMat3& f) const
    {
        const double logJ = std::log(f.Determinant());
        return m_Mu / 2 * (FrobeniusInner(f, f) - 3) - m_Mu * logJ + m_Lambda / 2 * logJ * logJ;
    }

    // P = μ (F − F⁻ᵀ) + λ ln J F⁻ᵀ です。
    DMat3 Gradient(const DMat3& f) const
    {
        const DMat3 inverseTransposed = f.Inverse()->Transposed();
        return (f - inverseTransposed) * m_Mu + inverseTransposed * (m_Lambda * std::log(f.Determinant()));
    }

    // ∂Pij/∂Fkl = μ δik δjl + (μ − λ ln J) F⁻¹jk F⁻¹li + λ F⁻ᵀij F⁻ᵀkl です（∂F⁻ᵀij/∂Fkl = −F⁻¹jk F⁻¹li）。
    Tensor4<double> Hessian(const DMat3& f) const
    {
        const DMat3 inverse = *f.Inverse();
        const double logJ = std::log(f.Determinant());
        Tensor4<double> result;
        for (std::size_t linear = 0; linear < result.Size; ++linear)
        {
            const auto index = result.MultiIndex(linear);
            const std::size_t i = index[0];
            const std::size_t j = index[1];
            const std::size_t k = index[2];
            const std::size_t l = index[3];
            result.m_Values[linear] = m_Mu * Delta(i, k) * Delta(j, l) + (m_Mu - m_Lambda * logJ) * inverse[j][k] * inverse[l][i] + m_Lambda * inverse[j][i] * inverse[l][k];
        }
        return result;
    }
};

// T14: 自動微分との連携
void TestAutoDiff()
{
    std::mt19937_64 random(0x7314);

    // 二次形式 Ψ = F:C:F / 2（C は major symmetry）: P = C:F、Hessian = C、作用 = C:ΔF。
    const auto randomFourth = RandomFourth(random);
    const auto majorSymmetric = (randomFourth + Permute<2, 3, 0, 1>(randomFourth)) * 0.5;
    const auto quadratic = [&](const auto& f)
    {
        using TScalar = std::remove_cvref_t<decltype(f[0][0])>;
        TScalar sum{};
        for (std::size_t i = 0; i < 3; ++i)
        {
            for (std::size_t j = 0; j < 3; ++j)
            {
                for (std::size_t k = 0; k < 3; ++k)
                {
                    for (std::size_t l = 0; l < 3; ++l)
                    {
                        sum = sum + f[i][j] * f[k][l] * majorSymmetric(i, j, k, l);
                    }
                }
            }
        }
        return sum * 0.5;
    };
    const DMat3 point = DMat3::Identity() + RandomMatrix(random, 0.2);
    const DMat3 direction = RandomMatrix(random);
    const auto quadraticGradient = EnergyGradient(quadratic, point);
    Check(Near(quadraticGradient.m_Gradient, DoubleContract(majorSymmetric, point), 1e-14) && Near(quadraticGradient.m_Value, 0.5 * FrobeniusInner(point, DoubleContract(majorSymmetric, point)), 1e-14), "Quadratic energy gradient");
    Check(Near(EnergyHessian(quadratic, point), majorSymmetric, 1e-14) && Near(EnergyHessianAction(quadratic, point, direction), DoubleContract(majorSymmetric, direction), 1e-14), "Quadratic energy Hessian and action");

    // neo-Hookean 型: 解析微分・自動微分・中心差分の比較（J > 0 の範囲）。
    const NeoHookeanReference neoHookean;
    bool isGradient = true;
    bool isHessian = true;
    bool isAction = true;
    bool isSymmetric = true;
    double worstGradientDifference = 0;
    double worstHessianDifference = 0;
    for (int trial = 0; trial < 50; ++trial)
    {
        const DMat3 f = DMat3::Identity() + RandomMatrix(random, 0.3);
        if (f.Determinant() <= 0.1)
        {
            continue;
        }
        const auto gradient = EnergyGradient(neoHookean, f);
        const Tensor4<double> hessian = EnergyHessian(neoHookean, f);
        const DMat3 analyticGradient = neoHookean.Gradient(f);
        const Tensor4<double> analyticHessian = neoHookean.Hessian(f);
        isGradient = isGradient && Near(gradient.m_Value, neoHookean.Value(f), 1e-14) && Near(gradient.m_Gradient, analyticGradient, 1e-13);
        isHessian = isHessian && Near(hessian, analyticHessian, 1e-12);
        isSymmetric = isSymmetric && HasMajorSymmetry(hessian, 0.0);
        const DMat3 delta = RandomMatrix(random);
        isAction = isAction && Near(EnergyHessianAction(neoHookean, f, delta), DoubleContract(analyticHessian, delta), 1e-12);

        // 中心差分（刻み h = 1e-5、誤差 O(h²)）による独立した確認です。
        const double h = 1e-5;
        for (std::size_t k = 0; k < 3; ++k)
        {
            for (std::size_t l = 0; l < 3; ++l)
            {
                DMat3 plus = f;
                DMat3 minus = f;
                plus[k][l] += h;
                minus[k][l] -= h;
                const double numericGradient = (neoHookean.Value(plus) - neoHookean.Value(minus)) / (2 * h);
                worstGradientDifference = std::max(worstGradientDifference, std::abs(numericGradient - gradient.m_Gradient[k][l]));
                const DMat3 numericColumn = (neoHookean.Gradient(plus) - neoHookean.Gradient(minus)) * (1 / (2 * h));
                for (std::size_t i = 0; i < 3; ++i)
                {
                    for (std::size_t j = 0; j < 3; ++j)
                    {
                        worstHessianDifference = std::max(worstHessianDifference, std::abs(numericColumn[i][j] - hessian(i, j, k, l)));
                    }
                }
            }
        }
    }
    Check(isGradient, "neo-Hookean gradient: AD = analytic");
    Check(isHessian, "neo-Hookean Hessian: AD = analytic");
    Check(isAction, "neo-Hookean Hessian action: AD (no Hessian built) = analytic");
    Check(isSymmetric, "AD Hessian is exactly major symmetric");
    Check(worstGradientDifference <= 1e-8 && worstHessianDifference <= 1e-7, "AD agrees with central differences");
    std::printf("Central difference max error: gradient %.3g, Hessian %.3g\n", worstGradientDifference, worstHessianDifference);

    // float でも使えます。
    const auto floatGradient = EnergyGradient([](const auto& f)
    {
        return FrobeniusInner(f, f);
    }, Mat3{1, 2, 3, 4, 5, 6, 7, 8, 9});
    Check(floatGradient.m_Value == 285.0f && floatGradient.m_Gradient[2][1] == 16.0f, "float energy gradient");
}
}

int main()
{
    TestFourthOrder();
    TestNotation();
    TestTangentOperator();
    TestAutoDiff();
    if (g_FailureCount != 0)
    {
        std::printf("MathFourthOrderTensor tests failed: %d\n", g_FailureCount);
        return 1;
    }
    std::printf("MathFourthOrderTensor tests passed\n");
    return 0;
}
