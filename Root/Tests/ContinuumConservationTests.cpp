// Physics Subsystem Integration PSI08: Continuum/FEM の独立診断（ContinuumConservation）の試験 F01〜F09 です
// （docs/Physics/Validation/PhysicsSubsystemIntegrationValidationPlan.md 5 章）。
// ビルド: Physics/Continuum の .cpp と、Physics/Conservation の Core（ConservationContext、ConservedQuantity）と
// Observation の .cpp（Math はヘッダーのみ）。判定は Check で数えるため Release でも有効です。
#include "ContinuumTestSupport.h"
#include "Raven/Physics/Continuum/AveragedNodalPressure.h"
#include "Raven/Physics/Continuum/ContinuumConservation.h"
#include "Raven/Physics/Continuum/HyperelasticTetElement.h"
#include "Raven/Physics/Continuum/LinearTetElement.h"
#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <limits>
#include <optional>
#include <random>
#include <string>
#include <variant>
#include <vector>

namespace ContinuumTest
{
namespace RavenMath = Raven::math;
namespace Conservation = Raven::ph::conservation;
using ContinuumState = Continuum::LinearElasticDynamicsState;

// 閾値（PSI08 の開始票で固定し、実施中に緩めない）。
constexpr double AnalyticTolerance = 1e-12;
constexpr double OperatorTolerance = 1e-12;
constexpr double StaticTolerance = 1e-9;
constexpr double DynamicTolerance = 1e-8;
constexpr double ConvergenceRatioThreshold = 3.5;

constexpr double SolveTolerance = 1e-12;
constexpr std::size_t SolveIterationLimit = 10000;
constexpr double Gravity = 9.81;

RavenMath::IterativeSolveOptions<double> SolveOptions(std::size_t iterationLimit = SolveIterationLimit)
{
    RavenMath::IterativeSolveOptions<double> options;
    options.m_Tolerance = SolveTolerance;
    options.m_MaxIterations = iterationLimit;
    return options;
}

double Length(const MathDVec3& value)
{
    return std::sqrt(MathDVec3::Dot(value, value));
}

// 絶対・相対のどちらかが許容値以下なら一致とします。
bool IsNear(double actual, double expected, double tolerance)
{
    return std::abs(actual - expected) <= tolerance * std::max(1.0, std::abs(expected));
}

double RelativeError(double actual, double expected)
{
    return std::abs(actual - expected) / std::abs(expected);
}

double RelativeError(const MathDVec3& actual, const MathDVec3& expected)
{
    return Length(actual - expected) / Length(expected);
}

template<class TValue>
bool HasError(const Continuum::ContinuumResult<TValue>& result, Continuum::ContinuumStatus status)
{
    return result.HasValue() == false && result.GetError().m_Status == status;
}

std::vector<Continuum::DirichletCondition> FixPlane(const TetMeshData& mesh, double MathDVec3::* pAxis)
{
    std::vector<Continuum::DirichletCondition> conditions;
    for (std::uint32_t node = 0; node < mesh.m_Points.size(); ++node)
    {
        if (mesh.m_Points[node].*pAxis <= 1e-12)
        {
            for (std::uint32_t axis = 0; axis < 3; ++axis)
            {
                conditions.push_back({node, axis, 0.0});
            }
        }
    }
    return conditions;
}

Continuum::NeoHookeanMaterial MakeNeoHookean(double youngsModulus, double poissonRatio)
{
    const auto material = Continuum::MakeNeoHookeanMaterial(youngsModulus, poissonRatio);
    Check(material.HasValue(), "precondition: Neo-Hookean material");
    return material.HasValue() ? *material : Continuum::NeoHookeanMaterial{};
}

// F01: 単位四面体の体積と集中質量。
void TestF01UnitTetrahedronMass()
{
    const std::vector<MathDVec3> points{{0.0, 0.0, 0.0}, {1.0, 0.0, 0.0}, {0.0, 1.0, 0.0}, {0.0, 0.0, 1.0}};
    const std::vector<ContinuumTetCell> cells{{0, 1, 2, 3}};
    const auto mass = Continuum::ComputeContinuumMass(points, cells, 1000.0);
    Check(mass.HasValue(), "F01: accepted");
    if (mass.HasValue() == false)
    {
        return;
    }
    Check(IsNear(mass->m_Volume, 1.0 / 6.0, AnalyticTolerance), "F01: volume");
    Check(IsNear(mass->m_TotalMass, 1000.0 / 6.0, AnalyticTolerance), "F01: total mass");
    Check(mass->m_NodeMass.size() == 4, "F01: node count");
    for (const double value : mass->m_NodeMass)
    {
        Check(IsNear(value, 1000.0 / 24.0, AnalyticTolerance), "F01: node mass");
    }
    std::printf("F01: volume %.17g m^3, mass %.17g kg\n", mass->m_Volume, mass->m_TotalMass);
}

// F02: 40 kg の自重。底面の反力と自由自由度の残差を分けて確かめます。
void TestF02SelfWeight()
{
    constexpr double density = 625.0;
    constexpr double weight = 392.4;
    const TetMeshData mesh = MakeBox(4, 4, 4, 0.1);
    const auto mass = Continuum::ComputeContinuumMass(mesh.m_Points, mesh.m_Cells, density);
    const auto stiffness = Continuum::AssembleLinearElasticStiffness(mesh.m_Points, mesh.m_Cells, MakeMaterial(1e6, 0.3));
    const std::vector<MathDVec3> bodyForces(mesh.m_Cells.size(), MathDVec3{0.0, 0.0, -density * Gravity});
    const auto load = Continuum::AssembleBodyForceLoad(mesh.m_Points, mesh.m_Cells, bodyForces);
    Check(mass.HasValue() && stiffness.HasValue() && load.HasValue(), "F02: precondition");
    if (mass.HasValue() == false || stiffness.HasValue() == false || load.HasValue() == false)
    {
        return;
    }
    Check(IsNear(mass->m_TotalMass, 40.0, AnalyticTolerance), "F02: total mass 40 kg");
    const auto conditions = FixPlane(mesh, &MathDVec3::z);
    const auto solved = Continuum::SolveLinearElasticStatic(*stiffness, mesh.m_Cells, *load, conditions, SolveOptions());
    Check(solved.HasValue(), "F02: solved");
    if (solved.HasValue() == false)
    {
        return;
    }
    const MathDVec3 origin{0.3, -0.2, 0.5};
    const auto diagnostics = Continuum::DiagnoseLinearElasticStatic(*stiffness, mesh.m_Points, *load, conditions, *solved, origin);
    Check(diagnostics.HasValue() && diagnostics->m_Evaluation == Continuum::ContinuumEvaluation::Evaluated && diagnostics->m_Balance.has_value(),
          "F02: evaluated");
    if (diagnostics.HasValue() == false || diagnostics->m_Balance.has_value() == false)
    {
        return;
    }
    const Continuum::ContinuumForceBalance& balance = *diagnostics->m_Balance;
    // 自重のモーメントの理論値は、重心 (0.2, 0.2, 0.2) に全荷重をかけた値です。
    const MathDVec3 moment = MathDVec3::Cross(MathDVec3{0.2, 0.2, 0.2} - origin, MathDVec3{0.0, 0.0, -weight});
    Check(RelativeError(balance.m_ReactionForce.z, weight) <= StaticTolerance, "F02: vertical reaction 392.4 N");
    Check(std::abs(balance.m_ReactionForce.x) <= StaticTolerance * weight && std::abs(balance.m_ReactionForce.y) <= StaticTolerance * weight,
          "F02: horizontal reaction 0");
    Check(Length(balance.m_ForceSum) <= StaticTolerance * weight, "F02: force balance");
    Check(RelativeError(balance.m_ExternalMoment, moment) <= StaticTolerance, "F02: external moment");
    Check(Length(balance.m_MomentSum) <= StaticTolerance * Length(moment), "F02: moment balance");
    Check(diagnostics->m_Residual.m_Max <= StaticTolerance * diagnostics->m_Residual.m_ForceScale, "F02: free residual");
    Check(balance.m_ReactionMismatch <= AnalyticTolerance * diagnostics->m_Residual.m_ForceScale, "F02: solver reaction == recomputed reaction");
    std::printf("F02: reaction z %.15g N (relative error %.3e), |force sum| %.3e N, |moment sum| %.3e N m, free residual max %.3e N, PCG %zu iterations, "
                "relative residual %.3e\n",
                balance.m_ReactionForce.z, RelativeError(balance.m_ReactionForce.z, weight), Length(balance.m_ForceSum), Length(balance.m_MomentSum),
                diagnostics->m_Residual.m_Max, diagnostics->m_Solve.m_Iterations, diagnostics->m_Solve.m_RelativeResidual);
}

// F03: 値の分かる対称行列（1 節点）と、要素の内力から独立に求めた弾性エネルギー。
void TestF03KnownEnergy()
{
    using MatrixEntry = MathSparseMatrix::Entry;
    const std::vector<MatrixEntry> entries{{0, 0, 4.0}, {0, 1, 1.0}, {1, 0, 1.0}, {1, 1, 3.0}, {1, 2, 1.0}, {2, 1, 1.0}, {2, 2, 2.0}};
    const auto matrix = MathSparseMatrix::FromCOO(3, 3, entries);
    Check(matrix.has_value(), "F03: matrix");
    if (matrix.has_value())
    {
        const std::vector<MathDVec3> points{{1.0, 2.0, 3.0}};
        Continuum::LinearElasticNewmarkSystem system;
        system.m_TimeStep = 0.1;
        system.m_Mass = {2.0, 2.0, 2.0};
        system.m_IsConstrained = {false, false, false};
        const ContinuumState state{{1.0, 2.0, 3.0}, {1.0, -2.0, 3.0}, {0.0, 0.0, 0.0}};
        const auto quantities = Continuum::ComputeLinearElasticStateQuantities({*matrix, points, system}, state, {});
        Check(quantities.HasValue(), "F03: accepted");
        if (quantities.HasValue())
        {
            // ½ uᵀKu = ½ · 50、½ m v² = ½ · 2 · 14 です。
            Check(IsNear(quantities->m_ElasticEnergy, 25.0, AnalyticTolerance), "F03: elastic energy 25 J");
            Check(IsNear(quantities->m_KineticEnergy, 14.0, AnalyticTolerance), "F03: kinetic energy 14 J");
            Check(IsNear(quantities->m_TotalMass, 2.0, AnalyticTolerance), "F03: mass counted once");
            // 静止座標 X × p = (1,2,3) × (2,−4,6) = (24, 0, −8)。u = X なので、変形後の位置ではちょうど 2 倍です。
            Check(Length(quantities->m_RestAngularMomentum - MathDVec3{24.0, 0.0, -8.0}) <= AnalyticTolerance * 24.0, "F03: rest angular momentum");
            Check(Length(quantities->m_DeformedAngularMomentum - MathDVec3{48.0, 0.0, -16.0}) <= AnalyticTolerance * 48.0, "F03: deformed angular momentum");
        }
    }

    const TetMeshData mesh = MakeBox(3, 2, 2, 0.5);
    const auto material = MakeMaterial(2.0, 0.3);
    const auto stiffness = Continuum::AssembleLinearElasticStiffness(mesh.m_Points, mesh.m_Cells, material);
    const auto mass = Continuum::ComputeContinuumMass(mesh.m_Points, mesh.m_Cells, 3.0);
    if (stiffness.HasValue() == false || mass.HasValue() == false)
    {
        Check(false, "F03: precondition");
        return;
    }
    const auto system = Continuum::PrepareLinearElasticNewmark(*stiffness, mass->m_NodeMass, {}, 0.1);
    if (system.HasValue() == false)
    {
        Check(false, "F03: system");
        return;
    }
    std::mt19937 random(20261226);
    std::uniform_real_distribution<double> distribution(-1.0, 1.0);
    ContinuumState state;
    state.m_Acceleration.assign(3 * mesh.m_Points.size(), 0.0);
    double kinetic = 0.0;
    for (std::size_t dof = 0; dof < 3 * mesh.m_Points.size(); ++dof)
    {
        state.m_Displacement.push_back(distribution(random));
        state.m_Velocity.push_back(distribution(random));
        kinetic += 0.5 * mass->m_NodeMass[dof / 3] * state.m_Velocity[dof] * state.m_Velocity[dof];
    }
    double elastic = 0.0;
    for (const ContinuumTetCell& cell : mesh.m_Cells)
    {
        const auto element = Continuum::BuildLinearTetElement({mesh.m_Points[cell[0]], mesh.m_Points[cell[1]], mesh.m_Points[cell[2]], mesh.m_Points[cell[3]]});
        if (element.HasValue() == false)
        {
            Check(false, "F03: element");
            return;
        }
        const std::array<double, 12> displacement = GatherElementDisplacement(state.m_Displacement, cell);
        const std::array<double, 12> force = Continuum::ComputeElementInternalForce(*element, material, displacement);
        for (std::size_t i = 0; i < 12; ++i)
        {
            elastic += 0.5 * displacement[i] * force[i];
        }
    }
    const auto quantities = Continuum::ComputeLinearElasticStateQuantities({*stiffness, mesh.m_Points, *system}, state, {});
    Check(quantities.HasValue(), "F03: random state accepted");
    if (quantities.HasValue())
    {
        Check(IsNear(quantities->m_ElasticEnergy, elastic, AnalyticTolerance), "F03: elastic energy == element sum");
        Check(IsNear(quantities->m_KineticEnergy, kinetic, AnalyticTolerance), "F03: kinetic energy == independent sum");
        std::printf("F03: relative error | elastic %.3e, kinetic %.3e\n", RelativeError(quantities->m_ElasticEnergy, elastic),
                    RelativeError(quantities->m_KineticEnergy, kinetic));
    }
}

// 単位立方体 n = 4、x = 0 面を固定、E = 1、ν = 0.3、ρ = 1（ContinuumDynamicsTests と同じ問題）。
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
    const auto mass = Continuum::ComputeContinuumMass(cube.m_Mesh.m_Points, cube.m_Mesh.m_Cells, 1.0);
    if (stiffness.HasValue() == false || load.HasValue() == false || mass.HasValue() == false)
    {
        return cube;
    }
    cube.m_Stiffness.emplace(*stiffness);
    cube.m_StaticLoad = *load;
    cube.m_NodeMass = mass->m_NodeMass;
    cube.m_Conditions = FixPlane(cube.m_Mesh, &MathDVec3::x);
    const auto solved = Continuum::SolveLinearElasticStatic(*cube.m_Stiffness, cube.m_Mesh.m_Cells, cube.m_StaticLoad, cube.m_Conditions, SolveOptions());
    if (solved.HasValue() == false || solved->m_Solve.m_Status != RavenMath::MatrixFreeStatus::Converged)
    {
        return cube;
    }
    cube.m_StaticDisplacement = solved->m_Displacement;
    cube.m_IsValid = true;
    return cube;
}

