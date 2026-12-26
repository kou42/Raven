#include "Raven/Physics/Tests/PhysicsConservationMonitorSelfTests.h"

#include "Raven/Core/CPUProfiler.h"
#include "Raven/Core/Memory/AllocationMeasurement.h"
#include "Raven/Physics/Astro/AstroConservation.h"
#include "Raven/Physics/Continuum/ContinuumConservation.h"
#include "Raven/Physics/Coupling/GridThermalCoupling.h"
#include "Raven/Physics/Debug/ConservationDebugReport.h"
#include "Raven/Physics/Electromagnetism/ElectromagneticConservation.h"
#include "Raven/Physics/Electromagnetism/GridElectromagnetism.h"
#include "Raven/Physics/Fluid/FluidConservation.h"
#include "Raven/Physics/Fluid/SPHSolver.h"
#include "Raven/Physics/PhysicsConservationMonitor.h"
#include "Raven/Physics/SoftBody/SoftBodySolver.h"
#include "Raven/Physics/Thermal/ThermalComponents.h"
#include "Raven/Scene/Scene.h"

#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <iostream>
#include <memory>
#include <optional>
#include <string>
#include <utility>

// PSI11: 複数Domainの収支をWorldのstepで評価する監視（I01〜I05）と、性能予算（I05・I06）を検証する。
namespace Raven::ph::tests
{
namespace
{
using Domain = MonitorDomain;
using External = MonitorExternalInput;
using MathVec3 = math::Vec3;
using Quantity = conservation::ConservedQuantity;
using Reason = MonitorReason;
using Report = ConservationMonitorReport;
using Row = ConservationMonitorRow;
using Vector = conservation::ConservationVector3;
using Verdict = conservation::ConservationVerdict;

constexpr float StepSeconds = 1.0f / 60.0f;
constexpr double SoftParticleMass = 0.5;
constexpr double GridHeatCapacity = 2.0;
constexpr float ParticleSpacing = 0.05f;
constexpr float RestDensity = 1000.0f;

struct StageSetup
{
    int m_FreeBodies = 1; // 何とも接触しない剛体。
    // 粒子をx軸に並べ、剛体も同じ軸を進める。0でなければ、代わりに1辺の数だけ並べた立方体を使う。
    int m_FluidSide = 0;
    int m_FluidLine = 12;
    int m_SoftParticles = 1;
    // 剛体の表面（半径1と接触の厚さ）から始めると、最初の反作用だけで静止する。
    // 離れて始めると、めり込みの補正で得た速度のまま遠ざかる。
    float m_SoftStart = 1.005f;
    // 粘性力は粒子を結ぶ線に沿わず、角運動量を変える。角運動量の収支が閉じる場面では0にする。
    float m_Viscosity = 0.0f;
    float m_PressureStiffness = 1.0f;
    // 粒子群へ向かって進む剛体。
    float m_FluidBodyMass = 2.0f;
    float m_FluidBodyRadius = 0.2f;
    float m_StepSeconds = StepSeconds;
};

Entity CreateBody(Scene& scene, MathVec3 position, MathVec3 velocity, float radius)
{
    TransformComponent transform;
    transform.Position = position;
    RigidBodyComponent body;
    body.SetMass(2.0f);
    body.LinearVelocity = velocity;
    body.AngularVelocity = {0.1f, 0.3f, -0.2f};
    body.UseGravity = false;
    body.AllowSleep = false;
    body.LinearDamping = 0.0f;
    body.AngularDamping = 0.0f;
    ColliderComponent collider;
    collider.Type = ColliderType::Sphere;
    collider.Radius = radius;
    return scene.GetPhysicsWorld().CreateCenterOfMassBody(scene, transform, body, collider);
}

// 重力と減衰のない剛体、SPH、Soft Bodyと、それらの連成。初期値は毎回同じ。
class Stage final : public FluidSimulationParticipant, public SoftBodySimulationParticipant
{
public:
    explicit Stage(const StageSetup& setup = {}) : m_Setup(setup)
    {
        auto& world = m_Scene.GetPhysicsSimulationWorld();
        if (setup.m_FluidSide + setup.m_FluidLine > 0)
        {
            BuildFluid(world);
        }
        if (setup.m_SoftParticles > 0)
        {
            BuildSoftBody(world);
        }
        constexpr int RowLength = 8;
        for (int i = 0; i < setup.m_FreeBodies; ++i)
        {
            const MathVec3 position{4.0f * static_cast<float>(i % RowLength), 20.0f + 4.0f * static_cast<float>(i / RowLength), 0.0f};
            m_Bodies.push_back(CreateBody(m_Scene, position, {0.1f, 0.2f, 0.0f}, 1.0f));
        }
    }

    ~Stage() override
    {
        auto& world = m_Scene.GetPhysicsSimulationWorld();
        world.SetConservationMonitor(nullptr);
        world.ClearRigidSoftSphereColliderBindings();
        world.GetSoftBodyWorld().UnregisterSimulationParticipant(*this);
        world.GetFluidWorld().Clear();
    }

    Stage(const Stage&) = delete;
    Stage& operator=(const Stage&) = delete;

    PhysicsSimulationWorld& GetWorld()
    {
        return m_Scene.GetPhysicsSimulationWorld();
    }

    void Step()
    {
        GetWorld().StepSimulation(m_Scene, m_Setup.m_StepSeconds);
    }

    bool Select(PhysicsConservationMonitor& monitor)
    {
        bool isAdded = true;
        for (const auto body : m_Bodies)
        {
            isAdded = isAdded && monitor.AddRigidBody({body.GetHandle(), External::None}).has_value();
        }
        if (m_Particles.empty() == false)
        {
            m_FluidOwner = monitor.AddFluid({&m_Particles, External::None}).value_or(0);
            isAdded = isAdded && m_FluidOwner != 0;
        }
        if (m_Setup.m_SoftParticles > 0)
        {
            m_SoftOwner = monitor.AddSoftBody(m_Scene, MakeSoftSource()).value_or(0);
            isAdded = isAdded && m_SoftOwner != 0;
        }
        return isAdded;
    }

    SoftBodyMonitorSource MakeSoftSource() const
    {
        SoftBodyMonitorSource source;
        source.m_pSolver = &m_Solver;
        source.m_Entity = m_Soft.GetHandle();
        source.m_Frame.m_Position = {m_SoftPosition.x, m_SoftPosition.y, m_SoftPosition.z};
        source.m_Masses.assign(m_Solver.GetParticles().size(), SoftParticleMass);
        source.m_ExternalInput = External::None;
        return source;
    }

    void SimulateFluid(float fixedDeltaTime) override
    {
        m_Fluid.Step(m_Particles, fixedDeltaTime);
        if (m_DuringStep)
        {
            m_DuringStep();
        }
    }

    void SimulateSoftBody(float fixedDeltaTime) override
    {
        m_Solver.Step(fixedDeltaTime);
    }

    bool HasSameState(const Stage& other) const
    {
        const auto isSameFluid = [](const FluidParticle& a, const FluidParticle& b)
        {
            return a.Position == b.Position && a.Velocity == b.Velocity;
        };
        const auto isSameSoft = [](const SoftBodyParticle& a, const SoftBodyParticle& b)
        {
            return a.Position == b.Position && a.Velocity == b.Velocity;
        };
        const auto isSameBody = [](Entity a, Entity b)
        {
            const auto& left = a.GetComponent<RigidBodyComponent>();
            const auto& right = b.GetComponent<RigidBodyComponent>();
            return left.LinearVelocity == right.LinearVelocity && left.AngularVelocity == right.AngularVelocity
                && a.GetComponent<TransformComponent>().Position == b.GetComponent<TransformComponent>().Position;
        };
        return std::ranges::equal(m_Particles, other.m_Particles, isSameFluid)
            && std::ranges::equal(m_Solver.GetParticles(), other.m_Solver.GetParticles(), isSameSoft)
            && std::ranges::equal(m_Bodies, other.m_Bodies, isSameBody);
    }

    StageSetup m_Setup;
    Scene m_Scene;
    std::vector<Entity> m_Bodies;
    std::vector<FluidParticle> m_Particles;
    SoftBodySolver m_Solver;
    Entity m_Soft;
    MathVec3 m_SoftPosition{0.0f, -20.0f, 0.5f};
    std::uint64_t m_FluidOwner = 0;
    std::uint64_t m_SoftOwner = 0;
    std::function<void()> m_DuringStep;

private:
    void BuildFluid(PhysicsSimulationWorld& world)
    {
        SPHSettings settings;
        settings.Gravity = {};
        settings.RestDensity = RestDensity;
        settings.Viscosity = m_Setup.m_Viscosity;
        settings.PressureStiffness = m_Setup.m_PressureStiffness;
        m_Fluid.SetSettings(settings);
        const int side = m_Setup.m_FluidSide;
        const int count = side > 0 ? side * side * side : m_Setup.m_FluidLine;
        const int row = side > 0 ? side : count;
        for (int i = 0; i < count; ++i)
        {
            FluidParticle particle;
            particle.Position = {ParticleSpacing * static_cast<float>(i % row),
                ParticleSpacing * static_cast<float>(i / row % row), ParticleSpacing * static_cast<float>(i / row / row)};
            particle.Velocity = {0.2f, side > 0 ? 0.1f : 0.0f, 0.0f};
            particle.Mass = RestDensity * ParticleSpacing * ParticleSpacing * ParticleSpacing;
            m_Particles.push_back(particle);
        }
        // 粒子群へ向かって進む剛体。
        const float extent = ParticleSpacing * static_cast<float>(row - 1);
        const MathVec3 offset = side > 0 ? MathVec3{0.0f, 0.5f * extent, 0.4f * extent} : MathVec3{};
        const float radius = m_Setup.m_FluidBodyRadius;
        constexpr float Gap = 0.02f;
        m_Bodies.push_back(CreateBody(m_Scene, MathVec3{extent + radius + Gap, 0.0f, 0.0f} + offset, {-1.0f, 0.0f, 0.0f}, radius));
        m_Bodies.back().GetComponent<RigidBodyComponent>().SetMass(m_Setup.m_FluidBodyMass);
        m_FluidBinding.Particles = &m_Particles;
        m_FluidBinding.StaticColliderCouplingEnabled = false;
        m_FluidBinding.RigidBodySettings.DragCoefficient = side > 0 ? 0.2f : 0.0f;
        world.GetFluidWorld().RegisterSimulationParticipant(*this);
        world.GetFluidWorld().RegisterCouplingBinding(m_FluidBinding);
    }

