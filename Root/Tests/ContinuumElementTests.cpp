// Computational Science ロードマップ Phase 5（Continuum）CM02 のテストです（Raven_Continuum_CM00_Baseline.md §5、§8 CM02）。
// ビルド: Physics/Continuum の LinearTetElement.cpp、LinearElasticMaterial.cpp、ContinuumTypes.cpp をリンクします（Math はヘッダーのみ）。
// 判定は Check で数えるため、assert が無効になる Release でも同じ検証が有効です。
#include "Raven/Physics/Continuum/LinearTetElement.h"
#include "Raven/Math/AutomaticDifferentiation/AutoDifferentiation.h"
#include "Raven/Math/Geometry/BarycentricCoordinates.h"
#include "Raven/Math/Geometry/SimplexGeometry.h"
#include "Raven/Math/Numerical/LinearAlgebra/DenseEigen.h"
#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdio>
#include <limits>
#include <random>
#include <string>
#include <vector>

// テストでは using namespace を使わず、名前空間エイリアスと別名宣言で修飾します（AGENTS.md 3 章）。
namespace Continuum = Raven::ph::continuum;
namespace MathGeometry = Raven::math::geometry;
using MathDVec3 = Raven::math::DVec3;
using MathDMat3 = Raven::math::DMat3;
using ElementPositions = std::array<MathDVec3, 4>;
using ElementVector = std::array<double, 12>;
using ElementMatrix = Raven::math::DenseMatrix<double, 12>;

namespace
{
int g_FailureCount = 0;

void Check(bool condition, const std::string& name)
{
    if (condition == false)
    {
        std::printf("FAILED: %s\n", name.c_str());
        ++g_FailureCount;
    }
}

// 閾値（Baseline §8 CM02。開始時に固定し、実施中に緩めない）。
constexpr double SymmetryTolerance = 1e-14;
constexpr double RigidForceTolerance = 1e-12;
constexpr double NullEigenTolerance = 1e-10;
constexpr double ReferenceTolerance = 1e-12;
// Jacobi 法の収束判定（非対角の Frobenius ノルム / ‖A‖_F）。
constexpr double JacobiTolerance = 1e-15;

struct ElementCase
{
    std::string m_Name;
    ElementPositions m_Positions;
};

struct MaterialCase
{
    const char* m_Name;
    double m_YoungsModulus;
    double m_PoissonRatio;
};

constexpr std::array<MaterialCase, 3> MaterialCases{{
    {"E=1 nu=0.3", 1.0, 0.3},
    {"E=1 nu=0.49", 1.0, 0.49},
    {"E=2e11 nu=0.3", 2e11, 0.3},
}};

ElementPositions Transform(const ElementPositions& positions, double scale, const MathDVec3& offset)
{
    ElementPositions result;
    for (std::size_t i = 0; i < 4; ++i)
    {
        result[i] = positions[i] * scale + offset;
    }
    return result;
}

// 正の向きの要素群です。単位直角四面体、正四面体、固定 seed で頂点を揺らした要素、平たい要素、平行移動・拡大縮小した要素。
std::vector<ElementCase> MakeElementCases()
{
    std::vector<ElementCase> cases;
    const ElementPositions corner{MathDVec3{0.0, 0.0, 0.0}, MathDVec3{1.0, 0.0, 0.0}, MathDVec3{0.0, 1.0, 0.0}, MathDVec3{0.0, 0.0, 1.0}};
    cases.push_back({"corner", corner});
    const double s = 1.0 / std::sqrt(2.0);
    cases.push_back({"regular", {MathDVec3{1.0, 0.0, -s}, MathDVec3{0.0, 1.0, s}, MathDVec3{-1.0, 0.0, -s}, MathDVec3{0.0, -1.0, s}}});
    std::mt19937 random(20261219);
    std::uniform_real_distribution<double> jitter(-0.2, 0.2);
    for (int sample = 0; sample < 5; ++sample)
    {
        ElementPositions positions = corner;
        for (MathDVec3& position : positions)
        {
            position = position + MathDVec3{jitter(random), jitter(random), jitter(random)};
        }
        cases.push_back({"jittered " + std::to_string(sample), positions});
    }
    cases.push_back({"flat", {MathDVec3{0.0, 0.0, 0.0}, MathDVec3{1.0, 0.0, 0.0}, MathDVec3{0.0, 1.0, 0.0}, MathDVec3{0.3, 0.3, 0.02}}});
    cases.push_back({"translated", Transform(cases[2].m_Positions, 1.0, MathDVec3{1e3, -2e3, 5e2})});
    cases.push_back({"scaled 1e-3", Transform(cases[3].m_Positions, 1e-3, MathDVec3{0.0, 0.0, 0.0})});
    // 正の向きか（揺らした要素も向きが変わっていないこと）をテストの前提として確かめます。
    for (const ElementCase& item : cases)
    {
        const ElementPositions& p = item.m_Positions;
        Check(MathGeometry::SignedTetrahedronVolume(p[0], p[1], p[2], p[3]) > 0.0, "precondition: positive orientation " + item.m_Name);
    }
    return cases;
}

double MaxAbs(const ElementMatrix& matrix)
{
    double result = 0.0;
    for (const auto& row : matrix)
    {
        for (const double value : row)
        {
            result = std::max(result, std::abs(value));
        }
    }
    return result;
}

double MaxAbs(const ElementVector& vector)
{
    double result = 0.0;
    for (const double value : vector)
    {
        result = std::max(result, std::abs(value));
    }
    return result;
}

ElementVector Multiply(const ElementMatrix& matrix, const ElementVector& vector)
{
    ElementVector result{};
    for (std::size_t i = 0; i < 12; ++i)
    {
        for (std::size_t j = 0; j < 12; ++j)
        {
            result[i] += matrix[i][j] * vector[j];
        }
    }
    return result;
}

ElementVector RandomDisplacement(std::mt19937& random, double magnitude)
{
    std::uniform_real_distribution<double> distribution(-magnitude, magnitude);
    ElementVector displacement{};
    for (double& value : displacement)
    {
        value = distribution(random);
    }
    return displacement;
}

// 要素の弾性エネルギー V Ψ(ε(u)) を 12 自由度の関数として書いたものです（Dual・HyperDual で評価して AD の参照にします）。
struct ElementEnergy
{
    const Continuum::LinearTetElement* m_pElement = nullptr;
    double m_Lambda = 0.0;
    double m_Mu = 0.0;

