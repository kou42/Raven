// Computational Science ロードマップ Phase 5（Continuum）CM03 のテストです（Raven_Continuum_CM00_Baseline.md §6、§8 CM03）。
// ビルド: Physics/Continuum の LinearElasticStatic.cpp、LinearElasticAssembly.cpp、LinearTetElement.cpp、LinearElasticMaterial.cpp、
// ContinuumTypes.cpp をリンクします（Math はヘッダーのみ）。判定は Check で数えるため Release でも有効です。
#include "Raven/Physics/Continuum/LinearElasticStatic.h"
#include "Raven/Physics/Continuum/LinearTetElement.h"
#include "Raven/Math/Numerical/LinearAlgebra/DenseEigen.h"
#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <limits>
#include <random>
#include <string>
#include <utility>
#include <vector>

// テストでは using namespace を使わず、名前空間エイリアスと別名宣言で修飾します（AGENTS.md 3 章）。
namespace Continuum = Raven::ph::continuum;
using MathDVec3 = Raven::math::DVec3;
using MathDMat3 = Raven::math::DMat3;
using MathSparseMatrix = Raven::math::SparseMatrix<double>;
using ContinuumTetCell = Raven::ph::continuum::TetCell;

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

// 閾値（Baseline §8 CM03。開始時に固定し、実施中に緩めない）。
constexpr double SolveTolerance = 1e-12;
constexpr std::size_t SolveIterationLimit = 10000;
constexpr double PatchTolerance = 1e-9;
constexpr double EquilibriumTolerance = 1e-9;
// 追加の判定（Baseline §8 にない）: K の対称性と剛体モードの作用。CM02 の要素と同じ閾値を使います。
constexpr double SymmetryTolerance = 1e-14;
constexpr double RigidForceTolerance = 1e-12;
constexpr double NullEigenTolerance = 1e-10;

struct TetMeshData
{
    std::vector<MathDVec3> m_Points;
    std::vector<ContinuumTetCell> m_Cells;
};

double SignedVolume6(const MathDVec3& a, const MathDVec3& b, const MathDVec3& c, const MathDVec3& d)
{
    return MathDVec3::Dot(b - a, MathDVec3::Cross(c - a, d - a));
}

// 格子 n0 × n1 × n2（辺長 h）の直方体を、各立方体の対角線を共有する 6 個の四面体に分けます（Freudenthal 分割。DecTestSupport.h の
// MakeGridSolid と同じ分割）。各セルは体積が正になるよう頂点順を整えます。
TetMeshData MakeBox(std::uint32_t n0, std::uint32_t n1, std::uint32_t n2, double h)
{
    TetMeshData mesh;
    auto index = [&](std::uint32_t i, std::uint32_t j, std::uint32_t k) { return (k * (n1 + 1) + j) * (n0 + 1) + i; };
    for (std::uint32_t k = 0; k <= n2; ++k)
    {
        for (std::uint32_t j = 0; j <= n1; ++j)
        {
            for (std::uint32_t i = 0; i <= n0; ++i)
            {
                mesh.m_Points.push_back({h * i, h * j, h * k});
            }
        }
    }
    const std::array<std::array<std::uint32_t, 3>, 6> permutations{{{0, 1, 2}, {0, 2, 1}, {1, 0, 2}, {1, 2, 0}, {2, 0, 1}, {2, 1, 0}}};
    for (std::uint32_t k = 0; k < n2; ++k)
    {
        for (std::uint32_t j = 0; j < n1; ++j)
        {
            for (std::uint32_t i = 0; i < n0; ++i)
            {
                for (const auto& order : permutations)
                {
                    std::array<std::uint32_t, 3> offset{0, 0, 0};
                    ContinuumTetCell cell{};
                    cell[0] = index(i, j, k);
                    for (std::size_t step = 0; step < 3; ++step)
                    {
                        offset[order[step]] = 1;
                        cell[step + 1] = index(i + offset[0], j + offset[1], k + offset[2]);
                    }
                    if (SignedVolume6(mesh.m_Points[cell[0]], mesh.m_Points[cell[1]], mesh.m_Points[cell[2]], mesh.m_Points[cell[3]]) < 0.0)
                    {
                        std::swap(cell[2], cell[3]);
                    }
                    mesh.m_Cells.push_back(cell);
                }
            }
        }
    }
    return mesh;
}

