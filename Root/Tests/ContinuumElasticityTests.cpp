// Computational Science ロードマップ Phase 5（Continuum）CM04 の Application テストです（Raven_Continuum_CM00_Baseline.md §7、§8 CM04）。
// (a) 一軸引張の厳密解、(b) 製造解によるメッシュ収束、(c) VolumeAsset から作った角柱の自重。
// ビルド: Physics/Continuum の 5 つの .cpp に加え、(c) の入力を作るため Geometry の Core・Topology・Spatial3D・Tetrahedral3D・Volumetric・
// VolumeAsset の .cpp と Math/Precision/RobustPredicate.cpp をリンクします（Geometry を使うのはテストだけで、Continuum の製品コードは
// Geometry に依存しません）。判定は Check で数えるため Release でも有効です。
#include "ContinuumTestSupport.h"
#include "Raven/Physics/Continuum/LinearTetElement.h"
#include "Raven/Geometry/Volumetric/Volumetric.h"
#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <numbers>
#include <string>
#include <vector>

// テストでは using namespace を使わず、名前空間エイリアスと別名宣言で修飾します（AGENTS.md 3 章）。共通の別名は ContinuumTestSupport.h にあります。
namespace ContinuumTest
{
using MathDMat3 = Raven::math::DMat3;
namespace Geometry = Raven::geometry;

// 閾値（Baseline §8 CM04。開始時に固定し、実施中に緩めない）。PCG の許容値と上限は CM03 と同じ値を使います。
constexpr double SolveTolerance = 1e-12;
constexpr std::size_t SolveIterationLimit = 10000;
constexpr double ExactSolutionTolerance = 1e-9;    // (a)
constexpr double ConvergenceRatioThreshold = 3.0;  // (b)
constexpr double WeightBalanceTolerance = 1e-9;    // (c)
// 追加の判定（Baseline §8 にない）。
constexpr double ForcingCheckTolerance = 1e-5;     // 製造解の体積力と、応力の中心差分による −div σ との差（相対）
constexpr double MassTolerance = 1e-12;            // 節点質量の総和と ρV（相対）

constexpr double Pi = std::numbers::pi;

Raven::math::IterativeSolveOptions<double> SolveOptions()
{
    Raven::math::IterativeSolveOptions<double> options;
    options.m_Tolerance = SolveTolerance;
    options.m_MaxIterations = SolveIterationLimit;
    return options;
}

std::uint32_t BoxIndex(std::uint32_t n0, std::uint32_t n1, std::uint32_t i, std::uint32_t j, std::uint32_t k)
{
    return (k * (n1 + 1) + j) * (n0 + 1) + i;
}

double CellVolume(const TetMeshData& mesh, const ContinuumTetCell& cell)
{
    return SignedVolume6(mesh.m_Points[cell[0]], mesh.m_Points[cell[1]], mesh.m_Points[cell[2]], mesh.m_Points[cell[3]]) / 6.0;
}

// (a) 一軸引張: 角柱 [0, L] × [0, 1] × [0, 1]。x = 0 面で u_x = 0、x = L 面で u_x = δ。横方向の剛体モード（y・z 並進、x 軸回り回転）は
// 原点の u_y = u_z = 0 と (0, 1, 0) の u_z = 0 の 3 自由度だけで除きます。厳密解 u = (δx / L, −νδy / L, −νδz / L) はこの拘束を満たします。
void TestUniaxialTension()
{
    constexpr std::uint32_t n0 = 8;
    constexpr std::uint32_t n1 = 4;
    constexpr std::uint32_t n2 = 4;
    constexpr double h = 0.25;
    constexpr double length = h * n0;
    constexpr double stretch = 1e-3;
    constexpr double youngsModulus = 1.0;
    constexpr double poissonRatio = 0.3;
    const TetMeshData mesh = MakeBox(n0, n1, n2, h);
    const Continuum::LinearElasticMaterial material = MakeMaterial(youngsModulus, poissonRatio);
    const auto stiffness = Continuum::AssembleLinearElasticStiffness(mesh.m_Points, mesh.m_Cells, material);
    Check(stiffness.HasValue(), "uniaxial: assembled");
    if (stiffness.HasValue() == false)
    {
        return;
    }
    std::vector<double> exact(3 * mesh.m_Points.size(), 0.0);
    std::vector<Continuum::DirichletCondition> conditions;
    for (std::uint32_t node = 0; node < mesh.m_Points.size(); ++node)
    {
        const MathDVec3& point = mesh.m_Points[node];
        exact[3 * node] = stretch * point.x / length;
        exact[3 * node + 1] = -poissonRatio * stretch * point.y / length;
        exact[3 * node + 2] = -poissonRatio * stretch * point.z / length;
        if (point.x <= 1e-12)
        {
            conditions.push_back({node, 0, 0.0});
        }
        else if (point.x >= length - 1e-12)
        {
            conditions.push_back({node, 0, stretch});
        }
    }
    conditions.push_back({BoxIndex(n0, n1, 0, 0, 0), 1, 0.0});
    conditions.push_back({BoxIndex(n0, n1, 0, 0, 0), 2, 0.0});
    conditions.push_back({BoxIndex(n0, n1, 0, n1, 0), 2, 0.0});
    const std::vector<double> load(exact.size(), 0.0);
    const auto result = Continuum::SolveLinearElasticStatic(*stiffness, mesh.m_Cells, load, conditions, SolveOptions());
    Check(result.HasValue() && result->m_Solve.m_Status == Raven::math::MatrixFreeStatus::Converged, "uniaxial: solved");
    if (result.HasValue() == false)
    {
        return;
    }
    double error = 0.0;
    for (std::size_t dof = 0; dof < exact.size(); ++dof)
    {
        error = std::max(error, std::abs(result->m_Displacement[dof] - exact[dof]));
    }
    const double scale = MaxAbs(exact);
    Check(error <= ExactSolutionTolerance * scale, "uniaxial: displacement matches exact solution");

    // 追加: 全要素で応力が一軸 σ_xx = Eδ / L（他成分 0）、x = L 面の反力の x 成分の和が σ_xx × 断面積 1。
    const double axialStress = youngsModulus * stretch / length;
    double stressError = 0.0;
    for (const ContinuumTetCell& cell : mesh.m_Cells)
    {
        const auto element = Continuum::BuildLinearTetElement(
            {mesh.m_Points[cell[0]], mesh.m_Points[cell[1]], mesh.m_Points[cell[2]], mesh.m_Points[cell[3]]});
        if (element.HasValue() == false)
        {
            Check(false, "uniaxial: element");
            return;
        }
        const MathDMat3 stress =
            Continuum::ComputeStress(material, Continuum::ComputeElementStrain(*element, GatherElementDisplacement(result->m_Displacement, cell)));
        for (std::size_t i = 0; i < 3; ++i)
        {
            for (std::size_t j = 0; j < 3; ++j)
            {
                const double expected = (i == 0 && j == 0) ? axialStress : 0.0;
                stressError = std::max(stressError, std::abs(stress[i][j] - expected));
            }
        }
    }
    Check(stressError <= ExactSolutionTolerance * axialStress, "uniaxial: element stress is uniaxial");
    double endReaction = 0.0;
    for (std::uint32_t node = 0; node < mesh.m_Points.size(); ++node)
    {
        if (mesh.m_Points[node].x >= length - 1e-12)
        {
            endReaction += result->m_Reaction[3 * node];
        }
    }
    Check(std::abs(endReaction - axialStress) <= ExactSolutionTolerance * axialStress, "uniaxial: end reaction equals stress times area");
    std::printf("uniaxial: %zu dofs, iterations %zu, displacement error / max|u| = %.3e, stress error / sigma_xx = %.3e, end reaction / (sigma_xx A) - 1 = %.3e\n",
                exact.size(), result->m_Solve.m_Iterations, error / scale, stressError / axialStress, endReaction / axialStress - 1.0);
}

// (b) 製造解 u = sin(πx) sin(πy) sin(πz)·(1, 1, 1)。f = −div σ(u) = −(μΔu + (λ + μ)∇(∇·u)) を解析的に与えます。
MathDVec3 ManufacturedDisplacement(const MathDVec3& point)
{
    const double value = std::sin(Pi * point.x) * std::sin(Pi * point.y) * std::sin(Pi * point.z);
    return {value, value, value};
}

MathDVec3 ManufacturedForce(const Continuum::LinearElasticMaterial& material, const MathDVec3& point)
{
    const std::array<double, 3> s{std::sin(Pi * point.x), std::sin(Pi * point.y), std::sin(Pi * point.z)};
    const std::array<double, 3> c{std::cos(Pi * point.x), std::cos(Pi * point.y), std::cos(Pi * point.z)};
    const double product = s[0] * s[1] * s[2];
    const double lambda = material.m_Lambda;
    const double mu = material.m_Mu;
    std::array<double, 3> force{};
    for (std::size_t j = 0; j < 3; ++j)
    {
        // Δu_j = −3π² s、∂_j(∇·u) = Σ_k ∂_j∂_k s = −π² s + π² Σ_{k≠j} cos(πx_j) cos(πx_k) sin(πx_l)（l は残りの軸）。
        double mixed = 0.0;
        for (std::size_t k = 0; k < 3; ++k)
        {
            if (k != j)
            {
                const std::size_t l = 3 - j - k;
                mixed += c[j] * c[k] * s[l];
            }
        }
        force[j] = 3.0 * Pi * Pi * mu * product + (lambda + mu) * Pi * Pi * product - (lambda + mu) * Pi * Pi * mixed;
    }
    return {force[0], force[1], force[2]};
}

// 追加: 体積力の式を、解析的な変位勾配から作った応力の中心差分 −div σ と照合します（式の誤りを独立に検出するため）。
void TestManufacturedForcing()
{
    const Continuum::LinearElasticMaterial material = MakeMaterial(1.0, 0.3);
    auto stressAt = [&](const MathDVec3& point)
    {
        const std::array<double, 3> s{std::sin(Pi * point.x), std::sin(Pi * point.y), std::sin(Pi * point.z)};
        const std::array<double, 3> c{std::cos(Pi * point.x), std::cos(Pi * point.y), std::cos(Pi * point.z)};
        // ∂_k u_i = π cos(πx_k) Π_{m≠k} sin(πx_m)（全成分で同じ）。
        std::array<double, 3> gradient{};
        for (std::size_t k = 0; k < 3; ++k)
        {
            gradient[k] = Pi * c[k] * s[(k + 1) % 3] * s[(k + 2) % 3];
        }
        MathDMat3 strain;
        for (std::size_t i = 0; i < 3; ++i)
        {
            for (std::size_t k = 0; k < 3; ++k)
            {
                strain[i][k] = 0.5 * (gradient[k] + gradient[i]);
            }
        }
        return Continuum::ComputeStress(material, strain);
    };
    constexpr double step = 1e-4;
    const std::array<MathDVec3, 4> samples{MathDVec3{0.3, 0.6, 0.2}, MathDVec3{0.71, 0.13, 0.52}, MathDVec3{0.5, 0.5, 0.5}, MathDVec3{0.9, 0.35, 0.77}};
    double worst = 0.0;
    for (const MathDVec3& point : samples)
    {
        std::array<double, 3> divergence{};
        for (std::size_t k = 0; k < 3; ++k)
        {
            MathDVec3 offset{0.0, 0.0, 0.0};
            offset[k] = step;
            const MathDMat3 plus = stressAt(point + offset);
            const MathDMat3 minus = stressAt(point - offset);
            for (std::size_t i = 0; i < 3; ++i)
            {
                divergence[i] += (plus[i][k] - minus[i][k]) / (2.0 * step);
            }
        }
        const MathDVec3 force = ManufacturedForce(material, point);
        const double scale = std::max({std::abs(force.x), std::abs(force.y), std::abs(force.z)});
        for (std::size_t i = 0; i < 3; ++i)
        {
            worst = std::max(worst, std::abs(force[i] + divergence[i]) / scale);
        }
    }
    Check(worst <= ForcingCheckTolerance, "manufactured: body force equals -div sigma (central difference)");
    std::printf("manufactured forcing: max relative difference to central-difference -div sigma = %.3e\n", worst);
}

struct ManufacturedRun
{
    bool m_IsSolved = false;
    Raven::math::MatrixFreeStatus m_Status = Raven::math::MatrixFreeStatus::InvalidInput;
    std::size_t m_Iterations = 0;
    double m_L2Error = 0.0;
};

// 単位立方体 n × n × n、全境界 u = 0。荷重は各要素の重心での f × V / 4 を 4 節点に配ります（1 点積分。Baseline §7 (b) で CM04 に
// 確定を委ねた積分則）。誤差は節点集中質量 w_a = Σ V / 4 で重み付けした離散 L2 ノルム sqrt(Σ_a w_a |u_h(a) − u(a)|²)。
ManufacturedRun RunManufactured(std::uint32_t n, double poissonRatio)
{
    ManufacturedRun run;
    const TetMeshData mesh = MakeBox(n, n, n, 1.0 / n);
    const Continuum::LinearElasticMaterial material = MakeMaterial(1.0, poissonRatio);
    const auto stiffness = Continuum::AssembleLinearElasticStiffness(mesh.m_Points, mesh.m_Cells, material);
    if (stiffness.HasValue() == false)
    {
        return run;
    }
    std::vector<double> load(3 * mesh.m_Points.size(), 0.0);
    std::vector<double> weight(mesh.m_Points.size(), 0.0);
    for (const ContinuumTetCell& cell : mesh.m_Cells)
    {
        const double volume = CellVolume(mesh, cell);
        const MathDVec3 centroid = (mesh.m_Points[cell[0]] + mesh.m_Points[cell[1]] + mesh.m_Points[cell[2]] + mesh.m_Points[cell[3]]) * 0.25;
        const MathDVec3 force = ManufacturedForce(material, centroid);
        for (const std::uint32_t node : cell)
        {
            load[3 * node] += force.x * volume / 4.0;
            load[3 * node + 1] += force.y * volume / 4.0;
            load[3 * node + 2] += force.z * volume / 4.0;
            weight[node] += volume / 4.0;
        }
    }
    const MathDVec3 extent{1.0, 1.0, 1.0};
    std::vector<Continuum::DirichletCondition> conditions;
    for (std::uint32_t node = 0; node < mesh.m_Points.size(); ++node)
    {
        if (IsOnBoxBoundary(mesh.m_Points[node], extent) == true)
        {
            for (std::uint32_t axis = 0; axis < 3; ++axis)
            {
                conditions.push_back({node, axis, 0.0});
            }
        }
    }
    const auto result = Continuum::SolveLinearElasticStatic(*stiffness, mesh.m_Cells, load, conditions, SolveOptions());
    if (result.HasValue() == false)
    {
        return run;
    }
    run.m_IsSolved = true;
    run.m_Status = result->m_Solve.m_Status;
    run.m_Iterations = result->m_Solve.m_Iterations;
    double sum = 0.0;
    for (std::uint32_t node = 0; node < mesh.m_Points.size(); ++node)
    {
        const MathDVec3 exact = ManufacturedDisplacement(mesh.m_Points[node]);
        for (std::size_t axis = 0; axis < 3; ++axis)
        {
            const double difference = result->m_Displacement[3 * node + axis] - exact[axis];
            sum += weight[node] * difference * difference;
        }
    }
    run.m_L2Error = std::sqrt(sum);
    return run;
}

void TestManufacturedConvergence()
{
    const std::array<std::uint32_t, 3> sizes{4, 8, 16};
    // 判定は ν = 0.3。ν = 0.45、0.49 は Baseline §8 のとおり記録のみ（判定しない）。
    const std::array<double, 3> poissonRatios{0.3, 0.45, 0.49};
    for (const double poissonRatio : poissonRatios)
    {
        std::array<ManufacturedRun, 3> runs{};
        for (std::size_t level = 0; level < sizes.size(); ++level)
        {
            runs[level] = RunManufactured(sizes[level], poissonRatio);
            std::printf("manufactured nu=%.2f n=%u: status %d, iterations %zu, L2 error %.6e%s\n", poissonRatio, sizes[level],
                        static_cast<int>(runs[level].m_Status), runs[level].m_Iterations, runs[level].m_L2Error,
                        level > 0 ? (std::string(", ratio ") + std::to_string(runs[level - 1].m_L2Error / runs[level].m_L2Error)).c_str() : "");
        }
        if (poissonRatio == 0.3)
        {
            for (std::size_t level = 0; level < sizes.size(); ++level)
            {
                Check(runs[level].m_IsSolved && runs[level].m_Status == Raven::math::MatrixFreeStatus::Converged,
                      "manufactured: solved n=" + std::to_string(sizes[level]));
            }
            Check(runs[0].m_L2Error / runs[1].m_L2Error >= ConvergenceRatioThreshold, "manufactured: L2 ratio n=4->8");
            Check(runs[1].m_L2Error / runs[2].m_L2Error >= ConvergenceRatioThreshold, "manufactured: L2 ratio n=8->16");
        }
    }
}

// (c) 自重: VolumeAsset（密度 1000 kg/m³、1 m × 0.2 m × 0.2 m、格子 10m × 2m × 2m）から BuildVolumeRestData で静止形状と節点質量を作り、
// 荷重 = 節点質量 × (0, 0, −9.81)。x = 0 面を全固定、E = 1e6 Pa、ν = 0.3。判定は m = 1、m = 2、4 は先端変位の記録。
struct SelfWeightRun
{
    bool m_IsSolved = false;
    Raven::math::MatrixFreeStatus m_Status = Raven::math::MatrixFreeStatus::InvalidInput;
    std::size_t m_Iterations = 0;
    double m_RelativeResidual = 0.0;
    std::size_t m_DofCount = 0;
    double m_TotalMass = 0.0;
    double m_Weight = 0.0;
    double m_ReactionZ = 0.0;
    double m_TipDeflection = 0.0;
};

SelfWeightRun RunSelfWeight(std::uint32_t refinement)
{
    constexpr double density = 1000.0;
    constexpr double gravity = 9.81;
    SelfWeightRun run;
    const TetMeshData box = MakeBox(10 * refinement, 2 * refinement, 2 * refinement, 0.1 / refinement);
    Geometry::VolumeAsset asset;
    asset.m_Mesh.m_Points = box.m_Points;
    asset.m_Mesh.m_Cells = box.m_Cells;
    asset.m_MetersPerUnit = 1.0;
    asset.m_DensityKgPerM3 = {density};
    asset.m_CellRegions.assign(box.m_Cells.size(), 0);
    const auto rest = Geometry::BuildVolumeRestData(asset);
    Check(rest.HasValue(), "self weight: BuildVolumeRestData");
    if (rest.HasValue() == false)
    {
        return run;
    }
    const std::vector<MathDVec3>& points = rest->m_Rest.m_Points;
    const std::vector<ContinuumTetCell>& cells = rest->m_Rest.m_Cells;
    for (const double mass : rest->m_NodeMass)
    {
        run.m_TotalMass += mass;
    }
    run.m_Weight = run.m_TotalMass * gravity;
    const Continuum::LinearElasticMaterial material = MakeMaterial(1e6, 0.3);
    const auto stiffness = Continuum::AssembleLinearElasticStiffness(points, cells, material);
    Check(stiffness.HasValue(), "self weight: assembled");
    if (stiffness.HasValue() == false)
    {
        return run;
    }
    std::vector<double> load(3 * points.size(), 0.0);
    std::vector<Continuum::DirichletCondition> conditions;
    for (std::uint32_t node = 0; node < points.size(); ++node)
    {
        load[3 * node + 2] = -rest->m_NodeMass[node] * gravity;
        if (points[node].x <= 1e-12)
        {
            for (std::uint32_t axis = 0; axis < 3; ++axis)
            {
                conditions.push_back({node, axis, 0.0});
            }
        }
    }
    const auto result = Continuum::SolveLinearElasticStatic(*stiffness, cells, load, conditions, SolveOptions());
    if (result.HasValue() == false)
    {
        return run;
    }
    run.m_IsSolved = true;
    run.m_Status = result->m_Solve.m_Status;
    run.m_Iterations = result->m_Solve.m_Iterations;
    run.m_RelativeResidual = result->m_Solve.m_RelativeResidual;
    run.m_DofCount = load.size();
    std::size_t tipCount = 0;
    for (std::uint32_t node = 0; node < points.size(); ++node)
    {
        if (points[node].x <= 1e-12)
        {
            run.m_ReactionZ += result->m_Reaction[3 * node + 2];
        }
        if (points[node].x >= 1.0 - 1e-12)
        {
            run.m_TipDeflection += result->m_Displacement[3 * node + 2];
            ++tipCount;
        }
    }
    run.m_TipDeflection /= static_cast<double>(tipCount);
    return run;
}

void TestSelfWeight()
{
    // 参考値（判定しない）: Euler–Bernoulli 片持ち梁の等分布荷重の先端たわみ qL⁴ / (8EI)、q = ρgA、I = b⁴ / 12。
    constexpr double beamReference = 1000.0 * 9.81 * 0.04 / (8.0 * 1e6 * (0.2 * 0.2 * 0.2 * 0.2 / 12.0));
    const std::array<std::uint32_t, 3> refinements{1, 2, 4};
    for (const std::uint32_t refinement : refinements)
    {
        const SelfWeightRun run = RunSelfWeight(refinement);
        std::printf("self weight m=%u: %zu dofs, status %d, iterations %zu, relative residual %.3e, total mass %.12g kg, weight %.12g N, reaction z sum %.12g N, "
                    "relative difference %.3e, tip mean u_z %.6e m (Euler-Bernoulli reference u_z %.6e m)\n",
                    refinement, run.m_DofCount, static_cast<int>(run.m_Status), run.m_Iterations, run.m_RelativeResidual, run.m_TotalMass, run.m_Weight, run.m_ReactionZ,
                    std::abs(run.m_ReactionZ - run.m_Weight) / run.m_Weight, run.m_TipDeflection, -beamReference);
        if (refinement == 1)
        {
            Check(run.m_IsSolved && run.m_Status == Raven::math::MatrixFreeStatus::Converged, "self weight: solved");
            Check(std::abs(run.m_TotalMass - 1000.0 * 0.04) <= MassTolerance * 1000.0 * 0.04, "self weight: node mass sums to rho V");
            Check(std::abs(run.m_ReactionZ - run.m_Weight) <= WeightBalanceTolerance * run.m_Weight, "self weight: reaction z sum equals weight");
        }
    }
}
}

int main()
{
    ContinuumTest::TestUniaxialTension();
    ContinuumTest::TestManufacturedForcing();
    ContinuumTest::TestManufacturedConvergence();
    ContinuumTest::TestSelfWeight();
    if (ContinuumTest::g_FailureCount != 0)
    {
        std::printf("ContinuumElasticityTests: %d failure(s)\n", ContinuumTest::g_FailureCount);
        return 1;
    }
    std::printf("ContinuumElasticityTests: all passed\n");
    return 0;
}
