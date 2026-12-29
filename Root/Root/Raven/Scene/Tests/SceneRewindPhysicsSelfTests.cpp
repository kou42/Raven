#include "Raven/Scene/Tests/SceneRewindPhysicsSelfTests.h"
#include "Raven/Physics/Astro/CelestialBody.h"
#include "Raven/Physics/Continuum/ContinuumDynamicsParticipant.h"
#include "Raven/Physics/Coupling/GridThermalCoupling.h"
#include "Raven/Physics/Electromagnetism/ElectricCharge.h"
#include "Raven/Physics/Electromagnetism/ElectricField.h"
#include "Raven/Physics/Electromagnetism/GridElectromagnetism.h"
#include "Raven/Physics/Electromagnetism/MagneticField.h"
#include "Raven/Physics/Thermal/TemperatureField.h"
#include "Raven/Physics/Thermal/ThermalComponents.h"
#include "Raven/Scene/Tests/SceneRewindReplay.h"

#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <memory>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

namespace Raven::tests
{
namespace
{
void Require(bool condition, const std::string& message)
{
    if (condition == false)
    {
        throw std::runtime_error("Scene rewind physics self-test failed: " + message);
    }
}

void RequireRegistrationChanged(const SceneSnapshotStatus& status, const char* pName)
{
    Require(status.Result == SceneSnapshotResult::PhysicsRegistrationChanged && status.pPhysicsFeatureName != nullptr
        && std::strcmp(status.pPhysicsFeatureName, pName) == 0, std::string("a changed registration is reported: ") + pName);
}

void Append(std::vector<double>& values, const math::Vec3& value)
{
    values.insert(values.end(), { value.x, value.y, value.z });
}

std::vector<double> ReadScene(Scene& scene)
{
    std::vector<double> values;
    for (auto [entity, transform] : scene.View<TransformComponent>())
    {
        values.push_back(static_cast<double>(entity.GetIndex()));
        Append(values, transform.Position);
        Append(values, transform.Rotation);
    }
    for (auto [entity, body] : scene.View<RigidBodyComponent>())
    {
        Append(values, body.LinearVelocity);
        Append(values, body.AngularVelocity);
    }
    for (auto [entity, thermal] : scene.View<ph::ThermalBodyComponent>())
    {
        values.insert(values.end(), { thermal.Body.Temperature, thermal.Body.MeltFraction });
    }
    return values;
}

Entity AddBody(Scene& scene, const math::Vec3& position, const math::Vec3& velocity)
{
    const Entity entity = scene.CreateEntity("Body");
    scene.GetComponent<TransformComponent>(entity.GetIndex()).Position = position;
    RigidBodyComponent body;
    body.SetMass(1.0f);
    body.LinearVelocity = velocity;
    body.UseGravity = false;
    body.AllowSleep = false;
    scene.AddComponent<RigidBodyComponent>(entity.GetIndex()) = body;
    ColliderComponent collider;
    collider.Type = ColliderType::Sphere;
    collider.Radius = 0.2f;
    // 接触の力を混ぜず、対象の領域の力だけで動かします。
    collider.IsTrigger = true;
    scene.AddComponent<ColliderComponent>(entity.GetIndex()) = collider;
    return entity;
}

// 近似計算への切り替えは物体数の履歴で決まります。戻した後に履歴も戻ることを確認するため、途中で増減させます。
constexpr std::size_t BaseBodyCount = 7u;
constexpr std::size_t ExtraBodyCount = 4u;
constexpr std::size_t ApproximationEnterCount = 10u;
constexpr std::size_t ApproximationLeaveCount = 6u;

template<class TComponent>
void ChangeBodyCount(Scene& scene, std::size_t frame, const TComponent& component)
{
    if (frame == 80u)
    {
        for (std::size_t index = 0u; index < ExtraBodyCount; ++index)
        {
            const float offset = static_cast<float>(index);
            const Entity entity = AddBody(scene, { -4.0f - offset, 3.0f + offset, 1.0f }, {});
            scene.GetComponent<TagComponent>(entity.GetIndex()).Tag = "Extra";
            scene.AddComponent<TComponent>(entity.GetIndex()) = component;
        }
    }
    if (frame == 90u)
    {
        std::vector<Entity> extras;
        for (auto [entity, tag] : scene.View<TagComponent>())
        {
            if (tag.Tag == "Extra")
            {
                extras.push_back(entity);
            }
        }
        Require(extras.size() == ExtraBodyCount, "the extra bodies exist");
        for (const Entity entity : extras)
        {
            scene.DestroyEntity(entity);
        }
    }
}

math::Vec3 GetStartPosition(std::size_t index)
{
    const float angle = static_cast<float>(index) * 0.9f;
    const float radius = 1.5f + static_cast<float>(index) * 0.7f;
    return { radius * std::cos(angle), 0.2f * static_cast<float>(index), radius * std::sin(angle) };
}

void ConfigureGravity(Scene& scene)
{
    ph::AstroWorld& astro = scene.GetPhysicsSimulationWorld().GetAstroWorld();
    ph::GravitySolverSettings gravity;
    gravity.GravitationalConstant = 4.0;
    gravity.MinimumDistance = 0.3;
    astro.SetGravitySolverSettings(gravity);
    ph::AstroGravitySolverSelectionSettings selection;
    selection.BarnesHutBodyThreshold = ApproximationEnterCount;
    selection.DirectBodyThreshold = ApproximationLeaveCount;
    // 切り替えの有無で結果が変わるよう、粗い近似にします。
    selection.BarnesHutTheta = 1.5;
    astro.SetGravitySolverSelectionSettings(selection);
    for (std::size_t index = 0u; index < BaseBodyCount; ++index)
    {
        const math::Vec3 position = GetStartPosition(index);
        const Entity entity = AddBody(scene, position, { -position.z * 0.4f, 0.0f, position.x * 0.4f });
        scene.AddComponent<ph::CelestialBodyComponent>(entity.GetIndex());
    }
}

void TestGravity(const ph::AstroMultiRateSettings& settings, bool isBodyCountChanged, const std::string& name)
{
    Scene scene;
    ConfigureGravity(scene);
    scene.GetPhysicsSimulationWorld().GetAstroWorld().SetMultiRateSettings(settings);
    const auto applyInput = [&scene, isBodyCountChanged](std::size_t frame)
    {
        if (isBodyCountChanged == true)
        {
            ChangeBodyCount(scene, frame, ph::CelestialBodyComponent{});
        }
    };
    const auto read = [&scene]()
    {
        std::vector<double> values = ReadScene(scene);
        values.push_back(scene.GetPhysicsSimulationWorld().GetAstroWorld().GetLastDiagnostics().TotalEnergy);
        return values;
    };
    Require(IsReproducedAfterRewind(scene, applyInput, read) == true, "the gravity is reproduced: " + name);
}

void TestGravityModes()
{
    ph::AstroMultiRateSettings settings;
    TestGravity(settings, true, "every step");
    settings.GravityUpdateIntervalSteps = 7u;
    TestGravity(settings, false, "reused forces");
    settings = {};
    settings.NearGravityDistance = 2.5;
    settings.FarGravityUpdateIntervalSteps = 5u;
    TestGravity(settings, false, "near and far");
    settings.SmoothFarGravityTransitions = true;
    settings.FarGravityTransitionSteps = 4u;
    settings.AdaptiveFarGravityUpdate = true;
    settings.AdaptiveFarGravityLowRelativeError = 0.05;
    settings.AdaptiveFarGravityHighRelativeError = 0.2;
    settings.AdaptiveFarGravityStableStepCount = 2u;
    TestGravity(settings, false, "adaptive and smooth");
    // 毎回計算して長く遷移させ、遷移の途中の値が次の遷移の開始値になるようにします。
    settings.AdaptiveFarGravityUpdate = false;
    settings.FarGravityUpdateIntervalSteps = 1u;
    settings.FarGravityTransitionSteps = 30u;
    TestGravity(settings, false, "overlapping transitions");
    // 常に周期を伸ばす側と判定させ、伸ばす前の観測回数の途中へ戻るようにします。
    settings.AdaptiveFarGravityUpdate = true;
    settings.AdaptiveFarGravityLowRelativeError = 1.0e6;
    settings.AdaptiveFarGravityHighRelativeError = 2.0e6;
    settings.AdaptiveFarGravityStableStepCount = 7u;
    TestGravity(settings, false, "increasing interval");
}

void TestGravitySettingsChange()
{
    Scene scene;
    ConfigureGravity(scene);
    ph::AstroWorld& astro = scene.GetPhysicsSimulationWorld().GetAstroWorld();
    ph::AstroMultiRateSettings multiRate;
    multiRate.GravityUpdateIntervalSteps = 1000u;
    astro.SetMultiRateSettings(multiRate);
    const auto advance = [&scene]() { scene.OnUpdate(scene.GetFixedPhysicsDeltaTime()); };
    advance();
    SceneSnapshot snapshot;
    Require(snapshot.Capture(scene).IsSucceeded() == true, "the gravity is captured");
    Require(snapshot.Restore(scene).IsSucceeded() == true, "the gravity is restored");
    advance();
    Require(astro.GetStatistics().CachedGravityForceUsed == true, "the saved gravity is reused");
    ph::GravitySolverSettings gravity = astro.GetGravitySolverSettings();
    gravity.GravitationalConstant *= 2.0;
    astro.SetGravitySolverSettings(gravity);
    advance();
    Require(snapshot.Restore(scene).IsSucceeded() == true, "the gravity is restored after a settings change");
    advance();
    Require(astro.GetStatistics().GravitySolveExecuted == true, "the gravity of the old settings is not reused");
}

void TestElectromagnetism(ph::MagneticForceMode mode)
{
    const ph::UniformElectricField electric({ 0.3f, 0.1f, 0.0f });
    const ph::UniformMagneticField magnetic({ 0.0f, 0.5f, 0.2f });
    ph::DipoleMagneticField dipole({}, {}, 0.5f);
    Scene scene;
    ph::PhysicsSimulationWorld& world = scene.GetPhysicsSimulationWorld();
    ph::ElectromagneticSystem& system = world.GetElectromagneticSystem();
    Require(system.RegisterElectricField(electric) == true && system.RegisterMagneticField(magnetic) == true
        && system.RegisterMagneticField(dipole) == true, "the fields are registered");
    system.SetMagneticForceMode(mode);
    ph::CoulombForceSettings force;
    force.CoulombConstant = 0.8;
    force.MinimumDistance = 0.3f;
    system.SetCoulombForceSettings(force);
    ph::CoulombSolverSelectionSettings selection;
    selection.BarnesHutBodyThreshold = ApproximationEnterCount;
    selection.DirectBodyThreshold = ApproximationLeaveCount;
    selection.BarnesHutTheta = 1.5;
    system.SetCoulombSolverSelectionSettings(selection);

    ph::ElectricChargeComponent charge;
    charge.ChargeCoulombs = 0.5;
    Entity source;
    for (std::size_t index = 0u; index < BaseBodyCount; ++index)
    {
        const Entity entity = AddBody(scene, GetStartPosition(index), { 0.5f, 0.1f * static_cast<float>(index), -0.3f });
        ph::ElectricChargeComponent bodyCharge = charge;
        bodyCharge.ChargeCoulombs *= index % 2u == 0u ? 1.0 : -1.5;
        scene.AddComponent<ph::ElectricChargeComponent>(entity.GetIndex()) = bodyCharge;
        source = entity;
    }
    ph::CelestialDipoleMagneticFieldBinding binding;
    binding.SourceEntity = source.GetHandle();
    binding.TargetField = &dipole;
    binding.LocalDipoleMoment = { 0.0f, 1.0e6f, 0.0f };
    Require(world.RegisterCelestialDipoleMagneticFieldBinding(binding) == true, "the moving dipole is registered");
    Require(IsReproducedAfterRewind(scene, [&scene, &charge](std::size_t frame) { ChangeBodyCount(scene, frame, charge); },
        [&scene]() { return ReadScene(scene); }) == true, "the charged bodies are reproduced");

    // 登録が変わった後は拒否し、元の登録へ戻せば復元できます。
    SceneSnapshot snapshot;
    Require(snapshot.Capture(scene).IsSucceeded() == true, "the charged bodies are captured");
    system.UnregisterElectricField(electric);
    RequireRegistrationChanged(snapshot.Restore(scene), "Electromagnetism");
    system.RegisterElectricField(electric);
    Require(world.UnregisterCelestialDipoleMagneticFieldBinding(dipole) == true, "the dipole is unregistered");
    RequireRegistrationChanged(snapshot.Restore(scene), "Electromagnetism");
    Require(world.RegisterCelestialDipoleMagneticFieldBinding(binding) == true, "the dipole is registered again");
    system.UnregisterMagneticField(dipole);
    RequireRegistrationChanged(snapshot.Restore(scene), "Electromagnetism");
    system.RegisterMagneticField(dipole);
    Require(snapshot.Restore(scene).IsSucceeded() == true, "the same registrations are accepted");
    world.ClearCelestialDipoleMagneticFieldBindings();
    system.ClearElectricFields();
    system.ClearMagneticFields();
}

void TestThermalBodies()
{
    ph::GradientTemperatureField ambient({}, 350.0f, { 20.0f, 0.0f, 0.0f });
    ph::UniformTemperatureField other(200.0f);
    Scene scene;
    ph::TemperatureFieldRegistry& registry =
        scene.GetPhysicsSimulationWorld().GetThermalWorld().GetTemperatureFieldRegistry();
    Require(registry.RegisterField(ambient) == true, "the temperature field is registered");
    std::vector<Entity> bodies;
    for (std::size_t index = 0u; index < 3u; ++index)
    {
        const Entity entity = AddBody(scene, GetStartPosition(index), { 0.5f, 0.0f, 0.0f });
        ph::ThermalBodyComponent thermal;
        thermal.Body.Mass = 0.02f;
        // 融点をまたぎ、液相率も変化するようにします。
        thermal.Body.Temperature = 272.0f + 60.0f * static_cast<float>(index);
        thermal.Body.LatentHeatOfFusion = 2000.0f;
        scene.AddComponent<ph::ThermalBodyComponent>(entity.GetIndex()) = thermal;
        scene.AddComponent<ph::ThermalConvectionComponent>(entity.GetIndex());
        scene.AddComponent<ph::ThermalRadiationComponent>(entity.GetIndex());
        bodies.push_back(entity);
    }
    ph::ThermalContactComponent contact;
    contact.TargetEntity = bodies[2].GetHandle();
    contact.ContactArea = 0.01f;
    contact.ConductionDistance = 0.5f;
    scene.AddComponent<ph::ThermalContactComponent>(bodies[0].GetIndex()) = contact;
    // 物体を消した前後のどちらへも戻るようにします。登録が古いComponentを指したままだと検出されます。
    const auto applyInput = [&scene, &bodies](std::size_t frame)
    {
        if (frame == 100u)
        {
            scene.DestroyEntity(bodies[1]);
        }
    };
    Require(IsReproducedAfterRewind(scene, applyInput, [&scene]() { return ReadScene(scene); }) == true,
        "the temperatures are reproduced");

    SceneSnapshot snapshot;
    Require(snapshot.Capture(scene).IsSucceeded() == true, "the thermal bodies are captured");
    Require(snapshot.Restore(scene).IsSucceeded() == true, "the thermal bodies are restored");
    Require(scene.GetPhysicsSimulationWorld().GetThermalWorld().GetRegisteredBodyCount() == 0u,
        "the registrations of the replaced components are removed");
    registry.RegisterField(other);
    RequireRegistrationChanged(snapshot.Restore(scene), "Thermal");
    registry.UnregisterField(other);
    registry.UnregisterField(ambient);
}

class SwirlField final : public ph::VectorField
{
public:
    explicit SwirlField(float speed) : m_Speed(speed) {}
    math::Vec3 Evaluate(const math::Vec3& position) const override
    {
        return { m_Speed * std::sin(position.y), m_Speed * std::cos(position.x), 0.0f };
    }

private:
    float m_Speed = 0.0f;
};

constexpr std::uint32_t ThermalGridSize = 6u;

ph::DenseSDFGrid CreateThermalGrid()
{
    return { { 0.0f, 0.0f, 0.0f }, { 1.0f, 1.0f, 1.0f }, { ThermalGridSize, ThermalGridSize, ThermalGridSize } };
}

std::shared_ptr<ph::GridThermalCoupling> CreateGridThermal()
{
    const ph::DenseSDFGrid grid = CreateThermalGrid();
    std::vector<double> temperatures(grid.GetVoxelCount());
    for (std::size_t cell = 0u; cell < temperatures.size(); ++cell)
    {
        temperatures[cell] = 300.0 + static_cast<double>(cell % 11u);
    }
    auto field = ph::GridTemperatureField::Create(grid, 1000.0, 50.0, temperatures);
    Require(field.has_value() == true, "the temperature grid is created");
    return std::make_shared<ph::GridThermalCoupling>(std::move(*field));
}

std::shared_ptr<const ph::ElectromagneticPotentialResult> CreateJouleHeat(double density)
{
    auto result = std::make_shared<ph::ElectromagneticPotentialResult>();
    result->Grid = CreateThermalGrid();
    result->JouleHeat.assign(result->Grid.GetVoxelCount(), 0.0);
    result->JouleHeat[7] = density;
    return result;
}

void TestGridThermal()
{
    const auto firstHeat = CreateJouleHeat(2000.0);
    const auto secondHeat = CreateJouleHeat(9000.0);
    const auto firstVelocity = std::make_shared<SwirlField>(0.5f);
    const auto secondVelocity = std::make_shared<SwirlField>(-1.0f);
    Scene scene;
    ph::PhysicsSimulationWorld& world = scene.GetPhysicsSimulationWorld();
    const auto thermal = CreateGridThermal();
    world.SetGridThermalCoupling(thermal);
    const std::size_t cellCount = thermal->GetField().GetTemperatures().size();
    const std::vector<double> fuel(cellCount, 1.0);
    const std::vector<ph::GridHeatParticle> firstParticles{ { { 2.5f, 2.5f, 2.5f }, 500.0 } };
    const std::vector<ph::GridHeatParticle> secondParticles{ { { 4.5f, 1.5f, 2.5f }, 900.0 } };
    // 熱源、流速、燃料は所有する側がいつでも変えられるため、変える前後のどちらへも戻します。
    const auto applyInput = [&](std::size_t frame)
    {
        if (frame == 0u)
        {
            Require(thermal->SetJouleHeating(firstHeat) == true, "the first heat source is set");
            thermal->SetFluidVelocity(firstVelocity);
            thermal->SetParticles(firstParticles);
            Require(thermal->SetCombustion({ 303.0, 0.4, 3000.0 }, fuel) == true, "the fuel is set");
        }
        if (frame == 80u)
        {
            Require(thermal->SetJouleHeating(secondHeat) == true, "the second heat source is set");
        }
        if (frame == 90u)
        {
            thermal->SetFluidVelocity(secondVelocity);
        }
        if (frame == 100u)
        {
            thermal->SetParticles(secondParticles);
        }
        if (frame == 105u)
        {
            Require(thermal->SetCombustion({ 301.0, 0.2, 8000.0 }, fuel) == true, "the fuel is replaced");
        }
    };
    const auto read = [&thermal]()
    {
        const auto temperatures = thermal->GetField().GetTemperatures();
        const auto remaining = thermal->GetFuelDensity();
        std::vector<double> values(temperatures.begin(), temperatures.end());
        values.insert(values.end(), remaining.begin(), remaining.end());
        const ph::GridThermalExchange& exchange = thermal->GetLastExchange();
        values.insert(values.end(), { exchange.m_ThermalTimeSeconds, static_cast<double>(exchange.m_TemperatureGeneration),
            static_cast<double>(exchange.m_JouleGeneration), static_cast<double>(exchange.m_VelocityGeneration),
            static_cast<double>(thermal->GetLastStatus()) });
        return values;
    };
    Require(IsReproducedAfterRewind(scene, applyInput, read) == true, "the grid temperature is reproduced");
    Require(thermal->GetLastStatus() == ph::GridThermalStepStatus::Advanced, "the grid temperature advances");

    SceneSnapshot snapshot;
    SceneSnapshot workspace;
    const long thermalUseCount = thermal.use_count();
    Require(snapshot.Capture(scene).IsSucceeded() == true, "the grid temperature is captured");
    Require(snapshot.GetAllocatedBytes() >= cellCount * 3u * sizeof(double), "the grid size is counted");
    const long useCount = secondHeat.use_count();
    Require(snapshot.Restore(scene, workspace).IsSucceeded() == true, "the grid temperature is restored");
    Require(secondHeat.use_count() == useCount, "the workspace does not keep the heat source");
    Require(thermal.use_count() == thermalUseCount + 1, "only the snapshot keeps the grid");
    thermal->SetFluidVelocity(std::make_shared<SwirlField>(1.0e6f));
    scene.OnUpdate(scene.GetFixedPhysicsDeltaTime());
    Require(thermal->GetLastStatus() == ph::GridThermalStepStatus::UnstableStep, "the unstable step is reported");
    Require(snapshot.Restore(scene).IsSucceeded() == true, "the grid is restored after an unstable step");
    Require(thermal->GetLastStatus() == ph::GridThermalStepStatus::Advanced, "the saved status is restored");
    const auto replacement = CreateGridThermal();
    world.SetGridThermalCoupling(replacement);
    RequireRegistrationChanged(snapshot.Restore(scene), "Thermal");
    // 別の格子へ替えた後も、前の格子の写しを混ぜずに保存できることを確認します。
    Require(snapshot.Capture(scene).IsSucceeded() == true, "the replaced grid is captured");
    const std::vector<double> saved(replacement->GetField().GetTemperatures().begin(),
        replacement->GetField().GetTemperatures().end());
    scene.OnUpdate(scene.GetFixedPhysicsDeltaTime());
    Require(snapshot.Restore(scene).IsSucceeded() == true, "the replaced grid is restored");
    const auto restored = replacement->GetField().GetTemperatures();
    Require(saved == std::vector<double>(restored.begin(), restored.end()), "the replaced grid returns to the saved values");
    world.SetGridThermalCoupling(nullptr);
}

// 単位立方体を6個の四面体に分け、底面を固定した弾性体です。
struct ElasticCube
{
    ElasticCube()
    {
        for (std::uint32_t corner = 0u; corner < 8u; ++corner)
        {
            Points.push_back({ static_cast<double>(corner & 1u), static_cast<double>((corner >> 1u) & 1u),
                static_cast<double>((corner >> 2u) & 1u) });
            for (std::uint32_t axis = 0u; corner < 4u && axis < 3u; ++axis)
            {
                Conditions.push_back({ corner, axis, 0.0 });
            }
        }
        Cells = { { 0, 1, 3, 7 }, { 0, 5, 1, 7 }, { 0, 3, 2, 7 }, { 0, 2, 6, 7 }, { 0, 4, 5, 7 }, { 0, 6, 4, 7 } };
    }