    void BuildSoftBody(PhysicsSimulationWorld& world)
    {
        m_Bodies.push_back(CreateBody(m_Scene, m_SoftPosition, {}, 1.0f));
        m_Soft = m_Scene.CreateEntity("Soft");
        m_Soft.GetComponent<TransformComponent>().Position = m_SoftPosition;
        m_Solver.SetGravity({});
        const auto collider = m_Solver.AddSphereCollider({}, 1.0f);
        m_Solver.SetSphereExchangeMeasurementEnabled(true);
        for (int i = 0; i < m_Setup.m_SoftParticles; ++i)
        {
            const float side = 0.1f * static_cast<float>(i % 8);
            const float height = 0.1f * static_cast<float>(i / 8);
            const auto index = m_Solver.AddParticle({m_Setup.m_SoftStart + height, side, 0.05f * side}, static_cast<float>(1.0 / SoftParticleMass));
            m_Solver.GetParticles()[index].Velocity = {-1.0f, 0.0f, 0.0f};
            if (i % 8 != 0)
            {
                m_Solver.AddDistanceConstraint(index - 1, index, 1e-5f);
            }
        }
        RigidSoftSphereColliderBinding binding;
        binding.SourceRigidEntity = m_Bodies.back().GetHandle();
        binding.TargetSoftBodyEntity = m_Soft.GetHandle();
        binding.TargetSolver = &m_Solver;
        binding.TargetColliderIndex = collider;
        binding.ReactionEnabled = true;
        world.RegisterRigidSoftSphereColliderBinding(binding);
        world.GetSoftBodyWorld().RegisterSimulationParticipant(*this);
    }

    SPHSolver m_Fluid;
    FluidCouplingBinding m_FluidBinding;
};

const Row* Find(const Report* pReport, std::uint64_t owner, Quantity quantity)
{
    if (pReport == nullptr)
    {
        return nullptr;
    }
    const auto row = std::ranges::find_if(pReport->m_Rows, [&](const Row& value)
    {
        return value.m_OwnerId == owner && value.m_Quantity == quantity && value.m_IsJudged;
    });
    return row != pReport->m_Rows.end() ? &*row : nullptr;
}

bool HasPassed(const Report* pReport, std::uint64_t owner, Quantity quantity)
{
    const auto* pRow = Find(pReport, owner, quantity);
    return pRow != nullptr && pRow->m_Verdict == Verdict::Pass && pRow->m_Reason == Reason::None;
}

bool IsNotEvaluated(const Report* pReport, std::uint64_t owner, Quantity quantity, Reason reason)
{
    const auto* pRow = Find(pReport, owner, quantity);
    return pRow != nullptr && pRow->m_Verdict == Verdict::NotEvaluated && pRow->m_Reason == reason;
}

ConservationMonitorSettings EveryStep()
{
    ConservationMonitorSettings settings;
    settings.m_SamplingInterval = 1;
    settings.m_Origin = {1.0, 2.0, -1.0};
    return settings;
}

bool Check(bool isPassed, const char* pName)
{
    if (isPassed == false)
    {
        std::cerr << "[ConservationMonitor] failed: " << pName << '\n';
    }
    return isPassed;
}

void PrintProblems(const Report* pReport)
{
    if (pReport == nullptr)
    {
        std::cerr << "[ConservationMonitor] no report\n";
        return;
    }
    std::cerr << FormatConservationReport(*pReport) << '\n';
    for (const auto& row : pReport->m_Rows)
    {
        if (row.m_IsJudged && row.m_Verdict != Verdict::Pass)
        {
            std::cerr << FormatConservationRow(row) << '\n';
        }
    }
}

const Report* StepAndGet(Stage& stage, const PhysicsConservationMonitor& monitor)
{
    stage.Step();
    return monitor.GetReport(stage.m_Scene);
}

bool HasReason(const Report* pReport, Reason reason)
{
    return pReport != nullptr && pReport->m_Verdict == Verdict::NotEvaluated && pReport->m_Reason == reason
        && pReport->m_Rows.empty();
}

double GetLength(const conservation::ObservationValue& value)
{
    if (const auto* pScalar = std::get_if<double>(&value))
    {
        return std::abs(*pScalar);
    }
    const auto& vector = std::get<Vector>(value);
    return std::hypot(vector.m_X, vector.m_Y, vector.m_Z);
}

double GetDistance(const conservation::ObservationValue& left, const conservation::ObservationValue& right)
{
    if (const auto* pScalar = std::get_if<double>(&left))
    {
        return std::abs(*pScalar - std::get<double>(right));
    }
    const auto& a = std::get<Vector>(left);
    const auto& b = std::get<Vector>(right);
    return std::hypot(a.m_X - b.m_X, a.m_Y - b.m_Y, a.m_Z - b.m_Z);
}

// 天体と電荷は、Worldのstepで変わらない状態を観測する。
struct FieldSources
{
    std::vector<AstroBodyState> m_Bodies{{{1, 1}, {-2, 0, 0}, {0, 1, 0}, 3.0}, {{2, 1}, {2, 0, 0}, {0, -1, 0}, 3.0}};
    ElectricChargeComponent m_Charge{2e-6, true};

    bool Select(PhysicsConservationMonitor& monitor)
    {
        ObservationMonitorSource astro;
        astro.m_Domain = Domain::Astro;
        astro.m_Judged = {Quantity::Mass};
        astro.m_ExternalInput = External::None;
        astro.m_Observe = [this](const auto& stamp, auto& collector)
        {
            const AstroBodySet set{AstroId, 1, 1, 1, 1, m_Bodies, {}, AstroForceModel::Direct, {}};
            return ObserveAstroBodies(set, stamp, collector).m_Snapshot;
        };
        ObservationMonitorSource electric;
        electric.m_Domain = Domain::Electromagnetism;
        electric.m_Judged = {Quantity::ElectricCharge};
        electric.m_ExternalInput = External::None;
        electric.m_Observe = [this](const auto& stamp, auto& collector)
        {
            const PointChargeSource charge{{ElectricId, 1, 1, 1, 1}, m_Charge};
            return ObserveElectromagnetism({1, {&charge, 1}, {}, nullptr}, stamp, collector).m_Snapshot;
        };
        m_AstroOwner = monitor.AddObservation(astro).value_or(0);
        m_ElectricOwner = monitor.AddObservation(electric).value_or(0);
        return m_AstroOwner != 0 && m_ElectricOwner != 0;
    }