Conservation::ConservationObservationStamp MakeStamp(const MathDVec3& origin)
{
    Conservation::ConservationObservationStamp stamp;
    stamp.m_Context.m_Scope = {1, 1, Conservation::ConservationBoundary::Closed};
    stamp.m_Context.m_FrameId = 1;
    stamp.m_Context.m_AngularMomentumOrigin = {origin.x, origin.y, origin.z};
    stamp.m_RunId = 1;
    stamp.m_Epoch = 1;
    return stamp;
}

bool IsVectorNear(const Conservation::ObservationValue& value, const MathDVec3& expected, double scale)
{
    const auto* pVector = std::get_if<Conservation::ConservationVector3>(&value);
    return pVector != nullptr && Length(MathDVec3{pVector->m_X, pVector->m_Y, pVector->m_Z} - expected) <= AnalyticTolerance * scale;
}

bool IsScalarNear(const Conservation::ObservationValue& value, double expected)
{
    const double* pScalar = std::get_if<double>(&value);
    return pScalar != nullptr && IsNear(*pScalar, expected, AnalyticTolerance);
}

// Snapshot の値が状態量と一致し、角運動量の定義を取り違えられず、未収束では未計測になることを確かめます。
void CheckSnapshot(const Continuum::LinearElasticDynamicsModel& model, const ContinuumState& state, const MathDVec3& origin)
{
    const auto quantities = Continuum::ComputeLinearElasticStateQuantities(model, state, origin);
    Conservation::ConservationCollector collector(4 * model.m_RestPositions.size() + 1);
    Continuum::LinearElasticObservationSource source{7, 1, 1, Continuum::ContinuumAngularMomentumDefinition::RestPosition};
    const auto stamp = MakeStamp(origin);
    const auto rest = Continuum::ObserveLinearElasticState(model, state, Continuum::ContinuumEvaluation::Evaluated, source, stamp, collector);
    source.m_AngularMomentum = Continuum::ContinuumAngularMomentumDefinition::DeformedPosition;
    const auto deformed = Continuum::ObserveLinearElasticState(model, state, Continuum::ContinuumEvaluation::Evaluated, source, stamp, collector);
    const auto skipped = Continuum::ObserveLinearElasticState(model, state, Continuum::ContinuumEvaluation::NotConverged, source, stamp, collector);
    Check(quantities.HasValue() && rest.HasValue() && deformed.HasValue() && skipped.HasValue(), "snapshot: accepted");
    if (quantities.HasValue() == false || rest.HasValue() == false || deformed.HasValue() == false || skipped.HasValue() == false)
    {
        return;
    }
    using Quantity = Conservation::ConservedQuantity;
    using Term = Conservation::EnergyTerm;
    using Coverage = Conservation::Coverage;
    Check(rest->GetError() == Conservation::CollectionError::None, "snapshot: no error");
    const auto* pRestAngular = rest->Find(Quantity::AngularMomentum);
    const auto* pDeformedAngular = deformed->Find(Quantity::AngularMomentum);
    Check(IsScalarNear(rest->Find(Quantity::Mass)->m_Value, quantities->m_TotalMass), "snapshot: mass");
    Check(IsVectorNear(rest->Find(Quantity::LinearMomentum)->m_Value, quantities->m_LinearMomentum, 1.0), "snapshot: momentum");
    Check(IsVectorNear(pRestAngular->m_Value, quantities->m_RestAngularMomentum, 1.0), "snapshot: rest angular momentum");
    Check(IsVectorNear(pDeformedAngular->m_Value, quantities->m_DeformedAngularMomentum, 1.0), "snapshot: deformed angular momentum");
    Check(pRestAngular->m_DefinitionId != pDeformedAngular->m_DefinitionId, "snapshot: angular momentum definitions are distinct");
    Check(IsScalarNear(rest->FindEnergyTerm(Term::Kinetic)->m_Value, quantities->m_KineticEnergy), "snapshot: kinetic energy");
    Check(IsScalarNear(rest->FindEnergyTerm(Term::Potential)->m_Value, quantities->m_ElasticEnergy), "snapshot: elastic energy as Potential");
    Check(rest->FindEnergyTerm(Term::Potential)->m_Coverage == Coverage::Complete && rest->Find(Quantity::Energy)->m_Coverage == Coverage::Partial,
          "snapshot: terms complete, total partial");
    Check(skipped->Find(Quantity::Mass)->m_Coverage == Coverage::Complete, "snapshot: mass measured without convergence");
    Check(skipped->Find(Quantity::LinearMomentum)->m_Coverage == Coverage::Missing
              && skipped->Find(Quantity::AngularMomentum)->m_Coverage == Coverage::Missing
              && skipped->FindEnergyTerm(Term::Kinetic)->m_Coverage == Coverage::Missing
              && skipped->FindEnergyTerm(Term::Potential)->m_Coverage == Coverage::Missing,
          "snapshot: motion is missing without convergence");
}

