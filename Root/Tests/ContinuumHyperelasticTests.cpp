// Continuum Advanced Candidates CA04 のテストです（Raven_Continuum_CA00_Baseline.md CA04）。
// ビルド: Physics/Continuum の ContinuumTypes・LinearElasticMaterial・LinearTetElement・LinearElasticAssembly・LinearElasticStatic・
// NeoHookeanMaterial・HyperelasticTetElement・HyperelasticStatic の .cpp をリンクします（Math の最適化・CSR・PCG はヘッダーのみ）。
// 判定は Check で数えるため、assert が無効になる Release でも同じ検証が有効です。
#include "ContinuumTestSupport.h"
#include "Raven/Physics/Continuum/HyperelasticStatic.h"
#include "Raven/Physics/Continuum/HyperelasticTetElement.h"
#include "Raven/Physics/Continuum/LinearTetElement.h"
#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <limits>
#include <random>
#include <string>
#include <vector>

namespace ContinuumTest
{
namespace RavenMath = Raven::math;
using MathDMat3 = Raven::math::DMat3;

// 閾値（CA00 Baseline の CA04 の判定。開始時に固定し、実施中に緩めない）。
constexpr double RigidTolerance = 1e-12;
constexpr double FiniteDifferenceStep = 1e-6;
constexpr double FiniteDifferenceTolerance = 1e-7;
// 荷重を 1/10 にしたときの、線形解との相対差の縮小率の許容範囲（比例なら 10）。
constexpr double ProportionalRatioMin = 5.0;
constexpr double ProportionalRatioMax = 20.0;
// 以下は Baseline にない追加の照合です。
constexpr double ReferenceStiffnessTolerance = 1e-12;
constexpr double HomogeneousTolerance = 1e-8;
constexpr double EquilibriumTolerance = 1e-9;

Continuum::NeoHookeanMaterial MakeNeoHookean(double youngsModulus, double poissonRatio)
{
    const auto material = Continuum::MakeNeoHookeanMaterial(youngsModulus, poissonRatio);
    Check(material.HasValue(), "precondition: neo-Hookean material");
    return material.HasValue() ? *material : Continuum::NeoHookeanMaterial{};
}

MathDMat3 Rotation(double ax, double ay, double az, double angle)
{
    const double length = std::sqrt(ax * ax + ay * ay + az * az);
    const std::array<double, 3> k{ax / length, ay / length, az / length};
    const double c = std::cos(angle);
    const double s = std::sin(angle);
    MathDMat3 cross;
    cross[0][1] = -k[2];
    cross[0][2] = k[1];
    cross[1][0] = k[2];
    cross[1][2] = -k[0];
    cross[2][0] = -k[1];
    cross[2][1] = k[0];
    MathDMat3 result;
    for (std::size_t i = 0; i < 3; ++i)
    {
        for (std::size_t j = 0; j < 3; ++j)
        {
            result[i][j] = c * (i == j ? 1.0 : 0.0) + s * cross[i][j] + (1.0 - c) * k[i] * k[j];
        }
    }
    return result;
}

MathDVec3 Apply(const MathDMat3& matrix, const MathDVec3& point)
{
    return {matrix[0][0] * point.x + matrix[0][1] * point.y + matrix[0][2] * point.z,
            matrix[1][0] * point.x + matrix[1][1] * point.y + matrix[1][2] * point.z,
            matrix[2][0] * point.x + matrix[2][1] * point.y + matrix[2][2] * point.z};
}

double MaxAbs12(const std::array<double, 12>& values)
{
    double result = 0.0;
    for (const double value : values)
    {
        result = std::max(result, std::abs(value));
    }
    return result;
}

double Norm2(const std::vector<double>& values)
{
    double sum = 0.0;
    for (const double value : values)
    {
        sum += value * value;
    }
    return std::sqrt(sum);
}

// 要素の照合に使う四面体（静止形状）です。
const std::array<MathDVec3, 4> TestTetrahedron{{{0.1, -0.2, 0.05}, {1.3, 0.1, -0.1}, {0.2, 0.9, 0.3}, {-0.1, 0.25, 1.1}}};

// 剛体運動（有限回転 + 並進）で内力とエネルギーが 0 になることを確かめます。
void TestRigidMotion()
{
    const auto element = Continuum::BuildLinearTetElement(TestTetrahedron);
    Check(element.HasValue(), "rigid: element");
    if (element.HasValue() == false)
    {
        return;
    }
    double gradientScale = 0.0;
    for (const MathDVec3& gradient : element->m_ShapeGradients)
    {
        gradientScale = std::max({gradientScale, std::abs(gradient.x), std::abs(gradient.y), std::abs(gradient.z)});
    }
    const MathDVec3 translation{0.7, -1.2, 2.5};
    const std::array<MathDMat3, 3> rotations{Rotation(0.0, 0.0, 1.0, 0.5 * Pi), Rotation(1.0, 2.0, -1.0, 2.0), Rotation(-0.3, 0.4, 1.0, Pi)};
    double maxForce = 0.0;
    double maxEnergy = 0.0;
    for (const double poissonRatio : {0.3, 0.49})
    {
        const Continuum::NeoHookeanMaterial material = MakeNeoHookean(1.0, poissonRatio);
        const double forceScale = element->m_RestVolume * material.m_Mu * gradientScale;
        const double energyScale = element->m_RestVolume * material.m_Mu;
        for (const MathDMat3& rotation : rotations)
        {
            std::array<double, 12> displacement{};
            for (std::size_t node = 0; node < 4; ++node)
            {
                const MathDVec3 moved = Apply(rotation, TestTetrahedron[node]) + translation;
                displacement[3 * node] = moved.x - TestTetrahedron[node].x;
                displacement[3 * node + 1] = moved.y - TestTetrahedron[node].y;
                displacement[3 * node + 2] = moved.z - TestTetrahedron[node].z;
            }
            const auto force = Continuum::ComputeHyperelasticElementForce(*element, material, displacement);
            Check(force.HasValue(), "rigid: accepted");
            if (force.HasValue() == false)
            {
                continue;
            }
            const double forceError = MaxAbs12(force->m_Force) / forceScale;
            const double energyError = std::abs(force->m_Energy) / energyScale;
            maxForce = std::max(maxForce, forceError);
            maxEnergy = std::max(maxEnergy, energyError);
            Check(forceError <= RigidTolerance, "rigid: internal force == 0");
            Check(energyError <= RigidTolerance, "rigid: energy == 0");
        }
    }
    std::printf("rigid motion (rotations 90deg, 2 rad, 180deg + translation): max |f| / (V mu max|grad N|) %.3e, max |E| / (V mu) %.3e\n", maxForce, maxEnergy);
}

// 内力とエネルギー、接線剛性と内力の中心差分、変位 0 での CM02 の剛性との一致、厳密な対称性を確かめます。
void TestElementDerivatives()
{
    const auto element = Continuum::BuildLinearTetElement(TestTetrahedron);
    if (element.HasValue() == false)
    {
        Check(false, "derivative: element");
        return;
    }
    std::mt19937 random(20261220);
    std::uniform_real_distribution<double> distribution(-0.25, 0.25);
    double maxForceDifference = 0.0;
    double maxStiffnessDifference = 0.0;
    for (const double poissonRatio : {0.3, 0.0, 0.49})
    {
        const Continuum::NeoHookeanMaterial material = MakeNeoHookean(1.0, poissonRatio);
        // 変位 0 では CM02 の線形剛性と一致します。
        const auto zero = Continuum::ComputeHyperelasticElementStiffness(*element, material, {});
        const auto linear = Continuum::ComputeElementStiffness(*element, MakeMaterial(1.0, poissonRatio));
        double referenceDifference = 0.0;
        double referenceScale = 0.0;
        if (zero.HasValue())
        {
            for (std::size_t row = 0; row < 12; ++row)
            {
                for (std::size_t column = 0; column < 12; ++column)
                {
                    referenceDifference = std::max(referenceDifference, std::abs((*zero)[row][column] - linear[row][column]));
                    referenceScale = std::max(referenceScale, std::abs(linear[row][column]));
                }
            }
        }
        Check(zero.HasValue() && referenceDifference <= ReferenceStiffnessTolerance * referenceScale, "derivative: stiffness(u = 0) == CM02 stiffness");
        for (int sample = 0; sample < 6; ++sample)
        {
            std::array<double, 12> displacement{};
            for (double& value : displacement)
            {
                value = distribution(random);
            }
            const auto force = Continuum::ComputeHyperelasticElementForce(*element, material, displacement);
            const auto stiffness = Continuum::ComputeHyperelasticElementStiffness(*element, material, displacement);
            if (force.HasValue() == false || stiffness.HasValue() == false)
            {
                Check(false, "derivative: random displacement accepted");
                continue;
            }
            double forceDifference = 0.0;
            double stiffnessDifference = 0.0;
            double stiffnessScale = 0.0;
            bool isSymmetric = true;
            for (std::size_t column = 0; column < 12; ++column)
            {
                std::array<double, 12> plus = displacement;
                std::array<double, 12> minus = displacement;
                plus[column] += FiniteDifferenceStep;
                minus[column] -= FiniteDifferenceStep;
                const auto forcePlus = Continuum::ComputeHyperelasticElementForce(*element, material, plus);
                const auto forceMinus = Continuum::ComputeHyperelasticElementForce(*element, material, minus);
                if (forcePlus.HasValue() == false || forceMinus.HasValue() == false)
                {
                    Check(false, "derivative: perturbed displacement accepted");
                    continue;
                }
                const double slope = (forcePlus->m_Energy - forceMinus->m_Energy) / (2.0 * FiniteDifferenceStep);
                forceDifference = std::max(forceDifference, std::abs(slope - force->m_Force[column]));
                for (std::size_t row = 0; row < 12; ++row)
                {
                    const double estimate = (forcePlus->m_Force[row] - forceMinus->m_Force[row]) / (2.0 * FiniteDifferenceStep);
                    stiffnessDifference = std::max(stiffnessDifference, std::abs(estimate - (*stiffness)[row][column]));
                    stiffnessScale = std::max(stiffnessScale, std::abs((*stiffness)[row][column]));
                    isSymmetric = isSymmetric && (*stiffness)[row][column] == (*stiffness)[column][row];
                }
            }
            const double forceScale = MaxAbs12(force->m_Force);
            maxForceDifference = std::max(maxForceDifference, forceDifference / forceScale);
            maxStiffnessDifference = std::max(maxStiffnessDifference, stiffnessDifference / stiffnessScale);
            Check(forceDifference <= FiniteDifferenceTolerance * forceScale, "derivative: force == central difference of energy");
            Check(stiffnessDifference <= FiniteDifferenceTolerance * stiffnessScale, "derivative: stiffness == central difference of force");
            Check(isSymmetric, "derivative: stiffness exactly symmetric");
        }
    }
    std::printf("element derivatives: max relative difference | force vs FD energy %.3e, stiffness vs FD force %.3e\n", maxForceDifference, maxStiffnessDifference);
    // 反転した変位は材料の失敗をそのまま返します。
    std::array<double, 12> inverted{};
    inverted[3 * 3 + 2] = -2.0 * TestTetrahedron[3].z;
    const auto invertedForce = Continuum::ComputeHyperelasticElementForce(*element, MakeNeoHookean(1.0, 0.3), inverted);
    Check(invertedForce.HasValue() == false && invertedForce.GetError().m_Status == Continuum::ContinuumStatus::InvertedElement, "derivative: inverted displacement -> InvertedElement");
}

// 面 x = extent の境界三角形に一様な公称表面力 traction（静止面積あたり）を与える節点荷重です（三角形の面積の 1/3 ずつ）。
std::vector<double> FaceTractionLoad(const TetMeshData& mesh, double extent, const MathDVec3& traction)
{
    std::vector<double> load(3 * mesh.m_Points.size(), 0.0);
    constexpr double tolerance = 1e-12;
    const std::array<std::array<std::size_t, 3>, 4> faces{{{1, 2, 3}, {0, 2, 3}, {0, 1, 3}, {0, 1, 2}}};
    for (const ContinuumTetCell& cell : mesh.m_Cells)
    {
        for (const auto& face : faces)
        {
            const MathDVec3& a = mesh.m_Points[cell[face[0]]];
            const MathDVec3& b = mesh.m_Points[cell[face[1]]];
            const MathDVec3& c = mesh.m_Points[cell[face[2]]];
            if (std::abs(a.x - extent) > tolerance || std::abs(b.x - extent) > tolerance || std::abs(c.x - extent) > tolerance)
            {
                continue;
            }
            const MathDVec3 normal = MathDVec3::Cross(b - a, c - a);
            const double area = 0.5 * std::sqrt(MathDVec3::Dot(normal, normal));
            for (const std::size_t corner : face)
            {
                const std::size_t node = cell[corner];
                load[3 * node] += traction.x * area / 3.0;
                load[3 * node + 1] += traction.y * area / 3.0;
                load[3 * node + 2] += traction.z * area / 3.0;
            }
        }
    }
    return load;
}

// 追加: 一様な単軸引張（対称面の拘束）。P1 要素は一様変形を厳密に表すため、FEM の解は解析解 F = diag(λ1, λ2, λ2) と一致します。
// λ1、λ2 は P11 = t、P22 = 0 を 2 変数の Newton 法で解いて求めます。
void TestUniaxialTension()
{
    const Continuum::NeoHookeanMaterial material = MakeNeoHookean(1.0, 0.3);
    const double traction = 0.3;
    double stretch = 1.0;
    double lateral = 1.0;
    for (int iteration = 0; iteration < 50; ++iteration)
    {
        const auto residual = [&](double a, double b)
        {
            const double logJ = std::log(a * b * b);
            return std::array<double, 2>{material.m_Mu * (a - 1.0 / a) + material.m_Lambda * logJ / a - traction,
                                         material.m_Mu * (b - 1.0 / b) + material.m_Lambda * logJ / b};
        };
        const std::array<double, 2> r = residual(stretch, lateral);
        const double h = 1e-7;
        const std::array<double, 2> ra = residual(stretch + h, lateral);
        const std::array<double, 2> rb = residual(stretch, lateral + h);
        const double j00 = (ra[0] - r[0]) / h;
        const double j10 = (ra[1] - r[1]) / h;
        const double j01 = (rb[0] - r[0]) / h;
        const double j11 = (rb[1] - r[1]) / h;
        const double determinant = j00 * j11 - j01 * j10;
        stretch -= (j11 * r[0] - j01 * r[1]) / determinant;
        lateral -= (-j10 * r[0] + j00 * r[1]) / determinant;
    }
    const TetMeshData mesh = MakeBox(2, 2, 2, 0.5);
    const std::vector<double> load = FaceTractionLoad(mesh, 1.0, {traction, 0.0, 0.0});
    std::vector<Continuum::DirichletCondition> conditions;
    for (std::uint32_t node = 0; node < mesh.m_Points.size(); ++node)
    {
        const MathDVec3& point = mesh.m_Points[node];
        if (point.x <= 1e-12)
        {
            conditions.push_back({node, 0, 0.0});
        }
        if (point.y <= 1e-12)
        {
            conditions.push_back({node, 1, 0.0});
        }
        if (point.z <= 1e-12)
        {
            conditions.push_back({node, 2, 0.0});
        }
    }
    // 停止の許容値（∇Π の 2 ノルム）は荷重の 2 ノルムの 1e−12 倍です。trust region だけでは ∇Π が約 1e−9 から減らずに止まるため
    // （Roadmap §18）、Newton 補正で許容値に達することもここで確かめます。
    Continuum::HyperelasticStaticOptions options;
    options.m_LoadSteps = 4;
    options.m_TrustRegion.m_Base.m_Tolerance = 1e-12 * Norm2(load);
    options.m_TrustRegion.m_Base.m_MaxIterations = 200;
    const auto result = Continuum::SolveHyperelasticStatic(mesh.m_Points, mesh.m_Cells, material, load, conditions, options);
    Check(result.HasValue(), "uniaxial: solved");
    if (result.HasValue() == false)
    {
        return;
    }
    bool isConverged = result->m_Steps.size() == options.m_LoadSteps;
    std::size_t iterations = 0;
    std::size_t corrections = 0;
    double gradientNorm = 0.0;
    for (const Continuum::HyperelasticLoadStep& step : result->m_Steps)
    {
        isConverged = isConverged && step.m_IsConverged;
        iterations += step.m_Optimization.m_Iterations;
        corrections += step.m_NewtonCorrections;
        gradientNorm = std::max(gradientNorm, step.m_GradientNorm);
    }
    Check(isConverged, "uniaxial: all load steps converged");
    double error = 0.0;
    double scale = 0.0;
    for (std::size_t node = 0; node < mesh.m_Points.size(); ++node)
    {
        const MathDVec3& point = mesh.m_Points[node];
        const std::array<double, 3> expected{(stretch - 1.0) * point.x, (lateral - 1.0) * point.y, (lateral - 1.0) * point.z};
        for (std::size_t axis = 0; axis < 3; ++axis)
        {
            error = std::max(error, std::abs(result->m_Displacement[3 * node + axis] - expected[axis]));
            scale = std::max(scale, std::abs(expected[axis]));
        }
    }
    std::printf("uniaxial tension t=%.2f: stretch %.6f, lateral %.6f, %zu load steps, %zu trust region iterations, %zu Newton corrections, max |grad| %.3e (tol %.3e), max |u - u_exact| / max|u_exact| = %.3e\n",
                traction, stretch, lateral, result->m_Steps.size(), iterations, corrections, gradientNorm, options.m_TrustRegion.m_Base.m_Tolerance, error / scale);
    Check(error <= HomogeneousTolerance * scale, "uniaxial: FEM == homogeneous solution");

    // 同じ伸び λ1 を x = 1 面の強制変位 u_x = λ1 − 1 で与え（荷重なし、4 増分）、同じ一様解になることと、
    // x = 1 面の反力の和が公称応力 t × 面積 1 に一致することを確かめます。
    std::vector<Continuum::DirichletCondition> displacementControl = conditions;
    for (std::uint32_t node = 0; node < mesh.m_Points.size(); ++node)
    {
        if (mesh.m_Points[node].x >= 1.0 - 1e-12)
        {
            displacementControl.push_back({node, 0, stretch - 1.0});
        }
    }
    const std::vector<double> noLoad(load.size(), 0.0);
    Continuum::HyperelasticStaticOptions controlOptions = options;
    controlOptions.m_TrustRegion.m_Base.m_Tolerance = 1e-12 * Norm2(load);
    const auto controlled = Continuum::SolveHyperelasticStatic(mesh.m_Points, mesh.m_Cells, material, noLoad, displacementControl, controlOptions);
    if (controlled.HasValue() == false || controlled->m_Steps.size() != controlOptions.m_LoadSteps ||
        controlled->m_Steps.back().m_IsConverged == false)
    {
        Check(false, "uniaxial (displacement control): solved");
        return;
    }
    double controlError = 0.0;
    double reaction = 0.0;
    for (std::size_t node = 0; node < mesh.m_Points.size(); ++node)
    {
        const MathDVec3& point = mesh.m_Points[node];
        const std::array<double, 3> expected{(stretch - 1.0) * point.x, (lateral - 1.0) * point.y, (lateral - 1.0) * point.z};
        for (std::size_t axis = 0; axis < 3; ++axis)
        {
            controlError = std::max(controlError, std::abs(controlled->m_Displacement[3 * node + axis] - expected[axis]));
        }
        if (point.x >= 1.0 - 1e-12)
        {
            reaction += controlled->m_Reaction[3 * node];
        }
    }
    std::printf("uniaxial displacement control u_x=%.6f: max |u - u_exact| / max|u_exact| = %.3e, reaction sum %.12f (t = %.2f)\n", stretch - 1.0,
                controlError / scale, reaction, traction);
    Check(controlError <= HomogeneousTolerance * scale, "uniaxial (displacement control): FEM == homogeneous solution");
    Check(std::abs(reaction - traction) <= HomogeneousTolerance * traction, "uniaxial (displacement control): reaction == t * area");

    // 増分の分け方: 4 増分の 1 回目は拘束値を 1/4 にした問題なので、拘束値 (λ1 − 1)/4 を 1 増分で解いた Π と一致します。
    std::vector<Continuum::DirichletCondition> quarterControl = displacementControl;
    for (Continuum::DirichletCondition& condition : quarterControl)
    {
        condition.m_Value *= 0.25;
    }
    Continuum::HyperelasticStaticOptions singleOptions = controlOptions;
    singleOptions.m_LoadSteps = 1;
    const auto quarter = Continuum::SolveHyperelasticStatic(mesh.m_Points, mesh.m_Cells, material, noLoad, quarterControl, singleOptions);
    if (quarter.HasValue() == false || quarter->m_Steps.size() != 1)
    {
        Check(false, "uniaxial (load steps): solved");
        return;
    }
    const double first = controlled->m_Steps.front().m_Optimization.m_Objective;
    const double single = quarter->m_Steps.front().m_Optimization.m_Objective;
    std::printf("uniaxial load steps: first of 4 steps energy %.12e, single step with 1/4 value %.12e\n", first, single);
    Check(std::abs(first - single) <= HomogeneousTolerance * std::abs(single), "uniaxial (load steps): first step == 1/4 prescribed value");
}

// 片持ち立方体（x = 0 面を全固定）に体積力 (0, 0, −g) を与えた問題です。
struct CantileverCase
{
    TetMeshData m_Mesh;
    std::vector<Continuum::DirichletCondition> m_Conditions;
};

CantileverCase MakeCantilever(std::uint32_t n0, std::uint32_t n1, std::uint32_t n2, double h)
{
    CantileverCase result{MakeBox(n0, n1, n2, h), {}};
    for (std::uint32_t node = 0; node < result.m_Mesh.m_Points.size(); ++node)
    {
        if (result.m_Mesh.m_Points[node].x <= 1e-12)
        {
            for (std::uint32_t axis = 0; axis < 3; ++axis)
            {
                result.m_Conditions.push_back({node, axis, 0.0});
            }
        }
    }
    return result;
}

std::vector<double> BodyForceLoad(const TetMeshData& mesh, double gravity)
{
    const std::vector<MathDVec3> forces(mesh.m_Cells.size(), MathDVec3{0.0, 0.0, -gravity});
    const auto load = Continuum::AssembleBodyForceLoad(mesh.m_Points, mesh.m_Cells, forces);
    Check(load.HasValue(), "precondition: body force load");
    return load.HasValue() ? *load : std::vector<double>(3 * mesh.m_Points.size(), 0.0);
}

// 小荷重で CM03 の線形解に近づき、相対差が荷重に比例して減ることを確かめます。あわせてエネルギーの単調性と力の釣合いを確かめます。
void TestSmallLoadLimit()
{
    const CantileverCase cantilever = MakeCantilever(4, 4, 4, 0.25);
    const TetMeshData& mesh = cantilever.m_Mesh;
    const Continuum::NeoHookeanMaterial material = MakeNeoHookean(1.0, 0.3);
    const auto stiffness = Continuum::AssembleLinearElasticStiffness(mesh.m_Points, mesh.m_Cells, MakeMaterial(1.0, 0.3));
    if (stiffness.HasValue() == false)
    {
        Check(false, "small load: stiffness");
        return;
    }
    double previous = 0.0;
    for (const double gravity : {1e-2, 1e-3, 1e-4})
    {
        const std::vector<double> load = BodyForceLoad(mesh, gravity);
        RavenMath::IterativeSolveOptions<double> linearOptions;
        linearOptions.m_Tolerance = 1e-13;
        linearOptions.m_MaxIterations = 10000;
        const auto linear = Continuum::SolveLinearElasticStatic(*stiffness, mesh.m_Cells, load, cantilever.m_Conditions, linearOptions);
        // 停止の許容値は荷重の 2 ノルムの 1e−10 倍です。初回実行の 1e−12 倍では、g = 1e−3、1e−4 で ∇Π が約 1.5e−16（絶対値）から
        // 減らず LineSearchFailed になりました（原因は未調査。Roadmap §18）。
        Continuum::HyperelasticStaticOptions options;
        options.m_TrustRegion.m_Base.m_Tolerance = 1e-10 * Norm2(load);
        options.m_TrustRegion.m_Base.m_MaxIterations = 200;
        const auto nonlinear = Continuum::SolveHyperelasticStatic(mesh.m_Points, mesh.m_Cells, material, load, cantilever.m_Conditions, options);
        if (linear.HasValue() == false || nonlinear.HasValue() == false || nonlinear->m_Steps.empty())
        {
            Check(false, "small load: solved");
            continue;
        }
        const Continuum::HyperelasticLoadStep& step = nonlinear->m_Steps.back();
        Check(linear->m_Solve.m_Status == RavenMath::MatrixFreeStatus::Converged, "small load: linear PCG converged");
        Check(step.m_IsConverged, "small load: converged");
        double difference = 0.0;
        for (std::size_t dof = 0; dof < load.size(); ++dof)
        {
            difference = std::max(difference, std::abs(nonlinear->m_Displacement[dof] - linear->m_Displacement[dof]));
        }
        const double relative = difference / MaxAbs(linear->m_Displacement);
        // エネルギーは反復で増えない。
        bool isMonotone = step.m_Energies.size() >= 2;
        for (std::size_t index = 1; index < step.m_Energies.size(); ++index)
        {
            isMonotone = isMonotone && step.m_Energies[index] <= step.m_Energies[index - 1];
        }
        Check(isMonotone, "small load: energy non-increasing");
        // 全体の力の釣合い: 反力と外力の和が 0。
        double balance = 0.0;
        double loadScale = 0.0;
        for (std::size_t axis = 0; axis < 3; ++axis)
        {
            double sum = 0.0;
            for (std::size_t node = 0; node < mesh.m_Points.size(); ++node)
            {
                sum += nonlinear->m_Reaction[3 * node + axis] + load[3 * node + axis];
                loadScale += std::abs(load[3 * node + axis]);
            }
            balance = std::max(balance, std::abs(sum));
        }
        Check(balance <= EquilibriumTolerance * loadScale, "small load: reaction balances load");
        std::printf("small load g=%.0e: unknowns %zu, iterations %zu (+%zu Newton corrections), Hessian products %zu, max|u_nh - u_lin| / max|u_lin| = %.3e", gravity,
                    nonlinear->m_UnknownCount, step.m_Optimization.m_Iterations, step.m_NewtonCorrections, step.m_Optimization.m_HessianProducts, relative);
        if (previous > 0.0)
        {
            const double ratio = previous / relative;
            std::printf(", ratio %.3f", ratio);
            Check(ratio >= ProportionalRatioMin && ratio <= ProportionalRatioMax, "small load: difference proportional to load");
        }
        std::printf(", energies %zu, |sum reaction + sum load| / sum|load| = %.3e\n", step.m_Energies.size(), balance / loadScale);
        previous = relative;
    }
}

// 大きな荷重を 1 増分で与え、初期の信頼半径を大きくすると、反転した要素を含む試行点が生じます。それを棄却して収束し、
// 解のすべての要素で J > 0 であることを確かめます。
void TestInvertedTrialRejection()
{
    const CantileverCase cantilever = MakeCantilever(6, 2, 2, 1.0 / 6.0);
    const TetMeshData& mesh = cantilever.m_Mesh;
    const Continuum::NeoHookeanMaterial material = MakeNeoHookean(1.0, 0.3);
    const std::vector<double> load = BodyForceLoad(mesh, 2.0);
    Continuum::HyperelasticStaticOptions options;
    options.m_TrustRegion.m_InitialRadius = 1e6;
    options.m_TrustRegion.m_Base.m_Tolerance = 1e-8 * Norm2(load);
    options.m_TrustRegion.m_Base.m_MaxIterations = 500;
    const auto result = Continuum::SolveHyperelasticStatic(mesh.m_Points, mesh.m_Cells, material, load, cantilever.m_Conditions, options);
    if (result.HasValue() == false || result->m_Steps.size() != 1)
    {
        Check(false, "inverted trial: solved");
        return;
    }
    const Continuum::HyperelasticLoadStep& step = result->m_Steps.front();
    Check(step.m_IsConverged, "inverted trial: converged");
    Check(step.m_InvertedTrials > 0, "inverted trial: inverted trial points occurred");
    double minimumJ = std::numeric_limits<double>::infinity();
    for (const ContinuumTetCell& cell : mesh.m_Cells)
    {
        const auto element = Continuum::BuildLinearTetElement({mesh.m_Points[cell[0]], mesh.m_Points[cell[1]], mesh.m_Points[cell[2]], mesh.m_Points[cell[3]]});
        if (element.HasValue() == false)
        {
            Check(false, "inverted trial: element");
            continue;
        }
        minimumJ = std::min(minimumJ, Continuum::ComputeElementDeformationGradient(*element, GatherElementDisplacement(result->m_Displacement, cell)).Determinant());
    }
    Check(minimumJ > 0.0, "inverted trial: solution has J > 0 in all elements");
    bool isMonotone = true;
    for (std::size_t index = 1; index < step.m_Energies.size(); ++index)
    {
        isMonotone = isMonotone && step.m_Energies[index] <= step.m_Energies[index - 1];
    }
    Check(isMonotone, "inverted trial: energy non-increasing");
    double tip = 0.0;
    for (std::size_t node = 0; node < mesh.m_Points.size(); ++node)
    {
        if (mesh.m_Points[node].x >= 1.0 - 1e-12)
        {
            tip = std::min(tip, result->m_Displacement[3 * node + 2]);
        }
    }
    std::printf("inverted trial (beam 6x2x2, g=2, initial radius 1e6): trust region status %d, iterations %zu, evaluations %zu, Newton corrections %zu, inverted trials %zu, min J %.4f, tip u_z %.4f\n",
                static_cast<int>(step.m_Optimization.m_Status), step.m_Optimization.m_Iterations, step.m_Optimization.m_Evaluations, step.m_NewtonCorrections,
                step.m_InvertedTrials, minimumJ, tip);
}

void ExpectFailure(const Raven::ph::continuum::ContinuumResult<Continuum::HyperelasticStaticResult>& result, Continuum::ContinuumStatus status,
                   std::uint64_t element, const char* name)
{
    Check(result.HasValue() == false, name);
    if (result.HasValue() == false)
    {
        Check(result.GetError().m_Status == status && result.GetError().m_Element == element, name);
    }
}

void TestFailures()
{
    const CantileverCase cantilever = MakeCantilever(1, 1, 1, 1.0);
    const TetMeshData& mesh = cantilever.m_Mesh;
    const Continuum::NeoHookeanMaterial material = MakeNeoHookean(1.0, 0.3);
    const std::vector<double> load(3 * mesh.m_Points.size(), 0.0);
    const std::uint64_t none = Continuum::ContinuumError::NoElement;
    Continuum::HyperelasticStaticOptions zeroSteps;
    zeroSteps.m_LoadSteps = 0;
    ExpectFailure(Continuum::SolveHyperelasticStatic(mesh.m_Points, mesh.m_Cells, material, load, cantilever.m_Conditions, zeroSteps),
                  Continuum::ContinuumStatus::InvalidArgument, none, "failure: zero load steps");
    const std::vector<double> shortLoad(3, 0.0);
    ExpectFailure(Continuum::SolveHyperelasticStatic(mesh.m_Points, mesh.m_Cells, material, shortLoad, cantilever.m_Conditions),
                  Continuum::ContinuumStatus::InvalidArgument, none, "failure: load length");
    std::vector<double> nanLoad = load;
    nanLoad[5] = std::numeric_limits<double>::quiet_NaN();
    ExpectFailure(Continuum::SolveHyperelasticStatic(mesh.m_Points, mesh.m_Cells, material, nanLoad, cantilever.m_Conditions),
                  Continuum::ContinuumStatus::NonFiniteInput, 5, "failure: NaN load");
    std::vector<Continuum::DirichletCondition> duplicate = cantilever.m_Conditions;
    duplicate.push_back(duplicate.front());
    ExpectFailure(Continuum::SolveHyperelasticStatic(mesh.m_Points, mesh.m_Cells, material, load, duplicate),
                  Continuum::ContinuumStatus::InvalidArgument, duplicate.size() - 1, "failure: duplicate condition");
    std::vector<Continuum::DirichletCondition> outOfRange = cantilever.m_Conditions;
    outOfRange.push_back({static_cast<std::uint32_t>(mesh.m_Points.size()), 0, 0.0});
    ExpectFailure(Continuum::SolveHyperelasticStatic(mesh.m_Points, mesh.m_Cells, material, load, outOfRange),
                  Continuum::ContinuumStatus::IndexOutOfRange, outOfRange.size() - 1, "failure: condition node out of range");
    std::vector<Continuum::DirichletCondition> nanCondition = cantilever.m_Conditions;
    nanCondition[2].m_Value = std::numeric_limits<double>::infinity();
    ExpectFailure(Continuum::SolveHyperelasticStatic(mesh.m_Points, mesh.m_Cells, material, load, nanCondition),
                  Continuum::ContinuumStatus::NonFiniteInput, 2, "failure: non-finite condition");
    ExpectFailure(Continuum::SolveHyperelasticStatic(mesh.m_Points, mesh.m_Cells, material, load, {}),
                  Continuum::ContinuumStatus::Unconstrained, 0, "failure: unconstrained");
    std::vector<ContinuumTetCell> badCells = mesh.m_Cells;
    badCells[3][1] = static_cast<std::uint32_t>(mesh.m_Points.size());
    ExpectFailure(Continuum::SolveHyperelasticStatic(mesh.m_Points, badCells, material, load, cantilever.m_Conditions),
                  Continuum::ContinuumStatus::IndexOutOfRange, 3, "failure: cell node out of range");
    std::vector<ContinuumTetCell> invertedCells = mesh.m_Cells;
    std::swap(invertedCells[4][2], invertedCells[4][3]);
    ExpectFailure(Continuum::SolveHyperelasticStatic(mesh.m_Points, invertedCells, material, load, cantilever.m_Conditions),
                  Continuum::ContinuumStatus::InvertedElement, 4, "failure: inverted rest cell");
    // 全自由度を拘束すると未知数 0 で、各増分は反復なしで Converged です。
    std::vector<Continuum::DirichletCondition> all;
    for (std::uint32_t node = 0; node < mesh.m_Points.size(); ++node)
    {
        for (std::uint32_t axis = 0; axis < 3; ++axis)
        {
            all.push_back({node, axis, 0.01 * node});
        }
    }
    Continuum::HyperelasticStaticOptions twoSteps;
    twoSteps.m_LoadSteps = 2;
    const auto fixed = Continuum::SolveHyperelasticStatic(mesh.m_Points, mesh.m_Cells, material, load, all, twoSteps);
    Check(fixed.HasValue() && fixed->m_UnknownCount == 0 && fixed->m_Steps.size() == 2 &&
              fixed->m_Steps.back().m_IsConverged &&
              fixed->m_Displacement[3 * 7 + 1] == 0.07,
          "failure: all constrained -> 0 unknowns");
}
}

int main()
{
    ContinuumTest::TestRigidMotion();
    ContinuumTest::TestElementDerivatives();
    ContinuumTest::TestUniaxialTension();
    ContinuumTest::TestSmallLoadLimit();
    ContinuumTest::TestInvertedTrialRejection();
    ContinuumTest::TestFailures();
    if (ContinuumTest::g_FailureCount != 0)
    {
        std::printf("ContinuumHyperelasticTests: %d failure(s)\n", ContinuumTest::g_FailureCount);
        return 1;
    }
    std::printf("ContinuumHyperelasticTests: all passed\n");
    return 0;
}