    static constexpr std::uint64_t AstroId = 101;
    static constexpr std::uint64_t ElectricId = 102;
    std::uint64_t m_AstroOwner = 0;
    std::uint64_t m_ElectricOwner = 0;
};

// I01: 異なるDomainを1つの報告にまとめ、同じ対象を二重に数えない。
bool TestDomains()
{
    Stage stage;
    FieldSources fields;
    PhysicsConservationMonitor monitor(EveryStep());
    if (stage.Select(monitor) == false || fields.Select(monitor) == false)
    {
        return Check(false, "I01 select");
    }
    const bool isUnique = monitor.AddRigidBody({stage.m_Bodies[0].GetHandle(), External::None}).has_value() == false
        && monitor.AddFluid({&stage.m_Particles, External::None}).has_value() == false
        && monitor.AddSoftBody(stage.m_Scene, stage.MakeSoftSource()).has_value() == false
        && monitor.AddRigidBody({}).has_value() == false && monitor.AddFluid({}).has_value() == false;
    ObservationMonitorSource mechanical;
    mechanical.m_Domain = Domain::Fluid;
    mechanical.m_Observe = [](const auto& stamp, auto& collector)
    {
        return collector.Collect({stamp, 1, {}, {}, {}}, {});
    };
    // 交換を持つDomainを観測だけで登録すると、系の合計から漏れる。
    const bool isRejected = monitor.AddObservation(mechanical).has_value() == false;

    stage.GetWorld().SetConservationMonitor(&monitor);
    const auto* pReport = StepAndGet(stage, monitor);
    if (pReport == nullptr || pReport->m_Verdict != Verdict::Pass)
    {
        PrintProblems(pReport);
        return Check(false, "I01 verdict");
    }
    double mass = 0.0;
    for (std::uint64_t owner = 1; owner < fields.m_AstroOwner; ++owner)
    {
        mass += std::get<double>(*Find(pReport, owner, Quantity::Mass)->m_After);
    }
    const double systemMass = std::get<double>(*Find(pReport, 0, Quantity::Mass)->m_After);
    const double expected = 2.0 * static_cast<double>(stage.m_Bodies.size()) + SoftParticleMass
        + static_cast<double>(stage.m_Particles.size()) * static_cast<double>(stage.m_Particles[0].Mass);
    const bool isMassPassed = std::abs(systemMass - expected) <= 1e-9 && std::abs(mass - expected) <= 1e-9;
    const bool isFieldPassed = HasPassed(pReport, fields.m_AstroOwner, Quantity::Mass)
        && HasPassed(pReport, fields.m_ElectricOwner, Quantity::ElectricCharge);
    // 向きの異なる運動量が相殺しても、尺度は質点ごとの大きさの和で決まる。
    double angularScale = 0.0;
    for (const auto& particle : stage.m_Particles)
    {
        const math::DVec3 arm{static_cast<double>(particle.Position.x) - 1.0, static_cast<double>(particle.Position.y) - 2.0,
            static_cast<double>(particle.Position.z) + 1.0};
        const math::DVec3 velocity{particle.Velocity.x, particle.Velocity.y, particle.Velocity.z};
        angularScale += arm.Length() * static_cast<double>(particle.Mass) * velocity.Length();
    }
    // 尺度はstep前後の大きい方なので、step後だけの値以上になる。
    const auto threshold = Find(pReport, stage.m_FluidOwner, Quantity::AngularMomentum)->m_Threshold.value_or(0.0);
    const double expectedThreshold = 1e-6 + 2e-5 * angularScale;
    const bool isScalePassed = threshold >= expectedThreshold && threshold <= 1.5 * expectedThreshold;
    // 全エネルギーは一部の項しか観測しない。値は示すが、合否は出さない。
    const bool isEnergyInformative = std::ranges::any_of(pReport->m_Rows, [](const Row& row)
    {
        return row.m_Quantity == Quantity::Energy;
    }) && std::ranges::none_of(pReport->m_Rows, [](const Row& row)
    {
        return row.m_Quantity == Quantity::Energy && (row.m_IsJudged || row.m_Verdict != Verdict::NotEvaluated
            || row.m_Reason != Reason::ModelNotCovered);
    });
    const auto before = pReport->m_Before;
    const auto after = pReport->m_After;
    const bool isStampPassed = before.m_Phase == conservation::ObservationPhase::Before
        && after.m_Phase == conservation::ObservationPhase::After && before.m_Epoch == after.m_Epoch
        && before.m_Context.m_Tick == 0 && after.m_Context.m_Tick == 1
        && after.m_Context.m_TimeSeconds == static_cast<double>(StepSeconds);
    // 状態が変われば合格にならない。
    fields.m_Charge.ChargeCoulombs = 2e-6;
    stage.m_DuringStep = [&]
    {
        fields.m_Charge.ChargeCoulombs = 3e-6;
    };
    const auto* pChanged = StepAndGet(stage, monitor);
    const auto* pCharge = Find(pChanged, fields.m_ElectricOwner, Quantity::ElectricCharge);
    const bool isChangeFound = pCharge != nullptr && pCharge->m_Verdict == Verdict::Fail
        && pChanged->m_Verdict == Verdict::Fail;
    return Check(isUnique && isRejected, "I01 duplicate owners") && Check(isMassPassed, "I01 mass")
        && Check(isFieldPassed, "I01 fields") && Check(isScalePassed, "I01 angular scale") && Check(isEnergyInformative, "I01 energy")
        && Check(isStampPassed, "I01 stamp") && Check(isChangeFound, "I01 charge change");
}

// I02: 連成する両側の運動量の授受と、未計測の入力がある場合の扱い。
bool TestMomentumExchange()
{
    Stage stage;
    PhysicsConservationMonitor monitor(EveryStep());
    if (stage.Select(monitor) == false)
    {
        return Check(false, "I02 select");
    }
    stage.GetWorld().SetConservationMonitor(&monitor);
    double fluidExchange = 0.0;
    double softExchange = 0.0;
    bool isPassed = true;
    constexpr int Steps = 60;
    for (int i = 0; i < Steps; ++i)
    {
        const auto* pReport = StepAndGet(stage, monitor);
        isPassed = isPassed && pReport != nullptr && pReport->m_Verdict == Verdict::Pass;
        if (isPassed)
        {
            fluidExchange += GetLength(*Find(pReport, stage.m_FluidOwner, Quantity::LinearMomentum)->m_Net);
            softExchange += GetLength(*Find(pReport, stage.m_SoftOwner, Quantity::LinearMomentum)->m_Net);
        }
    }
    const bool isExchanged = fluidExchange > 1e-3 && softExchange > 1e-3;

    // 片側だけを選ぶと、相手から受けた力積は系の外からの入力になる。
    Stage partial;
    PhysicsConservationMonitor fluidOnly(EveryStep());
    const auto fluid = fluidOnly.AddFluid({&partial.m_Particles, External::None});
    partial.GetWorld().SetConservationMonitor(&fluidOnly);
    double external = 0.0;
    bool isPartialPassed = fluid.has_value();
    for (int i = 0; i < Steps && isPartialPassed; ++i)
    {
        const auto* pReport = StepAndGet(partial, fluidOnly);
        isPartialPassed = pReport != nullptr && pReport->m_Verdict == Verdict::Pass;
        if (isPartialPassed)
        {
            external += GetLength(*Find(pReport, 0, Quantity::LinearMomentum)->m_Net);
        }
    }
    return Check(isPassed, "I02 momentum") && Check(isExchanged, "I02 momentum exchange exists")
        && Check(isPartialPassed && external > 1e-3, "I02 partial selection");
}

// I03: 法線と運動が平行でない多数の接触と抗力でも、運動量と角運動量を交換する。
bool TestObliqueContacts()
{
    StageSetup setup;
    setup.m_FluidSide = 5;
    setup.m_SoftParticles = 8;
    Stage stage(setup);
    PhysicsConservationMonitor monitor(EveryStep());
    if (stage.Select(monitor) == false)
    {
        return Check(false, "I03 oblique select");
    }
    stage.GetWorld().SetConservationMonitor(&monitor);
    double fluidExchange = 0.0;
    double softExchange = 0.0;
    double maximumRatio = 0.0;
    bool isPassed = true;
    // 接触がほぼ終わり、交換する力積が小さくなると、floatの丸めが判定の幅（力積の2e-5倍）を超える。衝突の間だけを調べる。
    constexpr int Steps = 20;
    for (int i = 0; i < Steps && isPassed; ++i)
    {
        const auto* pReport = StepAndGet(stage, monitor);
        isPassed = pReport != nullptr && pReport->m_Verdict == Verdict::Pass;
        if (isPassed == false)
        {
            PrintProblems(pReport);
            break;
        }
        const auto& row = *Find(pReport, 0, Quantity::AngularMomentum);
        maximumRatio = std::max(maximumRatio, *row.m_Norm / *row.m_Threshold);
        fluidExchange += GetLength(*Find(pReport, stage.m_FluidOwner, Quantity::AngularMomentum)->m_Net);
        softExchange += GetLength(*Find(pReport, stage.m_SoftOwner, Quantity::AngularMomentum)->m_Net);
    }
    std::cout << "[ConservationMonitor] oblique angular max/threshold=" << maximumRatio << " fluid_exchange=" << fluidExchange
        << " soft_exchange=" << softExchange << '\n';
    return Check(isPassed && fluidExchange > 1e-3 && softExchange > 1e-3, "I03 oblique contacts");
}

bool TestUnmeasuredExchange()
{
    // Soft側を計測しなければ、剛体側の記録だけでは合格にしない。
    Stage soft;
    soft.m_Solver.SetSphereExchangeMeasurementEnabled(false);
    PhysicsConservationMonitor softMonitor(EveryStep());
    bool isPassed = soft.Select(softMonitor);
    soft.GetWorld().SetConservationMonitor(&softMonitor);
    const auto* pSoft = StepAndGet(soft, softMonitor);
    isPassed = Check(isPassed && IsNotEvaluated(pSoft, 0, Quantity::LinearMomentum, Reason::ExchangeIncomplete)
        && HasPassed(pSoft, 0, Quantity::Mass) && pSoft->m_Verdict == Verdict::NotEvaluated, "I02 soft unmeasured");

    // 利用者が使っている記録は置き換えない。
    Stage used;
    FluidRigidBodyExchangeLog userLog(1024);
    used.GetWorld().GetFluidWorld().SetExchangeLog(&userLog);
    PhysicsConservationMonitor usedMonitor(EveryStep());
    bool isUsed = used.Select(usedMonitor);
    used.GetWorld().SetConservationMonitor(&usedMonitor);
    const auto* pUsed = StepAndGet(used, usedMonitor);
    isUsed = isUsed && IsNotEvaluated(pUsed, 0, Quantity::LinearMomentum, Reason::ExchangeLogInUse)
        && used.GetWorld().GetFluidWorld().GetExchangeLog() == &userLog && userLog.GetStep() == 1
        && used.GetWorld().GetSoftRigidBodyExchangeLog() == nullptr;
    used.GetWorld().GetFluidWorld().SetExchangeLog(nullptr);
    SoftRigidBodyExchangeLog userSoftLog(64);
    used.GetWorld().SetSoftRigidBodyExchangeLog(&userSoftLog);
    const auto* pSoftUsed = StepAndGet(used, usedMonitor);
    isUsed = isUsed && IsNotEvaluated(pSoftUsed, 0, Quantity::LinearMomentum, Reason::ExchangeLogInUse)
        && used.GetWorld().GetSoftRigidBodyExchangeLog() == &userSoftLog
        && used.GetWorld().GetFluidWorld().GetExchangeLog() == nullptr;
    used.GetWorld().SetSoftRigidBodyExchangeLog(nullptr);
    isPassed = Check(isUsed, "I02 log in use") && isPassed;

    // 外力の有無を宣言していない対象が1つでもあれば、全体を評価しない。
    Stage undeclared;
    PhysicsConservationMonitor undeclaredMonitor(EveryStep());
    bool isUndeclared = undeclaredMonitor.AddFluid({&undeclared.m_Particles}).has_value()
        && undeclaredMonitor.AddRigidBody({undeclared.m_Bodies[0].GetHandle(), External::None}).has_value();
    undeclared.GetWorld().SetConservationMonitor(&undeclaredMonitor);
    const auto* pUndeclared = StepAndGet(undeclared, undeclaredMonitor);
    isUndeclared = isUndeclared && IsNotEvaluated(pUndeclared, 0, Quantity::LinearMomentum, Reason::UnmeasuredInput)
        && IsNotEvaluated(pUndeclared, 1, Quantity::LinearMomentum, Reason::UnmeasuredInput)
        && HasPassed(pUndeclared, 2, Quantity::LinearMomentum) && pUndeclared->m_Verdict == Verdict::NotEvaluated;
    isPassed = Check(isUndeclared, "I02 undeclared input") && isPassed;

    // 宣言より剛体の設定を優先する。
    Stage gravity;
    gravity.m_Bodies.back().GetComponent<RigidBodyComponent>().UseGravity = true;
    PhysicsConservationMonitor gravityMonitor(EveryStep());
    const bool isGravitySelected = gravity.Select(gravityMonitor);
    gravity.GetWorld().SetConservationMonitor(&gravityMonitor);
    const auto* pGravity = StepAndGet(gravity, gravityMonitor);
    return Check(isGravitySelected && IsNotEvaluated(pGravity, 0, Quantity::LinearMomentum, Reason::UnmeasuredInput)
        && pGravity->m_Verdict == Verdict::NotEvaluated, "I02 gravity") && isPassed;
}

// 剛体同士の接触の力積は記録されない。両方を選ぶと系の内部で相殺し、片方だけなら評価しない。
bool TestRigidContact()
{
    StageSetup setup;
    setup.m_FreeBodies = 0;
    setup.m_FluidLine = 0;
    setup.m_SoftParticles = 0;
    const auto run = [&](bool isBothSelected)
    {
        Stage stage(setup);
        const auto a = CreateBody(stage.m_Scene, {-1.05f, 0, 0}, {1, 0, 0}, 1.0f);
        const auto b = CreateBody(stage.m_Scene, {1.05f, 0, 0}, {-1, 0, 0}, 1.0f);
        PhysicsConservationMonitor monitor(EveryStep());
        monitor.AddRigidBody({a.GetHandle(), External::None});
        if (isBothSelected)
        {
            monitor.AddRigidBody({b.GetHandle(), External::None});
        }
        stage.GetWorld().SetConservationMonitor(&monitor);
        int contacts = 0;
        bool isPassed = true;
        for (int i = 0; i < 10; ++i)
        {
            const auto* pReport = StepAndGet(stage, monitor);
            const bool hasContact = stage.m_Scene.GetPhysicsWorld().GetContactManifolds().empty() == false;
            contacts += hasContact ? 1 : 0;
            const auto expected = hasContact ? Reason::UnrecordedContact : Reason::None;
            const auto* pBody = Find(pReport, 1, Quantity::LinearMomentum);
            isPassed = isPassed && pBody != nullptr && pBody->m_Reason == expected
                && (hasContact == false || pBody->m_Verdict == Verdict::NotEvaluated);
            isPassed = isPassed && (isBothSelected || hasContact == false
                ? HasPassed(pReport, 0, Quantity::LinearMomentum)
                : IsNotEvaluated(pReport, 0, Quantity::LinearMomentum, Reason::UnrecordedContact));
        }
        return isPassed && contacts > 0;
    };
    return Check(run(true), "I02 internal rigid contact") && Check(run(false), "I02 external rigid contact");
}

struct ThermalStage
{
    ThermalStage()
    {
        const DenseSDFGrid grid{{0.5f, 0.5f, 0.0f}, {0.5f, 0.5f, 1.0f}, {4, 4, 2}};
        const std::vector<double> initial(grid.GetVoxelCount(), InitialGridKelvin);
        auto field = GridTemperatureField::Create(grid, GridHeatCapacity, 0.05, initial);
        if (field.has_value())
        {
            m_Coupling = std::make_shared<GridThermalCoupling>(std::move(*field));
            auto joule = std::make_shared<ElectromagneticPotentialResult>();
            joule->Grid = {{}, {1.0f, 1.0f, 2.0f}, {2, 2, 1}};
            joule->JouleHeat = {2.0, 4.0, 6.0, 8.0};
            m_IsReady = m_Coupling->SetJouleHeating(joule);
            m_Coupling->SetExchangeLog(&m_GridLog);
        }
        for (const float temperature : {400.0f, 300.0f})
        {
            Entity entity = m_Scene.CreateEntity("Heat");
            ThermalBodyComponent component;
            component.Body.Temperature = temperature;
            component.Body.Mass = 1.0f;
            component.Body.Material.SpecificHeatCapacity = 50.0f;
            entity.AddComponent<ThermalBodyComponent>(component);
            m_Bodies.push_back(entity);
        }
        ThermalContactComponent contact;
        contact.TargetEntity = m_Bodies[1].GetHandle();
        m_Bodies[0].AddComponent<ThermalContactComponent>(contact);
        ThermalConvectionComponent convection;
        convection.AmbientTemperature = 280.0f;
        m_Bodies[1].AddComponent<ThermalConvectionComponent>(convection);
        auto& world = m_Scene.GetPhysicsSimulationWorld();
        world.GetThermalWorld().SetExchangeLog(&m_BodyLog);
        world.SetGridThermalCoupling(m_Coupling);
        m_IsReady = m_IsReady && world.ConfigureGridThermalSchedule(true, 4);
    }

