#include "Raven/Physics/Continuum/ContinuumConservation.h"

#include "Raven/Math/MathNumeric.h"
#include "Raven/Physics/Continuum/HyperelasticTetElement.h"
#include "Raven/Physics/Continuum/LinearTetElement.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <utility>

namespace Raven::ph::continuum
{
namespace
{
using MathDVec3 = math::DVec3;
using MathSparseMatrix = math::SparseMatrix<double>;
using Quantity = conservation::ConservedQuantity;
using Term = conservation::EnergyTerm;
using Validity = conservation::ConservationValidity;

constexpr std::size_t AxisCount = 3;
constexpr std::size_t CornerCount = 4;
// 節点ごとの寄与（質量、運動量、角運動量、運動エネルギー）の数です。
constexpr std::size_t NodeContributionCount = 4;
constexpr std::uint64_t LumpedMassDefinition = 1;
constexpr std::uint64_t DeformedAngularMomentumDefinition = 2;

bool IsFinite(const MathDVec3& value)
{
    return std::isfinite(value.x) && std::isfinite(value.y) && std::isfinite(value.z);
}

double Sum(const std::vector<double>& values)
{
    return math::NeumaierSum<double>(values);
}

MathDVec3 NodeVector(std::span<const double> values, std::size_t node)
{
    return {values[AxisCount * node], values[AxisCount * node + 1], values[AxisCount * node + 2]};
}

conservation::ConservationVector3 ToConservationVector(const MathDVec3& value)
{
    return {value.x, value.y, value.z};
}

// 大きな反力同士の相殺が診断の誤差にならないよう、成分ごとに補償和で足します。
class VectorSum
{
public:
    explicit VectorSum(std::size_t count)
    {
        m_X.reserve(count);
        m_Y.reserve(count);
        m_Z.reserve(count);
    }

    void Add(const MathDVec3& value)
    {
        m_X.push_back(value.x);
        m_Y.push_back(value.y);
        m_Z.push_back(value.z);
    }

