#include "Raven/Physics/Contact.h"
#include "Raven/Physics/Coupling/ConservativeGridTransfer.h"
#include "Raven/Physics/Coupling/GridThermalCoupling.h"
#include "Raven/Physics/Electromagnetism/GridElectromagnetism.h"
#include "Raven/Physics/Numerical/Transport/GridTransport.h"
#include "Raven/Physics/Thermal/ThermalComponents.h"
#include "Raven/Physics/Thermal/ThermalSystem.h"
#include "Raven/Physics/Thermal/ThermalWorld.h"
#include "Raven/Scene/Scene.h"

#include <cstdio>
#include <utility>
#include <algorithm>
#include <array>
#include <cassert>
#include <cmath>
#include <limits>
#include <numbers>
#include <numeric>
#include <vector>

namespace Raven::ph::tests
{
namespace
{
float CalculateThermalEnergy(const ThermalBody& body)
{
    return body.GetHeatCapacity() * body.Temperature;
}

void RunThermalConductionTest()
{
    ThermalBody hotBody{};
    hotBody.Temperature = 373.15f;
    hotBody.Mass = 1.0f;
    hotBody.Material.SpecificHeatCapacity = 500.0f;
    hotBody.Material.ThermalConductivity = 50.0f;

    ThermalBody coldBody = hotBody;
    coldBody.Temperature = 293.15f;

    ThermalWorld world{};
    assert(world.RegisterBody(hotBody) == true);
    assert(world.RegisterBody(coldBody) == true);

    ThermalContact contact{};
    contact.BodyA = &hotBody;
    contact.BodyB = &coldBody;
    contact.ContactArea = 0.01f;
    contact.ConductionDistance = 0.01f;
    assert(world.RegisterContact(contact) == true);

    const float initialEnergy = CalculateThermalEnergy(hotBody) + CalculateThermalEnergy(coldBody);

    world.Step(1.0f);

    assert(hotBody.Temperature < 373.15f);
    assert(coldBody.Temperature > 293.15f);
    assert(std::abs(CalculateThermalEnergy(hotBody) + CalculateThermalEnergy(coldBody) - initialEnergy) < 1.0f);

    world.Step(100000.0f);

    assert(std::abs(hotBody.Temperature - 333.15f) < 1.0e-3f);
    assert(std::abs(coldBody.Temperature - 333.15f) < 1.0e-3f);
}

void RunThermalNetworkSubstepTest()
{
    ThermalBody hotBody{};
    ThermalBody centerBody{};
    ThermalBody coldBody{};

    hotBody.Temperature = 400.0f;
    centerBody.Temperature = 300.0f;
    coldBody.Temperature = 200.0f;

    hotBody.Material.SpecificHeatCapacity = 1.0f;
    centerBody.Material.SpecificHeatCapacity = 1.0f;
    coldBody.Material.SpecificHeatCapacity = 1.0f;

    ThermalWorld world{};
    assert(world.RegisterBody(hotBody) == true);
    assert(world.RegisterBody(centerBody) == true);
    assert(world.RegisterBody(coldBody) == true);

    ThermalContact hotToCenter{};
    hotToCenter.BodyA = &hotBody;
    hotToCenter.BodyB = &centerBody;
    hotToCenter.ThermalConductance = 10.0f;
    assert(world.RegisterContact(hotToCenter) == true);

    ThermalContact centerToCold{};
    centerToCold.BodyA = &centerBody;
    centerToCold.BodyB = &coldBody;
    centerToCold.ThermalConductance = 10.0f;
    assert(world.RegisterContact(centerToCold) == true);

    const float initialEnergy =
        CalculateThermalEnergy(hotBody)
        + CalculateThermalEnergy(centerBody)
        + CalculateThermalEnergy(coldBody);

    world.Step(1.0f);

    assert(world.GetLastSubstepCount() >= 40u && world.GetLastSubstepCount() <= 41u);
    assert(std::abs(
        CalculateThermalEnergy(hotBody)
        + CalculateThermalEnergy(centerBody)
        + CalculateThermalEnergy(coldBody)
        - initialEnergy) < 1.0e-3f);
    assert(std::abs(centerBody.Temperature - 300.0f) < 1.0e-3f);
}

void RunThermalConvectionTest()
{
    ThermalBody body{};
    body.Temperature = 373.15f;
    body.Material.SpecificHeatCapacity = 100.0f;

    ThermalWorld world{};
    assert(world.RegisterBody(body) == true);

    ThermalEnvironmentContact convection{};
    convection.Body = &body;
    convection.AmbientTemperature = 293.15f;
    convection.HeatTransferCoefficient = 10.0f;
    convection.SurfaceArea = 2.0f;
    assert(world.RegisterEnvironmentContact(convection) == true);

    assert(std::abs(world.GetEnvironmentContacts().front().ThermalConductance - 20.0f) < 1.0e-6f);

    world.Step(1.0f);
    assert(body.Temperature < 373.15f && body.Temperature >= 293.15f);

    for (std::size_t stepIndex = 0u; stepIndex < 100u; ++stepIndex)
    {
        world.Step(1.0f);
    }

    assert(std::abs(body.Temperature - 293.15f) < 1.0e-3f);
}

void RunThermalRadiationTest()
{
    ThermalBody body{};
    body.Temperature = 800.0f;
    body.Mass = 1.0f;
    body.Material.SpecificHeatCapacity = 100.0f;

    ThermalWorld world{};
    assert(world.RegisterBody(body) == true);

    ThermalRadiationContact radiation{};
    radiation.Body = &body;
    radiation.EnvironmentTemperature = 300.0f;
    radiation.Emissivity = 1.0f;
    radiation.SurfaceArea = 1.0f;
    assert(world.RegisterRadiationContact(radiation) == true);
    assert(world.GetRadiationContactCount() == 1u);

    const float heatFlow = ThermalWorld::CalculateRadiationHeatFlow(800.0f, 300.0f, 1.0f, 1.0f);
    assert(heatFlow < 0.0f);
    assert(ThermalWorld::CalculateRadiationTangentConductance(800.0f, 1.0f, 1.0f) > 0.0f);

    const float initialTemperature = body.Temperature;
    world.Step(0.1f);

    assert(body.Temperature < initialTemperature);
    assert(body.Temperature >= 300.0f);

    for (std::size_t stepIndex = 0u; stepIndex < 10000u; ++stepIndex)
    {
        world.Step(0.1f);
    }

    assert(body.Temperature < 310.0f);
    assert(body.Temperature >= 300.0f);

    ThermalRadiationContact invalidRadiation{};
    invalidRadiation.Body = &body;
    invalidRadiation.Emissivity = 1.1f;
    assert(world.RegisterRadiationContact(invalidRadiation) == false);
}

void RunThermalPhaseChangeTest()
{
    ThermalBody body{};
    body.Temperature = 263.15f;
    body.Mass = 1.0f;
    body.Material.SpecificHeatCapacity = 100.0f;
    body.PhaseChangeTemperature = 273.15f;
    body.LatentHeatOfFusion = 1000.0f;
    body.LiquidSpecificHeatCapacity = 200.0f;

    // 1000Jで固相を10K加熱して融点へ到達します。
    body.ApplyHeat(1000.0f);
    assert(std::abs(body.Temperature - 273.15f) < 1.0e-4f);
    assert(std::abs(body.MeltFraction) < 1.0e-6f);

    // 次の500Jは温度を変えず潜熱へ入り、半分だけ融解します。
    body.ApplyHeat(500.0f);
    assert(std::abs(body.Temperature - 273.15f) < 1.0e-4f);
    assert(std::abs(body.MeltFraction - 0.5f) < 1.0e-6f);

    body.ApplyHeat(500.0f);
    assert(std::abs(body.MeltFraction - 1.0f) < 1.0e-6f);
    assert(std::abs(body.Temperature - 273.15f) < 1.0e-4f);

    // 完全融解後は液相比熱で温度が上昇します。
    body.ApplyHeat(200.0f);
    assert(std::abs(body.Temperature - 274.15f) < 1.0e-4f);

    // 冷却時は逆順に、液相顕熱→凝固潜熱→固相顕熱へ戻ります。
    body.ApplyHeat(-200.0f);
    assert(std::abs(body.Temperature - 273.15f) < 1.0e-4f);

    body.ApplyHeat(-500.0f);
    assert(std::abs(body.MeltFraction - 0.5f) < 1.0e-6f);

    body.ApplyHeat(-500.0f);
    assert(std::abs(body.MeltFraction) < 1.0e-6f);

    body.ApplyHeat(-1000.0f);
    assert(std::abs(body.Temperature - 263.15f) < 1.0e-4f);

    // Solver経由でも熱量がApplyHeatへ流れ、潜熱が温度上昇より先に消費されることを確認します。
    body.Temperature = 273.15f;
    body.MeltFraction = 0.0f;

    ThermalWorld world{};
    assert(world.RegisterBody(body) == true);

    ThermalEnvironmentContact environment{};
    environment.Body = &body;
    environment.AmbientTemperature = 373.15f;
    environment.ThermalConductance = 10.0f;
    assert(world.RegisterEnvironmentContact(environment) == true);

    world.Step(0.5f);

    assert(std::abs(body.Temperature - 273.15f) < 1.0e-4f);
    assert(body.MeltFraction > 0.0f);
    assert(body.MeltFraction < 1.0f);
}

void RunThermalEcsSynchronizationTest()
{
    Scene scene{};

    Entity hotEntity = scene.CreateEntity("ThermalHot");
    Entity coldEntity = scene.CreateEntity("ThermalCold");

    hotEntity.AddComponent<ThermalBodyComponent>();
    coldEntity.AddComponent<ThermalBodyComponent>();

    ThermalBodyComponent& hotComponent = hotEntity.GetComponent<ThermalBodyComponent>();
    ThermalBodyComponent& coldComponent = coldEntity.GetComponent<ThermalBodyComponent>();
    hotComponent.Body.Temperature = 373.15f;
    coldComponent.Body.Temperature = 293.15f;

    ThermalContactComponent& link = hotEntity.AddComponent<ThermalContactComponent>();
    link.TargetEntity = coldEntity.GetHandle();
    link.ContactArea = 0.01f;
    link.ConductionDistance = 0.01f;

    ThermalConvectionComponent& convection = hotEntity.AddComponent<ThermalConvectionComponent>();
    convection.AmbientTemperature = 293.15f;
    convection.HeatTransferCoefficient = 5.0f;
    convection.SurfaceArea = 2.0f;

    ThermalRadiationComponent& radiation = hotEntity.AddComponent<ThermalRadiationComponent>();
    radiation.EnvironmentTemperature = 293.15f;
    radiation.Emissivity = 0.8f;
    radiation.SurfaceArea = 2.0f;

    ThermalSystem::SynchronizeWorld(scene);

    ThermalWorld& world = scene.GetPhysicsSimulationWorld().GetThermalWorld();
    assert(world.GetRegisteredBodyCount() == 2u);
    assert(world.GetContactCount() == 1u);
    assert(world.GetEnvironmentContactCount() == 1u);
    assert(world.GetRadiationContactCount() == 1u);

    world.Step(1.0f);

    assert(hotComponent.Body.Temperature < 373.15f);
    assert(coldComponent.Body.Temperature > 293.15f);

    scene.DestroyEntity(coldEntity);
    ThermalSystem::SynchronizeWorld(scene);

    assert(world.GetRegisteredBodyCount() == 1u);
    assert(world.GetContactCount() == 0u);
    assert(world.GetEnvironmentContactCount() == 1u);
    assert(world.GetRadiationContactCount() == 1u);
}

void RunRigidContactThermalCouplingTest()
{
    Scene scene{};

    Entity hotEntity = scene.CreateEntity("RigidThermalHot");
    Entity coldEntity = scene.CreateEntity("RigidThermalCold");

    hotEntity.AddComponent<ThermalBodyComponent>();
    coldEntity.AddComponent<ThermalBodyComponent>();
    hotEntity.AddComponent<ThermalRigidContactComponent>();
    coldEntity.AddComponent<ThermalRigidContactComponent>();

    ThermalBodyComponent& hotComponent = hotEntity.GetComponent<ThermalBodyComponent>();
    ThermalBodyComponent& coldComponent = coldEntity.GetComponent<ThermalBodyComponent>();
    hotComponent.Body.Temperature = 373.15f;
    coldComponent.Body.Temperature = 293.15f;

    ThermalRigidContactComponent& hotSettings = hotEntity.GetComponent<ThermalRigidContactComponent>();
    ThermalRigidContactComponent& coldSettings = coldEntity.GetComponent<ThermalRigidContactComponent>();

    hotSettings.NominalContactAreaPerPoint = 0.002f;
    coldSettings.NominalContactAreaPerPoint = 0.001f;
    hotSettings.ConductionDistance = 0.02f;
    coldSettings.ConductionDistance = 0.04f;
    hotSettings.ConductivityScale = 1.0f;
    coldSettings.ConductivityScale = 0.25f;

    ThermalSystem::SynchronizeWorld(scene);

    ContactManifold manifold{};
    manifold.A = hotEntity;
    manifold.B = coldEntity;
    manifold.AddPoint(ContactPoint{});
    manifold.AddPoint(ContactPoint{});

    std::vector<ContactManifold> manifolds{ manifold };
    ThermalSystem::AppendRigidBodyContacts(scene, manifolds);

    ThermalWorld& world = scene.GetPhysicsSimulationWorld().GetThermalWorld();
    assert(world.GetContactCount() == 1u);

    const ThermalContact& generatedContact = world.GetContacts().front();
    assert(std::abs(generatedContact.ContactArea - 0.002f) < 1.0e-6f);
    assert(generatedContact.ThermalConductance > 0.0f);

    world.Step(1.0f);

    assert(hotComponent.Body.Temperature < 373.15f);
    assert(coldComponent.Body.Temperature > 293.15f);
}

void RunPhysicsSimulationThermalContactTest()
{
    Scene scene{};

    Entity hotEntity = scene.CreateEntity("PhysicsThermalHot");
    Entity coldEntity = scene.CreateEntity("PhysicsThermalCold");

    hotEntity.GetComponent<TransformComponent>().Position = { 0.0f, 0.0f, 0.0f };
    coldEntity.GetComponent<TransformComponent>().Position = { 0.9f, 0.0f, 0.0f };

    RigidBodyComponent rigidBody{};
    rigidBody.UseGravity = false;
    rigidBody.AllowSleep = false;
    hotEntity.AddComponent<RigidBodyComponent>(rigidBody);
    coldEntity.AddComponent<RigidBodyComponent>(rigidBody);

    ColliderComponent collider{};
    collider.Type = ColliderType::Sphere;
    collider.Radius = 0.5f;
    hotEntity.AddComponent<ColliderComponent>(collider);
    coldEntity.AddComponent<ColliderComponent>(collider);

    hotEntity.AddComponent<ThermalBodyComponent>();
    coldEntity.AddComponent<ThermalBodyComponent>();
    hotEntity.AddComponent<ThermalRigidContactComponent>();
    coldEntity.AddComponent<ThermalRigidContactComponent>();

    ThermalBodyComponent& hotThermal = hotEntity.GetComponent<ThermalBodyComponent>();
    ThermalBodyComponent& coldThermal = coldEntity.GetComponent<ThermalBodyComponent>();
    hotThermal.Body.Temperature = 373.15f;
    coldThermal.Body.Temperature = 293.15f;

    hotEntity.GetComponent<ThermalRigidContactComponent>().NominalContactAreaPerPoint = 0.01f;
    coldEntity.GetComponent<ThermalRigidContactComponent>().NominalContactAreaPerPoint = 0.01f;
    hotEntity.GetComponent<ThermalRigidContactComponent>().ConductionDistance = 0.01f;
    coldEntity.GetComponent<ThermalRigidContactComponent>().ConductionDistance = 0.01f;

    PhysicsSimulationWorld& simulationWorld = scene.GetPhysicsSimulationWorld();
    simulationWorld.StepSimulation(scene, 1.0f / 60.0f);

    assert(simulationWorld.GetRigidBodyWorld().GetContactManifolds().empty() == false);
    assert(simulationWorld.GetThermalWorld().GetContactCount() == 1u);
    assert(hotThermal.Body.Temperature < 373.15f);
    assert(coldThermal.Body.Temperature > 293.15f);
}
}


namespace
{
bool VerifyTemperatureCellPlacement()
{
    const DenseSDFGrid grid{ { 2.0f, -1.0f, 5.0f }, { 1.0f, 2.0f, 0.5f }, { 2, 2, 1 } };
    const std::array initial{ 10.0, 20.0, 30.0, 40.0 };
    auto field = GridTemperatureField::Create(grid, 1.0, 0.0, initial);
    const math::Vec3 boundary{ 3.0f, -1.0f, 5.0f };
    if (field.has_value() == false ||
        field->FindCell({ 2.0f, -1.0f, 5.0f }) != 0 ||
        field->FindCell({ std::nextafter(3.0f, 2.0f), -1.0f, 5.0f }) != 0 ||
        field->FindCell(boundary) != 1 ||
        field->FindCell({ 3.0f, 1.0f, 5.0f }) != 3 ||
        field->FindCell({ 4.0f, 1.0f, 5.0f }).has_value() ||
        field->FindCell({ 3.0f, 1.0f, 5.5f }).has_value() ||
        field->FindCell({ std::numeric_limits<float>::quiet_NaN(), 1.0f, 5.0f }).has_value() ||
        field->Evaluate(boundary) != 20.0f || field->EvaluateInfluence(boundary) != 1.0f)
    {
        return false;
    }
    const std::array particles{ GridHeatParticle{ boundary, 2.0 } };
    if (field->Step(1.0, {}, {}, particles) != GridHeatStatus::Advanced ||
        field->Evaluate(boundary) != 22.0f || field->GetTotalEnergy() != 102.0)
    {
        return false;
    }

    const DenseSDFGrid legacyGrid{ { 1.0e20f, 0.0f, 0.0f }, { 1.0f, 1.0f, 1.0f }, { 1, 1, 1 } };
    const std::array legacyTemperature{ 100.0 };
    const auto legacy = GridTemperatureField::Create(legacyGrid, 1.0, 0.0, legacyTemperature);
    return legacyGrid.TryGetNumericalGeometry().has_value() == false && legacy.has_value() &&
        legacy->FindCell(legacyGrid.Origin) == 0 && legacy->Evaluate(legacyGrid.Origin) == 100.0f;
}

bool VerifyTransportAndSources()
{
    const DenseSDFGrid grid{ {}, { 2.0f, 1.0f, 0.5f }, { 2, 1, 1 } };
    const std::array initial{ 300.0, 320.0 };
    auto forward = GridTemperatureField::Create(grid, 4.0, 0.0, initial);
    auto reverse = GridTemperatureField::Create(grid, 4.0, 0.0, initial);
    if (forward.has_value() == false || reverse.has_value() == false)
    {
        return false;
    }
    const auto ignored = std::numeric_limits<float>::quiet_NaN();
    const std::array forwardSpeed{ math::Vec3{ 2.0f, ignored, ignored }, math::Vec3{ ignored, ignored, ignored } };
    const std::array reverseSpeed{ math::Vec3{ -2.0f, ignored, ignored }, math::Vec3{ ignored, ignored, ignored } };
    const std::array source{ 8.0, 0.0 };
    const std::array particles{ GridHeatParticle{ grid.GetCellCenter(0, 0, 0), 4.0 } };
    const auto unchanged = [&](const GridTemperatureField& field)
    {
        return std::equal(initial.begin(), initial.end(), field.GetTemperatures().begin());
    };
    const double originalEnergy = forward->GetTotalEnergy();
    const double beyondLimit = std::nextafter(1.0, 2.0);
    const std::array invalidSource{ -8.0, 0.0 };
    if (forward->Step(beyondLimit, forwardSpeed, source, particles) != GridHeatStatus::UnstableStep ||
        unchanged(*forward) == false ||
        forward->Step(1.0, forwardSpeed, invalidSource, particles) != GridHeatStatus::InvalidInput ||
        unchanged(*forward) == false ||
        forward->Step(1.0, forwardSpeed, source, particles) != GridHeatStatus::Advanced ||
        reverse->Step(1.0, reverseSpeed, {}, {}) != GridHeatStatus::Advanced)
    {
        return false;
    }
    return forward->GetTemperatures()[0] == 3.0 && forward->GetTemperatures()[1] == 620.0 &&
        forward->GetTotalEnergy() - originalEnergy == 12.0 &&
        reverse->GetTemperatures()[0] == 620.0 && reverse->GetTemperatures()[1] == 0.0 &&
        reverse->GetTotalEnergy() == originalEnergy;
}

double InsulatedDiffusionError(std::uint32_t resolution)
{
    constexpr double diffusivity = 0.125;
    constexpr double initialMean = 300.0;
    constexpr double initialAmplitude = 20.0;
    constexpr double time = 0.125;
    const auto cellWidth = 1.0f / static_cast<float>(resolution);
    const auto steps = resolution * resolution / 2;
    const double dt = time / steps;
    const DenseSDFGrid grid{ {}, { cellWidth, 0.5f, 0.75f }, { resolution, 2, 1 } };
    std::vector<double> initial(grid.GetVoxelCount());
    for (std::size_t cell = 0; cell < initial.size(); ++cell)
    {
        const double x = (static_cast<double>(cell % resolution) + 0.5) * cellWidth;
        initial[cell] = initialMean + initialAmplitude * std::cos(std::numbers::pi * x);
    }
    auto field = GridTemperatureField::Create(grid, 1.0, diffusivity, initial);
    const auto infinity = std::numeric_limits<double>::infinity();
    if (field.has_value() == false)
    {
        return infinity;
    }
    const double initialEnergy = field->GetTotalEnergy();
    for (std::uint32_t step = 0; step < steps; ++step)
    {
        if (field->Step(dt, {}, {}, {}) != GridHeatStatus::Advanced)
        {
            return infinity;
        }
    }
    if (std::abs(field->GetTotalEnergy() - initialEnergy) > 1.0e-10)
    {
        return infinity;
    }
    const double decay = std::exp(-diffusivity * std::numbers::pi * std::numbers::pi * time);
    double error = 0.0;
    for (std::size_t cell = 0; cell < initial.size(); ++cell)
    {
        const double expected = initialMean + (initial[cell] - initialMean) * decay;
        error = std::max(error, std::abs(field->GetTemperatures()[cell] - expected));
    }
    return error;
}
} // namespace

namespace
{
bool VerifyGridCouplingSchedule()
{
    const DenseSDFGrid sourceGrid{ {}, { 1.0f, 1.0f, 2.0f }, { 2, 2, 1 } };
    const DenseSDFGrid targetGrid{ { 0.5f, 0.5f, 0.0f }, { 0.5f, 0.5f, 1.0f }, { 4, 4, 2 } };
    const auto source = std::make_shared<ElectromagneticPotentialResult>();
    source->Grid = sourceGrid;
    source->JouleHeat = { 2.0, 4.0, 6.0, 8.0 };
    const auto mapped = TransferGridDensity(sourceGrid, source->JouleHeat, targetGrid);
    const double power = mapped.has_value() ? std::accumulate(mapped->begin(), mapped->end(), 0.0) * 0.25 : -1.0;
    auto shiftedGrid = targetGrid;
    shiftedGrid.Origin = { 0.75f, 0.75f, 0.0f };
    const auto mixed = TransferGridDensity(sourceGrid, source->JouleHeat, shiftedGrid);
    if (power != 27.0 || mapped->front() != 2.0 || mapped->back() != 0.0 || mixed.has_value() == false ||
        mixed->front() != 5.0 || std::accumulate(mixed->begin(), mixed->end(), 0.0) * 0.25 != 21.25)
    {
        return false;
    }
    std::vector<double> initial(targetGrid.GetVoxelCount(), 300.0);
    auto field = GridTemperatureField::Create(targetGrid, 1.0, 0.0, initial);
    if (field.has_value() == false)
    {
        return false;
    }
    auto coupling = std::make_shared<GridThermalCoupling>(std::move(*field));
    Scene scene;
    auto& world = scene.GetPhysicsSimulationWorld();
    world.SetGridThermalCoupling(coupling);
    if (coupling->SetJouleHeating(source) == false || world.ConfigureGridThermalSchedule(true, 4) == false ||
        world.ConfigureGridThermalSchedule(true, 0))
    {
        return false;
    }
    const double startingEnergy = coupling->GetField().GetTotalEnergy();
    world.StepSimulation(scene, 0.5f);
    const auto first = coupling->GetLastExchange();
    const auto buoyancy = world.SampleGridThermalBuoyancy(targetGrid.GetCellCenter(0, 0, 0),
        { 0.0f, -10.0f, 0.0f }, 300.0, 0.01);
    if (coupling->GetLastStatus() != GridThermalStepStatus::Advanced || first.m_World.has_value() == false ||
        first.m_World->m_Tick != 1 || first.m_World->m_EndTimeSeconds != 0.5 || first.m_ThermalTimeSeconds != 0.5 ||
        first.m_TemperatureGeneration != 1 || first.m_JouleGeneration != 1 ||
        coupling->GetField().GetTotalEnergy() - startingEnergy != 13.5 ||
        buoyancy.has_value() == false || std::abs(buoyancy->y - 0.1f) > 1e-6f)
    {
        return false;
    }
    coupling->StepScheduled(0.5f, 4, *first.m_World);
    const auto& registry = world.GetThermalWorld().GetTemperatureFieldRegistry();
    if (coupling->GetLastExchange().m_TemperatureGeneration != 1 ||
        world.ConfigureGridThermalSchedule(false, 4) == false || registry.ContainsField(coupling->GetField()) ||
        world.SampleGridThermalBuoyancy(targetGrid.GetCellCenter(0, 0, 0), {}, 300.0, 0.01).has_value())
    {
        return false;
    }
    world.StepSimulation(scene, 0.5f);
    if (coupling->GetField().GetTotalEnergy() - startingEnergy != 13.5 ||
        world.ConfigureGridThermalSchedule(true, 4) == false || registry.ContainsField(coupling->GetField()) == false ||
        coupling->SetJouleHeating(source) == false)
    {
        return false;
    }
    world.StepSimulation(scene, 0.5f);
    const auto& resumed = coupling->GetLastExchange();
    std::printf("Coupling transfer: overlap_power=%.9g W, resumed_energy_gain=%.9g J\n",
        power, coupling->GetField().GetTotalEnergy() - startingEnergy);
    return coupling->GetLastStatus() == GridThermalStepStatus::Advanced && resumed.m_World.has_value() &&
        resumed.m_World->m_Tick == 3 && resumed.m_World->m_EndTimeSeconds == 1.5 && resumed.m_ThermalTimeSeconds == 1.0 &&
        resumed.m_TemperatureGeneration == 2 && resumed.m_JouleGeneration == 1 &&
        coupling->GetField().GetTotalEnergy() - startingEnergy == 27.0;
}

bool VerifyGridCouplingRollback()
{
    const DenseSDFGrid grid{ {}, { 1.0f, 1.0f, 1.0f }, { 1, 1, 1 } };
    const std::array initial{ 300.0 };
    const std::array fuel{ 1.0 };
    auto field = GridTemperatureField::Create(grid, 1.0, 0.0, initial);
    if (field.has_value() == false)
    {
        return false;
    }
    GridThermalCoupling coupling(std::move(*field));
    const auto source = std::make_shared<ElectromagneticPotentialResult>();
    source->Grid = grid;
    source->JouleHeat = { 0.75 * (std::numeric_limits<float>::max)() };
    if (coupling.SetCombustion({ 100.0, 0.125, 0.0 }, fuel) == false || coupling.SetJouleHeating(source) == false)
    {
        return false;
    }
    // 最初のサブステップだけなら有効だが、2回目は温度の公開精度を超える。
    const GridThermalWorldStamp stamp{ 1, 2.0 };
    coupling.StepScheduled(2.0f, 2, stamp);
    if (coupling.GetLastStatus() != GridThermalStepStatus::InvalidInput ||
        coupling.GetLastExchange().m_TemperatureGeneration != 0 ||
        coupling.GetField().GetTemperatures().front() != 300.0 || coupling.GetFuelDensity().front() != 1.0 ||
        coupling.SetJouleHeating(nullptr) == false)
    {
        return false;
    }
    coupling.StepScheduled(2.0f, 2, stamp);
    coupling.StepScheduled(2.0f, 2, stamp);
    return coupling.GetLastStatus() == GridThermalStepStatus::Advanced &&
        coupling.GetLastExchange().m_TemperatureGeneration == 1 &&
        coupling.GetLastExchange().m_ThermalTimeSeconds == 2.0 && coupling.GetFuelDensity().front() == 0.75;
}

double GridCouplingTimeError(std::uint32_t substeps)
{
    const DenseSDFGrid grid{ {}, { 1.0f, 1.0f, 1.0f }, { 2, 1, 1 } };
    const std::array initial{ 320.0, 300.0 };
    auto field = GridTemperatureField::Create(grid, 1.0, 1.0, initial);
    if (field.has_value() == false)
    {
        return std::numeric_limits<double>::infinity();
    }
    GridThermalCoupling coupling(std::move(*field));
    const auto source = std::make_shared<ElectromagneticPotentialResult>();
    source->Grid = DenseSDFGrid{ {}, { 0.5f, 1.0f, 1.0f }, { 4, 1, 1 } };
    source->JouleHeat = { 4.0, 4.0, 0.0, 0.0 };
    if (coupling.SetJouleHeating(source) == false)
    {
        return std::numeric_limits<double>::infinity();
    }
    coupling.StepScheduled(0.5f, substeps, { 1, 0.5 });
    if (coupling.GetLastStatus() != GridThermalStepStatus::Advanced ||
        std::abs(coupling.GetField().GetTotalEnergy() - 622.0) > 1e-10)
    {
        return std::numeric_limits<double>::infinity();
    }
    // 左セルに 4 W を加えると、平均は 311 K、温度差の半分は 1 + 9 exp(-1) K。
    return std::abs(coupling.GetField().GetTemperatures().front() - (312.0 + 9.0 * std::exp(-1.0)));
}
bool VerifyTransportStabilityLimit()
{
    using namespace numerical;
    constexpr GridIndex extent{ 2, 1, 1 };
    constexpr GridPosition spacing{ 1.0, 1.0, 1.0 };
    constexpr GridPosition diffusion{ 0.25, 0.0, 0.0 };
    const std::array values{ 8.0, 4.0 };
    std::array<math::Vec3, 2> speeds{};
    speeds[0] = { 0.75f, 0.0f, 0.0f };
    const auto forward = ComputeClosedGridTransport(extent, spacing, 1.0, diffusion, values, speeds);
    speeds[0] = { -0.75f, 0.0f, 0.0f };
    const auto reverse = ComputeClosedGridTransport(extent, spacing, 1.0, diffusion, values, speeds);
    speeds[0] = { std::nextafter(0.75f, 1.0f), 0.0f, 0.0f };
    const auto unstable = ComputeClosedGridTransport(extent, spacing, 1.0, diffusion, values, speeds);
    speeds[0] = { std::numeric_limits<float>::infinity(), 0.0f, 0.0f };
    const auto invalid = ComputeClosedGridTransport(extent, spacing, 1.0, diffusion, values, speeds);
    return forward.m_Status == GridTransportStatus::Advanced && forward.m_Change == std::vector{ -7.0, 7.0 } &&
        reverse.m_Status == GridTransportStatus::Advanced && reverse.m_Change == std::vector{ 2.0, -2.0 } &&
        unstable.m_Status == GridTransportStatus::UnstableStep && unstable.m_Change.empty() &&
        invalid.m_Status == GridTransportStatus::InvalidInput && invalid.m_Change.empty();
}

} // namespace

bool RunGridThermalSelfTests()
{
    const double coarseTimeError = GridCouplingTimeError(8);
    const double fineTimeError = GridCouplingTimeError(16);
    const double timeRatio = coarseTimeError / fineTimeError;
    std::printf("Coupling time convergence: coarse=%.9g K fine=%.9g K ratio=%.5f\n",
        coarseTimeError, fineTimeError, timeRatio);
    if (VerifyGridCouplingSchedule() == false || VerifyGridCouplingRollback() == false ||
        std::isfinite(timeRatio) == false || timeRatio < 1.8 || timeRatio > 2.3)
    {
        return false;
    }
    const double coarseDiffusionError = InsulatedDiffusionError(8);
    const double fineDiffusionError = InsulatedDiffusionError(16);
    const double diffusionRatio = coarseDiffusionError / fineDiffusionError;
    std::printf("Insulated diffusion: coarse error=%.9g K, fine error=%.9g K, ratio=%.5f\n",
        coarseDiffusionError, fineDiffusionError, diffusionRatio);
    if (VerifyTemperatureCellPlacement() == false || VerifyTransportAndSources() == false ||
        VerifyTransportStabilityLimit() == false || fineDiffusionError > 0.01 ||
        diffusionRatio < 3.8 || diffusionRatio > 4.2 || std::isfinite(diffusionRatio) == false)
    {
        return false;
    }
    const DenseSDFGrid grid{ {}, { 1.0f, 1.0f, 1.0f }, { 3, 1, 1 } };
    const std::array material{ ElectromagneticMaterial{ 2.0, 1.0, 1.0 } };
    const auto materialGrid = ElectromagneticMaterialGrid::Build(grid, material, 0, {});
    const std::array<std::optional<double>, 3> electrode{ 4.0, std::nullopt, 0.0 };
    std::shared_ptr<const ElectromagneticPotentialResult> electrical;
    if (materialGrid.has_value() == false ||
        SolveElectromagneticPotential(*materialGrid, ElectromagneticPotentialMode::SteadyCurrent,
            electrode, {}, 100, 1.0e-12, electrical) != ElectromagneticSolveStatus::Converged)
    {
        return false;
    }

    const std::array initial{ 300.0, 300.0, 300.0 };
    auto temperature = GridTemperatureField::Create(grid, 2.0, 0.0, initial);
    if (temperature.has_value() == false)
    {
        return false;
    }
    auto thermal = std::make_shared<GridThermalCoupling>(std::move(*temperature));
    if (thermal->SetJouleHeating(electrical) == false)
    {
        return false;
    }
    const std::array particle{ GridHeatParticle{ grid.GetCellCenter(1, 0, 0), 4.0 } };
    thermal->SetParticles(particle);
    Scene scene;
    auto& world = scene.GetPhysicsSimulationWorld();
    world.SetGridThermalCoupling(thermal);
    const auto probe = grid.GetCellCenter(1, 0, 0);
    auto probeEntity = scene.CreateEntity("Grid temperature probe");
    probeEntity.GetComponent<TransformComponent>().Position = probe;
    auto& probeBody = probeEntity.AddComponent<ThermalBodyComponent>().Body;
    probeBody.Temperature = 300.0f;
    probeBody.Material.SpecificHeatCapacity = 1.0f;
    auto& convection = probeEntity.AddComponent<ThermalConvectionComponent>();
    convection.HeatTransferCoefficient = 1.0f;
    convection.SurfaceArea = 1.0f;
    world.StepSimulation(scene, 0.25f);
    const double energyError = std::abs(thermal->GetField().GetTotalEnergy() - 1804.0);
    const auto& registry = world.GetThermalWorld().GetTemperatureFieldRegistry();
    if (thermal->GetLastStatus() != GridThermalStepStatus::Advanced || energyError > 1.0e-10 || probeBody.Temperature <= 300.0f ||
        std::abs(registry.Evaluate(probe, 0.0f) - 301.5f) > 1.0e-6f ||
        registry.Evaluate({ -1.0f, 0.0f, 0.0f }, 275.0f) != 275.0f)
    {
        return false;
    }

    class TestFluid final : public FluidSimulationParticipant, public VectorField
    {
    public:
        void SimulateFluid(float) override { m_Speed = 1.0f; }
        math::Vec3 Evaluate(const math::Vec3&) const override { return { m_Speed, 0.0f, 0.0f }; }
    private:
        float m_Speed = 0.0f;
    };
    const std::array hotCell{ 100.0, 0.0, 0.0 };
    auto transport = GridTemperatureField::Create(grid, 1.0, 0.0, hotCell);
    if (transport.has_value() == false)
    {
        return false;
    }
    const auto fluid = std::make_shared<TestFluid>();
    auto advected = std::make_shared<GridThermalCoupling>(std::move(*transport));
    advected->SetFluidVelocity(fluid);
    if (world.GetFluidWorld().RegisterSimulationParticipant(*fluid) == false)
    {
        return false;
    }
    world.SetGridThermalCoupling(advected);
    world.StepSimulation(scene, 0.25f);
    const auto translated = advected->GetField().GetTemperatures();
    if (registry.ContainsField(thermal->GetField()) || advected->GetLastStatus() != GridThermalStepStatus::Advanced ||
        translated[0] != 75.0 || translated[1] != 25.0 || translated[2] != 0.0 ||
        advected->GetField().GetTotalEnergy() != 100.0)
    {
        return false;
    }
    world.GetFluidWorld().UnregisterSimulationParticipant(*fluid);
    world.SetGridThermalCoupling(nullptr);

    const DenseSDFGrid reactionGrid{ {}, { 1.0f, 1.0f, 1.0f }, { 2, 1, 1 } };
    const std::array ignitionTemperature{ 500.0, 299.0 };
    auto diffused = GridTemperatureField::Create(reactionGrid, 1.0, 1.0, ignitionTemperature);
    if (diffused.has_value() == false)
    {
        return false;
    }
    GridThermalCoupling reaction(std::move(*diffused));
    const std::array fuel{ 1.0, 1.0 };
    if (reaction.SetCombustion({ 300.0, 1.0, 100.0 }, fuel) == false)
    {
        return false;
    }
    reaction.Step(2.0f);
    if (reaction.GetLastStatus() != GridThermalStepStatus::UnstableStep ||
        reaction.GetFuelDensity()[0] != 1.0 || reaction.GetField().GetTemperatures()[0] != 500.0)
    {
        return false;
    }
    reaction.Step(0.25f);
    if (reaction.GetLastStatus() != GridThermalStepStatus::Advanced || reaction.GetFuelDensity()[1] != 1.0 ||
        reaction.GetField().GetTemperatures()[1] != 349.25 || reaction.GetField().GetTotalEnergy() != 824.0)
    {
        return false;
    }
    reaction.Step(0.25f);
    if (reaction.GetLastStatus() != GridThermalStepStatus::Advanced || reaction.GetFuelDensity()[1] != 0.75 ||
        reaction.GetField().GetTotalEnergy() != 874.0)
    {
        return false;
    }
    std::printf("Phase 09: heat balance error=%.9g J, advected heat=25 J, ignition propagated after 1 step\n", energyError);
    return true;
}

void RunThermalWorldSelfTests()
{
    RunThermalConductionTest();
    RunThermalNetworkSubstepTest();
    RunThermalConvectionTest();
    RunThermalRadiationTest();
    RunThermalPhaseChangeTest();
    RunThermalEcsSynchronizationTest();
    RunRigidContactThermalCouplingTest();
    RunPhysicsSimulationThermalContactTest();
}

}