    template<class TValue>
    TValue operator()(const std::array<TValue, 12>& u) const
    {
        TValue gradient[3][3]{};
        for (std::size_t node = 0; node < 4; ++node)
        {
            const MathDVec3& shape = m_pElement->m_ShapeGradients[node];
            const double components[3]{shape.x, shape.y, shape.z};
            for (std::size_t i = 0; i < 3; ++i)
            {
                for (std::size_t j = 0; j < 3; ++j)
                {
                    gradient[i][j] = gradient[i][j] + u[3 * node + i] * components[j];
                }
            }
        }
        TValue inner{};
        TValue trace{};
        for (std::size_t i = 0; i < 3; ++i)
        {
            for (std::size_t j = 0; j < 3; ++j)
            {
                const TValue strain = (gradient[i][j] + gradient[j][i]) * 0.5;
                inner = inner + strain * strain;
            }
            trace = trace + gradient[i][i];
        }
        return (inner * m_Mu + trace * trace * (0.5 * m_Lambda)) * m_pElement->m_RestVolume;
    }
};

// Sifakis & Barbič 2012 §4.2 式 4.7 の節点力（弾性力 = −内力）です。F = Ds Dm⁻¹ と線形弾性の P(F) = μ(F + Fᵀ − 2I) + λ tr(F − I) I
// （同 §3.2）から H = −W P Dm⁻ᵀ を作り、その列を節点 1〜3 の力、f0 = −(f1 + f2 + f3) とします。
// Ds = Dm + Du（Du は変位の辺行列 [u1 − u0, u2 − u0, u3 − u0]）なので F − I = Du Dm⁻¹ です。変形後の座標 X + u から Ds を作ると、
// 座標が 1e3 程度の要素で 1e3·ε 程度の桁落ちが F − I に入り、参照値自体が閾値 1e−12 を超えたため（初回実行で相対 1.5e−11。
// Roadmap §10 に記録）、F − I を Du Dm⁻¹ で直接作ります。P(F) は F − I だけで決まるので式は Sifakis–Barbič と同じです。
ElementVector SifakisElasticForce(const ElementPositions& rest, const ElementVector& displacement, double lambda, double mu)
{
    std::array<MathDVec3, 4> u;
    for (std::size_t node = 0; node < 4; ++node)
    {
        u[node] = MathDVec3{displacement[3 * node], displacement[3 * node + 1], displacement[3 * node + 2]};
    }
    const auto inverseRest = MathGeometry::InverseTetrahedronEdgeMatrix(rest[0], rest[1], rest[2], rest[3]);
    if (inverseRest.has_value() == false)
    {
        return ElementVector{};
    }
    const MathDMat3 deformationMinusIdentity = MathGeometry::TetrahedronEdgeMatrix(u[0], u[1], u[2], u[3]) * *inverseRest;
    MathDMat3 stress = (deformationMinusIdentity + deformationMinusIdentity.Transposed()) * mu;
    const double trace = deformationMinusIdentity.Trace();
    for (std::size_t i = 0; i < 3; ++i)
    {
        stress[i][i] += lambda * trace;
    }
    const double volume = std::abs(MathGeometry::TetrahedronEdgeMatrix(rest[0], rest[1], rest[2], rest[3]).Determinant()) / 6.0;
    const MathDMat3 h = stress * inverseRest->Transposed() * (-volume);
    ElementVector force{};
    for (std::size_t node = 1; node < 4; ++node)
    {
        for (std::size_t i = 0; i < 3; ++i)
        {
            force[3 * node + i] = h[i][node - 1];
            force[i] -= h[i][node - 1];
        }
    }
    return force;
}

void TestBuild(const std::vector<ElementCase>& cases)
{
    for (const ElementCase& item : cases)
    {
        const ElementPositions& p = item.m_Positions;
        const auto element = Continuum::BuildLinearTetElement(p);
        Check(element.HasValue(), "build: accepted " + item.m_Name);
        if (element.HasValue() == false)
        {
            continue;
        }
        const double volume = MathGeometry::SignedTetrahedronVolume(p[0], p[1], p[2], p[3]);
        Check(std::abs(element->m_RestVolume - volume) <= 1e-14 * volume, "build: rest volume == det(Dm) / 6 " + item.m_Name);
        // Σ∇N_a = 0（形状関数の和が 1）。
        MathDVec3 sum{0.0, 0.0, 0.0};
        double scale = 0.0;
        for (const MathDVec3& gradient : element->m_ShapeGradients)
        {
            sum = sum + gradient;
            scale = std::max(scale, gradient.Length());
        }
        Check(sum.Length() <= 1e-14 * scale, "build: sum of shape gradients == 0 " + item.m_Name);
    }
}

void TestFailures()
{
    const double nan = std::numeric_limits<double>::quiet_NaN();
    const double infinity = std::numeric_limits<double>::infinity();
    struct FailureCase
    {
        const char* m_Name;
        ElementPositions m_Positions;
        Continuum::ContinuumStatus m_Status;
    };
    const std::array<FailureCase, 6> cases{{
        {"failure: NaN coordinate", {MathDVec3{0.0, 0.0, 0.0}, MathDVec3{1.0, 0.0, 0.0}, MathDVec3{0.0, nan, 0.0}, MathDVec3{0.0, 0.0, 1.0}}, Continuum::ContinuumStatus::NonFiniteInput},
        {"failure: infinite coordinate", {MathDVec3{0.0, 0.0, 0.0}, MathDVec3{infinity, 0.0, 0.0}, MathDVec3{0.0, 1.0, 0.0}, MathDVec3{0.0, 0.0, 1.0}}, Continuum::ContinuumStatus::NonFiniteInput},
        {"failure: coplanar", {MathDVec3{0.0, 0.0, 0.0}, MathDVec3{1.0, 0.0, 0.0}, MathDVec3{0.0, 1.0, 0.0}, MathDVec3{0.3, 0.3, 0.0}}, Continuum::ContinuumStatus::DegenerateElement},
        {"failure: repeated vertex", {MathDVec3{0.0, 0.0, 0.0}, MathDVec3{1.0, 0.0, 0.0}, MathDVec3{1.0, 0.0, 0.0}, MathDVec3{0.0, 0.0, 1.0}}, Continuum::ContinuumStatus::DegenerateElement},
        {"failure: nearly coplanar (below 16 eps)", {MathDVec3{0.0, 0.0, 0.0}, MathDVec3{1.0, 0.0, 0.0}, MathDVec3{0.0, 1.0, 0.0}, MathDVec3{0.3, 0.3, 1e-15}}, Continuum::ContinuumStatus::DegenerateElement},
        {"failure: inverted (vertices 1 and 2 swapped)", {MathDVec3{0.0, 0.0, 0.0}, MathDVec3{0.0, 1.0, 0.0}, MathDVec3{1.0, 0.0, 0.0}, MathDVec3{0.0, 0.0, 1.0}}, Continuum::ContinuumStatus::InvertedElement},
    }};
    for (const FailureCase& item : cases)
    {
        const auto element = Continuum::BuildLinearTetElement(item.m_Positions);
        Check(element.HasValue() == false, item.m_Name);
        if (element.HasValue() == false)
        {
            Check(element.GetError().m_Status == item.m_Status, item.m_Name);
            Check(element.GetError().m_Element == Continuum::ContinuumError::NoElement, item.m_Name);
        }
    }
    // 判定は辺長で正規化しているので、相似な小さい・大きい要素は受理されます。
    const ElementPositions corner{MathDVec3{0.0, 0.0, 0.0}, MathDVec3{1.0, 0.0, 0.0}, MathDVec3{0.0, 1.0, 0.0}, MathDVec3{0.0, 0.0, 1.0}};
    Check(Continuum::BuildLinearTetElement(Transform(corner, 1e-100, MathDVec3{0.0, 0.0, 0.0})).HasValue(), "failure: tiny similar element accepted");
    Check(Continuum::BuildLinearTetElement(Transform(corner, 1e100, MathDVec3{0.0, 0.0, 0.0})).HasValue(), "failure: huge similar element accepted");
}

void TestElement(const ElementCase& item, const MaterialCase& materialCase)
{
    const std::string name = item.m_Name + " / " + materialCase.m_Name;
    const auto element = Continuum::BuildLinearTetElement(item.m_Positions);
    const auto material = Continuum::MakeLinearElasticMaterial(materialCase.m_YoungsModulus, materialCase.m_PoissonRatio);
    if (element.HasValue() == false || material.HasValue() == false)
    {
        Check(false, "setup " + name);
        return;
    }
    const ElementMatrix stiffness = Continuum::ComputeElementStiffness(*element, *material);
    const double stiffnessScale = MaxAbs(stiffness);

    // Ke の対称性。
    double asymmetry = 0.0;
    for (std::size_t i = 0; i < 12; ++i)
    {
        for (std::size_t j = 0; j < 12; ++j)
        {
            asymmetry = std::max(asymmetry, std::abs(stiffness[i][j] - stiffness[j][i]));
        }
    }
    Check(asymmetry <= SymmetryTolerance * stiffnessScale, "stiffness symmetric " + name);

    // 剛体並進 3 と微小回転 3（u = ω × x、線形化した回転）で内力がゼロ。
    std::vector<ElementVector> rigidModes;
    for (std::size_t axis = 0; axis < 3; ++axis)
    {
        ElementVector translation{};
        for (std::size_t node = 0; node < 4; ++node)
        {
            translation[3 * node + axis] = 1.0;
        }
        rigidModes.push_back(translation);
    }
    for (std::size_t axis = 0; axis < 3; ++axis)
    {
        MathDVec3 omega{0.0, 0.0, 0.0};
        (axis == 0 ? omega.x : axis == 1 ? omega.y : omega.z) = 1.0;
        ElementVector rotation{};
        for (std::size_t node = 0; node < 4; ++node)
        {
            const MathDVec3 velocity = MathDVec3::Cross(omega, item.m_Positions[node]);
            rotation[3 * node] = velocity.x;
            rotation[3 * node + 1] = velocity.y;
            rotation[3 * node + 2] = velocity.z;
        }
        rigidModes.push_back(rotation);
    }
    for (std::size_t mode = 0; mode < rigidModes.size(); ++mode)
    {
        const ElementVector& u = rigidModes[mode];
        const double bound = RigidForceTolerance * stiffnessScale * MaxAbs(u);
        Check(MaxAbs(Multiply(stiffness, u)) <= bound, "rigid mode " + std::to_string(mode) + " Ke u == 0 " + name);
        Check(MaxAbs(Continuum::ComputeElementInternalForce(*element, *material, u)) <= bound, "rigid mode " + std::to_string(mode) + " internal force == 0 " + name);
    }

    // 零固有値がちょうど 6 個で、残りは正。
    const auto eigen = Raven::math::JacobiEigenvalue(stiffness, JacobiTolerance, 200);
    Check(eigen.has_value() && eigen->m_Converged, "eigen converged " + name);
    if (eigen.has_value())
    {
        const double largest = eigen->m_Values[11];
        int zeroCount = 0;
        bool hasNegative = false;
        for (const double value : eigen->m_Values)
        {
            if (std::abs(value) <= NullEigenTolerance * largest)
            {
                ++zeroCount;
            }
            else if (value < 0.0)
            {
                hasNegative = true;
            }
        }
        Check(zeroCount == 6 && hasNegative == false, "six zero eigenvalues, rest positive " + name);
    }

    // AD 参照（エネルギーの勾配 = 内力、Hessian = Ke）と、Sifakis–Barbič の節点力式との一致。
    const ElementEnergy energy{&*element, material->m_Lambda, material->m_Mu};
    std::mt19937 random(7);
    // AD の Hessian は u に依らない（エネルギーが u の 2 次式）。
    const ElementMatrix hessian = Raven::math::AutoHessian(energy, ElementVector{});
    double hessianDifference = 0.0;
    for (std::size_t i = 0; i < 12; ++i)
    {
        for (std::size_t j = 0; j < 12; ++j)
        {
            hessianDifference = std::max(hessianDifference, std::abs(hessian[i][j] - stiffness[i][j]));
        }
    }
    Check(hessianDifference <= ReferenceTolerance * stiffnessScale, "Ke == AD Hessian of element energy " + name);
    for (int sample = 0; sample < 4; ++sample)
    {
        const ElementVector u = RandomDisplacement(random, 0.1);
        const ElementVector force = Continuum::ComputeElementInternalForce(*element, *material, u);
        const ElementVector product = Multiply(stiffness, u);
        const double forceScale = MaxAbs(force);
        double productDifference = 0.0;
        for (std::size_t i = 0; i < 12; ++i)
        {
            productDifference = std::max(productDifference, std::abs(force[i] - product[i]));
        }
        Check(productDifference <= ReferenceTolerance * forceScale, "internal force == Ke u " + name);

        const auto gradient = Raven::math::AutoGradient(energy, u);
        double gradientDifference = 0.0;
        for (std::size_t i = 0; i < 12; ++i)
        {
            gradientDifference = std::max(gradientDifference, std::abs(gradient.m_Gradient[i] - force[i]));
        }
        Check(gradientDifference <= ReferenceTolerance * forceScale, "internal force == AD gradient of element energy " + name);

        const ElementVector elastic = SifakisElasticForce(item.m_Positions, u, material->m_Lambda, material->m_Mu);
        double sifakisDifference = 0.0;
        for (std::size_t i = 0; i < 12; ++i)
        {
            sifakisDifference = std::max(sifakisDifference, std::abs(-elastic[i] - force[i]));
        }
        Check(sifakisDifference <= ReferenceTolerance * forceScale, "internal force == -(Sifakis-Barbic H = -W P Dm^-T) " + name);
    }

    // 一次の変位場 u = A x + b では ε = sym(A)（要素の再現性）。
    std::uniform_real_distribution<double> distribution(-1.0, 1.0);
    MathDMat3 a;
    for (std::size_t i = 0; i < 3; ++i)
    {
        for (std::size_t j = 0; j < 3; ++j)
        {
            a[i][j] = distribution(random);
        }
    }
    const MathDVec3 b{distribution(random), distribution(random), distribution(random)};
    ElementVector linear{};
    for (std::size_t node = 0; node < 4; ++node)
    {
        const MathDVec3 value = a * item.m_Positions[node] + b;
        linear[3 * node] = value.x;
        linear[3 * node + 1] = value.y;
        linear[3 * node + 2] = value.z;
    }
    const MathDMat3 strain = Continuum::ComputeElementStrain(*element, linear);
    double strainDifference = 0.0;
    for (std::size_t i = 0; i < 3; ++i)
    {
        for (std::size_t j = 0; j < 3; ++j)
        {
            strainDifference = std::max(strainDifference, std::abs(strain[i][j] - 0.5 * (a[i][j] + a[j][i])));
        }
    }
    // 平行移動した要素では座標が 1e3 程度なので、x と b の大きさに比例した丸め誤差を許します。
    double positionScale = 1.0;
    for (const MathDVec3& position : item.m_Positions)
    {
        positionScale = std::max({positionScale, std::abs(position.x), std::abs(position.y), std::abs(position.z)});
    }
    double gradientScale = 0.0;
    for (const MathDVec3& gradient : element->m_ShapeGradients)
    {
        gradientScale = std::max(gradientScale, gradient.Length());
    }
    Check(strainDifference <= ReferenceTolerance * positionScale * gradientScale, "linear field reproduces strain sym(A) " + name);
}
}

int main()
{
    const std::vector<ElementCase> cases = MakeElementCases();
    TestBuild(cases);
    TestFailures();
    for (const ElementCase& item : cases)
    {
        for (const MaterialCase& material : MaterialCases)
        {
            TestElement(item, material);
        }
    }
    if (g_FailureCount != 0)
    {
        std::printf("ContinuumElementTests: %d failure(s)\n", g_FailureCount);
        return 1;
    }
    std::printf("ContinuumElementTests: all passed\n");
    return 0;
}