    ~ThermalStage()
    {
        auto& world = m_Scene.GetPhysicsSimulationWorld();
        world.SetConservationMonitor(nullptr);
        world.GetThermalWorld().SetExchangeLog(nullptr);
        if (m_Coupling != nullptr)
        {
            m_Coupling->SetExchangeLog(nullptr);
        }
    }

    ThermalStage(const ThermalStage&) = delete;
    ThermalStage& operator=(const ThermalStage&) = delete;

    bool Select(PhysicsConservationMonitor& monitor)
    {
        bool isAdded = m_IsReady;
        for (const auto body : m_Bodies)
        {
            isAdded = isAdded && monitor.AddThermalBody({body.GetHandle(), External::None}).has_value()
                && monitor.AddThermalBody({body.GetHandle(), External::None}).has_value() == false;
        }
        const ThermalGridMonitorSource grid{m_IsReady ? &m_Coupling->GetField() : nullptr, GridHeatCapacity, External::None};
        return isAdded && monitor.AddThermalGrid(grid).has_value() && monitor.AddThermalGrid(grid).has_value() == false;
    }

    static constexpr double InitialGridKelvin = 300.0;
    static constexpr std::uint64_t GridOwner = 3;
    Scene m_Scene;
    std::vector<Entity> m_Bodies;
    std::shared_ptr<GridThermalCoupling> m_Coupling;
    ThermalBodyExchangeLog m_BodyLog{8, 8};
    GridThermalExchangeLog m_GridLog{16};
    bool m_IsReady = false;
};

bool TestThermalExchange()
{
    ThermalStage stage;
    PhysicsConservationMonitor monitor(EveryStep());
    if (stage.Select(monitor) == false)
    {
        return Check(false, "I02 thermal select");
    }
    monitor.SetThermalLogs(&stage.m_BodyLog, &stage.m_GridLog);
    auto& world = stage.m_Scene.GetPhysicsSimulationWorld();
    world.SetConservationMonitor(&monitor);
    double heat = 0.0;
    double conducted = 0.0;
    bool isPassed = true;
    constexpr int Steps = 60;
    for (int i = 0; i < Steps; ++i)
    {
        world.StepSimulation(stage.m_Scene, StepSeconds);
        const auto* pReport = monitor.GetReport(stage.m_Scene);
        const bool isStepPassed = pReport != nullptr && pReport->m_Verdict == Verdict::Pass;
        if (isStepPassed == false && isPassed)
        {
            PrintProblems(pReport);
        }
        isPassed = isPassed && isStepPassed;
        if (isStepPassed)
        {
            heat += std::get<double>(*Find(pReport, ThermalStage::GridOwner, Quantity::Energy)->m_Net);
            conducted += std::get<double>(*Find(pReport, 1, Quantity::Energy)->m_Net);
        }
    }
    // 温度Gridと重なる範囲の発熱は 27 W。
    const double expected = 27.0 * Steps * static_cast<double>(StepSeconds);
    const bool isHeatPassed = std::abs(heat - expected) <= 1e-9 * expected && conducted < -1.0;
    isPassed = Check(isPassed, "I02 thermal") && Check(isHeatPassed, "I02 thermal amount");

    // 片方の記録がなければ、熱の全体を評価しない。
    monitor.SetThermalLogs(nullptr, &stage.m_GridLog);
    world.StepSimulation(stage.m_Scene, StepSeconds);
    const auto* pMissing = monitor.GetReport(stage.m_Scene);
    isPassed = Check(IsNotEvaluated(pMissing, 0, Quantity::Energy, Reason::ExchangeIncomplete)
        && pMissing->m_Verdict == Verdict::NotEvaluated, "I02 thermal unmeasured") && isPassed;
    monitor.SetThermalLogs(&stage.m_BodyLog, &stage.m_GridLog);
    world.StepSimulation(stage.m_Scene, StepSeconds);
    const auto* pRecovered = monitor.GetReport(stage.m_Scene);
    return Check(pRecovered != nullptr && pRecovered->m_Verdict == Verdict::Pass, "I02 thermal recovery") && isPassed;
}

// 監視は、既存の計算が収支を満たさない場面を不合格として示す。
bool TestViolation()
{
    Stage stage;
    PhysicsConservationMonitor monitor(EveryStep());
    bool isPassed = stage.Select(monitor);
    stage.GetWorld().SetConservationMonitor(&monitor);
    stage.m_DuringStep = [&]
    {
        stage.m_Bodies.back().GetComponent<RigidBodyComponent>().LinearVelocity.y += 0.01f;
    };
    const auto* pReport = StepAndGet(stage, monitor);
    const auto* pSystem = Find(pReport, 0, Quantity::LinearMomentum);
    const auto* pBody = Find(pReport, stage.m_Bodies.size(), Quantity::LinearMomentum);
    // 2 kg の剛体へ 0.01 m/s を加えた。
    isPassed = Check(isPassed && pSystem != nullptr && pSystem->m_Verdict == Verdict::Fail && pBody != nullptr
        && pBody->m_Verdict == Verdict::Fail && std::abs(pBody->m_Norm.value_or(0.0) - 0.02) < 1e-5
        && HasPassed(pReport, stage.m_FluidOwner, Quantity::LinearMomentum) && pReport->m_Verdict == Verdict::Fail,
        "I02 violation");

    // 旧監査 G05: 密度の異なる粒子対でも、粘性力は相殺して運動量を保つ。
    StageSetup setup;
    setup.m_FluidSide = 5;
    setup.m_SoftParticles = 0;
    setup.m_Viscosity = 0.1f;
    Stage viscous(setup);
    for (auto& particle : viscous.m_Particles)
    {
        particle.Velocity.x = 0.2f + 10.0f * particle.Position.y * particle.Position.y;
    }
    PhysicsConservationMonitor viscousMonitor(EveryStep());
    const bool isSelected = viscous.Select(viscousMonitor);
    viscous.GetWorld().SetConservationMonitor(&viscousMonitor);
    const auto* pViscous = StepAndGet(viscous, viscousMonitor);
    const auto* pFluid = Find(pViscous, viscous.m_FluidOwner, Quantity::LinearMomentum);
    if (pFluid != nullptr)
    {
        std::cout << "[ConservationMonitor] G05 viscosity: " << FormatConservationRow(*pFluid) << '\n';
    }
    return Check(isSelected && pFluid != nullptr && pFluid->m_Verdict == Verdict::Pass, "I02 G05 viscosity") && isPassed;
}

struct Residual
{
    double m_Maximum = 0.0;
    double m_Last = 0.0;
    double m_SquareSum = 0.0;
    double m_MaximumRatio = 0.0;
    std::optional<conservation::ObservationValue> m_First;
    double m_Cumulative = 0.0;
};

// I03: 毎stepを判定し、100、1000、10000 stepの時点の残差を記録する。
bool TestLongRun(float stepSeconds)
{
    constexpr std::array Checkpoints{100, 1000, 10000};
    constexpr std::array Quantities{Quantity::Mass, Quantity::LinearMomentum, Quantity::AngularMomentum};
    StageSetup setup;
    setup.m_StepSeconds = stepSeconds;
    Stage stage(setup);
    PhysicsConservationMonitor monitor(EveryStep());
    if (stage.Select(monitor) == false)
    {
        return Check(false, "I03 select");
    }
    stage.GetWorld().SetConservationMonitor(&monitor);
    std::array<Residual, Quantities.size()> residuals;
    std::size_t records = 0;
    int failures = 0;
    std::size_t next = 0;
    for (int step = 1; step <= Checkpoints.back(); ++step)
    {
        const auto* pReport = StepAndGet(stage, monitor);
        if (pReport == nullptr || pReport->m_Verdict != Verdict::Pass)
        {
            if (failures++ == 0)
            {
                PrintProblems(pReport);
            }
            continue;
        }
        records += pReport->m_LedgerRecords;
        for (std::size_t i = 0; i < Quantities.size(); ++i)
        {
            const auto& row = *Find(pReport, 0, Quantities[i]);
            auto& residual = residuals[i];
            if (residual.m_First.has_value() == false)
            {
                residual.m_First = row.m_Before;
            }
            residual.m_Last = *row.m_Norm;
            residual.m_Maximum = std::max(residual.m_Maximum, residual.m_Last);
            residual.m_MaximumRatio = std::max(residual.m_MaximumRatio, residual.m_Last / *row.m_Threshold);
            residual.m_SquareSum += residual.m_Last * residual.m_Last;
            // 系の外との交換がないため、最初からの変化が累積の残差になる。合否には使わない。
            residual.m_Cumulative = GetDistance(*row.m_After, *residual.m_First);
        }
        if (step == Checkpoints[next])
        {
            for (std::size_t i = 0; i < Quantities.size(); ++i)
            {
                const auto& residual = residuals[i];
                std::cout << "[ConservationMonitor] steps=" << step << " dt=" << stepSeconds << " quantity="
                    << conservation::GetConservedQuantityInfo(Quantities[i])->m_SIUnit << " max=" << residual.m_Maximum
                    << " last=" << residual.m_Last << " rms=" << std::sqrt(residual.m_SquareSum / step)
                    << " cumulative=" << residual.m_Cumulative << " max/threshold=" << residual.m_MaximumRatio
                    << " records=" << records << '\n';
            }
            next = std::min(next + 1, Checkpoints.size() - 1);
        }
    }
    const auto& statistics = monitor.GetStatistics();
    const auto count = static_cast<std::uint64_t>(Checkpoints.back());
    const bool isCounted = statistics.m_Steps == count && statistics.m_Samples == count
        && statistics.m_Discarded == count - monitor.GetSettings().m_HistoryCapacity;
    return Check(failures == 0 && records > 0, "I03 long run") && Check(isCounted, "I03 statistics");
}

// I04: 評価できないstepの理由と、その後の回復。
bool TestRejectedSteps()
{
    Stage stage;
    PhysicsConservationMonitor monitor(EveryStep());
    if (stage.Select(monitor) == false)
    {
        return Check(false, "I04 select");
    }
    auto& world = stage.GetWorld();
    world.SetConservationMonitor(&monitor);
    const auto recovers = [&]
    {
        const auto* pReport = StepAndGet(stage, monitor);
        return pReport != nullptr && pReport->m_Verdict == Verdict::Pass
            && world.GetFluidWorld().GetExchangeLog() == nullptr && world.GetSoftRigidBodyExchangeLog() == nullptr;
    };
    world.StepSimulation(stage.m_Scene, 0.0f);
    bool isPassed = Check(HasReason(monitor.GetReport(stage.m_Scene), Reason::InvalidDeltaTime) && recovers(),
        "I04 invalid delta time");

    // 親のScaleが0の間は、子の姿勢を確定できない。
    Entity parent = stage.m_Scene.CreateEntity("Parent");
    Entity child = stage.m_Scene.CreateEntity("Child");
    isPassed = Check(stage.m_Scene.SetEntityParent(child.GetHandle(), parent.GetHandle())
        && stage.m_Scene.EnableLocalTransform(child.GetHandle()) && recovers(), "I04 parent") && isPassed;
    parent.GetComponent<TransformComponent>().Scale.x = 0.0f;
    stage.Step();
    isPassed = Check(HasReason(monitor.GetReport(stage.m_Scene), Reason::InputTransform), "I04 input transform") && isPassed;
    parent.GetComponent<TransformComponent>().Scale.x = 1.0f;
    isPassed = Check(recovers(), "I04 input transform recovery") && isPassed;

    stage.m_DuringStep = [&]
    {
        parent.GetComponent<TransformComponent>().Scale.x = 0.0f;
    };
    stage.Step();
    stage.m_DuringStep = nullptr;
    isPassed = Check(HasReason(monitor.GetReport(stage.m_Scene), Reason::OutputTransform), "I04 output transform") && isPassed;
    parent.GetComponent<TransformComponent>().Scale.x = 1.0f;
    isPassed = Check(recovers(), "I04 output transform recovery") && isPassed;

    // step中に別のstepを始めると、外側の区間は端点が揃わない。
    bool isNested = false;
    stage.m_DuringStep = [&]
    {
        if (isNested == false)
        {
            isNested = true;
            stage.Step();
        }
    };
    stage.Step();
    stage.m_DuringStep = nullptr;
    isPassed = Check(HasReason(monitor.GetReport(stage.m_Scene, 1), Reason::InterruptedStep) && recovers(),
        "I04 interrupted step") && isPassed;

    // step中に外すと、そのstepを評価せず、接続した記録も残さない。
    const auto samples = monitor.GetStatistics().m_Samples;
    const auto* pLatest = monitor.GetReport(stage.m_Scene);
    stage.m_DuringStep = [&]
    {
        world.SetConservationMonitor(nullptr);
    };
    stage.Step();
    stage.m_DuringStep = nullptr;
    isPassed = Check(monitor.GetStatistics().m_Samples == samples + 1 && monitor.GetReport(stage.m_Scene) == pLatest
        && world.GetFluidWorld().GetExchangeLog() == nullptr && world.GetSoftRigidBodyExchangeLog() == nullptr,
        "I04 detach during step") && isPassed;
    world.SetConservationMonitor(&monitor);
    isPassed = Check(recovers(), "I04 detach recovery") && isPassed;

    // step中に外して破棄しても、Worldは古い参照を使わない（ASanで検出する）。
    auto temporary = std::make_unique<PhysicsConservationMonitor>(EveryStep());
    isPassed = Check(stage.Select(*temporary), "I04 temporary select") && isPassed;
    world.SetConservationMonitor(temporary.get());
    stage.m_DuringStep = [&]
    {
        world.SetConservationMonitor(nullptr);
        temporary.reset();
    };
    stage.Step();
    stage.m_DuringStep = nullptr;
    world.SetConservationMonitor(&monitor);
    isPassed = Check(recovers(), "I04 destroyed monitor") && isPassed;

    // step中の登録は、前後で対象が異なるため受け付けない。
    bool isRejected = false;
    stage.m_DuringStep = [&]
    {
        isRejected = monitor.Clear() == false && monitor.AddRigidBody({EntityHandle{99, 1}}).has_value() == false;
    };
    isPassed = Check(recovers() && isRejected, "I04 registration during step") && isPassed;

    // 粒子が増えた区間は比較できない。
    stage.m_DuringStep = [&]
    {
        FluidParticle particle = stage.m_Particles.front();
        particle.Position = {0.0f, 50.0f, 0.0f};
        stage.m_Particles.push_back(particle);
    };
    const auto* pGrown = StepAndGet(stage, monitor);
    stage.m_DuringStep = nullptr;
    isPassed = Check(IsNotEvaluated(pGrown, stage.m_FluidOwner, Quantity::Mass, Reason::IncompatibleEvaluation)
        && IsNotEvaluated(pGrown, 0, Quantity::Mass, Reason::IncompatibleEvaluation) && recovers(),
        "I04 membership change") && isPassed;

    // 座標系のEntityが登録時から動いた場合、固定した座標系の値を使わない。
    auto& soft = stage.m_Soft.GetComponent<TransformComponent>();
    soft.Position.x += 1.0f;
    const auto* pMoved = StepAndGet(stage, monitor);
    isPassed = Check(IsNotEvaluated(pMoved, stage.m_SoftOwner, Quantity::LinearMomentum, Reason::IncompatibleEvaluation),
        "I04 moved frame") && isPassed;
    return isPassed;
}

bool TestCapacity()
{
    // 粒子数が登録した上限を超えた対象だけを評価しない。
    Stage large;
    auto settings = EveryStep();
    settings.m_MaximumContributions = 4 * (large.m_Particles.size() - 1);
    PhysicsConservationMonitor monitor(settings);
    bool isPassed = large.Select(monitor);
    large.GetWorld().SetConservationMonitor(&monitor);
    const auto* pReport = StepAndGet(large, monitor);
    isPassed = Check(isPassed && IsNotEvaluated(pReport, large.m_FluidOwner, Quantity::Mass, Reason::CapacityExceeded)
        && IsNotEvaluated(pReport, 0, Quantity::LinearMomentum, Reason::CapacityExceeded)
        && HasPassed(pReport, large.m_SoftOwner, Quantity::LinearMomentum), "I04 contribution capacity");

    // 交換の記録が上限を超えても、物理の状態は変わらない。
    Stage small;
    Stage reference;
    auto smallSettings = EveryStep();
    smallSettings.m_FluidExchanges = 1;
    PhysicsConservationMonitor smallMonitor(smallSettings);
    bool isSmallPassed = small.Select(smallMonitor);
    small.GetWorld().SetConservationMonitor(&smallMonitor);
    bool hasDropped = false;
    for (int i = 0; i < 60; ++i)
    {
        const auto* pSmall = StepAndGet(small, smallMonitor);
        reference.Step();
        const bool isDropped = pSmall != nullptr && pSmall->m_DroppedExchanges > 0;
        hasDropped = hasDropped || isDropped;
        isSmallPassed = isSmallPassed && pSmall != nullptr && (isDropped
            ? IsNotEvaluated(pSmall, 0, Quantity::LinearMomentum, Reason::CapacityExceeded)
            : HasPassed(pSmall, 0, Quantity::LinearMomentum));
    }
    return Check(isSmallPassed && hasDropped && small.HasSameState(reference), "I04 exchange capacity") && isPassed;
}

bool TestDestroyedOwner()
{
    Stage stage;
    PhysicsConservationMonitor monitor(EveryStep());
    if (stage.Select(monitor) == false)
    {
        return Check(false, "I04 owner select");
    }
    stage.GetWorld().SetConservationMonitor(&monitor);
    const auto* pBefore = StepAndGet(stage, monitor);
    bool isPassed = Check(pBefore != nullptr, "I04 owner before");
    stage.m_Scene.DestroyEntity(stage.m_Bodies.back());
    // 破棄した対象を含む過去の結果を返さず、同じ番号で作り直したEntityにも結び付けない。
    isPassed = Check(monitor.GetReport(stage.m_Scene) == nullptr, "I04 destroyed owner") && isPassed;
    stage.m_Bodies.back() = CreateBody(stage.m_Scene, {0, 40, 0}, {}, 1.0f);
    stage.Step();
    isPassed = Check(monitor.GetReport(stage.m_Scene) == nullptr, "I04 recreated owner") && isPassed;
    const auto epoch = pBefore->m_Before.m_Epoch;
    isPassed = Check(monitor.Clear() && stage.Select(monitor), "I04 reselect") && isPassed;
    const auto* pAfter = StepAndGet(stage, monitor);
    return Check(pAfter != nullptr && pAfter->m_Verdict == Verdict::Pass && pAfter->m_Before.m_Epoch > epoch,
        "I04 owner recovery") && isPassed;
}

// 拘束のない線形弾性体。1辺を両端から引く、合力もモーメントも0の荷重で変形し、運動量は保たれる。
struct ElasticStage
{
    explicit ElasticStage(bool isLimited)
    {
        for (std::uint32_t corner = 0; corner < 8; ++corner)
        {
            m_Points.push_back({static_cast<double>(corner & 1u), static_cast<double>((corner >> 1u) & 1u),
                static_cast<double>((corner >> 2u) & 1u)});
        }
        m_Cells = {{0, 1, 3, 7}, {0, 5, 1, 7}, {0, 3, 2, 7}, {0, 2, 6, 7}, {0, 4, 5, 7}, {0, 6, 4, 7}};
        m_IsReady = Prepare(isLimited);
        m_Scene.GetPhysicsSimulationWorld().GetContinuumWorld().RegisterParticipant(m_Participant);
    }