    bool Prepare(ph::continuum::ContinuumDynamicsParticipant& participant, double timeStep) const
    {
        const auto material = ph::continuum::MakeLinearElasticMaterial(1.0e5, 0.3);
        ph::continuum::ContinuumDynamicsDefinition definition;
        definition.m_RestPositions = Points;
        definition.m_Cells = Cells;
        definition.m_Material = *material;
        definition.m_Density = 1000.0;
        definition.m_Conditions = Conditions;
        definition.m_TimeStep = timeStep;
        const std::vector<double> zero(Points.size() * 3u, 0.0);
        return participant.Prepare(definition, CreateLoad(0u), zero, zero).HasValue();
    }

    std::vector<double> CreateLoad(std::size_t frame) const
    {
        std::vector<double> load(Points.size() * 3u, 0.0);
        for (std::size_t dof = 12u; dof < load.size(); ++dof)
        {
            load[dof] = 5.0 * std::sin(static_cast<double>(dof) + 0.1 * static_cast<double>(frame));
        }
        return load;
    }

    std::vector<math::DVec3> Points;
    std::vector<ph::continuum::TetCell> Cells;
    std::vector<ph::continuum::DirichletCondition> Conditions;
};

void TestContinuum()
{
    const ElasticCube cube;
    Scene scene;
    const double timeStep = scene.GetFixedPhysicsDeltaTime();
    ph::continuum::ContinuumWorld& world = scene.GetPhysicsSimulationWorld().GetContinuumWorld();
    ph::continuum::ContinuumDynamicsParticipant participant;
    ph::continuum::ContinuumDynamicsParticipant other;
    Require(cube.Prepare(participant, timeStep) == true && cube.Prepare(other, timeStep) == true, "the cubes are prepared");
    Require(world.RegisterParticipant(participant) == true, "the cube is registered");
    // 荷重は次に設定するまで持ち越されるため、毎フレームは設定しません。
    const auto applyInput = [&participant, &cube](std::size_t frame)
    {
        if (frame % 7u == 0u)
        {
            Require(participant.SetLoad(cube.CreateLoad(frame)) == true, "the load is set");
        }
    };
    const auto read = [&participant]()
    {
        const auto& state = *participant.GetAcceptedState();
        const auto& output = *participant.GetOutput();
        std::vector<double> values;
        for (const std::vector<double>* pValues : { &state.m_Displacement, &state.m_Velocity, &state.m_Acceleration,
            &output.m_Displacement, &output.m_Velocity })
        {
            values.insert(values.end(), pValues->begin(), pValues->end());
        }
        const auto& stamp = participant.GetStamp();
        values.insert(values.end(), { static_cast<double>(stamp.m_StateGeneration), static_cast<double>(stamp.m_Tick),
            stamp.m_TimeSeconds, output.m_Stamp.m_TimeSeconds });
        return values;
    };
    Require(IsReproducedAfterRewind(scene, applyInput, read) == true, "the elastic body is reproduced");
    Require(participant.GetLastReport().m_Outcome == ph::continuum::ContinuumStepOutcome::Accepted, "the step is accepted");

    SceneSnapshot snapshot;
    Require(snapshot.Capture(scene).IsSucceeded() == true, "the elastic body is captured");
    // 区間の仕事は、運動には使わない前回の荷重からも計算されます。
    const auto advanceAndGetWork = [&scene, &participant]()
    {
        scene.OnUpdate(scene.GetFixedPhysicsDeltaTime());
        return participant.GetLastReport().m_Diagnostics->m_Accounting->m_ExternalWork;
    };
    const double work = advanceAndGetWork();
    Require(participant.SetLoad(cube.CreateLoad(40u)) == true, "another load is set");
    advanceAndGetWork();
    Require(snapshot.Restore(scene).IsSucceeded() == true, "the elastic body is restored");
    Require(advanceAndGetWork() == work, "the work of the step is reproduced");
    Require(world.RegisterParticipant(other) == true, "another cube is registered");
    RequireRegistrationChanged(snapshot.Restore(scene), "Continuum");
    Require(world.UnregisterParticipant(other) == true, "another cube is unregistered");
    Require(snapshot.Restore(scene).IsSucceeded() == true, "the same participant is accepted");
    Require(cube.Prepare(participant, timeStep) == true, "the cube is prepared again");
    RequireRegistrationChanged(snapshot.Restore(scene), "Continuum");
    Require(world.UnregisterParticipant(participant) == true, "the cube is unregistered");
    RequireRegistrationChanged(snapshot.Restore(scene), "Continuum");
}
}

void RunSceneRewindPhysicsSelfTests()
{
    TestGravityModes();
    TestGravitySettingsChange();
    TestElectromagnetism(ph::MagneticForceMode::StepStartVelocity);
    TestElectromagnetism(ph::MagneticForceMode::Boris);
    TestThermalBodies();
    TestGridThermal();
    TestContinuum();
}
}