// F04: 拘束のない物体の剛体並進。
void TestF04RigidTranslation(const CantileverCube& cube)
{
    const auto system = Continuum::PrepareLinearElasticNewmark(*cube.m_Stiffness, cube.m_NodeMass, {}, 0.05);
    Check(system.HasValue(), "F04: system");
    if (system.HasValue() == false)
    {
        return;
    }
    const std::size_t nodeCount = cube.m_Mesh.m_Points.size();
    const std::vector<double> zero(3 * nodeCount, 0.0);
    const MathDVec3 velocity{0.3, -0.7, 1.1};
    std::vector<double> velocities;
    for (std::size_t node = 0; node < nodeCount; ++node)
    {
        velocities.insert(velocities.end(), {velocity.x, velocity.y, velocity.z});
    }
    const auto initial = Continuum::InitializeLinearElasticDynamics(*cube.m_Stiffness, *system, zero, zero, velocities);
    Check(initial.HasValue(), "F04: initial");
    if (initial.HasValue() == false)
    {
        return;
    }
    // 1 kg の立方体の重心は (0.5, 0.5, 0.5) です。
    const MathDVec3 origin{-0.4, 0.2, 0.1};
    const MathDVec3 angularMomentum = MathDVec3::Cross(MathDVec3{0.5, 0.5, 0.5} - origin, velocity);
    const double kinetic = 0.5 * MathDVec3::Dot(velocity, velocity);
    const Continuum::LinearElasticDynamicsModel model{*cube.m_Stiffness, cube.m_Mesh.m_Points, *system};
    ContinuumState state = *initial;
    double maxError = 0.0;
    constexpr std::size_t stepCount = 100;
    for (std::size_t step = 0; step <= stepCount; ++step)
    {
        const auto quantities = Continuum::ComputeLinearElasticStateQuantities(model, state, origin);
        if (quantities.HasValue() == false)
        {
            Check(false, "F04: accepted");
            return;
        }
        // 弾性エネルギーの理論値は 0 なので、運動エネルギーで割って比べます。
        maxError = std::max({maxError, RelativeError(quantities->m_TotalMass, 1.0), RelativeError(quantities->m_LinearMomentum, velocity),
                             RelativeError(quantities->m_RestAngularMomentum, angularMomentum),
                             RelativeError(quantities->m_DeformedAngularMomentum, angularMomentum), RelativeError(quantities->m_KineticEnergy, kinetic),
                             std::abs(quantities->m_ElasticEnergy) / kinetic});
        if (step == stepCount)
        {
            break;
        }
        const auto solve = Continuum::AdvanceLinearElasticNewmark(*system, zero, state, SolveOptions());
        if (solve.HasValue() == false || solve->m_Status != RavenMath::MatrixFreeStatus::Converged)
        {
            Check(false, "F04: step solved");
            return;
        }
    }
    Check(maxError <= OperatorTolerance, "F04: mass, momentum, angular momentum and energy are kept");
    CheckSnapshot(model, state, origin);
    std::printf("F04: %zu steps, max relative error %.3e\n", stepCount, maxError);
}