    bool Prepare(bool isLimited)
    {
        constexpr double Density = 1000.0;
        const auto material = continuum::MakeLinearElasticMaterial(1e5, 0.3);
        if (material.HasValue() == false)
        {
            return false;
        }
        continuum::ContinuumDynamicsDefinition definition;
        definition.m_RestPositions = m_Points;
        definition.m_Cells = m_Cells;
        definition.m_Material = *material;
        definition.m_Density = Density;
        definition.m_TimeStep = static_cast<double>(StepSeconds);
        definition.m_Solve = {1e-12, isLimited ? 1u : 1000u};
        const std::vector<double> load(3 * m_Points.size(), 0.0);
        std::vector<double> displacement(load.size());
        std::vector<double> velocity(load.size(), 0.0);
        for (std::size_t i = 0; i < displacement.size(); ++i)
        {
            displacement[i] = 1e-3 * std::cos(static_cast<double>(i));
            velocity[i] = i % 3 == 0 ? 1e-3 : 0.0;
        }
        auto stiffness = continuum::AssembleLinearElasticStiffness(m_Points, m_Cells, *material);
        const auto mass = continuum::ComputeContinuumMass(m_Points, m_Cells, Density);
        if (stiffness.HasValue() == false || mass.HasValue() == false)
        {
            return false;
        }
        auto system = continuum::PrepareLinearElasticNewmark(*stiffness, mass->m_NodeMass, {}, definition.m_TimeStep);
        if (system.HasValue() == false)
        {
            return false;
        }
        m_Stiffness.emplace(std::move(*stiffness));
        m_System = std::move(*system);
        return m_Participant.Prepare(definition, load, displacement, velocity).HasValue();
    }

