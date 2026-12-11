// Geometry / Tensor ロードマップ V01（数学統合テスト）と V02（Flesh / FEM 接続試験）です。
// ビルド: MathTensorIntegrationSecondUnit.cpp（2 つ目の翻訳単位）と Raven/Math/Precision/RobustPredicate.cpp を一緒にコンパイルしてリンクします。
//
// V02 は Math の公開 API だけを使い、Physics（Flesh）側のコードがそのまま書ける形で、四面体要素の
// 変形勾配 F = Ds Dm⁻¹、体積比 J、Green ひずみ、主ストレッチ、要素エネルギーの節点力・剛性（AD と解析解）、
// 重心座標による描画頂点の埋め込みを確認します。材料モデル（neo-Hookean 型）は検証用の例で、実材料は Flesh 側で実装します。
//
// V01 の統計: 各項目は固定 seed の乱数入力で、誤差の最大値・中央値・許容誤差を超えた件数を表示します。
#include "Raven/Math/Geometry/SimplexGeometry.h"
#include "Raven/Math/Geometry/BarycentricCoordinates.h"
#include "Raven/Math/Geometry/TetrahedronQuality.h"
#include "Raven/Math/Precision/RobustPredicate.h"
#include "Raven/Math/Tensor/Tensor.h"
#include "Raven/Math/Tensor/TensorOperations.h"
#include "Raven/Math/Tensor/TensorContraction.h"
#include "Raven/Math/Tensor/TensorDecomposition.h"
#include "Raven/Math/Tensor/TensorInvariants.h"
#include "Raven/Math/Tensor/TensorTransform.h"
#include "Raven/Math/Tensor/FourthOrderTensor.h"
#include "Raven/Math/Tensor/TensorNotation.h"
#include "Raven/Math/Tensor/TensorAutoDiff.h"
#include "Raven/Math/AutomaticDifferentiation/AutoDifferentiation.h"
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <limits>
#include <random>
#include <type_traits>
#include <vector>
using namespace Raven::math;
using namespace Raven::math::geometry;
using namespace Raven::math::tensor;

namespace Raven::math::integration
{
// MathTensorIntegrationSecondUnit.cpp で定義します。
double SecondUnitProbe(const DMat3& deformation);
}

namespace
{
int g_FailureCount = 0;
constexpr std::uint64_t Seed = 0x5602;

// 条件が偽なら名前を出力して失敗数を数えます。全項目を実行してから終了コードで報告します。
void Check(bool condition, const char* name)
{
    if (condition == false)
    {
        std::printf("FAILED: %s\n", name);
        ++g_FailureCount;
    }
}

// 誤差の統計（最大値・中央値・許容誤差超えの件数）を集め、表示と判定を行います。
class ErrorStatistics
{
public:
    ErrorStatistics(const char* name, double tolerance)
        : m_Name(name)
        , m_Tolerance(tolerance)
    {
    }

    void Add(double error)
    {
        m_Errors.push_back(error);
    }