bool IsOnBoxBoundary(const MathDVec3& point, const MathDVec3& extent)
{
    constexpr double tolerance = 1e-12;
    return point.x <= tolerance || point.y <= tolerance || point.z <= tolerance || point.x >= extent.x - tolerance ||
           point.y >= extent.y - tolerance || point.z >= extent.z - tolerance;
}

// 内部節点を固定 seed で揺らし、不規則な四面体のパッチにします（向きが変わらない範囲 ±0.2h）。
TetMeshData MakeIrregularBox(std::uint32_t n, double h, std::uint32_t seed)
{
    TetMeshData mesh = MakeBox(n, n, n, h);
    const MathDVec3 extent{h * n, h * n, h * n};
    std::mt19937 random(seed);
    std::uniform_real_distribution<double> jitter(-0.2 * h, 0.2 * h);
    for (MathDVec3& point : mesh.m_Points)
    {
        if (IsOnBoxBoundary(point, extent) == false)
        {
            point = point + MathDVec3{jitter(random), jitter(random), jitter(random)};
        }
    }
    for (const ContinuumTetCell& cell : mesh.m_Cells)
    {
        Check(SignedVolume6(mesh.m_Points[cell[0]], mesh.m_Points[cell[1]], mesh.m_Points[cell[2]], mesh.m_Points[cell[3]]) > 0.0,
              "precondition: irregular patch keeps positive orientation");
    }
    return mesh;
}

Continuum::LinearElasticMaterial MakeMaterial(double youngsModulus, double poissonRatio)
{
    const auto material = Continuum::MakeLinearElasticMaterial(youngsModulus, poissonRatio);
    Check(material.HasValue(), "precondition: material");
    return material.HasValue() ? *material : Continuum::LinearElasticMaterial{};
}

Raven::math::IterativeSolveOptions<double> SolveOptions()
{
    Raven::math::IterativeSolveOptions<double> options;
    options.m_Tolerance = SolveTolerance;
    options.m_MaxIterations = SolveIterationLimit;
    return options;
}

std::vector<double> Multiply(const MathSparseMatrix& matrix, const std::vector<double>& vector)
{
    std::vector<double> result(matrix.GetSize(), 0.0);
    const bool isApplied = matrix.Apply(vector, result);
    Check(isApplied, "precondition: sparse apply");
    return result;
}

double MaxAbs(const std::vector<double>& values)
{
    double result = 0.0;
    for (const double value : values)
    {
        result = std::max(result, std::abs(value));
    }
    return result;
}

// 全セルで同じ変位場を要素ごとに取り出し、要素のひずみ・応力を求めます。
std::array<double, 12> GatherElementDisplacement(const std::vector<double>& displacement, const ContinuumTetCell& cell)
{
    std::array<double, 12> result{};
    for (std::size_t corner = 0; corner < 4; ++corner)
    {
        for (std::size_t axis = 0; axis < 3; ++axis)
        {
            result[3 * corner + axis] = displacement[3 * static_cast<std::size_t>(cell[corner]) + axis];
        }
    }
    return result;
}