struct FreeVibration
{
    bool m_IsValid = false;
    std::vector<double> m_Displacement;
    double m_MaxEnergyDrift = 0.0;
    double m_MaxMismatch = 0.0;
    double m_MaxResidual = 0.0;
};

// 静的たわみから荷重を外した自由振動です。isDiagnosed の場合だけ毎ステップの収支を調べます。
FreeVibration RunFreeVibration(const CantileverCube& cube, double timeStep, std::size_t stepCount, bool isDiagnosed)
{
    FreeVibration run;
    const auto system = Continuum::PrepareLinearElasticNewmark(*cube.m_Stiffness, cube.m_NodeMass, cube.m_Conditions, timeStep);
    if (system.HasValue() == false)
    {
        return run;
    }
    const std::vector<double> zero(cube.m_StaticLoad.size(), 0.0);
    const auto initial = Continuum::InitializeLinearElasticDynamics(*cube.m_Stiffness, *system, zero, cube.m_StaticDisplacement, zero);
    if (initial.HasValue() == false)
    {
        return run;
    }
    const Continuum::LinearElasticDynamicsModel model{*cube.m_Stiffness, cube.m_Mesh.m_Points, *system};
    ContinuumState state = *initial;
    const auto first = Continuum::ComputeLinearElasticStateQuantities(model, state, {});
    if (first.HasValue() == false)
    {
        return run;
    }
    const double initialEnergy = first->m_KineticEnergy + first->m_ElasticEnergy;
    for (std::size_t step = 0; step < stepCount; ++step)
    {
        const ContinuumState before = isDiagnosed ? state : ContinuumState{};
        const auto solve = Continuum::AdvanceLinearElasticNewmark(*system, zero, state, SolveOptions());
        if (solve.HasValue() == false || solve->m_Status != RavenMath::MatrixFreeStatus::Converged)
        {
            return run;
        }
        if (isDiagnosed == false)
        {
            continue;
        }
        const auto diagnostics = Continuum::DiagnoseLinearElasticStep(model, zero, before, zero, state, *solve, {});
        if (diagnostics.HasValue() == false || diagnostics->m_Accounting.has_value() == false)
        {
            return run;
        }
        const Continuum::LinearElasticStateQuantities& after = diagnostics->m_Accounting->m_After;
        run.m_MaxEnergyDrift = std::max(run.m_MaxEnergyDrift, std::abs(after.m_KineticEnergy + after.m_ElasticEnergy - initialEnergy) / initialEnergy);
        run.m_MaxMismatch = std::max(run.m_MaxMismatch, std::abs(diagnostics->m_Accounting->m_EnergyMismatch) / initialEnergy);
        run.m_MaxResidual = std::max(run.m_MaxResidual, diagnostics->m_Residual.m_Max / diagnostics->m_Residual.m_ForceScale);
    }
    run.m_Displacement = state.m_Displacement;
    run.m_IsValid = true;
    return run;
}

// F05: 自由振動のエネルギーと、時間刻みを半分にしたときの誤差の比。
void TestF05FreeVibration(const CantileverCube& cube)
{
    for (const std::size_t stepCount : {std::size_t{100}, std::size_t{1000}})
    {
        const FreeVibration run = RunFreeVibration(cube, 0.05, stepCount, true);
        Check(run.m_IsValid, "F05: solved steps=" + std::to_string(stepCount));
        Check(run.m_MaxEnergyDrift <= DynamicTolerance, "F05: energy is kept steps=" + std::to_string(stepCount));
        Check(run.m_MaxMismatch <= DynamicTolerance, "F05: step energy balance steps=" + std::to_string(stepCount));
        Check(run.m_MaxResidual <= DynamicTolerance, "F05: equation of motion holds steps=" + std::to_string(stepCount));
        std::printf("F05: %zu steps, max relative energy drift %.3e, max step mismatch %.3e, max relative free residual %.3e\n", stepCount,
                    run.m_MaxEnergyDrift, run.m_MaxMismatch, run.m_MaxResidual);
    }
    constexpr double endTime = 2.0;
    constexpr std::size_t referenceSteps = 5120;
    const FreeVibration reference = RunFreeVibration(cube, endTime / static_cast<double>(referenceSteps), referenceSteps, false);
    Check(reference.m_IsValid, "F05: reference solved");
    if (reference.m_IsValid == false)
    {
        return;
    }
    double previousError = 0.0;
    for (const std::size_t stepCount : {std::size_t{40}, std::size_t{80}, std::size_t{160}, std::size_t{320}})
    {
        const FreeVibration run = RunFreeVibration(cube, endTime / static_cast<double>(stepCount), stepCount, false);
        Check(run.m_IsValid, "F05: convergence solved steps=" + std::to_string(stepCount));
        if (run.m_IsValid == false)
        {
            return;
        }
        double sum = 0.0;
        for (std::size_t dof = 0; dof < run.m_Displacement.size(); ++dof)
        {
            const double difference = run.m_Displacement[dof] - reference.m_Displacement[dof];
            sum += cube.m_NodeMass[dof / 3] * difference * difference;
        }
        const double error = std::sqrt(sum);
        if (previousError > 0.0)
        {
            Check(previousError / error >= ConvergenceRatioThreshold, "F05: error ratio steps=" + std::to_string(stepCount));
            std::printf("F05: steps %zu, error %.6e, ratio %.4f\n", stepCount, error, previousError / error);
        }
        previousError = error;
    }
}