    ObservationMonitorSource MakeSource()
    {
        ObservationMonitorSource source;
        source.m_Domain = Domain::Continuum;
        source.m_Judged = {Quantity::Mass, Quantity::LinearMomentum, Quantity::AngularMomentum};
        source.m_Tolerance = {SolveTolerance, SolveTolerance};
        source.m_ExternalInput = External::None;
        source.m_Observe = [this](const auto& stamp, auto& collector)
        {
            const auto outcome = m_Participant.GetLastReport().m_Outcome;
            const bool isAccepted = outcome == continuum::ContinuumStepOutcome::None
                || outcome == continuum::ContinuumStepOutcome::Accepted;
            const auto snapshot = continuum::ObserveLinearElasticState({*m_Stiffness, m_Points, m_System},
                *m_Participant.GetAcceptedState(), isAccepted ? continuum::ContinuumEvaluation::Evaluated
                : continuum::ContinuumEvaluation::NotConverged, {1, 1, 1}, stamp, collector);
            if (snapshot.HasValue())
            {
                return *snapshot;
            }
            return collector.Collect({stamp, 1, {}, {}, {}}, {});
        };
        return source;
    }

    // 運動量の誤差はPCGの打切り（相対1e-12）で決まる。1 kg·m/s 程度の運動量に対する値。
    static constexpr double SolveTolerance = 1e-9;
    Scene m_Scene;
    std::vector<math::DVec3> m_Points;
    std::vector<continuum::TetCell> m_Cells;
    std::optional<math::SparseMatrix<double>> m_Stiffness;
    continuum::LinearElasticNewmarkSystem m_System;
    continuum::ContinuumDynamicsParticipant m_Participant;
    bool m_IsReady = false;
};

bool TestContinuum()
{
    ElasticStage stage(false);
    PhysicsConservationMonitor monitor(EveryStep());
    if (stage.m_IsReady == false || monitor.AddObservation(stage.MakeSource()).has_value() == false)
    {
        return Check(false, "I04 continuum prepare");
    }
    auto& world = stage.m_Scene.GetPhysicsSimulationWorld();
    world.SetConservationMonitor(&monitor);
    const auto step = [&]
    {
        world.StepSimulation(stage.m_Scene, StepSeconds);
        return monitor.GetReport(stage.m_Scene);
    };
    bool isPassed = true;
    for (int i = 0; i < 20 && isPassed; ++i)
    {
        const auto* pReport = step();
        isPassed = pReport != nullptr && pReport->m_Verdict == Verdict::Pass;
        if (isPassed == false)
        {
            PrintProblems(pReport);
        }
    }
    const auto* pMass = Find(monitor.GetReport(stage.m_Scene), 1, Quantity::Mass);
    // 1000 kg/m³ × 1 m³。
    isPassed = Check(isPassed && pMass != nullptr && std::abs(std::get<double>(*pMass->m_After) - 1000.0) <= 1e-9,
        "I04 continuum");

    // 求解が収束しなかったstepは、前の状態が残っていても運動量を評価しない。
    const bool isLimited = stage.Prepare(true);
    const auto* pFailed = step();
    isPassed = Check(isLimited && stage.m_Participant.GetLastReport().m_Outcome == continuum::ContinuumStepOutcome::NotConverged
        && IsNotEvaluated(pFailed, 1, Quantity::LinearMomentum, Reason::ObservationFailed)
        && HasPassed(pFailed, 1, Quantity::Mass) && pFailed->m_Verdict == Verdict::NotEvaluated, "I04 not converged") && isPassed;
    const bool isRestored = stage.Prepare(false);
    const auto* pRecovered = step();
    isPassed = Check(isRestored && pRecovered != nullptr && pRecovered->m_Verdict == Verdict::Pass, "I04 converged again") && isPassed;
    world.SetConservationMonitor(nullptr);
    return isPassed;
}

// I05: 監視がないWorldと同じ状態になり、外した後は何も残さない。
bool TestDisabled()
{
    Stage reference;
    Stage sampled;
    Stage detached;
    PhysicsConservationMonitor monitor(EveryStep());
    PhysicsConservationMonitor unused(EveryStep());
    if (sampled.Select(monitor) == false || detached.Select(unused) == false)
    {
        return Check(false, "I05 select");
    }
    sampled.GetWorld().SetConservationMonitor(&monitor);
    detached.GetWorld().SetConservationMonitor(&unused);
    detached.GetWorld().SetConservationMonitor(nullptr);
    AllocationMeasurement baseline;
    AllocationMeasurement disabled;
    bool isSame = true;
    for (int i = 0; i < 300; ++i)
    {
        {
            AllocationMeasurementScope scope(baseline);
            reference.Step();
        }
        {
            AllocationMeasurementScope scope(disabled);
            detached.Step();
        }
        sampled.Step();
        isSame = isSame && sampled.HasSameState(reference) && detached.HasSameState(reference);
    }
    const auto& statistics = unused.GetStatistics();
    const bool isUnused = statistics.m_Steps == 0 && statistics.m_Samples == 0
        && unused.GetReport(detached.m_Scene) == nullptr
        && detached.GetWorld().GetFluidWorld().GetExchangeLog() == nullptr;
    std::cout << "[ConservationMonitor] disabled allocations available=" << baseline.Available << " baseline="
        << baseline.Count << '/' << baseline.Bytes << " disabled=" << disabled.Count << '/' << disabled.Bytes << '\n';
    return Check(isSame, "I05 identical state") && Check(isUnused, "I05 no observation")
        && Check(baseline.Count == disabled.Count && baseline.Bytes == disabled.Bytes, "I05 no allocation");
}

// 採取するstepは、有効化した直後と、その後の指定した間隔だけ。
bool TestInterval()
{
    Stage stage;
    auto settings = EveryStep();
    settings.m_SamplingInterval = 3;
    settings.m_HistoryCapacity = 2;
    PhysicsConservationMonitor monitor(settings);
    if (stage.Select(monitor) == false)
    {
        return Check(false, "I05 interval select");
    }
    stage.GetWorld().SetConservationMonitor(&monitor);
    for (int i = 0; i < 8; ++i)
    {
        stage.Step();
    }
    const auto* pLatest = monitor.GetReport(stage.m_Scene);
    const auto* pPrevious = monitor.GetReport(stage.m_Scene, 1);
    const auto& statistics = monitor.GetStatistics();
    return Check(pLatest != nullptr && pPrevious != nullptr && pLatest->m_Before.m_Context.m_Tick == 6
        && pLatest->m_After.m_Context.m_Tick == 7 && pPrevious->m_Before.m_Context.m_Tick == 3
        && monitor.GetReport(stage.m_Scene, 2) == nullptr && statistics.m_Steps == 8 && statistics.m_Samples == 3
        && statistics.m_Discarded == 1 && PhysicsConservationMonitor({}).GetSettings().m_SamplingInterval == 100,
        "I05 interval");
}

// I07: 表示する文字列とProfilerの値。どちらも状態を変えない。
bool TestDisplay()
{
    Stage stage;
    Stage reference;
    PhysicsConservationMonitor monitor(EveryStep());
    if (stage.Select(monitor) == false)
    {
        return Check(false, "I07 select");
    }
    stage.GetWorld().SetConservationMonitor(&monitor);
    const auto* pReport = StepAndGet(stage, monitor);
    reference.Step();
    const auto* pRow = Find(pReport, 0, Quantity::LinearMomentum);
    if (pRow == nullptr)
    {
        return Check(false, "I07 row");
    }
    const auto contains = [](const std::string& text, std::initializer_list<const char*> fields)
    {
        return std::ranges::all_of(fields, [&](const char* pField)
        {
            return text.find(pField) != std::string::npos;
        });
    };
    const auto header = FormatConservationReport(*pReport);
    const auto text = FormatConservationRow(*pRow);
    std::cout << "[ConservationMonitor] " << header << "\n[ConservationMonitor] " << text << '\n';
    bool isPassed = Check(contains(header, {"Conservation Pass", "run=1", "epoch=", "tick=0->1", "time=0->0.0166667 s",
        "records=", "dropped=0", "reason=None"}), "I07 header");
    isPassed = Check(contains(text, {"System#0 LinearMomentum [kg*m/s]", "before=(", "after=(", "net=(", "norm=", "threshold=",
        "validity=Valid", "coverage=Complete", "verdict=Pass", "reason=None"}), "I07 row text") && isPassed;

    // 計測していない値は0と区別する。
    const Row missing;
    isPassed = Check(contains(FormatConservationRow(missing), {"before=- after=- net=- norm=- threshold=-", "validity=Missing",
        "coverage=Missing", "verdict=NotEvaluated"}), "I07 missing") && isPassed;

    auto& profiler = CPUProfiler::Get();
    const bool wasEnabled = profiler.IsEnabled();
    profiler.SetEnabled(true);
    profiler.BeginFrame();
    RecordConservationCounters(*pReport);
    profiler.BeginFrame();
    const auto getCounter = [&](const char* pName) -> std::optional<double>
    {
        const auto& counters = profiler.GetLastFrame().Counters;
        const auto found = std::ranges::find(counters, std::string(pName), &CPUProfileCounter::Name);
        return found != counters.end() ? std::optional(found->Value) : std::nullopt;
    };
    const auto judged = std::ranges::count_if(pReport->m_Rows, &Row::m_IsJudged);
    isPassed = Check(getCounter("Physics.Conservation.Passed") == static_cast<double>(judged)
        && getCounter("Physics.Conservation.Failed") == 0.0 && getCounter("Physics.Conservation.NotEvaluated") == 0.0
        && getCounter("Physics.Conservation.LedgerRecords") == static_cast<double>(pReport->m_LedgerRecords)
        && getCounter("Physics.Conservation.System.LinearMomentum.Norm") == pRow->m_Norm
        && getCounter("Physics.Conservation.System.ThermalEnergy.Norm").has_value() == false, "I07 counters") && isPassed;
    Report mixed;
    mixed.m_Rows.resize(4);
    mixed.m_Rows[0].m_IsJudged = true;
    mixed.m_Rows[1].m_IsJudged = true;
    mixed.m_Rows[1].m_Norm = 5.0;
    mixed.m_Rows[2].m_IsJudged = true;
    mixed.m_Rows[2].m_Verdict = Verdict::Fail;
    RecordConservationCounters(mixed);
    profiler.BeginFrame();
    // 評価しなかった残差は出力しない。
    isPassed = Check(getCounter("Physics.Conservation.NotEvaluated") == 2.0 && getCounter("Physics.Conservation.Failed") == 1.0
        && getCounter("Physics.Conservation.Passed") == 0.0
        && getCounter("Physics.Conservation.System.Mass.Norm").has_value() == false, "I07 mixed counters") && isPassed;
    profiler.SetEnabled(wasEnabled);
    return Check(stage.HasSameState(reference), "I07 state") && isPassed;
}
}

bool RunPhysicsConservationMonitorSelfTests()
{
    bool isPassed = TestDomains();
    isPassed = TestMomentumExchange() && isPassed;
    isPassed = TestUnmeasuredExchange() && isPassed;
    isPassed = TestRigidContact() && isPassed;
    isPassed = TestThermalExchange() && isPassed;
    isPassed = TestViolation() && isPassed;
    isPassed = TestObliqueContacts() && isPassed;
    isPassed = TestRejectedSteps() && isPassed;
    isPassed = TestCapacity() && isPassed;
    isPassed = TestDestroyedOwner() && isPassed;
    isPassed = TestContinuum() && isPassed;
    isPassed = TestDisabled() && isPassed;
    isPassed = TestInterval() && isPassed;
    isPassed = TestDisplay() && isPassed;
    std::cout << "[ConservationMonitor] " << (isPassed ? "passed" : "failed") << '\n';
    return isPassed;
}

bool RunPhysicsConservationMonitorLongTests()
{
    const bool isPassed = TestLongRun(StepSeconds);
    return TestLongRun(0.5f * StepSeconds) && isPassed;
}

namespace
{
constexpr int WarmupSteps = 100;
constexpr int MeasuredSteps = 1000;
constexpr int Repetitions = 5;
constexpr double Percentile = 0.95;
constexpr double MaximumIncrease = 0.05;
constexpr double MaximumSampledMilliseconds = 2.0;

double GetPercentile(std::vector<double> values)
{
    if (values.empty())
    {
        return 0.0;
    }
    const auto index = static_cast<std::size_t>(std::ceil(Percentile * static_cast<double>(values.size()))) - 1;
    std::ranges::nth_element(values, values.begin() + static_cast<std::ptrdiff_t>(index));
    return values[index];
}

double GetMedian(std::vector<double> values)
{
    std::ranges::sort(values);
    return values[values.size() / 2];
}

struct Lane
{
    Stage m_Stage;
    std::vector<double> m_Milliseconds;
    AllocationMeasurement m_Allocation;
    double m_Total = 0.0;

