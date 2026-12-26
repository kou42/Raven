#include "Raven/Physics/Tests/ContinuumRuntimeSelfTests.h"

#include "Raven/Physics/Continuum/ContinuumConservation.h"
#include "Raven/Physics/Fluid/FluidSimulationParticipant.h"
#include "Raven/Physics/Fluid/SPHSolver.h"
#include "Raven/Physics/SoftBody/SoftBodySolver.h"
#include "Raven/Scene/Scene.h"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <iostream>
#include <limits>
#include <optional>
#include <string>
#include <utility>
#include <vector>

// PSI09: 線形動的 FEM の World 参加（F10〜F15）を検証します。F01〜F09 の計算と診断は Root/Tests/ContinuumConservationTests.cpp です。
namespace Raven::ph::tests
{
namespace
{
using MathDVec3 = math::DVec3;
using MathVec3 = math::Vec3;
using Definition = continuum::ContinuumDynamicsDefinition;
using Outcome = continuum::ContinuumStepOutcome;
using Participant = continuum::ContinuumDynamicsParticipant;
using State = continuum::LinearElasticDynamicsState;

constexpr float StepSeconds = 1.0f / 60.0f;
constexpr double PreparedStep = static_cast<double>(StepSeconds);
constexpr double Density = 1000.0;
constexpr double ResidualTolerance = 1e-8;
constexpr double DisplacementScale = 1e-3;
constexpr double LoadScale = 5.0;
constexpr std::uint64_t ObservationRunId = 7;
constexpr int StepCount = 20;

// 単位立方体を 6 個の四面体に分けた物体です。底面（z = 0）の 4 節点を固定します。
struct Model
{
    std::vector<MathDVec3> m_Points;
    std::vector<continuum::TetCell> m_Cells;
    std::vector<continuum::DirichletCondition> m_Conditions;
    continuum::LinearElasticMaterial m_Material;
    std::vector<double> m_Load;
    std::vector<double> m_Displacement;
    std::vector<double> m_Velocity;
    double m_TimeStep = PreparedStep;
    math::IterativeSolveOptions<double> m_Solve{1e-12, 10000};
};

Model MakeModel()
{
    Model model;
    for (std::uint32_t corner = 0; corner < 8; ++corner)
    {
        const std::uint32_t x = corner & 1u;
        const std::uint32_t y = (corner >> 1u) & 1u;
        const std::uint32_t z = (corner >> 2u) & 1u;
        model.m_Points.push_back({static_cast<double>(x), static_cast<double>(y), static_cast<double>(z)});
        if (z == 0u)
        {
            for (std::uint32_t axis = 0; axis < 3; ++axis)
            {
                model.m_Conditions.push_back({corner, axis, 0.0});
            }
        }
    }
    // 対角線 0-7 を共有する分割です。符号付き体積が正になる頂点順にしています。
    model.m_Cells = {{0, 1, 3, 7}, {0, 5, 1, 7}, {0, 3, 2, 7}, {0, 2, 6, 7}, {0, 4, 5, 7}, {0, 6, 4, 7}};
    const auto material = continuum::MakeLinearElasticMaterial(1e5, 0.3);
    if (material.HasValue())
    {
        model.m_Material = *material;
    }
    const std::size_t dofCount = 3 * model.m_Points.size();
    model.m_Load.assign(dofCount, 0.0);
    model.m_Displacement.assign(dofCount, 0.0);
    model.m_Velocity.assign(dofCount, 0.0);
    for (std::size_t dof = 12; dof < dofCount; ++dof)
    {
        // 軸ごとの取り違えを検出できるよう、自由度ごとに異なる値にします。
        model.m_Load[dof] = LoadScale * std::sin(static_cast<double>(dof));
        model.m_Displacement[dof] = DisplacementScale * std::cos(static_cast<double>(dof));
    }
    return model;
}

Definition MakeDefinition(const Model& model)
{
    Definition definition;
    definition.m_RestPositions = model.m_Points;
    definition.m_Cells = model.m_Cells;
    definition.m_Material = model.m_Material;
    definition.m_Density = Density;
    definition.m_Conditions = model.m_Conditions;
    definition.m_TimeStep = model.m_TimeStep;
    definition.m_Solve = model.m_Solve;
    definition.m_ResidualTolerance = ResidualTolerance;
    return definition;
}

bool Prepare(Participant& participant, const Model& model)
{
    return participant.Prepare(MakeDefinition(model), model.m_Load, model.m_Displacement, model.m_Velocity).HasValue();
}

std::vector<double> LoadAt(const Model& model, int step)
{
    std::vector<double> load = model.m_Load;
    for (double& value : load)
    {
        value *= std::cos(0.1 * step);
    }
    return load;
}

bool IsSame(const State& a, const State& b)
{
    return a.m_Displacement == b.m_Displacement && a.m_Velocity == b.m_Velocity && a.m_Acceleration == b.m_Acceleration;
}

// 参加者を使わず、既存の関数を直接呼んだ基準です。
struct Standalone
{
    std::optional<math::SparseMatrix<double>> m_Stiffness;
    continuum::LinearElasticNewmarkSystem m_System;
    State m_State;
};

std::optional<Standalone> MakeStandalone(const Model& model)
{
    auto stiffness = continuum::AssembleLinearElasticStiffness(model.m_Points, model.m_Cells, model.m_Material);
    const auto mass = continuum::ComputeContinuumMass(model.m_Points, model.m_Cells, Density);
    if (stiffness.HasValue() == false || mass.HasValue() == false)
    {
        return std::nullopt;
    }
    auto system = continuum::PrepareLinearElasticNewmark(*stiffness, mass->m_NodeMass, model.m_Conditions, model.m_TimeStep);
    if (system.HasValue() == false)
    {
        return std::nullopt;
    }
    auto state = continuum::InitializeLinearElasticDynamics(*stiffness, *system, model.m_Load, model.m_Displacement, model.m_Velocity);
    if (state.HasValue() == false)
    {
        return std::nullopt;
    }
    return Standalone{std::move(*stiffness), std::move(*system), std::move(*state)};
}

bool Advance(Standalone& standalone, const Model& model, const std::vector<double>& load)
{
    const auto solve = continuum::AdvanceLinearElasticNewmark(standalone.m_System, load, standalone.m_State, model.m_Solve);
    return solve.HasValue() && solve->m_Status == math::MatrixFreeStatus::Converged;
}

class Checker
{
public:
    void operator()(bool isPassed, const std::string& name)
    {
        if (isPassed == false)
        {
            ++m_Failures;
            std::cerr << "Continuum runtime failed: " << name << '\n';
        }
    }