// F06: 時間変化する荷重と固定境界。力積・角力積・仕事の収支を毎ステップと累積で確かめます。
void TestF06TimeVaryingLoad(const CantileverCube& cube, double prescribedStretch)
{
    constexpr double timeStep = 0.05;
    constexpr std::size_t stepCount = 200;
    const std::string suffix = prescribedStretch == 0.0 ? " (fixed)" : " (fixed + stretched)";
    std::vector<Continuum::DirichletCondition> conditions = cube.m_Conditions;
    if (prescribedStretch != 0.0)
    {
        for (std::uint32_t node = 0; node < cube.m_Mesh.m_Points.size(); ++node)
        {
            if (cube.m_Mesh.m_Points[node].x >= 1.0 - 1e-12)
            {
                conditions.push_back({node, 0, prescribedStretch});
            }
        }
    }
    const auto system = Continuum::PrepareLinearElasticNewmark(*cube.m_Stiffness, cube.m_NodeMass, conditions, timeStep);
    Check(system.HasValue(), "F06: system" + suffix);
    if (system.HasValue() == false)
    {
        return;
    }
    // 向きと位置で変わる荷重にして、力とモーメントの全成分が 0 でないようにします。
    const auto makeLoad = [&](double time)
    {
        std::vector<double> load(cube.m_StaticLoad.size(), 0.0);
        for (std::size_t node = 0; node < cube.m_Mesh.m_Points.size(); ++node)
        {
            const MathDVec3& point = cube.m_Mesh.m_Points[node];
            load[3 * node] = 0.5 * cube.m_NodeMass[node] * std::cos(1.3 * time) * (1.0 + point.y);
            load[3 * node + 1] = 0.3 * cube.m_NodeMass[node] * std::sin(2.1 * time) * (1.0 + point.z);
            load[3 * node + 2] = -cube.m_NodeMass[node] * std::sin(0.7 * time + 0.2) * (1.0 + point.x);
        }
        return load;
    };
    const std::vector<double> zero(cube.m_StaticLoad.size(), 0.0);
    std::vector<double> loadBefore = makeLoad(0.0);
    const auto initial = Continuum::InitializeLinearElasticDynamics(*cube.m_Stiffness, *system, loadBefore, zero, zero);
    Check(initial.HasValue(), "F06: initial" + suffix);
    if (initial.HasValue() == false)
    {
        return;
    }
    const MathDVec3 origin{-0.4, 0.2, 0.1};
    const Continuum::LinearElasticDynamicsModel model{*cube.m_Stiffness, cube.m_Mesh.m_Points, *system};
    ContinuumState state = *initial;
    std::optional<Continuum::LinearElasticStateQuantities> first;
    MathDVec3 impulse{};
    MathDVec3 angularImpulse{};
    double impulseScale = 0.0;
    double angularImpulseScale = 0.0;
    double work = 0.0;
    double workScale = 0.0;
    double independentWork = 0.0;
    double maxMomentumMismatch = 0.0;
    double maxAngularMismatch = 0.0;
    double maxEnergyMismatch = 0.0;
    double maxConstraintWork = 0.0;
    double maxReaction = 0.0;
    double maxConstraintImpulse = 0.0;
    double maxAngularDefinitionDifference = 0.0;
    Continuum::LinearElasticStateQuantities last;
    for (std::size_t step = 1; step <= stepCount; ++step)
    {
        const std::vector<double> loadAfter = makeLoad(timeStep * static_cast<double>(step));
        const ContinuumState before = state;
        const auto solve = Continuum::AdvanceLinearElasticNewmark(*system, loadAfter, state, SolveOptions());
        if (solve.HasValue() == false)
        {
            Check(false, "F06: step" + suffix);
            return;
        }
        const auto diagnostics = Continuum::DiagnoseLinearElasticStep(model, loadBefore, before, loadAfter, state, *solve, origin);
        if (diagnostics.HasValue() == false || diagnostics->m_Accounting.has_value() == false)
        {
            Check(false, "F06: step evaluated" + suffix);
            return;
        }
        const Continuum::LinearElasticStepAccounting& accounting = *diagnostics->m_Accounting;
        if (first.has_value() == false)
        {
            first = accounting.m_Before;
        }
        last = accounting.m_After;
        const double momentumScale = Length(accounting.m_ExternalImpulse) + Length(accounting.m_ConstraintImpulse);
        const double angularScale = Length(accounting.m_ExternalAngularImpulse) + Length(accounting.m_ConstraintAngularImpulse);
        const double energyScale = accounting.m_After.m_KineticEnergy + accounting.m_After.m_ElasticEnergy + std::abs(accounting.m_ExternalWork);
        maxMomentumMismatch = std::max(maxMomentumMismatch, Length(accounting.m_MomentumMismatch) / momentumScale);
        maxAngularMismatch = std::max(maxAngularMismatch, Length(accounting.m_RestAngularMomentumMismatch) / angularScale);
        maxEnergyMismatch = std::max(maxEnergyMismatch, std::abs(accounting.m_EnergyMismatch) / energyScale);
        maxConstraintWork = std::max(maxConstraintWork, std::abs(accounting.m_ConstraintWork));
        maxReaction = std::max(maxReaction, MaxAbs(diagnostics->m_Reaction));
        maxConstraintImpulse = std::max(maxConstraintImpulse, Length(accounting.m_ConstraintImpulse));
        maxAngularDefinitionDifference = std::max(maxAngularDefinitionDifference, Length(last.m_DeformedAngularMomentum - last.m_RestAngularMomentum));
        impulse = impulse + accounting.m_ExternalImpulse + accounting.m_ConstraintImpulse;
        angularImpulse = angularImpulse + accounting.m_ExternalAngularImpulse + accounting.m_ConstraintAngularImpulse;
        impulseScale += momentumScale;
        angularImpulseScale += angularScale;
        work += accounting.m_ExternalWork;
        workScale += std::abs(accounting.m_ExternalWork);
        for (std::size_t dof = 0; dof < loadAfter.size(); ++dof)
        {
            independentWork += 0.5 * (loadBefore[dof] + loadAfter[dof]) * (state.m_Displacement[dof] - before.m_Displacement[dof]);
        }
        loadBefore = loadAfter;
    }
    const double momentumError = Length(last.m_LinearMomentum - first->m_LinearMomentum - impulse) / impulseScale;
    const double angularError = Length(last.m_RestAngularMomentum - first->m_RestAngularMomentum - angularImpulse) / angularImpulseScale;
    const double energyError =
        std::abs(last.m_KineticEnergy + last.m_ElasticEnergy - first->m_KineticEnergy - first->m_ElasticEnergy - work) / workScale;
    Check(maxMomentumMismatch <= DynamicTolerance && momentumError <= DynamicTolerance, "F06: impulse balance" + suffix);
    Check(maxAngularMismatch <= DynamicTolerance && angularError <= DynamicTolerance, "F06: angular impulse balance" + suffix);
    Check(maxEnergyMismatch <= DynamicTolerance && energyError <= DynamicTolerance, "F06: work balance" + suffix);
    Check(std::abs(independentWork - work) <= DynamicTolerance * workScale, "F06: external work == independent sum" + suffix);
    Check(maxConstraintWork == 0.0, "F06: fixed points do no work" + suffix);
    Check(maxReaction > 1e-3 && maxConstraintImpulse > 1e-3, "F06: fixed points have reaction" + suffix);
    Check(maxAngularDefinitionDifference > DynamicTolerance, "F06: angular momentum definitions differ under deformation" + suffix);
    CheckSnapshot(model, state, origin);
    std::printf("F06%s: %zu steps, max step mismatch | impulse %.3e, angular %.3e, work %.3e; cumulative | %.3e, %.3e, %.3e; max reaction %.3e N, "
                "constraint work %.1e J, max |L(X+u) - L(X)| %.3e\n",
                suffix.c_str(), stepCount, maxMomentumMismatch, maxAngularMismatch, maxEnergyMismatch, momentumError, angularError, energyError, maxReaction,
                maxConstraintWork, maxAngularDefinitionDifference);
}