    explicit Lane(const StageSetup& setup, std::size_t steps) : m_Stage(setup)
    {
        m_Milliseconds.reserve(steps);
    }

    void Step()
    {
        const auto begin = std::chrono::steady_clock::now();
        m_Stage.Step();
        const std::chrono::duration<double, std::milli> elapsed = std::chrono::steady_clock::now() - begin;
        m_Milliseconds.push_back(elapsed.count());
        m_Total += elapsed.count();
    }

    // 割当の計測は時間に影響するため、時間とは別のstepで行う。
    void CountAllocations()
    {
        AllocationMeasurementScope scope(m_Allocation);
        m_Stage.Step();
    }
};

struct Repetition
{
    double m_BaselineMean = 0.0;
    double m_DisabledP95Increase = 0.0;
    double m_EnabledMeanIncrease = 0.0;
    double m_SampledExtraP95 = 0.0;
    std::size_t m_MaximumRecords = 0;
    bool m_IsUnchanged = false;
};

// 同じ初期値の3つの場面を1 stepずつ交互に進め、周波数や負荷の変化を均等に受けさせる。
Repetition MeasureRepetition(const StageSetup& setup, std::uint32_t interval, int steps)
{
    constexpr std::size_t LaneCount = 3;
    const auto count = static_cast<std::size_t>(steps);
    Lane baseline(setup, count);
    Lane disabled(setup, count);
    Lane enabled(setup, count);
    ConservationMonitorSettings settings;
    settings.m_SamplingInterval = interval;
    PhysicsConservationMonitor monitor(settings);
    PhysicsConservationMonitor unused(settings);
    Repetition result;
    if (enabled.m_Stage.Select(monitor) == false || disabled.m_Stage.Select(unused) == false)
    {
        return result;
    }
    disabled.m_Stage.GetWorld().SetConservationMonitor(&unused);
    disabled.m_Stage.GetWorld().SetConservationMonitor(nullptr);
    enabled.m_Stage.GetWorld().SetConservationMonitor(&monitor);
    const std::array<Lane*, LaneCount> lanes{&baseline, &disabled, &enabled};
    for (int i = 0; i < WarmupSteps; ++i)
    {
        for (auto* pLane : lanes)
        {
            pLane->m_Stage.Step();
        }
    }
    std::vector<double> sampled;
    auto samples = monitor.GetStatistics().m_Samples;
    for (std::size_t i = 0; i < count; ++i)
    {
        // 先に進めた場面だけが不利にならないよう、順番を回す。
        for (std::size_t j = 0; j < LaneCount; ++j)
        {
            lanes[(i + j) % LaneCount]->Step();
        }
        if (monitor.GetStatistics().m_Samples != samples)
        {
            samples = monitor.GetStatistics().m_Samples;
            sampled.push_back(enabled.m_Milliseconds.back() - baseline.m_Milliseconds.back());
            const auto* pReport = monitor.GetReport(enabled.m_Stage.m_Scene);
            result.m_MaximumRecords = std::max(result.m_MaximumRecords, pReport != nullptr ? pReport->m_LedgerRecords : 0);
        }
    }
    result.m_BaselineMean = baseline.m_Total / steps;
    result.m_DisabledP95Increase = GetPercentile(disabled.m_Milliseconds) / GetPercentile(baseline.m_Milliseconds) - 1.0;
    result.m_EnabledMeanIncrease = enabled.m_Total / baseline.m_Total - 1.0;
    result.m_SampledExtraP95 = GetPercentile(sampled);
    result.m_IsUnchanged = disabled.m_Stage.HasSameState(baseline.m_Stage) && enabled.m_Stage.HasSameState(baseline.m_Stage)
        && unused.GetStatistics().m_Steps == 0;
    return result;
}

// 全反復の中央値で判定する。isJudgedがfalseの条件は記録だけに使う。
bool MeasureTime(const char* pScene, const StageSetup& setup, std::uint32_t interval, int steps, int repetitions, bool isJudged)
{
    std::vector<double> means;
    std::vector<double> disabledIncreases;
    std::vector<double> enabledIncreases;
    std::vector<double> sampledExtras;
    std::size_t records = 0;
    bool isUnchanged = true;
    for (int i = 0; i < repetitions; ++i)
    {
        const auto result = MeasureRepetition(setup, interval, steps);
        std::cout << "[ConservationMonitorBenchmark] scene=" << pScene << " interval=" << interval << " repetition=" << i + 1
            << " baseline_mean_ms=" << result.m_BaselineMean << " disabled_p95_increase=" << result.m_DisabledP95Increase
            << " enabled_mean_increase=" << result.m_EnabledMeanIncrease << " sampled_extra_p95_ms="
            << result.m_SampledExtraP95 << " unchanged=" << result.m_IsUnchanged << '\n';
        means.push_back(result.m_BaselineMean);
        disabledIncreases.push_back(result.m_DisabledP95Increase);
        enabledIncreases.push_back(result.m_EnabledMeanIncrease);
        sampledExtras.push_back(result.m_SampledExtraP95);
        records = std::max(records, result.m_MaximumRecords);
        isUnchanged = isUnchanged && result.m_IsUnchanged;
    }
    const double disabled = GetMedian(disabledIncreases);
    const double enabled = GetMedian(enabledIncreases);
    const double sampled = GetMedian(sampledExtras);
    const bool isWithinBudget = disabled <= MaximumIncrease && enabled <= MaximumIncrease && sampled <= MaximumSampledMilliseconds;
    std::cout << "[ConservationMonitorBenchmark] scene=" << pScene << " interval=" << interval << " median baseline_mean_ms="
        << GetMedian(means) << " disabled_p95_increase=" << disabled << " enabled_mean_increase=" << enabled
        << " sampled_extra_p95_ms=" << sampled << " maximum_records=" << records << " budget="
        << (isJudged == false ? "record-only" : isWithinBudget ? "passed" : "exceeded") << '\n';
    return isUnchanged && (isJudged == false || isWithinBudget);
}

// 粒子は剛体に触れると同じ速度になって離れるため、基準sceneの採取stepには交換がほとんど現れない。
// 多数の粒子が同時に触れる最初のstepを別に測る。記録だけに使う。
bool MeasureContact(StageSetup setup)
{
    constexpr int Samples = 40;
    constexpr float WideRadius = 5.0f; // 粒子群の前面全体へ触れる大きさ。
    setup.m_FluidBodyRadius = WideRadius;
    std::vector<double> extras;
    std::size_t records = 0;
    bool isPassed = true;
    for (int i = 0; i < Samples; ++i)
    {
        Lane baseline(setup, 1);
        Lane enabled(setup, 1);
        PhysicsConservationMonitor monitor({});
        isPassed = enabled.m_Stage.Select(monitor) && isPassed;
        enabled.m_Stage.GetWorld().SetConservationMonitor(&monitor);
        baseline.Step();
        enabled.Step();
        extras.push_back(enabled.m_Total - baseline.m_Total);
        const auto* pReport = monitor.GetReport(enabled.m_Stage.m_Scene);
        records = std::max(records, pReport != nullptr ? pReport->m_LedgerRecords : 0);
        isPassed = isPassed && enabled.m_Stage.HasSameState(baseline.m_Stage);
    }
    std::cout << "[ConservationMonitorBenchmark] scene=contact samples=" << Samples << " sampled_extra_median_ms="
        << GetMedian(extras) << " sampled_extra_p95_ms=" << GetPercentile(extras) << " maximum_records=" << records
        << " budget=record-only\n";
    return isPassed && records > 0;
}

bool MeasureAllocations(const StageSetup& setup)
{
    Lane baseline(setup, 0);
    Lane disabled(setup, 0);
    Lane enabled(setup, 0);
    ConservationMonitorSettings settings;
    settings.m_SamplingInterval = 1;
    AllocationMeasurement creation;
    std::optional<PhysicsConservationMonitor> monitor;
    PhysicsConservationMonitor unused(settings);
    bool isSelected = disabled.m_Stage.Select(unused);
    {
        AllocationMeasurementScope scope(creation);
        monitor.emplace(settings);
        isSelected = enabled.m_Stage.Select(*monitor) && isSelected;
    }
    disabled.m_Stage.GetWorld().SetConservationMonitor(&unused);
    disabled.m_Stage.GetWorld().SetConservationMonitor(nullptr);
    enabled.m_Stage.GetWorld().SetConservationMonitor(&*monitor);
    for (int i = 0; i < WarmupSteps; ++i)
    {
        baseline.m_Stage.Step();
        disabled.m_Stage.Step();
        enabled.m_Stage.Step();
    }
    constexpr std::uint64_t Steps = 10;
    for (std::uint64_t i = 0; i < Steps; ++i)
    {
        baseline.CountAllocations();
        disabled.CountAllocations();
        enabled.CountAllocations();
    }
    const auto extra = [&](const Lane& lane)
    {
        return std::pair{static_cast<std::int64_t>(lane.m_Allocation.Count - baseline.m_Allocation.Count),
            static_cast<std::int64_t>(lane.m_Allocation.Bytes - baseline.m_Allocation.Bytes)};
    };
    const auto disabledExtra = extra(disabled);
    const auto sampledExtra = extra(enabled);
    // Releaseでは計測できない。0件とは区別する。
    std::cout << "[ConservationMonitorBenchmark] allocations available=" << baseline.m_Allocation.Available
        << " disabled_extra=" << disabledExtra.first << '/' << disabledExtra.second << " sampled_extra_per_step="
        << sampledExtra.first / static_cast<std::int64_t>(Steps) << '/' << sampledExtra.second / static_cast<std::int64_t>(Steps)
        << " setup=" << creation.Count << '/' << creation.Bytes << '\n';
    return isSelected && disabledExtra.first == 0 && disabledExtra.second == 0;
}
}

bool RunPhysicsConservationMonitorBenchmark()
{
    // 基準scene: 剛体64、SPH 1000粒子、Soft Body 64粒子。連成する剛体2つを含む。
    StageSetup reference;
    reference.m_FluidSide = 10;
    reference.m_SoftParticles = 64;
    reference.m_SoftStart = 1.2f;
    reference.m_FreeBodies = 62;
    StageSetup rigid;
    rigid.m_FluidLine = 0;
    rigid.m_SoftParticles = 0;
    rigid.m_FreeBodies = 64;
    constexpr std::uint32_t DefaultInterval = 100;
    constexpr int RecordSteps = 200;
    bool isPassed = MeasureTime("reference", reference, DefaultInterval, MeasuredSteps, Repetitions, true);
    isPassed = MeasureTime("reference", reference, 10, RecordSteps, 1, false) && isPassed;
    isPassed = MeasureTime("reference", reference, 1, RecordSteps, 1, false) && isPassed;
    isPassed = MeasureTime("rigid-64", rigid, DefaultInterval, MeasuredSteps, Repetitions, false) && isPassed;
    isPassed = MeasureContact(reference) && isPassed;
    isPassed = MeasureAllocations(reference) && isPassed;
    std::cout << "[ConservationMonitorBenchmark] " << (isPassed ? "passed" : "failed") << '\n';
    return isPassed;
}
}