// K が厳密に対称で、6 つの剛体モード（並進 3、微小回転 3）に対して K·u = 0、小さなメッシュで零固有値がちょうど 6 個。
void TestStiffnessStructure()
{
    const TetMeshData mesh = MakeIrregularBox(2, 0.5, 11);
    const Continuum::LinearElasticMaterial material = MakeMaterial(1.0, 0.3);
    const auto stiffness = Continuum::AssembleLinearElasticStiffness(mesh.m_Points, mesh.m_Cells, material);
    Check(stiffness.HasValue(), "structure: assembled");
    if (stiffness.HasValue() == false)
    {
        return;
    }
    const std::size_t dofCount = stiffness->GetSize();
    Check(dofCount == 3 * mesh.m_Points.size(), "structure: size == 3n");
    // CSR を密行列に写して対称性と固有値を調べます（27 節点、81 自由度）。
    constexpr std::size_t DenseSize = 81;
    Check(dofCount == DenseSize, "structure: dense size");
    if (dofCount != DenseSize)
    {
        return;
    }
    Raven::math::DenseMatrix<double, DenseSize> dense{};
    const auto offsets = stiffness->GetRowOffsets();
    const auto columns = stiffness->GetColumnIndices();
    const auto values = stiffness->GetValues();
    double scale = 0.0;
    for (std::size_t row = 0; row < dofCount; ++row)
    {
        for (std::size_t position = offsets[row]; position < offsets[row + 1]; ++position)
        {
            dense[row][columns[position]] = values[position];
            scale = std::max(scale, std::abs(values[position]));
        }
    }
    double asymmetry = 0.0;
    for (std::size_t i = 0; i < dofCount; ++i)
    {
        for (std::size_t j = 0; j < dofCount; ++j)
        {
            asymmetry = std::max(asymmetry, std::abs(dense[i][j] - dense[j][i]));
        }
    }
    Check(asymmetry <= SymmetryTolerance * scale, "structure: K symmetric");
    for (std::size_t mode = 0; mode < 6; ++mode)
    {
        std::vector<double> u(dofCount, 0.0);
        for (std::size_t node = 0; node < mesh.m_Points.size(); ++node)
        {
            MathDVec3 value{0.0, 0.0, 0.0};
            if (mode < 3)
            {
                (mode == 0 ? value.x : mode == 1 ? value.y : value.z) = 1.0;
            }
            else
            {
                MathDVec3 omega{0.0, 0.0, 0.0};
                (mode == 3 ? omega.x : mode == 4 ? omega.y : omega.z) = 1.0;
                value = MathDVec3::Cross(omega, mesh.m_Points[node]);
            }
            u[3 * node] = value.x;
            u[3 * node + 1] = value.y;
            u[3 * node + 2] = value.z;
        }
        Check(MaxAbs(Multiply(*stiffness, u)) <= RigidForceTolerance * scale * MaxAbs(u), "structure: K * rigid mode " + std::to_string(mode) + " == 0");
    }
    const auto eigen = Raven::math::JacobiEigenvalue(dense, 1e-15, 400);
    Check(eigen.has_value() && eigen->m_Converged, "structure: eigen converged");
    if (eigen.has_value())
    {
        const double largest = eigen->m_Values[DenseSize - 1];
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
        Check(zeroCount == 6 && hasNegative == false, "structure: unconstrained K has exactly six zero eigenvalues");
    }
}