// F07: 入力の誤りは失敗、反復不足は NotConverged として区別します。
void TestF07InvalidAndUnconverged(const CantileverCube& cube)
{
    using Status = Continuum::ContinuumStatus;
    using Evaluation = Continuum::ContinuumEvaluation;
    const double notANumber = std::numeric_limits<double>::quiet_NaN();
    const std::vector<MathDVec3> points{{0.0, 0.0, 0.0}, {1.0, 0.0, 0.0}, {0.0, 1.0, 0.0}, {0.0, 0.0, 1.0}};
    std::vector<MathDVec3> flat = points;
    flat[3] = {0.5, 0.5, 0.0};
    std::vector<MathDVec3> broken = points;
    broken[2].y = notANumber;
    const std::vector<ContinuumTetCell> cells{{0, 1, 2, 3}};
    const std::vector<ContinuumTetCell> reversed{{0, 2, 1, 3}};
    const std::vector<ContinuumTetCell> outside{{0, 1, 2, 4}};
    Check(HasError(Continuum::ComputeContinuumMass(points, reversed, 1.0), Status::InvertedElement), "F07: negative volume");
    Check(HasError(Continuum::ComputeContinuumMass(flat, cells, 1.0), Status::DegenerateElement), "F07: zero volume");
    Check(HasError(Continuum::ComputeContinuumMass(points, outside, 1.0), Status::IndexOutOfRange), "F07: node out of range");
    Check(HasError(Continuum::ComputeContinuumMass(broken, cells, 1.0), Status::NonFiniteInput), "F07: NaN position");
    Check(HasError(Continuum::ComputeContinuumMass(points, cells, 0.0), Status::InvalidArgument), "F07: zero density");
    Check(HasError(Continuum::ComputeContinuumMass(points, {}, 1.0), Status::EmptyInput), "F07: no cells");

    const auto solved = Continuum::SolveLinearElasticStatic(*cube.m_Stiffness, cube.m_Mesh.m_Cells, cube.m_StaticLoad, cube.m_Conditions, SolveOptions());
    const auto limited = Continuum::SolveLinearElasticStatic(*cube.m_Stiffness, cube.m_Mesh.m_Cells, cube.m_StaticLoad, cube.m_Conditions, SolveOptions(3));
    Check(solved.HasValue() && limited.HasValue(), "F07: static results");
    if (solved.HasValue() == false || limited.HasValue() == false)
    {
        return;
    }
    const auto diagnose = [&](const std::vector<double>& load, const std::vector<Continuum::DirichletCondition>& conditions,
                              const Continuum::LinearElasticStaticResult& result)
    {
        return Continuum::DiagnoseLinearElasticStatic(*cube.m_Stiffness, cube.m_Mesh.m_Points, load, conditions, result, {});
    };
    std::vector<Continuum::DirichletCondition> duplicated = cube.m_Conditions;
    duplicated.push_back(cube.m_Conditions.front());
    std::vector<Continuum::DirichletCondition> wrongNode = cube.m_Conditions;
    wrongNode.front().m_Node = static_cast<std::uint32_t>(cube.m_Mesh.m_Points.size());
    std::vector<double> brokenLoad = cube.m_StaticLoad;
    brokenLoad[5] = notANumber;
    Continuum::LinearElasticStaticResult invalidSolve = *solved;
    invalidSolve.m_Solve.m_Status = RavenMath::MatrixFreeStatus::InvalidInput;
    Check(HasError(diagnose(cube.m_StaticLoad, duplicated, *solved), Status::InvalidArgument), "F07: duplicate constraint");
    Check(HasError(diagnose(cube.m_StaticLoad, wrongNode, *solved), Status::IndexOutOfRange), "F07: constraint node out of range");
    Check(HasError(diagnose(brokenLoad, cube.m_Conditions, *solved), Status::NonFiniteInput), "F07: NaN load");
    Check(HasError(diagnose({1.0}, cube.m_Conditions, *solved), Status::InvalidArgument), "F07: load length");
    Check(HasError(diagnose(cube.m_StaticLoad, cube.m_Conditions, invalidSolve), Status::InvalidArgument), "F07: solver input error is not unconverged");
    const auto unconverged = diagnose(cube.m_StaticLoad, cube.m_Conditions, *limited);
    Check(unconverged.HasValue() && unconverged->m_Evaluation == Evaluation::NotConverged && unconverged->m_Balance.has_value() == false,
          "F07: static iteration limit is not evaluated");
    if (unconverged.HasValue())
    {
        Check(unconverged->m_Solve.m_Status == RavenMath::MatrixFreeStatus::IterationLimit && unconverged->m_Residual.m_Max > 0.0,
              "F07: status and residual are reported together");
        std::printf("F07: static with 3 iterations, PCG relative residual %.3e, free residual max %.3e N\n", unconverged->m_Solve.m_RelativeResidual,
                    unconverged->m_Residual.m_Max);
    }

    const auto system = Continuum::PrepareLinearElasticNewmark(*cube.m_Stiffness, cube.m_NodeMass, cube.m_Conditions, 0.05);
    const std::vector<double> zero(cube.m_StaticLoad.size(), 0.0);
    if (system.HasValue() == false)
    {
        Check(false, "F07: system");
        return;
    }
    const auto initial = Continuum::InitializeLinearElasticDynamics(*cube.m_Stiffness, *system, zero, cube.m_StaticDisplacement, zero);
    if (initial.HasValue() == false)
    {
        Check(false, "F07: initial");
        return;
    }
    ContinuumState state = *initial;
    const auto solve = Continuum::AdvanceLinearElasticNewmark(*system, zero, state, SolveOptions(1));
    Check(solve.HasValue(), "F07: limited step");
    if (solve.HasValue() == false)
    {
        return;
    }
    const Continuum::LinearElasticDynamicsModel model{*cube.m_Stiffness, cube.m_Mesh.m_Points, *system};
    const auto step = Continuum::DiagnoseLinearElasticStep(model, zero, *initial, zero, state, *solve, {});
    Check(step.HasValue() && step->m_Evaluation == Evaluation::NotConverged && step->m_Accounting.has_value() == false && step->m_Residual.m_Max > 0.0,
          "F07: dynamic iteration limit is not evaluated");
    ContinuumState brokenState = *initial;
    brokenState.m_Velocity[7] = notANumber;
    Check(HasError(Continuum::ComputeLinearElasticStateQuantities(model, brokenState, {}), Status::NonFiniteInput), "F07: NaN velocity");
    Continuum::LinearElasticNewmarkSystem unevenMass = *system;
    unevenMass.m_Mass[1] *= 2.0;
    const Continuum::LinearElasticDynamicsModel unevenModel{*cube.m_Stiffness, cube.m_Mesh.m_Points, unevenMass};
    Check(HasError(Continuum::ComputeLinearElasticStateQuantities(unevenModel, *initial, {}), Status::InvalidArgument), "F07: mass differs between axes");
}