    int m_Failures = 0;
};

Entity CreateBody(Scene& scene, const MathVec3& position)
{
    TransformComponent transform;
    transform.Position = position;
    RigidBodyComponent body;
    body.SetMass(2.0f);
    body.LinearVelocity = {1, 2, 0};
    body.AllowSleep = false;
    ColliderComponent collider;
    collider.Type = ColliderType::Sphere;
    collider.Radius = 0.5f;
    return scene.GetPhysicsWorld().CreateCenterOfMassBody(scene, transform, body, collider);
}

// F10: 単独で進めた結果と、World の固定ステップで進めた結果が全ビット一致します。
void TestStandaloneMatch(Checker& check)
{
    const Model model = MakeModel();
    auto standalone = MakeStandalone(model);
    Participant participant;
    Scene scene;
    auto& world = scene.GetPhysicsSimulationWorld();
    check(standalone.has_value() && Prepare(participant, model), "F10 prepare");
    if (standalone.has_value() == false || participant.IsPrepared() == false)
    {
        return;
    }
    check(IsSame(standalone->m_State, *participant.GetAcceptedState()), "F10 initial state");
    check(world.GetContinuumWorld().RegisterParticipant(participant), "F10 register");
    double expectedTime = 0.0;
    double maximumResidual = 0.0;
    bool isSame = true;
    bool isImpulseSame = true;
    std::vector<double> previousLoad = model.m_Load;
    for (int step = 1; step <= StepCount; ++step)
    {
        const std::vector<double> load = LoadAt(model, step);
        isSame = participant.SetLoad(load) && Advance(*standalone, model, load) && isSame;
        world.StepSimulation(scene, StepSeconds);
        expectedTime += PreparedStep;
        const auto& stamp = participant.GetStamp();
        isSame = isSame && participant.GetLastReport().m_Outcome == Outcome::Accepted
            && IsSame(standalone->m_State, *participant.GetAcceptedState())
            && stamp.m_StateGeneration == static_cast<std::uint64_t>(step) && stamp.m_Tick == static_cast<std::uint64_t>(step)
            && stamp.m_TimeSeconds == expectedTime;
        // 診断の外力の力積は、前後 2 時刻の荷重から直接求めた台形則と一致します。
        MathDVec3 impulse{};
        for (std::size_t node = 0; node < model.m_Points.size(); ++node)
        {
            for (std::size_t axis = 0; axis < 3; ++axis)
            {
                impulse[axis] += 0.5 * PreparedStep * (previousLoad[3 * node + axis] + load[3 * node + axis]);
            }
        }
        previousLoad = load;
        const auto& diagnostics = participant.GetLastReport().m_Diagnostics;
        isImpulseSame = isImpulseSame && diagnostics.has_value() && diagnostics->m_Accounting.has_value()
            && (diagnostics->m_Accounting->m_ExternalImpulse - impulse).Length() <= 1e-12;
        maximumResidual = std::max(maximumResidual, participant.GetLastReport().m_RelativeResidual);
    }
    check(isSame, "F10 state and time are bitwise equal");
    check(isImpulseSame, "F10 diagnostics use both loads");
    check(maximumResidual <= ResidualTolerance && maximumResidual > 0.0, "F10 residual");
    check(participant.GetStatistics().m_AcceptedSteps == StepCount && participant.GetStatistics().m_RejectedSteps == 0, "F10 statistics");
    std::cout << "F10 steps=" << StepCount << " max_relative_residual=" << maximumResidual << '\n';
}

// F11: 未収束・非有限の候補は採用せず、直前の状態、時刻、公開値を保ちます。
void TestRejection(Checker& check)
{
    Model model = MakeModel();
    Participant participant;
    check(Prepare(participant, model), "F11 prepare");
    check(participant.StepSimulation({PreparedStep, 1, PreparedStep}) == Outcome::Accepted, "F11 first step");
    participant.SynchronizeOutputs();

    std::vector<double> invalid = model.m_Load;
    invalid[20] = std::numeric_limits<double>::quiet_NaN();
    check(participant.SetLoad(invalid) == false, "F11 NaN load is refused");
    invalid[20] = std::numeric_limits<double>::infinity();
    check(participant.SetLoad(invalid) == false, "F11 infinite load is refused");
    invalid.pop_back();
    check(participant.SetLoad(invalid) == false, "F11 load size is refused");

    // 有限の入力でも、計算の途中で桁あふれすれば採用しません。
    const State before = *participant.GetAcceptedState();
    const auto stamp = participant.GetStamp();
    std::vector<double> huge = model.m_Load;
    std::fill(huge.begin() + 12, huge.end(), std::numeric_limits<double>::max());
    check(participant.SetLoad(huge), "F11 finite load is accepted as input");
    const Outcome overflow = participant.StepSimulation({PreparedStep, 2, 2 * PreparedStep});
    check(overflow != Outcome::Accepted && overflow != Outcome::None, "F11 overflow is rejected");
    check(IsSame(before, *participant.GetAcceptedState()) && participant.GetStamp() == stamp, "F11 overflow keeps the state");
    participant.SynchronizeOutputs();
    check(participant.GetStatistics().m_Publications == 1 && participant.GetOutput()->m_Stamp == stamp
              && participant.GetOutput()->m_Displacement == before.m_Displacement,
          "F11 a rejected step is not published");

    // 荷重を戻せば、拒否がなかった場合と同じ状態から続きます。
    check(participant.SetLoad(model.m_Load), "F11 restore load");
    Participant reference;
    check(Prepare(reference, model), "F11 reference");
    check(reference.StepSimulation({PreparedStep, 1, PreparedStep}) == Outcome::Accepted
              && reference.StepSimulation({PreparedStep, 2, 2 * PreparedStep}) == Outcome::Accepted
              && participant.StepSimulation({PreparedStep, 3, 3 * PreparedStep}) == Outcome::Accepted
              && IsSame(*reference.GetAcceptedState(), *participant.GetAcceptedState()),
          "F11 continues from the kept state");
    check(participant.GetStamp().m_StateGeneration == 2 && participant.GetStamp().m_Tick == 3, "F11 generation skips the rejected step");

    // 反復の上限を 1 回にして未収束にします。
    model.m_Solve = {1e-12, 1};
    Participant unconverged;
    check(Prepare(unconverged, model), "F11 unconverged prepare");
    const State initial = *unconverged.GetAcceptedState();
    check(unconverged.StepSimulation({PreparedStep, 1, PreparedStep}) == Outcome::NotConverged, "F11 unconverged outcome");
    check(IsSame(initial, *unconverged.GetAcceptedState()) && unconverged.GetStamp().m_StateGeneration == 0
              && unconverged.GetStatistics().m_RejectedSteps == 1 && unconverged.GetStatistics().m_AcceptedSteps == 0,
          "F11 unconverged keeps the state");

    // 求解は収束と報告しても、計算し直した残差が上限を超えれば採用しません。
    model.m_Solve = {1e-2, 10000};
    Participant loose;
    check(Prepare(loose, model), "F11 loose prepare");
    const State looseInitial = *loose.GetAcceptedState();
    check(loose.StepSimulation({PreparedStep, 1, PreparedStep}) == Outcome::ResidualExceeded, "F11 residual outcome");
    check(loose.GetLastReport().m_Solve.m_Status == math::MatrixFreeStatus::Converged
              && loose.GetLastReport().m_RelativeResidual > ResidualTolerance && IsSame(looseInitial, *loose.GetAcceptedState()),
          "F11 residual keeps the state");

    Participant unprepared;
    check(unprepared.StepSimulation({PreparedStep, 1, PreparedStep}) == Outcome::NotPrepared && unprepared.GetAcceptedState() == nullptr
              && unprepared.SetLoad(model.m_Load) == false,
          "F11 unprepared");
}

// F12: 時間刻みの不一致は拒否します。変更は再準備で反映し、作り直した場合と一致します。
void TestChanges(Checker& check)
{
    const Model model = MakeModel();
    Participant participant;
    check(Prepare(participant, model), "F12 prepare");
    const State initial = *participant.GetAcceptedState();
    // double の 1/60 は、World が渡す float の 1/60 とは異なる値です。
    for (const double step : {1.0 / 60.0, 0.5 * PreparedStep, 0.0, std::numeric_limits<double>::quiet_NaN()})
    {
        check(participant.StepSimulation({step, 1, step}) == Outcome::TimeStepMismatch, "F12 time step mismatch");
    }
    check(IsSame(initial, *participant.GetAcceptedState()) && participant.GetStamp().m_StateGeneration == 0, "F12 mismatch keeps the state");

    Model changedStep = model;
    changedStep.m_TimeStep = 0.5 * PreparedStep;
    Model changedMaterial = model;
    changedMaterial.m_Material.m_Mu *= 2.0;
    Model changedCondition = model;
    changedCondition.m_Conditions.push_back({4, 0, 1e-4});
    Model changedMesh = model;
    changedMesh.m_Points[7].z = 1.25;
    std::uint64_t generation = participant.GetStamp().m_DefinitionGeneration;
    for (const Model* pModel : {&changedStep, &changedMaterial, &changedCondition, &changedMesh})
    {
        Participant fresh;
        check(Prepare(participant, *pModel) && Prepare(fresh, *pModel), "F12 prepare again");
        ++generation;
        const double step = pModel->m_TimeStep;
        check(participant.StepSimulation({step, 1, step}) == Outcome::Accepted && fresh.StepSimulation({step, 1, step}) == Outcome::Accepted
                  && IsSame(*participant.GetAcceptedState(), *fresh.GetAcceptedState()),
              "F12 prepared again equals fresh");
        check(participant.GetStamp().m_DefinitionGeneration == generation && participant.GetOutput() == nullptr, "F12 generation");
        Participant unchanged;
        check(Prepare(unchanged, model) && unchanged.StepSimulation({PreparedStep, 1, PreparedStep}) == Outcome::Accepted
                  && IsSame(*unchanged.GetAcceptedState(), *fresh.GetAcceptedState()) == false,
              "F12 the change affects the result");
    }

    // 採用済みの状態を引き継いだ再準備です。渡す配列は、破棄される古い系が所有しています。
    const State carried = *participant.GetAcceptedState();
    check(participant.Prepare(MakeDefinition(changedStep), changedStep.m_Load, participant.GetAcceptedState()->m_Displacement,
                              participant.GetAcceptedState()->m_Velocity).HasValue()
              && participant.GetAcceptedState()->m_Displacement == carried.m_Displacement
              && participant.GetAcceptedState()->m_Velocity == carried.m_Velocity,
          "F12 carries the accepted state");

    // 準備に失敗したら、古い系で計算を続けません。
    Model invalidMaterial = model;
    invalidMaterial.m_Material.m_Mu = std::numeric_limits<double>::quiet_NaN();
    Model invalidCell = model;
    invalidCell.m_Cells[0][3] = 100;
    Model invalidCondition = model;
    invalidCondition.m_Conditions[0].m_Axis = 3;
    Model invalidStep = model;
    invalidStep.m_TimeStep = 0.0;
    for (const Model* pModel : {&invalidMaterial, &invalidCell, &invalidCondition, &invalidStep})
    {
        check(Prepare(participant, model), "F12 valid prepare");
        check(Prepare(participant, *pModel) == false && participant.IsPrepared() == false && participant.GetOutput() == nullptr
                  && participant.StepSimulation({PreparedStep, 1, PreparedStep}) == Outcome::NotPrepared,
              "F12 invalid prepare");
    }
    Definition definition = MakeDefinition(model);
    for (const double tolerance : {0.0, -1.0, std::numeric_limits<double>::quiet_NaN()})
    {
        definition.m_ResidualTolerance = tolerance;
        check(participant.Prepare(definition, model.m_Load, model.m_Displacement, model.m_Velocity).HasValue() == false,
              "F12 invalid residual tolerance");
    }
}

// F13: 重複登録、解除、Reset、どちらが先でも安全な破棄を確認します。
void TestLifetime(Checker& check)
{
    const Model model = MakeModel();
    Participant participant;
    check(Prepare(participant, model), "F13 prepare");
    {
        continuum::ContinuumWorld first;
        continuum::ContinuumWorld second;
        check(first.RegisterParticipant(participant) && participant.IsRegistered(), "F13 register");
        check(first.RegisterParticipant(participant) == false && second.RegisterParticipant(participant) == false
                  && first.GetParticipantCount() == 1 && second.GetParticipantCount() == 0,
              "F13 duplicate registration");
        first.StepSimulation({PreparedStep, 1, PreparedStep});
        check(participant.GetStamp().m_StateGeneration == 1, "F13 steps once");
        check(second.UnregisterParticipant(participant) == false && participant.IsRegistered(), "F13 other world cannot unregister");
        check(first.UnregisterParticipant(participant) && first.UnregisterParticipant(participant) == false
                  && participant.IsRegistered() == false,
              "F13 unregister");
        first.StepSimulation({PreparedStep, 2, 2 * PreparedStep});
        check(participant.GetStamp().m_StateGeneration == 1, "F13 unregistered participant does not step");
        check(second.RegisterParticipant(participant), "F13 register to another world");
        second.Clear();
        check(participant.IsRegistered() == false && second.GetParticipantCount() == 0, "F13 clear");
        check(second.RegisterParticipant(participant), "F13 register again");
    }
    check(participant.IsRegistered() == false && participant.IsPrepared(), "F13 world is destroyed first");

    continuum::ContinuumWorld world;
    Participant other;
    check(Prepare(other, model), "F13 other prepare");
    {
        Participant temporary;
        check(Prepare(temporary, model) && world.RegisterParticipant(temporary) && world.RegisterParticipant(other)
                  && world.GetParticipantCount() == 2,
              "F13 two participants");
    }
    check(world.GetParticipantCount() == 1, "F13 participant is destroyed first");
    world.StepSimulation({PreparedStep, 1, PreparedStep});
    world.SynchronizeOutputs();
    check(other.GetStamp().m_StateGeneration == 1 && other.GetOutput() != nullptr, "F13 remaining participant steps");

    // 失敗した参加者がいても、他の参加者は進みます。
    Participant failing;
    check(world.UnregisterParticipant(other) && world.RegisterParticipant(failing) && world.RegisterParticipant(other), "F13 failing first");
    world.StepSimulation({PreparedStep, 2, 2 * PreparedStep});
    check(failing.GetLastReport().m_Outcome == Outcome::NotPrepared && other.GetStamp().m_StateGeneration == 2, "F13 failure is isolated");

    other.Reset();
    check(other.IsRegistered() && other.IsPrepared() == false && other.GetOutput() == nullptr && other.GetAcceptedState() == nullptr
              && other.GetStamp() == continuum::ContinuumDynamicsStamp{},
          "F13 reset");
    check(Prepare(other, model) && other.GetStamp().m_DefinitionGeneration == 2, "F13 prepare after reset");
    world.StepSimulation({PreparedStep, 3, 3 * PreparedStep});
    check(other.GetStamp().m_StateGeneration == 1, "F13 steps after reset");
}

// F14: 1 フレームに複数の固定ステップが走っても、計算はステップごと、公開は最後の世代を 1 回だけです。
void TestCatchUp(Checker& check)
{
    const Model model = MakeModel();
    Participant participant;
    Scene scene;
    check(Prepare(participant, model) && scene.GetPhysicsSimulationWorld().GetContinuumWorld().RegisterParticipant(participant), "F14 prepare");
    // 丸めで 3 回目が次のフレームへ回らないよう、1 ステップの半分だけ長くします。
    scene.OnUpdate(3.5f * StepSeconds);
    check(participant.GetStatistics().m_AcceptedSteps == 3 && participant.GetStatistics().m_Publications == 1, "F14 steps and publications");
    const auto* pOutput = participant.GetOutput();
    check(pOutput != nullptr && pOutput->m_Stamp.m_StateGeneration == 3 && pOutput->m_Stamp == participant.GetStamp()
              && pOutput->m_Displacement == participant.GetAcceptedState()->m_Displacement
              && pOutput->m_Velocity == participant.GetAcceptedState()->m_Velocity,
          "F14 latest generation is published");
    scene.GetPhysicsSimulationWorld().SynchronizeOutputs();
    check(participant.GetStatistics().m_Publications == 1, "F14 the same generation is published once");
    scene.GetPhysicsSimulationWorld().StepSimulation(scene, StepSeconds);
    check(participant.GetStamp().m_StateGeneration == 4 && participant.GetOutput()->m_Stamp.m_StateGeneration == 3, "F14 output waits");
}

class SoftParticipant final : public SoftBodySimulationParticipant
{
public:
    void SimulateSoftBody(float fixedDeltaTime) override
    {
        m_Solver.Step(fixedDeltaTime);
    }