    // 表示して、全件が許容誤差以内なら true を返します。NaN は許容誤差超えとして数えます。
    bool Report()
    {
        std::size_t failures = 0;
        for (const double error : m_Errors)
        {
            if ((error <= m_Tolerance) == false)
            {
                ++failures;
            }
        }
        std::vector<double> sorted = m_Errors;
        std::sort(sorted.begin(), sorted.end());
        const double maximum = sorted.empty() ? 0.0 : sorted.back();
        const double median = sorted.empty() ? 0.0 : sorted[sorted.size() / 2];
        std::printf("  %-46s n=%5zu max=%9.3g median=%9.3g tol=%8.1g failures=%zu\n", m_Name, m_Errors.size(), maximum, median, m_Tolerance, failures);
        const bool isPassed = failures == 0 && m_Errors.empty() == false;
        Check(isPassed, m_Name);
        return isPassed;
    }

private:
    const char* m_Name;
    double m_Tolerance;
    std::vector<double> m_Errors;
};

double Delta(std::size_t a, std::size_t b)
{
    return a == b ? 1.0 : 0.0;
}

double MaxAbsDifference(const DMat3& a, const DMat3& b)
{
    double result = 0;
    for (std::size_t i = 0; i < 3; ++i)
    {
        for (std::size_t j = 0; j < 3; ++j)
        {
            result = std::max(result, std::abs(a[i][j] - b[i][j]));
        }
    }
    return result;
}

DMat3 Diagonal(double a, double b, double c)
{
    return DMat3{a, 0, 0, 0, b, 0, 0, 0, c};
}

DVec3 RandomPoint(std::mt19937_64& random, double scale)
{
    std::uniform_real_distribution<double> uniform(-scale, scale);
    return DVec3{uniform(random), uniform(random), uniform(random)};
}

DMat3 RandomMatrix(std::mt19937_64& random, double scale)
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

// 一様ランダムな回転行列（det = +1）です。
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

// 四面体要素（静止形状 X と変形後 x）です。
struct Element
{
    std::array<DVec3, 4> m_Rest{};
    std::array<DVec3, 4> m_Deformed{};
};

// 品質の良い（radius ratio >= 0.3、正の向きの）ランダムな静止四面体です。
std::array<DVec3, 4> RandomRestTetrahedron(std::mt19937_64& random)
{
    for (;;)
    {
        const DVec3 center = RandomPoint(random, 2.0);
        std::array<DVec3, 4> rest{center + DVec3{1, 1, 1}, center + DVec3{1, -1, -1}, center + DVec3{-1, 1, -1}, center + DVec3{-1, -1, 1}};
        for (DVec3& vertex : rest)
        {
            vertex = vertex + RandomPoint(random, 0.4);
        }
        const auto quality = EvaluateTetrahedronQuality(rest[0], rest[1], rest[2], rest[3]);
        if (quality.has_value() && quality->m_RadiusRatio >= 0.3)
        {
            if (quality->m_SignedVolume < 0)
            {
                std::swap(rest[2], rest[3]);
            }
            return rest;
        }
    }
}

Element MakeAffineElement(const std::array<DVec3, 4>& rest, const DMat3& a, const DVec3& translation)
{
    Element element;
    element.m_Rest = rest;
    for (std::size_t vertex = 0; vertex < 4; ++vertex)
    {
        element.m_Deformed[vertex] = a * rest[vertex] + translation;
    }
    return element;
}

// Flesh 側で書く想定の変形勾配 F = Ds Dm⁻¹ です。静止形状が退化していれば nullopt です。
std::optional<DMat3> DeformationGradient(const Element& element)
{
    const auto inverseRest = InverseTetrahedronEdgeMatrix(element.m_Rest[0], element.m_Rest[1], element.m_Rest[2], element.m_Rest[3]);
    if (inverseRest.has_value() == false)
    {
        return std::nullopt;
    }
    return TetrahedronEdgeMatrix(element.m_Deformed[0], element.m_Deformed[1], element.m_Deformed[2], element.m_Deformed[3]) * *inverseRest;
}

// Green–Lagrange ひずみ E = (FᵀF − I) / 2 です。
DMat3 GreenStrain(const DMat3& f)
{
    return (f.Transposed() * f - DMat3::Identity()) * 0.5;
}

// 検証用の neo-Hookean 型エネルギー密度 ψ(F) = μ/2 (F:F − 3) − μ ln J + λ/2 (ln J)² とその解析微分です。
struct NeoHookean
{
    double m_Mu = 0.8;
    double m_Lambda = 2.5;

    template<class TMatrix>
    auto operator()(const TMatrix& f) const
    {
        const auto logJ = Log(ThirdInvariant(f));
        return FrobeniusInner(f, f) * (m_Mu / 2) - m_Mu * 1.5 - logJ * m_Mu + logJ * logJ * (m_Lambda / 2);
    }

    // P = μ (F − F⁻ᵀ) + λ ln J F⁻ᵀ です。
    DMat3 Stress(const DMat3& f) const
    {
        const DMat3 inverseTransposed = f.Inverse()->Transposed();
        return (f - inverseTransposed) * m_Mu + inverseTransposed * (m_Lambda * std::log(f.Determinant()));
    }