// F08: 有限変形の既知のエネルギーと応力、J ≤ 0 の拒否、静的解の診断。
void TestF08Hyperelastic()
{
    const TetMeshData mesh = MakeBox(2, 2, 2, 0.5);
    const Continuum::NeoHookeanMaterial material = MakeNeoHookean(1000.0, 0.3);
    const std::size_t dofCount = 3 * mesh.m_Points.size();
    const std::vector<double> zero(dofCount, 0.0);
    const auto rest = Continuum::ComputeHyperelasticStateQuantities(mesh.m_Points, mesh.m_Cells, material, zero);
    Check(rest.HasValue() && std::abs(rest->m_StrainEnergy) <= AnalyticTolerance && MaxAbs(rest->m_InternalForce) <= AnalyticTolerance
              && IsNear(rest->m_MinimumJ, 1.0, AnalyticTolerance),
          "F08: F = I has no energy and force");

    const std::array<double, 3> stretch{1.2, 0.9, 1.1};
    const auto stretched = [&](const std::array<double, 3>& scale)
    {
        std::vector<double> displacement;
        for (const MathDVec3& point : mesh.m_Points)
        {
            displacement.insert(displacement.end(), {(scale[0] - 1.0) * point.x, (scale[1] - 1.0) * point.y, (scale[2] - 1.0) * point.z});
        }
        return displacement;
    };
    const double determinant = stretch[0] * stretch[1] * stretch[2];
    const double logarithm = std::log(determinant);
    const double invariant = stretch[0] * stretch[0] + stretch[1] * stretch[1] + stretch[2] * stretch[2];
    const double energy = 0.5 * material.m_Mu * (invariant - 3.0) - material.m_Mu * logarithm + 0.5 * material.m_Lambda * logarithm * logarithm;
    const auto state = Continuum::ComputeHyperelasticStateQuantities(mesh.m_Points, mesh.m_Cells, material, stretched(stretch));
    Check(state.HasValue(), "F08: stretch accepted");
    if (state.HasValue() == false)
    {
        return;
    }
    // 単位立方体なので、全エネルギーはエネルギー密度と、面 x_i = 1 の内力の合計は応力 P_ii と等しくなります。
    Check(IsNear(state->m_StrainEnergy, energy, AnalyticTolerance), "F08: strain energy");
    Check(IsNear(state->m_MinimumJ, determinant, AnalyticTolerance), "F08: minimum J");
    double maxStressError = 0.0;
    for (std::size_t axis = 0; axis < 3; ++axis)
    {
        const double stress = material.m_Mu * (stretch[axis] - 1.0 / stretch[axis]) + material.m_Lambda * logarithm / stretch[axis];
        double force = 0.0;
        for (std::size_t node = 0; node < mesh.m_Points.size(); ++node)
        {
            const std::array<double, 3> position{mesh.m_Points[node].x, mesh.m_Points[node].y, mesh.m_Points[node].z};
            if (position[axis] >= 1.0 - 1e-12)
            {
                force += state->m_InternalForce[3 * node + axis];
            }
        }
        Check(IsNear(force, stress, AnalyticTolerance), "F08: stress axis=" + std::to_string(axis));
        maxStressError = std::max(maxStressError, RelativeError(force, stress));
    }
    std::printf("F08: relative error | energy %.3e, stress %.3e; min J %.17g\n", RelativeError(state->m_StrainEnergy, energy), maxStressError, state->m_MinimumJ);
    // セルごとに J が違う変形です。変形後と静止時の体積の比から、最小値とそのセルを独立に求めます。
    std::vector<double> uneven = stretched(stretch);
    uneven[3 * 13] += 0.1;
    double minimumJ = std::numeric_limits<double>::infinity();
    std::size_t minimumCell = 0;
    for (std::size_t i = 0; i < mesh.m_Cells.size(); ++i)
    {
        std::array<MathDVec3, 4> before{};
        std::array<MathDVec3, 4> after{};
        for (std::size_t corner = 0; corner < 4; ++corner)
        {
            const std::size_t node = mesh.m_Cells[i][corner];
            before[corner] = mesh.m_Points[node];
            after[corner] = before[corner] + MathDVec3{uneven[3 * node], uneven[3 * node + 1], uneven[3 * node + 2]};
        }
        const double ratio = SignedVolume6(after[0], after[1], after[2], after[3]) / SignedVolume6(before[0], before[1], before[2], before[3]);
        if (ratio < minimumJ * (1.0 - AnalyticTolerance))
        {
            minimumJ = ratio;
            minimumCell = i;
        }
    }
    const auto unevenState = Continuum::ComputeHyperelasticStateQuantities(mesh.m_Points, mesh.m_Cells, material, uneven);
    Check(minimumJ < determinant - 0.01 && minimumCell != 0, "F08: precondition: uneven J");
    Check(unevenState.HasValue() && IsNear(unevenState->m_MinimumJ, minimumJ, AnalyticTolerance), "F08: minimum J over cells");
    if (unevenState.HasValue())
    {
        const std::array<double, 12> cellDisplacement = GatherElementDisplacement(uneven, mesh.m_Cells[unevenState->m_MinimumJCell]);
        const ContinuumTetCell& cell = mesh.m_Cells[unevenState->m_MinimumJCell];
        const auto element = Continuum::BuildLinearTetElement({mesh.m_Points[cell[0]], mesh.m_Points[cell[1]], mesh.m_Points[cell[2]], mesh.m_Points[cell[3]]});
        // 最小値が同じセルが複数あると丸めで番号が変わるため、番号ではなく、そのセルの J が最小値であることを確かめます。
        Check(element.HasValue() && IsNear(Continuum::ComputeElementDeformationGradient(*element, cellDisplacement).Determinant(), minimumJ, AnalyticTolerance),
              "F08: minimum J cell");
    }
    Check(HasError(Continuum::ComputeHyperelasticStateQuantities(mesh.m_Points, mesh.m_Cells, material, stretched({-0.5, 1.0, 1.0})),
                   Continuum::ContinuumStatus::InvertedElement),
          "F08: J < 0 rejected");
    Check(HasError(Continuum::ComputeHyperelasticStateQuantities(mesh.m_Points, mesh.m_Cells, material, stretched({0.0, 1.0, 1.0})),
                   Continuum::ContinuumStatus::InvertedElement),
          "F08: J = 0 rejected");

    const std::vector<MathDVec3> bodyForces(mesh.m_Cells.size(), MathDVec3{20.0, -30.0, -100.0});
    const auto load = Continuum::AssembleBodyForceLoad(mesh.m_Points, mesh.m_Cells, bodyForces);
    if (load.HasValue() == false)
    {
        Check(false, "F08: load");
        return;
    }
    const auto conditions = FixPlane(mesh, &MathDVec3::x);
    const double loadScale = Length({20.0, -30.0, -100.0});
    Continuum::HyperelasticStaticOptions options;
    options.m_LoadSteps = 4;
    options.m_TrustRegion.m_Base.m_Tolerance = 1e-10 * loadScale;
    options.m_TrustRegion.m_Base.m_MaxIterations = 200;
    const auto solved = Continuum::SolveHyperelasticStatic(mesh.m_Points, mesh.m_Cells, material, *load, conditions, options);
    Check(solved.HasValue(), "F08: static solved");
    if (solved.HasValue())
    {
        const MathDVec3 origin{0.1, 0.4, -0.3};
        const auto diagnostics =
            Continuum::DiagnoseHyperelasticStatic(mesh.m_Points, mesh.m_Cells, material, *load, conditions, options.m_LoadSteps, *solved, origin);
        Check(diagnostics.HasValue() && diagnostics->m_Evaluation == Continuum::ContinuumEvaluation::Evaluated && diagnostics->m_Balance.has_value()
                  && diagnostics->m_State.has_value(),
              "F08: static evaluated");
        if (diagnostics.HasValue() && diagnostics->m_Balance.has_value() && diagnostics->m_State.has_value())
        {
            const Continuum::ContinuumForceBalance& balance = *diagnostics->m_Balance;
            Check(diagnostics->m_Residual.m_Norm <= StaticTolerance * loadScale, "F08: internal - external residual");
            Check(Length(balance.m_ForceSum) <= StaticTolerance * loadScale, "F08: force balance");
            Check(Length(balance.m_MomentSum) <= StaticTolerance * Length(balance.m_ExternalMoment), "F08: moment balance at deformed positions");
            Check(balance.m_ReactionMismatch <= AnalyticTolerance * diagnostics->m_Residual.m_ForceScale, "F08: solver reaction == recomputed reaction");
            Check(diagnostics->m_State->m_StrainEnergy > 0.0 && diagnostics->m_State->m_MinimumJ > 0.0, "F08: strain energy and J are positive");
            std::printf("F08: static residual norm %.3e N, |force sum| %.3e N, |moment sum| %.3e N m, strain energy %.6e J, min J %.6f\n",
                        diagnostics->m_Residual.m_Norm, Length(balance.m_ForceSum), Length(balance.m_MomentSum), diagnostics->m_State->m_StrainEnergy,
                        diagnostics->m_State->m_MinimumJ);
        }
    }
    options.m_TrustRegion.m_Base.m_MaxIterations = 1;
    options.m_MaxNewtonCorrections = 0;
    const auto limited = Continuum::SolveHyperelasticStatic(mesh.m_Points, mesh.m_Cells, material, *load, conditions, options);
    Check(limited.HasValue(), "F08: limited result");
    if (limited.HasValue())
    {
        const auto diagnostics =
            Continuum::DiagnoseHyperelasticStatic(mesh.m_Points, mesh.m_Cells, material, *load, conditions, options.m_LoadSteps, *limited, {});
        Check(diagnostics.HasValue() && diagnostics->m_Evaluation == Continuum::ContinuumEvaluation::NotConverged
                  && diagnostics->m_Balance.has_value() == false && diagnostics->m_State.has_value() == false,
              "F08: iteration limit is not evaluated");
        if (diagnostics.HasValue())
        {
            // 途中の増分の荷重で残差を測れば、ソルバーが返した勾配のノルムと一致します。
            Check(diagnostics->m_SolvedSteps == 1 && diagnostics->m_LoadFraction == 0.25, "F08: stopped at the first load step");
            Check(std::abs(diagnostics->m_Residual.m_Norm - diagnostics->m_SolverGradientNorm) <= AnalyticTolerance * loadScale,
                  "F08: residual uses the load of the last step");
        }
    }
}