// patch test: 境界節点の全自由度に一次の変位 u = A x + b を与え、外力なしで解くと、内部節点が厳密解に一致し、全要素の応力が C:sym(A) で一定。
void TestPatch(const char* name, double poissonRatio, std::uint32_t seed)
{
    const TetMeshData mesh = MakeIrregularBox(3, 1.0 / 3.0, seed);
    const Continuum::LinearElasticMaterial material = MakeMaterial(1.0, poissonRatio);
    const auto stiffness = Continuum::AssembleLinearElasticStiffness(mesh.m_Points, mesh.m_Cells, material);
    Check(stiffness.HasValue(), std::string("patch: assembled ") + name);
    if (stiffness.HasValue() == false)
    {
        return;
    }
    std::mt19937 random(seed + 1);
    std::uniform_real_distribution<double> distribution(-1e-3, 1e-3);
    MathDMat3 a;
    for (std::size_t i = 0; i < 3; ++i)
    {
        for (std::size_t j = 0; j < 3; ++j)
        {
            a[i][j] = distribution(random);
        }
    }
    const MathDVec3 b{distribution(random), distribution(random), distribution(random)};
    const MathDVec3 extent{1.0, 1.0, 1.0};
    std::vector<double> exact(3 * mesh.m_Points.size(), 0.0);
    std::vector<Continuum::DirichletCondition> conditions;
    for (std::uint32_t node = 0; node < mesh.m_Points.size(); ++node)
    {
        const MathDVec3 value = a * mesh.m_Points[node] + b;
        exact[3 * node] = value.x;
        exact[3 * node + 1] = value.y;
        exact[3 * node + 2] = value.z;
        if (IsOnBoxBoundary(mesh.m_Points[node], extent) == true)
        {
            conditions.push_back({node, 0, value.x});
            conditions.push_back({node, 1, value.y});
            conditions.push_back({node, 2, value.z});
        }
    }
    const std::vector<double> load(3 * mesh.m_Points.size(), 0.0);
    const auto result = Continuum::SolveLinearElasticStatic(*stiffness, mesh.m_Cells, load, conditions, SolveOptions());
    Check(result.HasValue(), std::string("patch: solved ") + name);
    if (result.HasValue() == false)
    {
        return;
    }
    Check(result->m_Solve.m_Status == Raven::math::MatrixFreeStatus::Converged, std::string("patch: PCG converged ") + name);
    Check(result->m_UnknownCount == 3 * 8, std::string("patch: 8 interior nodes are unknown ") + name);
    double error = 0.0;
    for (std::size_t dof = 0; dof < exact.size(); ++dof)
    {
        error = std::max(error, std::abs(result->m_Displacement[dof] - exact[dof]));
    }
    Check(error <= PatchTolerance * MaxAbs(exact), std::string("patch: interior displacement exact ") + name);

    MathDMat3 strain;
    for (std::size_t i = 0; i < 3; ++i)
    {
        for (std::size_t j = 0; j < 3; ++j)
        {
            strain[i][j] = 0.5 * (a[i][j] + a[j][i]);
        }
    }
    const MathDMat3 expectedStress = Continuum::ComputeStress(material, strain);
    double stressScale = 0.0;
    for (std::size_t i = 0; i < 3; ++i)
    {
        for (std::size_t j = 0; j < 3; ++j)
        {
            stressScale = std::max(stressScale, std::abs(expectedStress[i][j]));
        }
    }
    double stressError = 0.0;
    for (const ContinuumTetCell& cell : mesh.m_Cells)
    {
        const auto element = Continuum::BuildLinearTetElement({mesh.m_Points[cell[0]], mesh.m_Points[cell[1]], mesh.m_Points[cell[2]], mesh.m_Points[cell[3]]});
        if (element.HasValue() == false)
        {
            Check(false, std::string("patch: element ") + name);
            continue;
        }
        const MathDMat3 stress = Continuum::ComputeStress(material, Continuum::ComputeElementStrain(*element, GatherElementDisplacement(result->m_Displacement, cell)));
        for (std::size_t i = 0; i < 3; ++i)
        {
            for (std::size_t j = 0; j < 3; ++j)
            {
                stressError = std::max(stressError, std::abs(stress[i][j] - expectedStress[i][j]));
            }
        }
    }
    Check(stressError <= PatchTolerance * stressScale, std::string("patch: element stress constant == C:sym(A) ") + name);
    std::printf("patch %s: iterations %zu, displacement error / max|u| = %.3e, stress error / max|sigma| = %.3e\n", name,
                result->m_Solve.m_Iterations, error / MaxAbs(exact), stressError / stressScale);
}