    // ∂Pij/∂Fkl = μ δik δjl + (μ − λ ln J) F⁻¹jk F⁻¹li + λ F⁻ᵀij F⁻ᵀkl です。
    Tensor4<double> Tangent(const DMat3& f) const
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

// V01: レイアウト・型の互換性と複数翻訳単位
void TestLayoutAndTranslationUnits()
{
    std::printf("V01 layout / translation units\n");
    static_assert(sizeof(Tensor<double, 3, 3>) == 9 * sizeof(double) && sizeof(DMat3) == 9 * sizeof(double));
    static_assert(sizeof(Tensor4<double>) == sizeof(DenseMatrix<double, 9>) && sizeof(Tensor4<float>) == 81 * sizeof(float));
    static_assert(std::is_standard_layout_v<Tensor4<double>> && std::is_trivially_copyable_v<Tensor4<double>>);
    static_assert(std::is_standard_layout_v<DMat3> && std::is_trivially_copyable_v<DMat3>);
    static_assert(std::is_trivially_copyable_v<PrincipalDecomposition<double, 3>> && std::is_trivially_copyable_v<TetrahedronQuality<double>>);

    // Tensor・Matrix・DenseMatrix のバイト列が同じ行優先の並びであることを確認します（memcpy での受け渡しが可能）。
    std::mt19937_64 random(Seed);
    const DMat3 matrix = RandomMatrix(random, 1.0);
    const Tensor<double, 3, 3> tensor = ToTensor(matrix);
    Check(std::memcmp(&matrix, &tensor, sizeof(DMat3)) == 0, "Matrix and Tensor<3, 3> share byte layout");
    Tensor4<double> fourth;
    for (double& value : fourth.m_Values)
    {
        value = std::uniform_real_distribution<double>(-1.0, 1.0)(random);
    }
    const DenseMatrix<double, 9> nine = ToNineByNine(fourth);
    Check(std::memcmp(&fourth, &nine, sizeof(nine)) == 0, "Tensor4 and 9x9 DenseMatrix share byte layout");

    // 2 つ目の翻訳単位で同じ計算をして、同じ値になることを確認します。
    const DMat3 deformation = DMat3::Identity() + RandomMatrix(random, 0.2);
    const auto energy = [](const auto& f)
    {
        return FrobeniusInner(f, f) + ThirdInvariant(f);
    };
    const auto gradient = EnergyGradient(energy, deformation);
    const auto principal = PrincipalValues(Symmetric(deformation));
    const auto voigt = ToVoigtStress(Symmetric(deformation));
    const double volume = SignedTetrahedronVolume(DVec3{0, 0, 0}, deformation.Column(0), deformation.Column(1), deformation.Column(2));
    const auto orientation = Orient3DExact(DVec3{0, 0, 0}, deformation.Column(0), deformation.Column(1), deformation.Column(2));
    const double symmetricIdentity = SymmetricIdentityFourth<double, 3>()(0, 1, 1, 0);
    const double local = gradient.m_Value + gradient.m_Gradient[1][2] + principal->m_Values[2] + (*voigt)[3] + volume + static_cast<double>(static_cast<int>(*orientation)) + symmetricIdentity;
    Check(local == Raven::math::integration::SecondUnitProbe(deformation), "Second translation unit gives identical result");
}

// V02: 単一四面体・剛体回転・既知の変形・反転・退化
void TestSingleTetrahedron()
{
    std::printf("V02 single tetrahedron (seed 0x%llx, 1000 random elements, rest coordinates in [-3.4, 3.4], radius ratio >= 0.3)\n", static_cast<unsigned long long>(Seed));
    std::mt19937_64 random(Seed + 1);
    ErrorStatistics affineError("F = Ds Dm^-1 reproduces affine map (abs)", 1e-13);
    ErrorStatistics volumeRatioError("J = det(F) = V / V0 (rel)", 1e-13);
    ErrorStatistics shapeGradientError("F = sum x_a (x) grad N_a (abs)", 1e-13);
    ErrorStatistics rigidMetricError("Rigid rotation: |F^T F - I| (abs)", 1e-14);
    ErrorStatistics rigidStrainError("Rigid rotation: |E| and |J - 1| (abs)", 1e-14);
    for (int trial = 0; trial < 1000; ++trial)
    {
        const std::array<DVec3, 4> rest = RandomRestTetrahedron(random);
        const DMat3 a = DMat3::Identity() + RandomMatrix(random, 0.4);
        const DVec3 translation = RandomPoint(random, 3.0);
        const Element element = MakeAffineElement(rest, a, translation);
        const auto f = DeformationGradient(element);
        if (f.has_value() == false)
        {
            affineError.Add(std::numeric_limits<double>::quiet_NaN());
            continue;
        }
        affineError.Add(MaxAbsDifference(*f, a));
        const double restVolume = SignedTetrahedronVolume(rest[0], rest[1], rest[2], rest[3]);
        const double deformedVolume = SignedTetrahedronVolume(element.m_Deformed[0], element.m_Deformed[1], element.m_Deformed[2], element.m_Deformed[3]);
        volumeRatioError.Add(std::abs(ThirdInvariant(*f) - deformedVolume / restVolume) / std::abs(a.Determinant()));

        // 形状関数の勾配からの組み立て F = Σa xa ⊗ ∇Na（G06）も同じ F になります。
        const auto gradients = TetrahedronShapeFunctionGradients(rest[0], rest[1], rest[2], rest[3]);
        DMat3 assembled{};
        for (std::size_t vertex = 0; vertex < 4; ++vertex)
        {
            assembled = assembled + OuterProduct(element.m_Deformed[vertex], (*gradients)[vertex]);
        }
        shapeGradientError.Add(MaxAbsDifference(assembled, *f));

        const DMat3 rotation = RandomRotation(random);
        const auto rigid = DeformationGradient(MakeAffineElement(rest, rotation, translation));
        rigidMetricError.Add(MaxAbsDifference(rigid->Transposed() * *rigid, DMat3::Identity()));
        rigidStrainError.Add(std::max(MaxAbs(ToTensor(GreenStrain(*rigid))), std::abs(ThirdInvariant(*rigid) - 1.0)));
    }
    affineError.Report();
    volumeRatioError.Report();
    shapeGradientError.Report();
    rigidMetricError.Report();
    rigidStrainError.Report();

    // 既知の変形（静止形状は単位直角四面体、さらに剛体回転を後から掛けても主ストレッチ・不変量は同じ）。
    const std::array<DVec3, 4> unit{DVec3{0, 0, 0}, DVec3{1, 0, 0}, DVec3{0, 1, 0}, DVec3{0, 0, 1}};
    const DMat3 rotation = RandomRotation(random);
    struct KnownCase
    {
        const char* m_Name;
        DMat3 m_F;
        std::array<double, 3> m_Stretches;
        double m_J;
        DMat3 m_Strain;
    };
    const double stretch = 1.5;
    const double shear = 0.4;
    const double compression = 0.8;
    // 単純せん断 F = I + γ e_x ⊗ e_y の主ストレッチは √(1 + γ²/4) ± γ/2 と 1 です。
    const double shearStretchLow = std::sqrt(1 + shear * shear / 4) - shear / 2;
    const double shearStretchHigh = std::sqrt(1 + shear * shear / 4) + shear / 2;
    const std::array<KnownCase, 3> cases{{
        {"Uniaxial stretch", Diagonal(stretch, 1, 1), {1, 1, stretch}, stretch, Diagonal((stretch * stretch - 1) / 2, 0, 0)},
        {"Simple shear", DMat3{1, shear, 0, 0, 1, 0, 0, 0, 1}, {shearStretchLow, 1, shearStretchHigh}, 1, DMat3{0, shear / 2, 0, shear / 2, shear * shear / 2, 0, 0, 0, 0}},
        {"Isotropic compression", Diagonal(compression, compression, compression), {compression, compression, compression}, compression * compression * compression, Diagonal(1, 1, 1) * ((compression * compression - 1) / 2)},
    }};
    for (const KnownCase& known : cases)
    {
        for (const bool isRotated : {false, true})
        {
            const DMat3 applied = isRotated ? rotation * known.m_F : known.m_F;
            const auto f = DeformationGradient(MakeAffineElement(unit, applied, DVec3{0.5, -1, 2}));
            const DMat3 strain = GreenStrain(*f);
            const auto principal = PrincipalValues(Symmetric(f->Transposed() * *f));
            bool isKnown = principal.has_value() && std::abs(ThirdInvariant(*f) - known.m_J) <= 1e-14;
            // 回転を後から掛けても右 Cauchy–Green C = FᵀF と E は変わりません（物質側の量）。
            isKnown = isKnown && MaxAbsDifference(strain, known.m_Strain) <= 1e-14;
            for (std::size_t k = 0; k < 3 && principal.has_value(); ++k)
            {
                isKnown = isKnown && std::abs(std::sqrt(principal->m_Values[k]) - known.m_Stretches[k]) <= 1e-14;
            }
            Check(isKnown, known.m_Name);
        }
    }
    // 等方圧縮の偏差ひずみはゼロ、単純せん断は体積を保ち I1(C) = 3 + γ² です。
    Check(FrobeniusNorm(Deviatoric(GreenStrain(Diagonal(compression, compression, compression)))) <= 1e-16, "Isotropic compression has zero deviatoric strain");
    const DMat3 shearF{1, shear, 0, 0, 1, 0, 0, 0, 1};
    Check(std::abs(FirstInvariant(shearF.Transposed() * shearF) - (3 + shear * shear)) <= 1e-15, "Simple shear I1(C) = 3 + gamma^2");

    // 反転: 鏡映で J < 0、厳密な向き判定（G01）と品質評価（G08）の向きも負になります。
    const Element inverted = MakeAffineElement(unit, Diagonal(-1, 1, 1), DVec3{0, 0, 0});
    const auto invertedF = DeformationGradient(inverted);
    const auto invertedOrientation = Orient3DExact(inverted.m_Deformed[0], inverted.m_Deformed[1], inverted.m_Deformed[2], inverted.m_Deformed[3]);
    const auto invertedQuality = EvaluateTetrahedronQuality(inverted.m_Deformed[0], inverted.m_Deformed[1], inverted.m_Deformed[2], inverted.m_Deformed[3]);
    Check(invertedF.has_value() && ThirdInvariant(*invertedF) == -1.0 && invertedOrientation == PredicateSign::Negative && invertedQuality->m_Orientation == PredicateSign::Negative, "Inverted element is detected (J < 0, Orient3D negative)");
    Check(Orient3DExact(unit[0], unit[1], unit[2], unit[3]) == PredicateSign::Positive, "Rest element is positively oriented");

    // 退化: 静止形状が共面なら Dm⁻¹ を作れず nullopt、変形後が平面に潰れれば J = 0 と厳密判定のゼロ。
    Element degenerateRest;
    degenerateRest.m_Rest = {DVec3{0, 0, 0}, DVec3{1, 0, 0}, DVec3{0, 1, 0}, DVec3{1, 1, 0}};
    degenerateRest.m_Deformed = degenerateRest.m_Rest;
    Check(DeformationGradient(degenerateRest).has_value() == false, "Degenerate rest element is rejected");
    const Element flattened = MakeAffineElement(unit, Diagonal(1, 1, 0), DVec3{0, 0, 0});
    const auto flattenedF = DeformationGradient(flattened);
    Check(flattenedF.has_value() && ThirdInvariant(*flattenedF) == 0.0 && Orient3DExact(flattened.m_Deformed[0], flattened.m_Deformed[1], flattened.m_Deformed[2], flattened.m_Deformed[3]) == PredicateSign::Zero, "Flattened element has J = 0 and exact zero orientation");
}

// V02: 要素エネルギー E(x) = V0 ψ(F(x)) の節点力・剛性を AD（12 自由度）と解析解（連鎖律）で比較します。
void TestElementEnergy()
{
    std::printf("V02 element energy (neo-Hookean test energy, 200 elements)\n");
    std::mt19937_64 random(Seed + 2);
    const NeoHookean material;
    ErrorStatistics forceError("Nodal force: AD vs V0 P grad N (rel)", 1e-12);
    ErrorStatistics stiffnessError("Element stiffness: AD vs chain rule (rel)", 1e-11);
    ErrorStatistics translationError("Sum of nodal forces and stiffness rows (rel)", 1e-12);
    ErrorStatistics hessianActionError("Element stiffness action: HVP vs K v (rel)", 1e-12);
    for (int trial = 0; trial < 200; ++trial)
    {
        const std::array<DVec3, 4> rest = RandomRestTetrahedron(random);
        const DMat3 a = DMat3::Identity() + RandomMatrix(random, 0.25);
        const Element element = MakeAffineElement(rest, a, RandomPoint(random, 1.0));
        const double restVolume = TetrahedronVolume(rest[0], rest[1], rest[2], rest[3]);
        const auto gradients = *TetrahedronShapeFunctionGradients(rest[0], rest[1], rest[2], rest[3]);
        const DMat3 inverseRest = *InverseTetrahedronEdgeMatrix(rest[0], rest[1], rest[2], rest[3]);

        // 12 自由度（節点 a の座標 k が 3a + k）のエネルギーです。Dual / HyperDual で F を組み立てるため、Dm⁻¹ を同じ型へ写します。
        const auto elementEnergy = [&](const auto& positions)
        {
            using TScalar = std::remove_cvref_t<decltype(positions[0])>;
            Matrix<TScalar, 3> deformedEdges{};
            Matrix<TScalar, 3> inverse{};
            for (std::size_t i = 0; i < 3; ++i)
            {
                for (std::size_t j = 0; j < 3; ++j)
                {
                    deformedEdges[i][j] = positions[3 * (j + 1) + i] - positions[i];
                    inverse[i][j] = TScalar(inverseRest[i][j]);
                }
            }
            return material(deformedEdges * inverse) * restVolume;
        };
        DenseVector<double, 12> positions{};
        for (std::size_t vertex = 0; vertex < 4; ++vertex)
        {
            for (std::size_t k = 0; k < 3; ++k)
            {
                positions[3 * vertex + k] = element.m_Deformed[vertex][k];
            }
        }
        const auto automaticGradient = AutoGradient(elementEnergy, positions);
        const auto automaticHessian = AutoHessian(elementEnergy, positions);

        // 解析解: ∂E/∂x(a,k) = V0 (P ∇Na)_k、∂²E/∂x(a,k)∂x(b,m) = V0 Σjl (∂P/∂F)kjml ∇Na_j ∇Nb_l。
        const DMat3 f = *DeformationGradient(element);
        const DMat3 stress = material.Stress(f);
        const Tensor4<double> tangent = material.Tangent(f);
        double forceScale = 0;
        double maxForceDifference = 0;
        for (std::size_t vertex = 0; vertex < 4; ++vertex)
        {
            const DVec3 force = stress * gradients[vertex] * restVolume;
            for (std::size_t k = 0; k < 3; ++k)
            {
                forceScale = std::max(forceScale, std::abs(force[k]));
                maxForceDifference = std::max(maxForceDifference, std::abs(force[k] - automaticGradient.m_Gradient[3 * vertex + k]));
            }
        }
        forceError.Add(maxForceDifference / std::max(1.0, forceScale));

        double stiffnessScale = 0;
        double maxStiffnessDifference = 0;
        double maxTranslationResidual = 0;
        for (std::size_t vertexA = 0; vertexA < 4; ++vertexA)
        {
            for (std::size_t k = 0; k < 3; ++k)
            {
                for (std::size_t vertexB = 0; vertexB < 4; ++vertexB)
                {
                    for (std::size_t m = 0; m < 3; ++m)
                    {
                        double analytic = 0;
                        for (std::size_t j = 0; j < 3; ++j)
                        {
                            for (std::size_t l = 0; l < 3; ++l)
                            {
                                analytic += tangent(k, j, m, l) * gradients[vertexA][j] * gradients[vertexB][l];
                            }
                        }
                        analytic *= restVolume;
                        stiffnessScale = std::max(stiffnessScale, std::abs(analytic));
                        maxStiffnessDifference = std::max(maxStiffnessDifference, std::abs(analytic - automaticHessian[3 * vertexA + k][3 * vertexB + m]));
                    }
                }
                // 平行移動不変性: 剛性の行を節点 b について足すと（座標 m ごとに）ゼロになります。
                for (std::size_t m = 0; m < 3; ++m)
                {
                    double rowSum = 0;
                    for (std::size_t vertexB = 0; vertexB < 4; ++vertexB)
                    {
                        rowSum += automaticHessian[3 * vertexA + k][3 * vertexB + m];
                    }
                    maxTranslationResidual = std::max(maxTranslationResidual, std::abs(rowSum));
                }
            }
        }
        stiffnessError.Add(maxStiffnessDifference / std::max(1.0, stiffnessScale));
        // 平行移動不変性: 節点力の総和はゼロです。
        for (std::size_t k = 0; k < 3; ++k)
        {
            double forceSum = 0;
            for (std::size_t vertex = 0; vertex < 4; ++vertex)
            {
                forceSum += automaticGradient.m_Gradient[3 * vertex + k];
            }
            maxTranslationResidual = std::max(maxTranslationResidual, std::abs(forceSum));
        }
        translationError.Add(maxTranslationResidual / std::max(1.0, std::max(forceScale, stiffnessScale)));

        // Hessian を作らない作用 H v（Krylov 法などで使う形）と、組み立てた K v の比較です。
        DenseVector<double, 12> direction{};
        for (double& value : direction)
        {
            value = std::uniform_real_distribution<double>(-1.0, 1.0)(random);
        }
        const auto action = AutoHessianVectorProduct(elementEnergy, positions, direction);
        double maxActionDifference = 0;
        for (std::size_t row = 0; row < 12; ++row)
        {
            double product = 0;
            for (std::size_t column = 0; column < 12; ++column)
            {
                product += automaticHessian[row][column] * direction[column];
            }
            maxActionDifference = std::max(maxActionDifference, std::abs(product - action[row]));
        }
        hessianActionError.Add(maxActionDifference / std::max(1.0, stiffnessScale));
    }
    forceError.Report();
    stiffnessError.Report();
    translationError.Report();
    hessianActionError.Report();
}

// V02: 重心座標による描画頂点の埋め込み（アフィン変形の再現）
void TestEmbedding()
{
    std::printf("V02 render-vertex embedding (200 elements x 20 vertices)\n");
    std::mt19937_64 random(Seed + 3);
    ErrorStatistics embeddingError("Embedded vertex follows affine map (abs)", 1e-12);
    ErrorStatistics weightSumError("Barycentric weights sum to 1 (abs)", 1e-14);
    std::size_t locationMismatches = 0;
    for (int trial = 0; trial < 200; ++trial)
    {
        const std::array<DVec3, 4> rest = RandomRestTetrahedron(random);
        const DMat3 a = DMat3::Identity() + RandomMatrix(random, 0.4);
        const DVec3 translation = RandomPoint(random, 2.0);
        const Element element = MakeAffineElement(rest, a, translation);
        for (int sample = 0; sample < 20; ++sample)
        {
            // 半分は四面体の内部（正の重みの凸結合）、半分は外部を含む任意の点です。外部の点は外挿として扱います。
            DVec3 renderVertex{};
            bool isInsideByConstruction = false;
            if (sample % 2 == 0)
            {
                std::array<double, 4> weights{};
                double sum = 0;
                for (double& weight : weights)
                {
                    weight = std::uniform_real_distribution<double>(0.05, 1.0)(random);
                    sum += weight;
                }
                for (std::size_t vertex = 0; vertex < 4; ++vertex)
                {
                    renderVertex = renderVertex + rest[vertex] * (weights[vertex] / sum);
                }
                isInsideByConstruction = true;
            }
            else
            {
                renderVertex = TetrahedronCentroid(rest[0], rest[1], rest[2], rest[3]) + RandomPoint(random, 4.0);
            }
            const auto coordinates = TetrahedronBarycentric(renderVertex, rest[0], rest[1], rest[2], rest[3]);
            if (coordinates.has_value() == false)
            {
                embeddingError.Add(std::numeric_limits<double>::quiet_NaN());
                continue;
            }
            const DVec3 deformed = InterpolateBarycentric(coordinates->m_Weights, element.m_Deformed[0], element.m_Deformed[1], element.m_Deformed[2], element.m_Deformed[3]);
            const DVec3 expected = a * renderVertex + translation;
            embeddingError.Add(std::max({std::abs(deformed.x - expected.x), std::abs(deformed.y - expected.y), std::abs(deformed.z - expected.z)}));
            weightSumError.Add(std::abs(coordinates->m_Weights[0] + coordinates->m_Weights[1] + coordinates->m_Weights[2] + coordinates->m_Weights[3] - 1.0));
            bool hasNegative = false;
            for (const double weight : coordinates->m_Weights)
            {
                hasNegative = hasNegative || weight < 0;
            }
            const bool isInsideByWeights = coordinates->m_Location == SimplexLocation::Inside;
            if (isInsideByConstruction == true && isInsideByWeights == false)
            {
                ++locationMismatches;
            }
            if (hasNegative == true && coordinates->m_Location != SimplexLocation::Outside)
            {
                ++locationMismatches;
            }
        }
    }
    embeddingError.Report();
    weightSumError.Report();
    std::printf("  %-46s mismatches=%zu\n", "Inside / outside classification", locationMismatches);
    Check(locationMismatches == 0, "Embedding location classification");
}
}

int main()
{
    TestLayoutAndTranslationUnits();
    TestSingleTetrahedron();
    TestElementEnergy();
    TestEmbedding();
    if (g_FailureCount != 0)
    {
        std::printf("MathTensorIntegration tests failed: %d\n", g_FailureCount);
        return 1;
    }
    std::printf("MathTensorIntegration tests passed\n");
    return 0;
}
