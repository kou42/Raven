// Computational Science ロードマップ Phase 5（Continuum）Advanced Candidates CA02 のテストです（Raven_Continuum_CA00_Baseline.md §4 CA02）。
// Newmark 平均加速度法（LinearElasticDynamics）の時間収束、エネルギー保存、静的平衡の保持、剛体並進、失敗契約を判定します。
// ビルド: Physics/Continuum の LinearElasticDynamics.cpp、LinearElasticStatic.cpp、LinearElasticAssembly.cpp、LinearTetElement.cpp、
// LinearElasticMaterial.cpp、ContinuumTypes.cpp（Math はヘッダーのみ）。判定は Check で数えるため Release でも有効です。
#include "ContinuumTestSupport.h"
#include "Raven/Physics/Continuum/LinearElasticDynamics.h"
#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <limits>
#include <optional>
#include <string>
#include <vector>

namespace ContinuumTest
{
namespace RavenMath = Raven::math;

// 閾値（CA00 Baseline §4 CA02。開始時に固定し、実施中に緩めない）。PCG の許容値と上限は CM03 と同じ値です。
constexpr double SolveTolerance = 1e-12;
constexpr std::size_t SolveIterationLimit = 10000;
constexpr double ConvergenceRatioThreshold = 3.0;
constexpr double EnergyDriftTolerance = 1e-8;
constexpr double EquilibriumHoldTolerance = 1e-9;
// 追加の判定（Baseline にない）: 拘束のない物体の剛体並進 u = v t。K·(一様並進) = 0 なので厳密には各ステップの PCG 誤差だけが残ります。
constexpr double RigidTranslationTolerance = 1e-12;

constexpr double Density = 1.0;

RavenMath::IterativeSolveOptions<double> SolveOptions()
{
    RavenMath::IterativeSolveOptions<double> options;
    options.m_Tolerance = SolveTolerance;
    options.m_MaxIterations = SolveIterationLimit;
    return options;
}

// 節点の集中質量 ρV/4 の和（VolumeRestData::m_NodeMass と同じ定義）。
std::vector<double> LumpedMass(const TetMeshData& mesh)
{
    std::vector<double> mass(mesh.m_Points.size(), 0.0);
    for (const ContinuumTetCell& cell : mesh.m_Cells)
    {
        const double volume = SignedVolume6(mesh.m_Points[cell[0]], mesh.m_Points[cell[1]], mesh.m_Points[cell[2]], mesh.m_Points[cell[3]]) / 6.0;
        for (const std::uint32_t node : cell)
        {
            mass[node] += Density * volume / 4.0;
        }
    }
    return mass;
}

double Dot(const std::vector<double>& left, const std::vector<double>& right)
{
    double sum = 0.0;
    for (std::size_t i = 0; i < left.size(); ++i)
    {
        sum += left[i] * right[i];
    }
    return sum;
}

double TotalEnergy(const MathSparseMatrix& stiffness, const Continuum::LinearElasticNewmarkSystem& system, const Continuum::LinearElasticDynamicsState& state)
{
    double kinetic = 0.0;
    for (std::size_t dof = 0; dof < state.m_Velocity.size(); ++dof)
    {
        kinetic += 0.5 * system.m_Mass[dof] * state.m_Velocity[dof] * state.m_Velocity[dof];
    }
    return kinetic + 0.5 * Dot(state.m_Displacement, Multiply(stiffness, state.m_Displacement));
}

// 単位立方体 n = 4（375 自由度）、x = 0 面を全固定、E = 1、ν = 0.3、ρ = 1。
struct CantileverCube
{
    TetMeshData m_Mesh;
    std::optional<MathSparseMatrix> m_Stiffness;
    std::vector<double> m_NodeMass;
    std::vector<Continuum::DirichletCondition> m_Conditions;
    std::vector<double> m_StaticLoad;
    std::vector<double> m_StaticDisplacement;
    bool m_IsValid = false;
};

CantileverCube MakeCantileverCube()
{
    CantileverCube cube;
    cube.m_Mesh = MakeBox(4, 4, 4, 0.25);
    const auto stiffness = Continuum::AssembleLinearElasticStiffness(cube.m_Mesh.m_Points, cube.m_Mesh.m_Cells, MakeMaterial(1.0, 0.3));
    const std::vector<MathDVec3> bodyForces(cube.m_Mesh.m_Cells.size(), MathDVec3{0.0, 0.0, -1.0});
    const auto load = Continuum::AssembleBodyForceLoad(cube.m_Mesh.m_Points, cube.m_Mesh.m_Cells, bodyForces);
    if (stiffness.HasValue() == false || load.HasValue() == false)
    {
        return cube;
    }
    cube.m_Stiffness.emplace(*stiffness);
    cube.m_StaticLoad = *load;
    cube.m_NodeMass = LumpedMass(cube.m_Mesh);
    for (std::uint32_t node = 0; node < cube.m_Mesh.m_Points.size(); ++node)
    {
        if (cube.m_Mesh.m_Points[node].x <= 1e-12)
        {
            for (std::uint32_t axis = 0; axis < 3; ++axis)
            {
                cube.m_Conditions.push_back({node, axis, 0.0});
            }
        }
    }
    const auto solved = Continuum::SolveLinearElasticStatic(*cube.m_Stiffness, cube.m_Mesh.m_Cells, cube.m_StaticLoad, cube.m_Conditions, SolveOptions());
    if (solved.HasValue() == false || solved->m_Solve.m_Status != RavenMath::MatrixFreeStatus::Converged)
    {
        return cube;
    }
    cube.m_StaticDisplacement = solved->m_Displacement;
    cube.m_IsValid = true;
    return cube;
}

struct RunResult
{
    bool m_IsValid = false;
    Continuum::LinearElasticDynamicsState m_State;
    double m_MaxEnergyDrift = 0.0;
    std::size_t m_MaxIterations = 0;
};

// 拘束 conditions、初期変位 initialDisplacement、初期速度 0 から、一定荷重 load で stepCount ステップ進めます。
RunResult Run(const CantileverCube& cube, const std::vector<Continuum::DirichletCondition>& conditions, const std::vector<double>& initialDisplacement,
              const std::vector<double>& load, double timeStep, std::size_t stepCount)
{
    RunResult run;
    const auto system = Continuum::PrepareLinearElasticNewmark(*cube.m_Stiffness, cube.m_NodeMass, conditions, timeStep);
    if (system.HasValue() == false)
    {
        return run;
    }
    const std::vector<double> velocity(load.size(), 0.0);
    const auto initial = Continuum::InitializeLinearElasticDynamics(*cube.m_Stiffness, *system, load, initialDisplacement, velocity);
    if (initial.HasValue() == false)
    {
        return run;
    }
    run.m_State = *initial;
    const double initialEnergy = TotalEnergy(*cube.m_Stiffness, *system, run.m_State);
    for (std::size_t step = 0; step < stepCount; ++step)
    {
        const auto solve = Continuum::AdvanceLinearElasticNewmark(*system, load, run.m_State, SolveOptions());
        if (solve.HasValue() == false || solve->m_Status != RavenMath::MatrixFreeStatus::Converged)
        {
            return run;
        }
        run.m_MaxIterations = std::max(run.m_MaxIterations, solve->m_Iterations);
        run.m_MaxEnergyDrift = std::max(run.m_MaxEnergyDrift, std::abs(TotalEnergy(*cube.m_Stiffness, *system, run.m_State) - initialEnergy) / initialEnergy);
    }
    run.m_IsValid = true;
    return run;
}

double MassWeightedDifference(const CantileverCube& cube, const std::vector<double>& left, const std::vector<double>& right)
{
    double sum = 0.0;
    for (std::size_t dof = 0; dof < left.size(); ++dof)
    {
        const double difference = left[dof] - right[dof];
        sum += cube.m_NodeMass[dof / 3] * difference * difference;
    }
    return std::sqrt(sum);
}

// 時間収束: 静的たわみ u0 から荷重を外して自由振動させ、T = 2 での変位を Δt = T/40、T/80、T/160、T/320 で比べます。
// 基準解は最小 Δt のさらに 1/16（T/5120）。誤差は集中質量で重み付けした L2 ノルム。
void TestTimeConvergence(const CantileverCube& cube)
{
    constexpr double endTime = 2.0;
    const std::vector<double> zeroLoad(cube.m_StaticLoad.size(), 0.0);
    const std::array<std::size_t, 4> stepCounts{40, 80, 160, 320};
    const RunResult reference = Run(cube, cube.m_Conditions, cube.m_StaticDisplacement, zeroLoad, endTime / 5120.0, 5120);
    Check(reference.m_IsValid, "convergence: reference solved");
    if (reference.m_IsValid == false)
    {
        return;
    }
    std::array<double, 4> errors{};
    for (std::size_t level = 0; level < stepCounts.size(); ++level)
    {
        const RunResult run = Run(cube, cube.m_Conditions, cube.m_StaticDisplacement, zeroLoad, endTime / static_cast<double>(stepCounts[level]), stepCounts[level]);
        Check(run.m_IsValid, "convergence: solved steps=" + std::to_string(stepCounts[level]));
        errors[level] = MassWeightedDifference(cube, run.m_State.m_Displacement, reference.m_State.m_Displacement);
        std::printf("time convergence: steps %4zu, dt %.6e, error %.6e", stepCounts[level], endTime / static_cast<double>(stepCounts[level]), errors[level]);
        if (level > 0)
        {
            std::printf(", ratio %.4f", errors[level - 1] / errors[level]);
        }
        std::printf(", max PCG iterations %zu\n", run.m_MaxIterations);
    }
    for (std::size_t level = 1; level < stepCounts.size(); ++level)
    {
        Check(errors[level - 1] / errors[level] >= ConvergenceRatioThreshold, "convergence: ratio steps=" + std::to_string(stepCounts[level]));
    }
}

// エネルギー: 荷重なし・減衰なしで 1000 ステップ（Δt = 0.05）の全エネルギーの相対変化。
void TestEnergyConservation(const CantileverCube& cube)
{
    const std::vector<double> zeroLoad(cube.m_StaticLoad.size(), 0.0);
    const RunResult run = Run(cube, cube.m_Conditions, cube.m_StaticDisplacement, zeroLoad, 0.05, 1000);
    Check(run.m_IsValid, "energy: solved");
    Check(run.m_MaxEnergyDrift <= EnergyDriftTolerance, "energy: total energy preserved");
    std::printf("energy: 1000 steps, dt 0.05, max relative energy change %.3e, max PCG iterations %zu\n", run.m_MaxEnergyDrift, run.m_MaxIterations);
}

// 静的平衡の保持: 一定荷重で静的解 u0、v0 = 0 から始めると 100 ステップ後も u = u0。
// 拘束値が 0 の場合（片持ち）と、x = 1 面に u_x = 0.01 を与えた場合（拘束値の力 K_fc u_c の経路を通す）の 2 通り。
void CheckHeld(const CantileverCube& cube, const std::vector<Continuum::DirichletCondition>& conditions, const std::vector<double>& staticDisplacement,
               const char* name)
{
    const RunResult run = Run(cube, conditions, staticDisplacement, cube.m_StaticLoad, 0.05, 100);
    Check(run.m_IsValid, std::string("equilibrium: solved ") + name);
    double difference = 0.0;
    for (std::size_t dof = 0; dof < staticDisplacement.size(); ++dof)
    {
        const double value = run.m_State.m_Displacement[dof] - staticDisplacement[dof];
        difference += value * value;
    }
    const double relative = std::sqrt(difference) / std::sqrt(Dot(staticDisplacement, staticDisplacement));
    Check(relative <= EquilibriumHoldTolerance, std::string("equilibrium: static solution is held ") + name);
    std::printf("equilibrium (%s): 100 steps, dt 0.05, |u - u0| / |u0| = %.3e, max PCG iterations %zu\n", name, relative, run.m_MaxIterations);
}

void TestStaticEquilibrium(const CantileverCube& cube)
{
    CheckHeld(cube, cube.m_Conditions, cube.m_StaticDisplacement, "fixed");
    std::vector<Continuum::DirichletCondition> stretched = cube.m_Conditions;
    for (std::uint32_t node = 0; node < cube.m_Mesh.m_Points.size(); ++node)
    {
        if (cube.m_Mesh.m_Points[node].x >= 1.0 - 1e-12)
        {
            stretched.push_back({node, 0, 0.01});
        }
    }
    const auto solved = Continuum::SolveLinearElasticStatic(*cube.m_Stiffness, cube.m_Mesh.m_Cells, cube.m_StaticLoad, stretched, SolveOptions());
    Check(solved.HasValue() && solved->m_Solve.m_Status == RavenMath::MatrixFreeStatus::Converged, "equilibrium: stretched static solved");
    if (solved.HasValue() == true)
    {
        CheckHeld(cube, stretched, solved->m_Displacement, "prescribed");
    }
}

// 追加: 拘束のない物体（Unconstrained の事前判定をしない）に一様な初速度を与えると、荷重なしで u = v t の剛体並進になる。
void TestRigidTranslation()
{
    const TetMeshData mesh = MakeBox(2, 2, 2, 0.5);
    const auto stiffness = Continuum::AssembleLinearElasticStiffness(mesh.m_Points, mesh.m_Cells, MakeMaterial(1.0, 0.3));
    Check(stiffness.HasValue(), "rigid: assembled");
    if (stiffness.HasValue() == false)
    {
        return;
    }
    const std::vector<double> mass = LumpedMass(mesh);
    const auto system = Continuum::PrepareLinearElasticNewmark(*stiffness, mass, {}, 0.1);
    Check(system.HasValue(), "rigid: prepared without constraints");
    if (system.HasValue() == false)
    {
        return;
    }
    const std::size_t dofCount = 3 * mesh.m_Points.size();
    const std::vector<double> zero(dofCount, 0.0);
    std::vector<double> velocity(dofCount, 0.0);
    const std::array<double, 3> uniform{0.3, -0.2, 0.5};
    for (std::size_t dof = 0; dof < dofCount; ++dof)
    {
        velocity[dof] = uniform[dof % 3];
    }
    auto state = Continuum::InitializeLinearElasticDynamics(*stiffness, *system, zero, zero, velocity);
    Check(state.HasValue(), "rigid: initialized");
    if (state.HasValue() == false)
    {
        return;
    }
    constexpr std::size_t stepCount = 50;
    for (std::size_t step = 0; step < stepCount; ++step)
    {
        const auto solve = Continuum::AdvanceLinearElasticNewmark(*system, zero, *state, SolveOptions());
        Check(solve.HasValue() && solve->m_Status == RavenMath::MatrixFreeStatus::Converged, "rigid: step converged");
    }
    double error = 0.0;
    for (std::size_t dof = 0; dof < dofCount; ++dof)
    {
        error = std::max(error, std::abs(state->m_Displacement[dof] - uniform[dof % 3] * 0.1 * stepCount));
        error = std::max(error, std::abs(state->m_Velocity[dof] - uniform[dof % 3]));
    }
    Check(error <= RigidTranslationTolerance, "rigid: u = v t and v constant");
    std::printf("rigid translation: 50 steps, max error %.3e\n", error);
}

void TestFailures(const CantileverCube& cube)
{
    const std::uint64_t none = Continuum::ContinuumError::NoElement;
    auto expectError = [](const auto& value, Continuum::ContinuumStatus status, std::size_t element, const std::string& name)
    {
        Check(value.HasValue() == false, name);
        if (value.HasValue() == false)
        {
            Check(value.GetError().m_Status == status, name);
            Check(value.GetError().m_Element == element, name);
        }
    };
    const MathSparseMatrix& stiffness = *cube.m_Stiffness;
    const std::vector<double>& mass = cube.m_NodeMass;
    expectError(Continuum::PrepareLinearElasticNewmark(stiffness, mass, cube.m_Conditions, 0.0), Continuum::ContinuumStatus::InvalidArgument, none, "failure: zero dt");
    expectError(Continuum::PrepareLinearElasticNewmark(stiffness, mass, cube.m_Conditions, std::numeric_limits<double>::quiet_NaN()),
                Continuum::ContinuumStatus::InvalidArgument, none, "failure: NaN dt");
    const std::vector<double> shortMass(mass.begin(), mass.end() - 1);
    expectError(Continuum::PrepareLinearElasticNewmark(stiffness, shortMass, cube.m_Conditions, 0.1), Continuum::ContinuumStatus::InvalidArgument, none, "failure: mass length");
    std::vector<double> zeroMass = mass;
    zeroMass[7] = 0.0;
    expectError(Continuum::PrepareLinearElasticNewmark(stiffness, zeroMass, cube.m_Conditions, 0.1), Continuum::ContinuumStatus::InvalidArgument, 7, "failure: zero mass");
    std::vector<Continuum::DirichletCondition> duplicate = cube.m_Conditions;
    duplicate.push_back(cube.m_Conditions[0]);
    expectError(Continuum::PrepareLinearElasticNewmark(stiffness, mass, duplicate, 0.1), Continuum::ContinuumStatus::InvalidArgument, duplicate.size() - 1,
                "failure: duplicate constraint");
    const std::vector<Continuum::DirichletCondition> badNode{{static_cast<std::uint32_t>(mass.size()), 0, 0.0}};
    expectError(Continuum::PrepareLinearElasticNewmark(stiffness, mass, badNode, 0.1), Continuum::ContinuumStatus::IndexOutOfRange, 0, "failure: constraint node");
    const std::vector<Continuum::DirichletCondition> badAxis{{0, 3, 0.0}};
    expectError(Continuum::PrepareLinearElasticNewmark(stiffness, mass, badAxis, 0.1), Continuum::ContinuumStatus::IndexOutOfRange, 0, "failure: constraint axis");
    const std::vector<Continuum::DirichletCondition> badValue{{0, 0, std::numeric_limits<double>::infinity()}};
    expectError(Continuum::PrepareLinearElasticNewmark(stiffness, mass, badValue, 0.1), Continuum::ContinuumStatus::NonFiniteInput, 0, "failure: constraint value");

    const auto system = Continuum::PrepareLinearElasticNewmark(stiffness, mass, cube.m_Conditions, 0.1);
    Check(system.HasValue(), "failure: setup");
    if (system.HasValue() == false)
    {
        return;
    }
    const std::size_t dofCount = cube.m_StaticLoad.size();
    const std::vector<double> zero(dofCount, 0.0);
    const std::vector<double> shortVector(dofCount - 1, 0.0);
    expectError(Continuum::InitializeLinearElasticDynamics(stiffness, *system, zero, shortVector, zero), Continuum::ContinuumStatus::InvalidArgument, none,
                "failure: initial displacement length");
    std::vector<double> nonFinite = zero;
    nonFinite[11] = std::numeric_limits<double>::quiet_NaN();
    expectError(Continuum::InitializeLinearElasticDynamics(stiffness, *system, zero, zero, nonFinite), Continuum::ContinuumStatus::NonFiniteInput, 11,
                "failure: initial velocity NaN");
    auto state = Continuum::InitializeLinearElasticDynamics(stiffness, *system, zero, zero, zero);
    Check(state.HasValue(), "failure: initial state");
    if (state.HasValue() == false)
    {
        return;
    }
    const Continuum::LinearElasticDynamicsState before = *state;
    expectError(Continuum::AdvanceLinearElasticNewmark(*system, shortVector, *state), Continuum::ContinuumStatus::InvalidArgument, none, "failure: load length");
    expectError(Continuum::AdvanceLinearElasticNewmark(*system, nonFinite, *state), Continuum::ContinuumStatus::NonFiniteInput, 11, "failure: load NaN");
    Check(state->m_Displacement == before.m_Displacement && state->m_Velocity == before.m_Velocity && state->m_Acceleration == before.m_Acceleration,
          "failure: state unchanged on error");

    // 全自由度を拘束すると未知数 0 で、求解なしに Converged。状態は拘束値のまま。
    std::vector<Continuum::DirichletCondition> all;
    for (std::uint32_t node = 0; node < mass.size(); ++node)
    {
        for (std::uint32_t axis = 0; axis < 3; ++axis)
        {
            all.push_back({node, axis, 0.01 * axis});
        }
    }
    const auto allSystem = Continuum::PrepareLinearElasticNewmark(stiffness, mass, all, 0.1);
    Check(allSystem.HasValue() && allSystem->m_FreeDofs.empty(), "failure: fully constrained prepared");
    if (allSystem.HasValue() == true)
    {
        auto allState = Continuum::InitializeLinearElasticDynamics(stiffness, *allSystem, zero, zero, zero);
        Check(allState.HasValue() && allState->m_Displacement[5] == 0.02, "failure: constrained displacement overwritten");
        if (allState.HasValue() == true)
        {
            const auto solve = Continuum::AdvanceLinearElasticNewmark(*allSystem, zero, *allState);
            Check(solve.HasValue() && solve->m_Status == RavenMath::MatrixFreeStatus::Converged && solve->m_Iterations == 0, "failure: no unknowns converge");
        }
    }
}
}

int main()
{
    const ContinuumTest::CantileverCube cube = ContinuumTest::MakeCantileverCube();
    ContinuumTest::Check(cube.m_IsValid, "setup: cantilever cube");
    if (cube.m_IsValid == true)
    {
        ContinuumTest::TestTimeConvergence(cube);
        ContinuumTest::TestEnergyConservation(cube);
        ContinuumTest::TestStaticEquilibrium(cube);
        ContinuumTest::TestFailures(cube);
    }
    ContinuumTest::TestRigidTranslation();
    if (ContinuumTest::g_FailureCount != 0)
    {
        std::printf("ContinuumDynamicsTests: %d failure(s)\n", ContinuumTest::g_FailureCount);
        return 1;
    }
    std::printf("ContinuumDynamicsTests: all passed\n");
    return 0;
}