// 内力の釣合い: 底面 z = 0 を全固定し、体積力を与えた直方体で、反力と外力の和（力と原点まわりのモーメント）がゼロ。
void TestEquilibrium()
{
    const TetMeshData mesh = MakeBox(4, 2, 3, 0.25);
    const Continuum::LinearElasticMaterial material = MakeMaterial(1e6, 0.3);
    const auto stiffness = Continuum::AssembleLinearElasticStiffness(mesh.m_Points, mesh.m_Cells, material);
    const std::vector<MathDVec3> bodyForces(mesh.m_Cells.size(), MathDVec3{300.0, -200.0, -9810.0});
    const auto load = Continuum::AssembleBodyForceLoad(mesh.m_Points, mesh.m_Cells, bodyForces);
    Check(stiffness.HasValue() && load.HasValue(), "equilibrium: assembled");
    if (stiffness.HasValue() == false || load.HasValue() == false)
    {
        return;
    }
    // 一致荷重の総和は体積 × 体積力（体積 1 × 0.5 × 0.75 = 0.375）。
    MathDVec3 totalLoad{0.0, 0.0, 0.0};
    for (std::size_t node = 0; node < mesh.m_Points.size(); ++node)
    {
        totalLoad = totalLoad + MathDVec3{(*load)[3 * node], (*load)[3 * node + 1], (*load)[3 * node + 2]};
    }
    const MathDVec3 expectedTotal = MathDVec3{300.0, -200.0, -9810.0} * 0.375;
    Check((totalLoad - expectedTotal).Length() <= 1e-12 * expectedTotal.Length(), "equilibrium: consistent load sums to volume * body force");

    std::vector<Continuum::DirichletCondition> conditions;
    for (std::uint32_t node = 0; node < mesh.m_Points.size(); ++node)
    {
        if (mesh.m_Points[node].z <= 1e-12)
        {
            for (std::uint32_t axis = 0; axis < 3; ++axis)
            {
                conditions.push_back({node, axis, 0.0});
            }
        }
    }
    const auto result = Continuum::SolveLinearElasticStatic(*stiffness, mesh.m_Cells, *load, conditions, SolveOptions());
    Check(result.HasValue(), "equilibrium: solved");
    if (result.HasValue() == false)
    {
        return;
    }
    Check(result->m_Solve.m_Status == Raven::math::MatrixFreeStatus::Converged, "equilibrium: PCG converged");
    MathDVec3 force{0.0, 0.0, 0.0};
    MathDVec3 moment{0.0, 0.0, 0.0};
    double absoluteLoad = 0.0;
    for (std::size_t node = 0; node < mesh.m_Points.size(); ++node)
    {
        const MathDVec3 total{(*load)[3 * node] + result->m_Reaction[3 * node], (*load)[3 * node + 1] + result->m_Reaction[3 * node + 1],
                              (*load)[3 * node + 2] + result->m_Reaction[3 * node + 2]};
        force = force + total;
        moment = moment + MathDVec3::Cross(mesh.m_Points[node], total);
        absoluteLoad += std::abs((*load)[3 * node]) + std::abs((*load)[3 * node + 1]) + std::abs((*load)[3 * node + 2]);
    }
    Check(force.Length() <= EquilibriumTolerance * absoluteLoad, "equilibrium: sum of reactions and loads == 0");
    // モーメントは Baseline §8 にない追加の判定です。腕の長さの最大値（対角 ≈ 1.25）を掛けた同じ相対閾値で判定します。
    Check(moment.Length() <= EquilibriumTolerance * absoluteLoad * 1.25, "equilibrium: moment of reactions and loads == 0");
    std::printf("equilibrium: iterations %zu, |sum F| / sum|f| = %.3e, |sum M| / sum|f| = %.3e\n", result->m_Solve.m_Iterations,
                force.Length() / absoluteLoad, moment.Length() / absoluteLoad);
}