    MathDVec3 Get() const
    {
        return {Sum(m_X), Sum(m_Y), Sum(m_Z)};
    }

private:
    std::vector<double> m_X;
    std::vector<double> m_Y;
    std::vector<double> m_Z;
};

struct ForceMoment
{
    MathDVec3 m_Force{};
    MathDVec3 m_Moment{};
};

ForceMoment SumForceAndMoment(std::span<const MathDVec3> positions, std::span<const double> forces, const MathDVec3& origin)
{
    VectorSum force(positions.size());
    VectorSum moment(positions.size());
    for (std::size_t node = 0; node < positions.size(); ++node)
    {
        const MathDVec3 value = NodeVector(forces, node);
        force.Add(value);
        moment.Add(MathDVec3::Cross(positions[node] - origin, value));
    }
    return {force.Get(), moment.Get()};
}

double DotProduct(std::span<const double> left, std::span<const double> right)
{
    std::vector<double> products(left.size());
    for (std::size_t i = 0; i < left.size(); ++i)
    {
        products[i] = left[i] * right[i];
    }
    return Sum(products);
}

std::optional<ContinuumFailure> CheckFinite(std::span<const double> values)
{
    for (std::size_t i = 0; i < values.size(); ++i)
    {
        if (std::isfinite(values[i]) == false)
        {
            return MakeContinuumError(ContinuumStatus::NonFiniteInput, i);
        }
    }
    return std::nullopt;
}

std::optional<ContinuumFailure> CheckPositions(std::span<const MathDVec3> positions, const MathDVec3& origin)
{
    if (positions.empty())
    {
        return MakeContinuumError(ContinuumStatus::EmptyInput);
    }
    for (std::size_t node = 0; node < positions.size(); ++node)
    {
        if (IsFinite(positions[node]) == false)
        {
            return MakeContinuumError(ContinuumStatus::NonFiniteInput, node);
        }
    }
    if (IsFinite(origin) == false)
    {
        return MakeContinuumError(ContinuumStatus::NonFiniteInput);
    }
    return std::nullopt;
}

bool IsStiffnessSize(const MathSparseMatrix& stiffness, std::size_t dofCount)
{
    return stiffness.GetSize() == dofCount && stiffness.GetColumnCount() == dofCount;
}

ContinuumResult<std::vector<bool>> BuildConstraintMask(std::span<const DirichletCondition> conditions, std::size_t nodeCount)
{
    std::vector<bool> isConstrained(AxisCount * nodeCount, false);
    for (std::size_t i = 0; i < conditions.size(); ++i)
    {
        const DirichletCondition& condition = conditions[i];
        if (condition.m_Node >= nodeCount || condition.m_Axis >= AxisCount)
        {
            return MakeContinuumError(ContinuumStatus::IndexOutOfRange, i);
        }
        if (std::isfinite(condition.m_Value) == false)
        {
            return MakeContinuumError(ContinuumStatus::NonFiniteInput, i);
        }
        const std::size_t dof = AxisCount * condition.m_Node + condition.m_Axis;
        if (isConstrained[dof])
        {
            return MakeContinuumError(ContinuumStatus::InvalidArgument, i);
        }
        isConstrained[dof] = true;
    }
    return isConstrained;
}

struct ResidualSplit
{
    ContinuumFreeResidual m_Free;
    // 拘束自由度の反力（3n）です。
    std::vector<double> m_Reaction;
};

// 「内力（慣性力を含む）− 外力」を、自由自由度の残差と拘束自由度の反力に分けます。両者を混ぜると、反力が残差として、
// または求解の誤差が反力として現れるためです。
// 動的な問題では、慣性力を含まない弾性力も渡します。荷重がないと弾性力と慣性力の和は残差と等しくなり、和だけでは力の大きさを測れません。
ResidualSplit SplitResidual(std::span<const double> internalForce, std::span<const double> load, const std::vector<bool>& isConstrained,
                            std::span<const double> elasticForce = {})
{
    ResidualSplit split;
    split.m_Reaction.assign(load.size(), 0.0);
    std::vector<double> squares;
    squares.reserve(load.size());
    for (std::size_t dof = 0; dof < load.size(); ++dof)
    {
        const double value = internalForce[dof] - load[dof];
        split.m_Free.m_ForceScale = std::max({split.m_Free.m_ForceScale, std::abs(internalForce[dof]), std::abs(load[dof])});
        if (elasticForce.empty() == false)
        {
            const double inertia = internalForce[dof] - elasticForce[dof];
            split.m_Free.m_ForceScale = std::max({split.m_Free.m_ForceScale, std::abs(elasticForce[dof]), std::abs(inertia)});
        }
        if (isConstrained[dof])
        {
            split.m_Reaction[dof] = value;
            continue;
        }
        split.m_Free.m_Max = std::max(split.m_Free.m_Max, std::abs(value));
        squares.push_back(value * value);
    }
    split.m_Free.m_Norm = std::sqrt(Sum(squares));
    return split;
}

ContinuumForceBalance MakeForceBalance(std::span<const MathDVec3> positions, std::span<const double> load, std::span<const double> reaction,
                                       std::span<const double> solverReaction, const MathDVec3& origin)
{
    ContinuumForceBalance balance;
    const ForceMoment external = SumForceAndMoment(positions, load, origin);
    const ForceMoment constraint = SumForceAndMoment(positions, reaction, origin);
    balance.m_ExternalForce = external.m_Force;
    balance.m_ExternalMoment = external.m_Moment;
    balance.m_ReactionForce = constraint.m_Force;
    balance.m_ReactionMoment = constraint.m_Moment;
    balance.m_ForceSum = external.m_Force + constraint.m_Force;
    balance.m_MomentSum = external.m_Moment + constraint.m_Moment;
    for (std::size_t dof = 0; dof < reaction.size(); ++dof)
    {
        balance.m_ReactionMismatch = std::max(balance.m_ReactionMismatch, std::abs(reaction[dof] - solverReaction[dof]));
    }
    return balance;
}

std::array<double, 12> GatherCell(std::span<const double> values, const TetCell& cell)
{
    std::array<double, 12> result{};
    for (std::size_t corner = 0; corner < CornerCount; ++corner)
    {
        for (std::size_t axis = 0; axis < AxisCount; ++axis)
        {
            result[AxisCount * corner + axis] = values[AxisCount * cell[corner] + axis];
        }
    }
    return result;
}

ContinuumResult<LinearTetElement> BuildCellElement(std::span<const MathDVec3> restPositions, const TetCell& cell, std::size_t cellIndex)
{
    std::array<MathDVec3, CornerCount> corners{};
    for (std::size_t corner = 0; corner < CornerCount; ++corner)
    {
        if (cell[corner] >= restPositions.size())
        {
            return MakeContinuumError(ContinuumStatus::IndexOutOfRange, cellIndex);
        }
        corners[corner] = restPositions[cell[corner]];
    }
    const auto element = BuildLinearTetElement(corners);
    if (element.HasValue() == false)
    {
        return MakeContinuumError(element.GetError().m_Status, cellIndex);
    }
    return *element;
}

std::optional<ContinuumFailure> CheckModel(const LinearElasticDynamicsModel& model, const MathDVec3& origin)
{
    if (const auto failure = CheckPositions(model.m_RestPositions, origin))
    {
        return failure;
    }
    const std::size_t dofCount = AxisCount * model.m_RestPositions.size();
    const LinearElasticNewmarkSystem& system = model.m_System;
    if (IsStiffnessSize(model.m_Stiffness, dofCount) == false || system.m_Mass.size() != dofCount
        || system.m_IsConstrained.size() != dofCount || std::isfinite(system.m_TimeStep) == false || system.m_TimeStep <= 0.0)
    {
        return MakeContinuumError(ContinuumStatus::InvalidArgument);
    }
    for (std::size_t node = 0; node < model.m_RestPositions.size(); ++node)
    {
        const MathDVec3 mass = NodeVector(system.m_Mass, node);
        // 3 軸の値が違うと節点の質量を 1 つに決められません。
        if (std::isfinite(mass.x) == false || mass.x <= 0.0 || mass.y != mass.x || mass.z != mass.x)
        {
            return MakeContinuumError(ContinuumStatus::InvalidArgument, node);
        }
    }
    return std::nullopt;
}

std::optional<ContinuumFailure> CheckState(const LinearElasticDynamicsState& state, std::size_t dofCount)
{
    if (state.m_Displacement.size() != dofCount || state.m_Velocity.size() != dofCount || state.m_Acceleration.size() != dofCount)
    {
        return MakeContinuumError(ContinuumStatus::InvalidArgument);
    }
    for (const std::vector<double>* pValues : {&state.m_Displacement, &state.m_Velocity, &state.m_Acceleration})
    {
        if (const auto failure = CheckFinite(*pValues))
        {
            return failure;
        }
    }
    return std::nullopt;
}

struct NodeQuantities
{
    double m_Mass = 0.0;
    MathDVec3 m_Momentum{};
    MathDVec3 m_RestAngularMomentum{};
    MathDVec3 m_DeformedAngularMomentum{};
    double m_KineticEnergy = 0.0;
};

NodeQuantities ComputeNodeQuantities(const LinearElasticDynamicsModel& model, const LinearElasticDynamicsState& state, std::size_t node,
                                     const MathDVec3& origin)
{
    NodeQuantities result;
    const MathDVec3 velocity = NodeVector(state.m_Velocity, node);
    const MathDVec3 arm = model.m_RestPositions[node] - origin;
    result.m_Mass = model.m_System.m_Mass[AxisCount * node];
    result.m_Momentum = velocity * result.m_Mass;
    result.m_RestAngularMomentum = MathDVec3::Cross(arm, result.m_Momentum);
    result.m_DeformedAngularMomentum = MathDVec3::Cross(arm + NodeVector(state.m_Displacement, node), result.m_Momentum);
    result.m_KineticEnergy = 0.5 * MathDVec3::Dot(velocity, result.m_Momentum);
    return result;
}

// 検査済みのモデルと状態から求めます。elasticForce は K u です。
LinearElasticStateQuantities SumStateQuantities(const LinearElasticDynamicsModel& model, const LinearElasticDynamicsState& state,
                                                std::span<const double> elasticForce, const MathDVec3& origin)
{
    const std::size_t nodeCount = model.m_RestPositions.size();
    std::vector<double> masses(nodeCount);
    std::vector<double> kineticEnergies(nodeCount);
    VectorSum momentum(nodeCount);
    VectorSum restAngularMomentum(nodeCount);
    VectorSum deformedAngularMomentum(nodeCount);
    for (std::size_t node = 0; node < nodeCount; ++node)
    {
        const NodeQuantities quantities = ComputeNodeQuantities(model, state, node, origin);
        masses[node] = quantities.m_Mass;
        kineticEnergies[node] = quantities.m_KineticEnergy;
        momentum.Add(quantities.m_Momentum);
        restAngularMomentum.Add(quantities.m_RestAngularMomentum);
        deformedAngularMomentum.Add(quantities.m_DeformedAngularMomentum);
    }
    LinearElasticStateQuantities result;
    result.m_TotalMass = Sum(masses);
    result.m_LinearMomentum = momentum.Get();
    result.m_RestAngularMomentum = restAngularMomentum.Get();
    result.m_DeformedAngularMomentum = deformedAngularMomentum.Get();
    result.m_KineticEnergy = Sum(kineticEnergies);
    result.m_ElasticEnergy = 0.5 * DotProduct(state.m_Displacement, elasticForce);
    return result;
}

bool AreFinite(const LinearElasticStateQuantities& quantities)
{
    return std::isfinite(quantities.m_TotalMass) && IsFinite(quantities.m_LinearMomentum) && IsFinite(quantities.m_RestAngularMomentum)
        && IsFinite(quantities.m_DeformedAngularMomentum) && std::isfinite(quantities.m_KineticEnergy)
        && std::isfinite(quantities.m_ElasticEnergy);
}

// 運動方程式の左辺 K u + M a です。
std::vector<double> AddInertia(const LinearElasticDynamicsModel& model, const LinearElasticDynamicsState& state, std::vector<double> elasticForce)
{
    for (std::size_t dof = 0; dof < elasticForce.size(); ++dof)
    {
        elasticForce[dof] += model.m_System.m_Mass[dof] * state.m_Acceleration[dof];
    }
    return elasticForce;
}

// 有効行列 K + 4/Δt² M と変位の積を、項ごとの絶対値で足した最大値です。
double ComputeRoundingScale(const LinearElasticDynamicsModel& model, std::span<const double> displacement)
{
    const auto offsets = model.m_Stiffness.GetRowOffsets();
    const auto columns = model.m_Stiffness.GetColumnIndices();
    const auto values = model.m_Stiffness.GetValues();
    const double timeStep = model.m_System.m_TimeStep;
    const double inertiaFactor = 4.0 / (timeStep * timeStep);
    double scale = 0.0;
    for (std::size_t dof = 0; dof < displacement.size(); ++dof)
    {
        double sum = inertiaFactor * model.m_System.m_Mass[dof] * std::abs(displacement[dof]);
        for (std::size_t entry = offsets[dof]; entry < offsets[dof + 1]; ++entry)
        {
            sum += std::abs(values[entry] * displacement[columns[entry]]);
        }
        scale = std::max(scale, sum);
    }
    return scale;
}
}

ContinuumResult<ContinuumEvaluation> EvaluateLinearSolve(const math::MatrixFreeResult<double>& solve)
{
    switch (solve.m_Status)
    {
    case math::MatrixFreeStatus::Converged:
        return ContinuumEvaluation::Evaluated;
    case math::MatrixFreeStatus::IterationLimit:
    case math::MatrixFreeStatus::Breakdown:
        return ContinuumEvaluation::NotConverged;
    case math::MatrixFreeStatus::InvalidInput:
        return MakeContinuumError(ContinuumStatus::InvalidArgument);
    case math::MatrixFreeStatus::OperatorFailure:
    case math::MatrixFreeStatus::PreconditionerFailure:
        return MakeContinuumError(ContinuumStatus::SolveFailed);
    }
    return MakeContinuumError(ContinuumStatus::InvalidArgument);
}

ContinuumResult<ContinuumMass> ComputeContinuumMass(std::span<const math::DVec3> restPositions, std::span<const TetCell> cells, double density)
{
    if (restPositions.empty() || cells.empty())
    {
        return MakeContinuumError(ContinuumStatus::EmptyInput);
    }
    if (std::isfinite(density) == false || density <= 0.0)
    {
        return MakeContinuumError(ContinuumStatus::InvalidArgument);
    }
    ContinuumMass result;
    result.m_NodeMass.assign(restPositions.size(), 0.0);
    std::vector<double> volumes(cells.size());
    std::vector<double> masses(cells.size());
    for (std::size_t i = 0; i < cells.size(); ++i)
    {
        const auto element = BuildCellElement(restPositions, cells[i], i);
        if (element.HasValue() == false)
        {
            return MakeContinuumError(element.GetError().m_Status, i);
        }
        volumes[i] = element->m_RestVolume;
        masses[i] = density * element->m_RestVolume;
        for (const std::uint32_t node : cells[i])
        {
            result.m_NodeMass[node] += masses[i] / static_cast<double>(CornerCount);
        }
    }
    result.m_Volume = Sum(volumes);
    result.m_TotalMass = Sum(masses);
    if (std::isfinite(result.m_Volume) == false || std::isfinite(result.m_TotalMass) == false)
    {
        return MakeContinuumError(ContinuumStatus::NonFiniteInput);
    }
    return result;
}

ContinuumResult<LinearElasticStaticDiagnostics> DiagnoseLinearElasticStatic(const math::SparseMatrix<double>& stiffness,
                                                                           std::span<const math::DVec3> restPositions,
                                                                           std::span<const double> load,
                                                                           std::span<const DirichletCondition> conditions,
                                                                           const LinearElasticStaticResult& result,
                                                                           const math::DVec3& origin)
{
    if (const auto failure = CheckPositions(restPositions, origin))
    {
        return *failure;
    }
    const std::size_t dofCount = AxisCount * restPositions.size();
    if (IsStiffnessSize(stiffness, dofCount) == false || load.size() != dofCount || result.m_Displacement.size() != dofCount
        || result.m_Reaction.size() != dofCount)
    {
        return MakeContinuumError(ContinuumStatus::InvalidArgument);
    }
    const std::array<std::span<const double>, 3> inputs{load, result.m_Displacement, result.m_Reaction};
    for (const std::span<const double> values : inputs)
    {
        if (const auto failure = CheckFinite(values))
        {
            return *failure;
        }
    }
    const auto isConstrained = BuildConstraintMask(conditions, restPositions.size());
    if (isConstrained.HasValue() == false)
    {
        return ContinuumFailure{isConstrained.GetError()};
    }
    const auto evaluation = EvaluateLinearSolve(result.m_Solve);
    if (evaluation.HasValue() == false)
    {
        return ContinuumFailure{evaluation.GetError()};
    }
    std::vector<double> internalForce(dofCount, 0.0);
    if (stiffness.Apply(result.m_Displacement, internalForce) == false)
    {
        return MakeContinuumError(ContinuumStatus::InvalidArgument);
    }
    if (const auto failure = CheckFinite(internalForce))
    {
        return *failure;
    }
    const ResidualSplit split = SplitResidual(internalForce, load, *isConstrained);
    LinearElasticStaticDiagnostics diagnostics;
    diagnostics.m_Evaluation = *evaluation;
    diagnostics.m_Solve = result.m_Solve;
    diagnostics.m_Residual = split.m_Free;
    if (*evaluation == ContinuumEvaluation::Evaluated)
    {
        diagnostics.m_Balance = MakeForceBalance(restPositions, load, split.m_Reaction, result.m_Reaction, origin);
    }
    return diagnostics;
}

ContinuumResult<LinearElasticStateQuantities> ComputeLinearElasticStateQuantities(const LinearElasticDynamicsModel& model,
                                                                                 const LinearElasticDynamicsState& state,
                                                                                 const math::DVec3& origin)
{
    if (const auto failure = CheckModel(model, origin))
    {
        return *failure;
    }
    const std::size_t dofCount = AxisCount * model.m_RestPositions.size();
    if (const auto failure = CheckState(state, dofCount))
    {
        return *failure;
    }
    std::vector<double> elasticForce(dofCount, 0.0);
    if (model.m_Stiffness.Apply(state.m_Displacement, elasticForce) == false)
    {
        return MakeContinuumError(ContinuumStatus::InvalidArgument);
    }
    const LinearElasticStateQuantities result = SumStateQuantities(model, state, elasticForce, origin);
    if (AreFinite(result) == false)
    {
        return MakeContinuumError(ContinuumStatus::NonFiniteInput);
    }
    return result;
}

ContinuumResult<LinearElasticStepDiagnostics> DiagnoseLinearElasticStep(const LinearElasticDynamicsModel& model,
                                                                      std::span<const double> loadBefore,
                                                                      const LinearElasticDynamicsState& stateBefore,
                                                                      std::span<const double> loadAfter,
                                                                      const LinearElasticDynamicsState& stateAfter,
                                                                      const math::MatrixFreeResult<double>& solve,
                                                                      const math::DVec3& origin)
{
    if (const auto failure = CheckModel(model, origin))
    {
        return *failure;
    }
    const std::size_t dofCount = AxisCount * model.m_RestPositions.size();
    if (loadBefore.size() != dofCount || loadAfter.size() != dofCount)
    {
        return MakeContinuumError(ContinuumStatus::InvalidArgument);
    }
    for (const std::span<const double> load : {loadBefore, loadAfter})
    {
        if (const auto failure = CheckFinite(load))
        {
            return *failure;
        }
    }
    for (const LinearElasticDynamicsState* pState : {&stateBefore, &stateAfter})
    {
        if (const auto failure = CheckState(*pState, dofCount))
        {
            return *failure;
        }
    }
    const auto evaluation = EvaluateLinearSolve(solve);
    if (evaluation.HasValue() == false)
    {
        return ContinuumFailure{evaluation.GetError()};
    }
    std::vector<double> elasticBefore(dofCount, 0.0);
    std::vector<double> elasticAfter(dofCount, 0.0);
    if (model.m_Stiffness.Apply(stateBefore.m_Displacement, elasticBefore) == false
        || model.m_Stiffness.Apply(stateAfter.m_Displacement, elasticAfter) == false)
    {
        return MakeContinuumError(ContinuumStatus::InvalidArgument);
    }
    const std::vector<bool>& isConstrained = model.m_System.m_IsConstrained;
    const ResidualSplit before = SplitResidual(AddInertia(model, stateBefore, elasticBefore), loadBefore, isConstrained, elasticBefore);
    ResidualSplit after = SplitResidual(AddInertia(model, stateAfter, elasticAfter), loadAfter, isConstrained, elasticAfter);
    after.m_Free.m_RoundingScale = ComputeRoundingScale(model, stateAfter.m_Displacement);
    LinearElasticStepDiagnostics diagnostics;
    diagnostics.m_Evaluation = *evaluation;
    diagnostics.m_Solve = solve;
    diagnostics.m_Residual = after.m_Free;
    diagnostics.m_Reaction = std::move(after.m_Reaction);
    if (*evaluation == ContinuumEvaluation::NotConverged)
    {
        return diagnostics;
    }

    // 平均加速度法は両端の力の平均でステップを進めるため、力積と仕事も同じ平均で測ります。
    std::vector<double> meanLoad(dofCount);
    std::vector<double> meanReaction(dofCount);
    std::vector<double> displacementChange(dofCount);
    for (std::size_t dof = 0; dof < dofCount; ++dof)
    {
        meanLoad[dof] = 0.5 * (loadBefore[dof] + loadAfter[dof]);
        meanReaction[dof] = 0.5 * (before.m_Reaction[dof] + diagnostics.m_Reaction[dof]);
        displacementChange[dof] = stateAfter.m_Displacement[dof] - stateBefore.m_Displacement[dof];
    }
    LinearElasticStepAccounting accounting;
    accounting.m_Before = SumStateQuantities(model, stateBefore, elasticBefore, origin);
    accounting.m_After = SumStateQuantities(model, stateAfter, elasticAfter, origin);
    const double timeStep = model.m_System.m_TimeStep;
    const ForceMoment external = SumForceAndMoment(model.m_RestPositions, meanLoad, origin);
    const ForceMoment constraint = SumForceAndMoment(model.m_RestPositions, meanReaction, origin);
    accounting.m_ExternalImpulse = external.m_Force * timeStep;
    accounting.m_ConstraintImpulse = constraint.m_Force * timeStep;
    accounting.m_MomentumMismatch = accounting.m_After.m_LinearMomentum - accounting.m_Before.m_LinearMomentum
        - accounting.m_ExternalImpulse - accounting.m_ConstraintImpulse;
    accounting.m_ExternalAngularImpulse = external.m_Moment * timeStep;
    accounting.m_ConstraintAngularImpulse = constraint.m_Moment * timeStep;
    accounting.m_RestAngularMomentumMismatch = accounting.m_After.m_RestAngularMomentum - accounting.m_Before.m_RestAngularMomentum
        - accounting.m_ExternalAngularImpulse - accounting.m_ConstraintAngularImpulse;
    accounting.m_ExternalWork = DotProduct(meanLoad, displacementChange);
    accounting.m_ConstraintWork = DotProduct(meanReaction, displacementChange);
    accounting.m_EnergyMismatch = (accounting.m_After.m_KineticEnergy - accounting.m_Before.m_KineticEnergy)
        + (accounting.m_After.m_ElasticEnergy - accounting.m_Before.m_ElasticEnergy) - accounting.m_ExternalWork - accounting.m_ConstraintWork;
    if (AreFinite(accounting.m_Before) == false || AreFinite(accounting.m_After) == false || IsFinite(accounting.m_MomentumMismatch) == false
        || IsFinite(accounting.m_RestAngularMomentumMismatch) == false || std::isfinite(accounting.m_EnergyMismatch) == false)
    {
        return MakeContinuumError(ContinuumStatus::NonFiniteInput);
    }
    diagnostics.m_Accounting = accounting;
    return diagnostics;
}

ContinuumResult<conservation::ConservationSnapshot> ObserveLinearElasticState(const LinearElasticDynamicsModel& model,
                                                                            const LinearElasticDynamicsState& state,
                                                                            ContinuumEvaluation evaluation,
                                                                            const LinearElasticObservationSource& source,
                                                                            const conservation::ConservationObservationStamp& stamp,
                                                                            conservation::ConservationCollector& collector)
{
    const conservation::ConservationVector3& stampOrigin = stamp.m_Context.m_AngularMomentumOrigin;
    const MathDVec3 origin{stampOrigin.m_X, stampOrigin.m_Y, stampOrigin.m_Z};
    const auto quantities = ComputeLinearElasticStateQuantities(model, state, origin);
    if (quantities.HasValue() == false)
    {
        return ContinuumFailure{quantities.GetError()};
    }
    const std::size_t nodeCount = model.m_RestPositions.size();
    const std::size_t contributionCount = NodeContributionCount * nodeCount + 1;
    std::vector<conservation::ExpectedContribution> expected;
    std::vector<conservation::ConservationContribution> values;
    expected.reserve(contributionCount);
    values.reserve(contributionCount);
    const auto add = [&](std::uint64_t degree, Quantity quantity, Term term, std::uint64_t definition,
                         const conservation::ObservationValue& value, Validity validity)
    {
        const conservation::ExpectedContribution item{{source.m_OwnerId, degree, quantity, term},
                                                      source.m_OwnerGeneration, stamp.m_StateGeneration, definition};
        expected.push_back(item);
        values.push_back({item, stamp, value, validity});
    };
    const bool isRest = source.m_AngularMomentum == ContinuumAngularMomentumDefinition::RestPosition;
    const std::uint64_t angularDefinition = isRest ? LumpedMassDefinition : DeformedAngularMomentumDefinition;
    // 質量は求解の結果によらないため、未収束でも有効です。
    const Validity motion = evaluation == ContinuumEvaluation::Evaluated ? Validity::Valid : Validity::Missing;
    for (std::size_t node = 0; node < nodeCount; ++node)
    {
        const NodeQuantities item = ComputeNodeQuantities(model, state, node, origin);
        const MathDVec3& angularMomentum = isRest ? item.m_RestAngularMomentum : item.m_DeformedAngularMomentum;
        const std::uint64_t degree = node + 1;
        add(degree, Quantity::Mass, Term::Total, LumpedMassDefinition, item.m_Mass, Validity::Valid);
        add(degree, Quantity::LinearMomentum, Term::Total, LumpedMassDefinition, ToConservationVector(item.m_Momentum), motion);
        add(degree, Quantity::AngularMomentum, Term::Total, angularDefinition, ToConservationVector(angularMomentum), motion);
        add(degree, Quantity::Energy, Term::Kinetic, LumpedMassDefinition, item.m_KineticEnergy, motion);
    }
    // 弾性エネルギーは要素が共有する量で節点へ一意に分けられないため、節点の次の番号で 1 件だけ渡します。
    add(nodeCount + 1, Quantity::Energy, Term::Potential, LumpedMassDefinition, quantities->m_ElasticEnergy, motion);
    return collector.Collect({stamp, source.m_MembershipGeneration, expected, {}, {}}, values);
}

ContinuumResult<HyperelasticStateQuantities> ComputeHyperelasticStateQuantities(std::span<const math::DVec3> restPositions,
                                                                               std::span<const TetCell> cells,
                                                                               const NeoHookeanMaterial& material,
                                                                               std::span<const double> displacement)
{
    if (restPositions.empty() || cells.empty())
    {
        return MakeContinuumError(ContinuumStatus::EmptyInput);
    }
    if (displacement.size() != AxisCount * restPositions.size())
    {
        return MakeContinuumError(ContinuumStatus::InvalidArgument);
    }
    if (const auto failure = CheckFinite(displacement))
    {
        return *failure;
    }
    HyperelasticStateQuantities result;
    result.m_InternalForce.assign(displacement.size(), 0.0);
    std::vector<double> energies(cells.size());
    for (std::size_t i = 0; i < cells.size(); ++i)
    {
        const auto element = BuildCellElement(restPositions, cells[i], i);
        if (element.HasValue() == false)
        {
            return ContinuumFailure{element.GetError()};
        }
        const std::array<double, 12> cellDisplacement = GatherCell(displacement, cells[i]);
        const auto force = ComputeHyperelasticElementForce(*element, material, cellDisplacement);
        if (force.HasValue() == false)
        {
            return MakeContinuumError(force.GetError().m_Status, i);
        }
        const double determinant = ComputeElementDeformationGradient(*element, cellDisplacement).Determinant();
        if (i == 0 || determinant < result.m_MinimumJ)
        {
            result.m_MinimumJ = determinant;
            result.m_MinimumJCell = i;
        }
        energies[i] = force->m_Energy;
        for (std::size_t corner = 0; corner < CornerCount; ++corner)
        {
            for (std::size_t axis = 0; axis < AxisCount; ++axis)
            {
                result.m_InternalForce[AxisCount * cells[i][corner] + axis] += force->m_Force[AxisCount * corner + axis];
            }
        }
    }
    result.m_StrainEnergy = Sum(energies);
    if (std::isfinite(result.m_StrainEnergy) == false || CheckFinite(result.m_InternalForce).has_value())
    {
        return MakeContinuumError(ContinuumStatus::NonFiniteInput);
    }
    return result;
}

ContinuumResult<HyperelasticStaticDiagnostics> DiagnoseHyperelasticStatic(std::span<const math::DVec3> restPositions,
                                                                        std::span<const TetCell> cells,
                                                                        const NeoHookeanMaterial& material,
                                                                        std::span<const double> load,
                                                                        std::span<const DirichletCondition> conditions,
                                                                        std::size_t loadSteps,
                                                                        const HyperelasticStaticResult& result,
                                                                        const math::DVec3& origin)
{
    if (const auto failure = CheckPositions(restPositions, origin))
    {
        return *failure;
    }
    const std::size_t dofCount = AxisCount * restPositions.size();
    if (load.size() != dofCount || result.m_Reaction.size() != dofCount || result.m_Steps.empty() || result.m_Steps.size() > loadSteps)
    {
        return MakeContinuumError(ContinuumStatus::InvalidArgument);
    }
    const std::array<std::span<const double>, 2> inputs{load, result.m_Reaction};
    for (const std::span<const double> values : inputs)
    {
        if (const auto failure = CheckFinite(values))
        {
            return *failure;
        }
    }
    const auto isConstrained = BuildConstraintMask(conditions, restPositions.size());
    if (isConstrained.HasValue() == false)
    {
        return ContinuumFailure{isConstrained.GetError()};
    }
    auto state = ComputeHyperelasticStateQuantities(restPositions, cells, material, result.m_Displacement);
    if (state.HasValue() == false)
    {
        return ContinuumFailure{state.GetError()};
    }
    HyperelasticStaticDiagnostics diagnostics;
    diagnostics.m_SolvedSteps = result.m_Steps.size();
    diagnostics.m_LoadFraction = static_cast<double>(diagnostics.m_SolvedSteps) / static_cast<double>(loadSteps);
    diagnostics.m_SolverGradientNorm = result.m_Steps.back().m_GradientNorm;
    // 途中で止まった解は、最終荷重ではなく最後に解いた増分の荷重につり合おうとした解です。
    std::vector<double> appliedLoad(load.begin(), load.end());
    for (double& value : appliedLoad)
    {
        value *= diagnostics.m_LoadFraction;
    }
    const ResidualSplit split = SplitResidual(state->m_InternalForce, appliedLoad, *isConstrained);
    diagnostics.m_Residual = split.m_Free;
    const bool isConverged = result.m_Steps.size() == loadSteps
        && std::all_of(result.m_Steps.begin(), result.m_Steps.end(), [](const HyperelasticLoadStep& step) { return step.m_IsConverged; });
    if (isConverged == false)
    {
        return diagnostics;
    }
    std::vector<MathDVec3> deformedPositions(restPositions.begin(), restPositions.end());
    for (std::size_t node = 0; node < deformedPositions.size(); ++node)
    {
        deformedPositions[node] = deformedPositions[node] + NodeVector(result.m_Displacement, node);
    }
    diagnostics.m_Evaluation = ContinuumEvaluation::Evaluated;
    diagnostics.m_Balance = MakeForceBalance(deformedPositions, appliedLoad, split.m_Reaction, result.m_Reaction, origin);
    diagnostics.m_State = std::move(*state);
    return diagnostics;
}

ContinuumResult<StiffnessActionDifference> CompareStiffnessAction(const math::SparseMatrix<double>& stiffness,
                                                                 const LinearElasticStiffnessOperator& matrixFree,
                                                                 std::span<const double> displacement)
{
    if (IsStiffnessSize(stiffness, displacement.size()) == false || matrixFree.GetSize() != displacement.size())
    {
        return MakeContinuumError(ContinuumStatus::InvalidArgument);
    }
    if (const auto failure = CheckFinite(displacement))
    {
        return *failure;
    }
    std::vector<double> assembled(displacement.size(), 0.0);
    std::vector<double> direct(displacement.size(), 0.0);
    if (stiffness.Apply(displacement, assembled) == false || matrixFree.Apply(displacement, direct) == false)
    {
        return MakeContinuumError(ContinuumStatus::InvalidArgument);
    }
    if (CheckFinite(assembled).has_value() || CheckFinite(direct).has_value())
    {
        return MakeContinuumError(ContinuumStatus::NonFiniteInput);
    }
    StiffnessActionDifference result;
    for (std::size_t dof = 0; dof < displacement.size(); ++dof)
    {
        result.m_MaxDifference = std::max(result.m_MaxDifference, std::abs(assembled[dof] - direct[dof]));
        result.m_Scale = std::max({result.m_Scale, std::abs(assembled[dof]), std::abs(direct[dof])});
    }
    return result;
}
}