// F09: 組立済みと組立なしの剛性作用。平均節点圧力の剛性は対象外で、同じ作用にはなりません。
void TestF09StiffnessAction()
{
    std::mt19937 random(20261227);
    std::uniform_real_distribution<double> distribution(-1.0, 1.0);
    double maxDifference = 0.0;
    for (const double poissonRatio : {0.0, 0.3, 0.49})
    {
        const TetMeshData mesh = MakeBox(5, 3, 4, 0.2);
        const auto material = MakeMaterial(2.0e5, poissonRatio);
        const auto stiffness = Continuum::AssembleLinearElasticStiffness(mesh.m_Points, mesh.m_Cells, material);
        const auto averaged = Continuum::AssembleAveragedNodalPressureStiffness(mesh.m_Points, mesh.m_Cells, material);
        const auto matrixFree = Continuum::LinearElasticStiffnessOperator::Build(mesh.m_Points, mesh.m_Cells, material);
        if (stiffness.HasValue() == false || averaged.HasValue() == false || matrixFree.HasValue() == false)
        {
            Check(false, "F09: precondition");
            return;
        }
        std::vector<double> displacement(3 * mesh.m_Points.size());
        for (double& value : displacement)
        {
            value = distribution(random);
        }
        const auto standard = Continuum::CompareStiffnessAction(*stiffness, *matrixFree, displacement);
        Check(standard.HasValue() && standard->m_MaxDifference <= OperatorTolerance * standard->m_Scale, "F09: CSR == matrix-free");
        if (standard.HasValue())
        {
            maxDifference = std::max(maxDifference, standard->m_MaxDifference / standard->m_Scale);
        }
        const auto different = Continuum::CompareStiffnessAction(*averaged, *matrixFree, displacement);
        if (poissonRatio == 0.49)
        {
            Check(different.HasValue() && different->m_MaxDifference > 1e-3 * different->m_Scale, "F09: averaged nodal pressure is out of scope");
        }
        displacement.pop_back();
        Check(HasError(Continuum::CompareStiffnessAction(*stiffness, *matrixFree, displacement), Continuum::ContinuumStatus::InvalidArgument), "F09: length");
    }
    std::printf("F09: max relative difference CSR vs matrix-free %.3e\n", maxDifference);
}
}

int main()
{
    ContinuumTest::TestF01UnitTetrahedronMass();
    ContinuumTest::TestF02SelfWeight();
    ContinuumTest::TestF03KnownEnergy();
    const ContinuumTest::CantileverCube cube = ContinuumTest::MakeCantileverCube();
    ContinuumTest::Check(cube.m_IsValid, "precondition: cantilever cube");
    if (cube.m_IsValid)
    {
        ContinuumTest::TestF04RigidTranslation(cube);
        ContinuumTest::TestF05FreeVibration(cube);
        ContinuumTest::TestF06TimeVaryingLoad(cube, 0.0);
        ContinuumTest::TestF06TimeVaryingLoad(cube, 0.01);
        ContinuumTest::TestF07InvalidAndUnconverged(cube);
    }
    ContinuumTest::TestF08Hyperelastic();
    ContinuumTest::TestF09StiffnessAction();
    if (ContinuumTest::g_FailureCount != 0)
    {
        std::printf("Continuum conservation tests: %d failure(s)\n", ContinuumTest::g_FailureCount);
        return 1;
    }
    std::printf("Continuum conservation tests: all passed\n");
    return 0;
}