void TestFailures()
{
    const TetMeshData mesh = MakeBox(1, 1, 1, 1.0);
    const Continuum::LinearElasticMaterial material = MakeMaterial(1.0, 0.3);
    const auto stiffness = Continuum::AssembleLinearElasticStiffness(mesh.m_Points, mesh.m_Cells, material);
    if (stiffness.HasValue() == false)
    {
        Check(false, "failure: setup");
        return;
    }
    const std::size_t dofCount = 3 * mesh.m_Points.size();
    const std::vector<double> zeroLoad(dofCount, 0.0);
    auto expectError = [](const auto& value, Continuum::ContinuumStatus status, std::uint64_t element, const char* name) {
        Check(value.HasValue() == false, name);
        if (value.HasValue() == false)
        {
            Check(value.GetError().m_Status == status, name);
            Check(value.GetError().m_Element == element, name);
        }
    };
    const std::uint64_t none = Continuum::ContinuumError::NoElement;

    // 組立の失敗。
    expectError(Continuum::AssembleLinearElasticStiffness({}, mesh.m_Cells, material), Continuum::ContinuumStatus::EmptyInput, none, "failure: no points");
    expectError(Continuum::AssembleLinearElasticStiffness(mesh.m_Points, {}, material), Continuum::ContinuumStatus::EmptyInput, none, "failure: no cells");
    std::vector<ContinuumTetCell> outOfRange = mesh.m_Cells;
    outOfRange[3][2] = 99;
    expectError(Continuum::AssembleLinearElasticStiffness(mesh.m_Points, outOfRange, material), Continuum::ContinuumStatus::IndexOutOfRange, 3, "failure: cell node out of range");
    std::vector<ContinuumTetCell> inverted = mesh.m_Cells;
    std::swap(inverted[4][1], inverted[4][2]);
    expectError(Continuum::AssembleLinearElasticStiffness(mesh.m_Points, inverted, material), Continuum::ContinuumStatus::InvertedElement, 4, "failure: inverted cell");
    std::vector<MathDVec3> nonFinite = mesh.m_Points;
    nonFinite[7].x = std::numeric_limits<double>::quiet_NaN();
    // 節点 7（(1,1,1)）は全セルの共有頂点なので、最初のセル 0 で失敗します。
    expectError(Continuum::AssembleLinearElasticStiffness(nonFinite, mesh.m_Cells, material), Continuum::ContinuumStatus::NonFiniteInput, 0, "failure: non-finite point");
    const std::vector<MathDVec3> shortForces(mesh.m_Cells.size() - 1, MathDVec3{0.0, 0.0, -1.0});
    expectError(Continuum::AssembleBodyForceLoad(mesh.m_Points, mesh.m_Cells, shortForces), Continuum::ContinuumStatus::InvalidArgument, none, "failure: body force length");
    std::vector<MathDVec3> nonFiniteForces(mesh.m_Cells.size(), MathDVec3{0.0, 0.0, -1.0});
    nonFiniteForces[2].y = std::numeric_limits<double>::infinity();
    expectError(Continuum::AssembleBodyForceLoad(mesh.m_Points, mesh.m_Cells, nonFiniteForces), Continuum::ContinuumStatus::NonFiniteInput, 2, "failure: non-finite body force");

    // 求解の失敗。
    std::vector<Continuum::DirichletCondition> fixed;
    for (std::uint32_t axis = 0; axis < 3; ++axis)
    {
        fixed.push_back({0, axis, 0.0});
    }
    const std::vector<double> shortLoad(dofCount - 1, 0.0);
    expectError(Continuum::SolveLinearElasticStatic(*stiffness, mesh.m_Cells, shortLoad, fixed), Continuum::ContinuumStatus::InvalidArgument, none, "failure: load length");
    std::vector<double> nonFiniteLoad = zeroLoad;
    nonFiniteLoad[5] = std::numeric_limits<double>::quiet_NaN();
    expectError(Continuum::SolveLinearElasticStatic(*stiffness, mesh.m_Cells, nonFiniteLoad, fixed), Continuum::ContinuumStatus::NonFiniteInput, 5, "failure: non-finite load");
    std::vector<Continuum::DirichletCondition> badNode = fixed;
    badNode.push_back({8, 0, 0.0});
    expectError(Continuum::SolveLinearElasticStatic(*stiffness, mesh.m_Cells, zeroLoad, badNode), Continuum::ContinuumStatus::IndexOutOfRange, 3, "failure: constraint node out of range");
    std::vector<Continuum::DirichletCondition> badAxis = fixed;
    badAxis.push_back({1, 3, 0.0});
    expectError(Continuum::SolveLinearElasticStatic(*stiffness, mesh.m_Cells, zeroLoad, badAxis), Continuum::ContinuumStatus::IndexOutOfRange, 3, "failure: constraint axis out of range");
    std::vector<Continuum::DirichletCondition> duplicate = fixed;
    duplicate.push_back({0, 1, 0.0});
    expectError(Continuum::SolveLinearElasticStatic(*stiffness, mesh.m_Cells, zeroLoad, duplicate), Continuum::ContinuumStatus::InvalidArgument, 3, "failure: duplicate constraint");
    std::vector<Continuum::DirichletCondition> nonFiniteValue = fixed;
    nonFiniteValue[1].m_Value = std::numeric_limits<double>::infinity();
    expectError(Continuum::SolveLinearElasticStatic(*stiffness, mesh.m_Cells, zeroLoad, nonFiniteValue), Continuum::ContinuumStatus::NonFiniteInput, 1, "failure: non-finite constraint value");
    expectError(Continuum::SolveLinearElasticStatic(*stiffness, mesh.m_Cells, zeroLoad, {}), Continuum::ContinuumStatus::Unconstrained, 0, "failure: no constraint at all");

    // 2 つの離れた立方体で、片方だけを拘束すると、もう片方の成分の最小節点番号で Unconstrained。
    TetMeshData twoBlocks = mesh;
    const std::uint32_t offset = static_cast<std::uint32_t>(mesh.m_Points.size());
    for (const MathDVec3& point : mesh.m_Points)
    {
        twoBlocks.m_Points.push_back(point + MathDVec3{3.0, 0.0, 0.0});
    }
    for (ContinuumTetCell cell : mesh.m_Cells)
    {
        for (std::uint32_t& node : cell)
        {
            node += offset;
        }
        twoBlocks.m_Cells.push_back(cell);
    }
    const auto twoStiffness = Continuum::AssembleLinearElasticStiffness(twoBlocks.m_Points, twoBlocks.m_Cells, material);
    if (twoStiffness.HasValue())
    {
        const std::vector<double> twoLoad(3 * twoBlocks.m_Points.size(), 0.0);
        expectError(Continuum::SolveLinearElasticStatic(*twoStiffness, twoBlocks.m_Cells, twoLoad, fixed), Continuum::ContinuumStatus::Unconstrained, offset, "failure: second component unconstrained");
    }
    // どのセルにも属さない節点（末尾に 1 点追加）は単独の成分で、拘束がなければ Unconstrained。一部の軸だけ拘束すると対角 0 で SolveFailed。
    std::vector<MathDVec3> withIsolated = mesh.m_Points;
    withIsolated.push_back(MathDVec3{5.0, 5.0, 5.0});
    const auto isolatedStiffness = Continuum::AssembleLinearElasticStiffness(withIsolated, mesh.m_Cells, material);
    if (isolatedStiffness.HasValue())
    {
        const std::vector<double> isolatedLoad(3 * withIsolated.size(), 0.0);
        const std::uint32_t isolated = static_cast<std::uint32_t>(mesh.m_Points.size());
        expectError(Continuum::SolveLinearElasticStatic(*isolatedStiffness, mesh.m_Cells, isolatedLoad, fixed), Continuum::ContinuumStatus::Unconstrained, isolated, "failure: isolated node unconstrained");
        std::vector<Continuum::DirichletCondition> partial = fixed;
        partial.push_back({isolated, 0, 0.0});
        expectError(Continuum::SolveLinearElasticStatic(*isolatedStiffness, mesh.m_Cells, isolatedLoad, partial), Continuum::ContinuumStatus::SolveFailed, none, "failure: isolated node partially constrained");
        std::vector<Continuum::DirichletCondition> full = partial;
        full.push_back({isolated, 1, 0.0});
        full.push_back({isolated, 2, 0.0});
        const auto isolatedResult = Continuum::SolveLinearElasticStatic(*isolatedStiffness, mesh.m_Cells, isolatedLoad, full, SolveOptions());
        Check(isolatedResult.HasValue(), "failure: isolated node fully constrained solves");
    }
}