    void SynchronizeSoftBodyOutput() override
    {
    }

    SoftBodySolver m_Solver;
};

class SphParticipant final : public FluidSimulationParticipant
{
public:
    void SimulateFluid(float fixedDeltaTime) override
    {
        m_Solver.Step(m_Particles, fixedDeltaTime);
    }

    SPHSolver m_Solver;
    std::vector<FluidParticle> m_Particles;
};

struct DomainScene
{
    Scene m_Scene;
    Entity m_Body;
    Entity m_Neighbour;
    SoftParticipant m_Soft;
    SphParticipant m_Fluid;
};

bool SetUp(DomainScene& domain)
{
    domain.m_Body = CreateBody(domain.m_Scene, {0.0f, 0.0f, 0.0f});
    domain.m_Neighbour = CreateBody(domain.m_Scene, {1.2f, 0.4f, 0.0f});
    domain.m_Soft.m_Solver.AddParticle({5.0f, 2.0f, 0.0f}, 1.0f);
    domain.m_Soft.m_Solver.AddParticle({6.1f, 2.5f, 0.0f}, 0.5f);
    domain.m_Soft.m_Solver.AddDistanceConstraint(0u, 1u, 1e-4f);
    for (int index = 0; index < 8; ++index)
    {
        FluidParticle particle;
        particle.Mass = 0.125f;
        particle.Position = {-5.0f + 0.05f * static_cast<float>(index & 1), 0.05f * static_cast<float>((index >> 1) & 1),
                             0.05f * static_cast<float>((index >> 2) & 1)};
        domain.m_Fluid.m_Particles.push_back(particle);
    }
    auto& world = domain.m_Scene.GetPhysicsSimulationWorld();
    return world.GetSoftBodyWorld().RegisterSimulationParticipant(domain.m_Soft) && world.GetFluidWorld().RegisterSimulationParticipant(domain.m_Fluid);
}

bool HasSameDomains(DomainScene& a, DomainScene& b)
{
    for (const auto& [pLeft, pRight] : {std::pair{&a.m_Body, &b.m_Body}, std::pair{&a.m_Neighbour, &b.m_Neighbour}})
    {
        const auto& left = pLeft->GetComponent<RigidBodyComponent>();
        const auto& right = pRight->GetComponent<RigidBodyComponent>();
        if (left.LinearVelocity != right.LinearVelocity || left.AngularVelocity != right.AngularVelocity
            || pLeft->GetComponent<TransformComponent>().Position != pRight->GetComponent<TransformComponent>().Position)
        {
            return false;
        }
    }
    for (std::size_t index = 0; index < a.m_Soft.m_Solver.GetParticles().size(); ++index)
    {
        const auto& left = a.m_Soft.m_Solver.GetParticles()[index];
        const auto& right = b.m_Soft.m_Solver.GetParticles()[index];
        if (left.Position != right.Position || left.Velocity != right.Velocity)
        {
            return false;
        }
    }
    for (std::size_t index = 0; index < a.m_Fluid.m_Particles.size(); ++index)
    {
        const auto& left = a.m_Fluid.m_Particles[index];
        const auto& right = b.m_Fluid.m_Particles[index];
        if (left.Position != right.Position || left.Velocity != right.Velocity)
        {
            return false;
        }
    }
    return true;
}

// F15: FEM の有無と成否は、Rigid・Soft・Fluid の状態を変えません。
void TestIndependence(Checker& check)
{
    const Model model = MakeModel();
    DomainScene without;
    DomainScene with;
    DomainScene failing;
    Participant participant;
    Participant unprepared;
    check(SetUp(without) && SetUp(with) && SetUp(failing) && Prepare(participant, model), "F15 prepare");
    check(with.m_Scene.GetPhysicsSimulationWorld().GetContinuumWorld().RegisterParticipant(participant)
              && failing.m_Scene.GetPhysicsSimulationWorld().GetContinuumWorld().RegisterParticipant(unprepared),
          "F15 register");
    const MathVec3 initialPosition = without.m_Body.GetComponent<TransformComponent>().Position;
    const MathVec3 initialSoft = without.m_Soft.m_Solver.GetParticles()[0].Position;
    const MathVec3 initialFluid = without.m_Fluid.m_Particles[0].Position;
    for (int step = 0; step < StepCount; ++step)
    {
        for (DomainScene* pDomain : {&without, &with, &failing})
        {
            pDomain->m_Scene.GetPhysicsSimulationWorld().Step(pDomain->m_Scene, StepSeconds);
        }
    }
    check(HasSameDomains(without, with), "F15 other domains are identical with FEM");
    check(HasSameDomains(without, failing), "F15 other domains are identical with failing FEM");
    check(participant.GetStatistics().m_AcceptedSteps == StepCount && unprepared.GetStatistics().m_RejectedSteps == StepCount, "F15 FEM steps");
    // 比較した Domain が実際に動いていることを確認します。
    check(initialPosition != without.m_Body.GetComponent<TransformComponent>().Position
              && initialSoft != without.m_Soft.m_Solver.GetParticles()[0].Position && initialFluid != without.m_Fluid.m_Particles[0].Position,
          "F15 domains move");

    // 剛体だけの World として扱う観測は、FEM の登録中は成立しません。
    Scene observed;
    Entity target = CreateBody(observed, {0.0f, 0.0f, 0.0f});
    auto& world = observed.GetPhysicsSimulationWorld();
    check(world.EnableRigidBodyObservation(observed, target, ObservationRunId, {0, 0, 0}), "F15 enable observation");
    world.StepSimulation(observed, StepSeconds);
    const auto rigidOnly = world.GetRigidBodyObservation(observed);
    check(rigidOnly.has_value() && rigidOnly->m_Status == WorldObservationStatus::Observed, "F15 observed without FEM");
    continuum::ContinuumWorld& domain = with.m_Scene.GetPhysicsSimulationWorld().GetContinuumWorld();
    check(domain.UnregisterParticipant(participant) && world.GetContinuumWorld().RegisterParticipant(participant), "F15 move the registration");
    world.StepSimulation(observed, StepSeconds);
    const auto mixed = world.GetRigidBodyObservation(observed);
    check(mixed.has_value() && mixed->m_Status == WorldObservationStatus::Partial
              && mixed->m_Reason == WorldObservationReason::UnconfirmedDomain,
          "F15 observation is partial with FEM");
}

// F16: 外力も拘束もない物体のステップを採用し、運動量を保ちます。求解が粗い場合は、荷重がなくても拒否します。
void TestFreeBody(Checker& check)
{
    constexpr int FreeStepCount = 600;
    constexpr double Speed = 10.0;
    constexpr double FarDisplacement = 1000.0;
    // 総質量 1000 kg に対する、求解の打切りによる運動量の差の上限（相対）です。
    constexpr double MomentumTolerance = 1e-9;
    const auto makeFree = []
    {
        Model model = MakeModel();
        model.m_Conditions.clear();
        std::fill(model.m_Load.begin(), model.m_Load.end(), 0.0);
        std::fill(model.m_Displacement.begin(), model.m_Displacement.end(), 0.0);
        return model;
    };
    Model rest = makeFree();
    Model vibrating = makeFree();
    Model translating = makeFree();
    Model displaced = makeFree();
    Model spinning = makeFree();
    for (std::size_t dof = 0; dof < rest.m_Load.size(); ++dof)
    {
        const bool isX = dof % 3 == 0;
        vibrating.m_Displacement[dof] = DisplacementScale * std::cos(static_cast<double>(dof));
        translating.m_Velocity[dof] = isX ? Speed : 0.0;
        displaced.m_Displacement[dof] = isX ? FarDisplacement : 0.0;
    }
    for (std::size_t node = 0; node < spinning.m_Points.size(); ++node)
    {
        // 立方体の中心を通る z 軸まわりの角速度 1 rad/s です。
        spinning.m_Velocity[3 * node] = 0.5 - spinning.m_Points[node].y;
        spinning.m_Velocity[3 * node + 1] = spinning.m_Points[node].x - 0.5;
    }
    Model both = vibrating;
    both.m_Velocity = translating.m_Velocity;
    for (const Model* pModel : {&rest, &vibrating, &translating, &displaced, &spinning, &both})
    {
        Participant participant;
        check(Prepare(participant, *pModel), "F16 prepare");
        for (int step = 1; step <= FreeStepCount; ++step)
        {
            if (participant.StepSimulation({PreparedStep, static_cast<std::uint64_t>(step), PreparedStep * step}) != Outcome::Accepted)
            {
                check(false, "F16 accepted without load");
                break;
            }
        }
        const auto& accounting = participant.GetLastReport().m_Diagnostics->m_Accounting;
        check(accounting.has_value(), "F16 accounting");
        if (accounting.has_value())
        {
            const double expected = pModel->m_Velocity[0] == Speed ? Speed * accounting->m_After.m_TotalMass : 0.0;
            const MathDVec3 error = accounting->m_After.m_LinearMomentum - MathDVec3{expected, 0.0, 0.0};
            check(error.Length() <= MomentumTolerance * accounting->m_After.m_TotalMass * Speed, "F16 momentum");
        }
    }

    // 丸め誤差として認める幅は、求解の誤りを見逃すほど大きくありません。
    Model loose = vibrating;
    loose.m_Solve = {1e-4, 10000};
    Participant rejected;
    check(Prepare(rejected, loose) && rejected.StepSimulation({PreparedStep, 1, PreparedStep}) == Outcome::ResidualExceeded,
          "F16 loose solve is rejected");
}
}

bool RunContinuumRuntimeSelfTests()
{
    Checker check;
    TestStandaloneMatch(check);
    TestRejection(check);
    TestChanges(check);
    TestLifetime(check);
    TestCatchUp(check);
    TestIndependence(check);
    TestFreeBody(check);
    if (check.m_Failures == 0)
    {
        std::cout << "Continuum runtime self-tests passed (F10-F16).\n";
    }
    return check.m_Failures == 0;
}
}