// PCG の非収束は失敗にせず、状態を m_Solve で返し、変位は有限な最後の反復値。
void TestSolveStatusPropagation()
{
    const TetMeshData mesh = MakeBox(2, 2, 2, 0.5);
    const Continuum::LinearElasticMaterial material = MakeMaterial(1.0, 0.3);
    const auto stiffness = Continuum::AssembleLinearElasticStiffness(mesh.m_Points, mesh.m_Cells, material);
    const std::vector<MathDVec3> bodyForces(mesh.m_Cells.size(), MathDVec3{0.0, 0.0, -1.0});
    const auto load = Continuum::AssembleBodyForceLoad(mesh.m_Points, mesh.m_Cells, bodyForces);
    if (stiffness.HasValue() == false || load.HasValue() == false)
    {
        Check(false, "status: setup");
        return;
    }
    std::vector<Continuum::DirichletCondition> bottom;
    for (std::uint32_t node = 0; node < mesh.m_Points.size(); ++node)
    {
        if (mesh.m_Points[node].z <= 1e-12)
        {
            for (std::uint32_t axis = 0; axis < 3; ++axis)
            {
                bottom.push_back({node, axis, 0.0});
            }
        }
    }
    Raven::math::IterativeSolveOptions<double> limited = SolveOptions();
    limited.m_MaxIterations = 1;
    const auto limitedResult = Continuum::SolveLinearElasticStatic(*stiffness, mesh.m_Cells, *load, bottom, limited);
    Check(limitedResult.HasValue(), "status: iteration limit is not a failure");
    if (limitedResult.HasValue())
    {
        Check(limitedResult->m_Solve.m_Status == Raven::math::MatrixFreeStatus::IterationLimit, "status: IterationLimit reported");
        Check(std::all_of(limitedResult->m_Displacement.begin(), limitedResult->m_Displacement.end(), [](double value) { return std::isfinite(value); }),
              "status: last iterate is finite");
    }

    // 1 節点だけを全固定すると、その節点まわりの剛体回転が残り K_ff は特異です。モーメントがつり合わない荷重
    // （一様な体積力。重心は固定節点の真上にない）では系が不整合で、PCG は収束しません。事前判定はせず、状態だけを返す契約です。
    std::vector<Continuum::DirichletCondition> single;
    for (std::uint32_t axis = 0; axis < 3; ++axis)
    {
        single.push_back({0, axis, 0.0});
    }
    std::vector<MathDVec3> sideForces(mesh.m_Cells.size(), MathDVec3{1.0, 0.0, 0.0});
    const auto sideLoad = Continuum::AssembleBodyForceLoad(mesh.m_Points, mesh.m_Cells, sideForces);
    if (sideLoad.HasValue() == false)
    {
        Check(false, "status: side load");
        return;
    }
    const auto singularResult = Continuum::SolveLinearElasticStatic(*stiffness, mesh.m_Cells, *sideLoad, single, SolveOptions());
    Check(singularResult.HasValue(), "status: singular system is not a pre-check failure");
    if (singularResult.HasValue())
    {
        Check(singularResult->m_Solve.m_Status != Raven::math::MatrixFreeStatus::Converged, "status: singular inconsistent system does not converge");
        std::printf("status: single fixed node -> status %d after %zu iterations, relative residual %.3e\n", static_cast<int>(singularResult->m_Solve.m_Status),
                    singularResult->m_Solve.m_Iterations, singularResult->m_Solve.m_RelativeResidual);
    }

    // 全自由度を拘束すると未知数 0 で、求解なしに Converged。
    std::vector<Continuum::DirichletCondition> all;
    for (std::uint32_t node = 0; node < mesh.m_Points.size(); ++node)
    {
        for (std::uint32_t axis = 0; axis < 3; ++axis)
        {
            all.push_back({node, axis, 0.001 * node});
        }
    }
    const auto allResult = Continuum::SolveLinearElasticStatic(*stiffness, mesh.m_Cells, *load, all);
    Check(allResult.HasValue() && allResult->m_UnknownCount == 0 && allResult->m_Solve.m_Status == Raven::math::MatrixFreeStatus::Converged &&
              allResult->m_Solve.m_Iterations == 0,
          "status: fully constrained has no unknowns");
}
}

int main()
{
    TestStiffnessStructure();
    TestPatch("nu=0.3", 0.3, 101);
    TestPatch("nu=0.49", 0.49, 202);
    TestPatch("nu=0", 0.0, 303);
    TestEquilibrium();
    TestFailures();
    TestSolveStatusPropagation();
    Check(Continuum::GetContinuumStatusName(Continuum::ContinuumStatus::InvalidArgument) == "InvalidArgument", "status name InvalidArgument");
    if (g_FailureCount != 0)
    {
        std::printf("ContinuumAssemblyTests: %d failure(s)\n", g_FailureCount);
        return 1;
    }
    std::printf("ContinuumAssemblyTests: all passed\n");
    return 0;
}
