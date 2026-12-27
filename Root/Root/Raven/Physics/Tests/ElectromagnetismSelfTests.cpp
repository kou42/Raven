#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <Windows.h>
#include <Psapi.h>
#endif

#include "Raven/Physics/Tests/ElectromagnetismSelfTests.h"

#include <algorithm>
#include <cstdio>
#include <numbers>
#include <numeric>
#include <cassert>
#include <charconv>
#include <chrono>
#include <cmath>

#include "Raven/Physics/Electromagnetism/CoulombForce.h"
#include "Raven/Physics/Electromagnetism/BarnesHutCoulombSolver.h"
#include "Raven/Physics/Electromagnetism/ElectricCharge.h"
#include "Raven/Physics/Electromagnetism/ElectricField.h"
#include "Raven/Physics/Electromagnetism/ElectromagneticSystem.h"
#include "Raven/Physics/Electromagnetism/GridElectromagnetism.h"
#include "Raven/Physics/Electromagnetism/YeeFDTD.h"
#include "Raven/Physics/Electromagnetism/MagneticField.h"
#include "Raven/Physics/Electromagnetism/Spatial/CoulombOctree.h"
#include "Raven/Physics/Astro/CelestialBody.h"
#include "Raven/Physics/Field/GravityField.h"
#include "Raven/Physics/PhysicsSimulationWorld.h"
#include "Raven/Scene/Components.h"
#include "Raven/Scene/Entity.h"
#include "Raven/Scene/Scene.h"

namespace Raven::ph::tests
{
namespace
{
bool NearlyEqual(float left, float right, float epsilon = 1.0e-4f)
{
    return std::abs(left - right) <= epsilon;
}

Entity CreateChargedSphere(Scene& scene, const char* name, const math::Vec3& position, double charge)
{
    Entity entity = scene.CreateEntity(name);
    entity.GetComponent<TransformComponent>().Position = position;

    RigidBodyComponent rigidBody{};
    rigidBody.SetBodyType(BodyType::Dynamic);
    rigidBody.SetMass(1.0f);
    rigidBody.UseGravity = false;
    rigidBody.AllowSleep = false;
    entity.AddComponent<RigidBodyComponent>(rigidBody);

    ColliderComponent collider{};
    collider.Type = ColliderType::Sphere;
    collider.Radius = 0.1f;
    entity.AddComponent<ColliderComponent>(collider);

    ElectricChargeComponent electricCharge{};
    electricCharge.ChargeCoulombs = charge;
    entity.AddComponent<ElectricChargeComponent>(electricCharge);
    return entity;
}

Entity CreateGravityTestSphere(
    Scene& scene,
    const char* name,
    const math::Vec3& position,
    bool useGravity)
{
    Entity entity = scene.CreateEntity(name);
    entity.GetComponent<TransformComponent>().Position = position;

    RigidBodyComponent rigidBody{};
    rigidBody.SetBodyType(BodyType::Dynamic);
    rigidBody.SetMass(1.0f);
    rigidBody.UseGravity = useGravity;
    rigidBody.AllowSleep = false;
    rigidBody.LinearDamping = 0.0f;
    rigidBody.AngularDamping = 0.0f;
    entity.AddComponent<RigidBodyComponent>(rigidBody);

    ColliderComponent collider{};
    collider.Type = ColliderType::Sphere;
    collider.Radius = 0.1f;
    entity.AddComponent<ColliderComponent>(collider);
    return entity;
}
}

// Release の明示テストでも同じ解析解と保存則を検証する。
bool RunElectromagneticGridSelfTests()
{
    class PlaneDistance final : public ScalarField
    {
    public:
        PlaneDistance(int axis, float offset) : m_Axis(axis), m_Offset(offset) {}
        float Evaluate(const math::Vec3& p) const override { return p[m_Axis] - m_Offset; }
    private:
        int m_Axis;
        float m_Offset;
    };

    const DenseSDFGrid grid{ {}, { 0.25f, 0.5f, 2.0f }, { 9, 2, 1 } };
    const PlaneDistance materialInterface(0, 1.0f);
    const PlaneDistance insulator(1, 0.5f);
    const std::array materials{
        ElectromagneticMaterial{ 0.0, 1.0, 1.0 },
        ElectromagneticMaterial{ 1.0, 1.0, 1.0 },
        ElectromagneticMaterial{ 3.0, 1.0, 1.0 }
    };
    const std::array regions{
        ElectromagneticMaterialRegion{ 0, insulator },
        ElectromagneticMaterialRegion{ 1, materialInterface }
    };
    const auto material = ElectromagneticMaterialGrid::Build(grid, materials, 2, regions);
    if (material.has_value() == false || material->MaterialIDs[9] != 1 ||
        material->MaterialIDs[13] != 2 || material->MaterialIDs[4] != 0)
    {
        return false;
    }

    using Status = ElectromagneticSolveStatus;
    using Mode = ElectromagneticPotentialMode;
    std::shared_ptr<const ElectromagneticPotentialResult> result;
    std::vector<std::optional<double>> electrodes(18);
    electrodes[9] = 5.0;
    electrodes[17] = 0.0;
    ElectromagneticSolveDiagnostics diagnostics;
    const auto solve = [&](Mode mode, std::span<const double> charge, std::uint32_t maxIterations)
    {
        return SolveElectromagneticPotential(*material, mode, electrodes, charge, maxIterations, 1.0e-12, result,
            &diagnostics);
    };
    if (solve(Mode::SteadyCurrent, {}, 1) != Status::IterationLimit || result != nullptr ||
        diagnostics.Iterations != 1 || diagnostics.MaximumAbsoluteResidual.has_value() == false ||
        *diagnostics.MaximumAbsoluteResidual <= 0.0 ||
        solve(Mode::SteadyCurrent, {}, 2000) != Status::Converged || diagnostics.Iterations <= 1 ||
        diagnostics.MaximumAbsoluteResidual.has_value() == false ||
        *diagnostics.MaximumAbsoluteResidual > 1.0e-10)
    {
        return false;
    }

    // x 方向に 3.5 セルと 4.5 セルの導体が直列に並ぶ。断面積は 1 m²。
    const double current = 5.0 / (0.25 * (3.5 + 4.5 / 3.0));
    double currentError = 0.0;
    double conservationError = 0.0;
    for (std::size_t cell = 9; cell < 17; ++cell)
    {
        currentError = std::max(currentError, std::abs(result->PositiveFaceFlux[cell][0] - current));
        if (cell != 9)
        {
            conservationError = std::max(conservationError, std::abs(result->NetOutwardFlux[cell]));
        }
        if (result->PositiveFaceFlux[cell - 9][1] != 0.0)
        {
            return false;
        }
    }

    const GridElectricPotentialField potential(result);
    const GridElectricField electric(result);
    const GridCurrentDensityField density(result);
    const GridJouleHeatField heat(result);
    const auto probe = grid.GetCellCenter(5, 1, 0);
    if (currentError > 1.0e-8 || conservationError > 1.0e-8 ||
        std::abs(result->NetOutwardFlux[9] + result->NetOutwardFlux[17]) > 1.0e-8 ||
        NearlyEqual(potential.Evaluate(probe), 1.0f) == false ||
        NearlyEqual(electric.Evaluate(probe).x, static_cast<float>(current / 3.0)) == false ||
        NearlyEqual(density.Evaluate(probe).x, static_cast<float>(current)) == false ||
        NearlyEqual(heat.Evaluate(probe), static_cast<float>(current * current / 3.0)) == false ||
        density.Evaluate({ -1.0f, 0.0f, 0.0f }) != math::Vec3{})
    {
        return false;
    }

    electrodes[9].reset();
    electrodes[17].reset();
    if (solve(Mode::SteadyCurrent, {}, 2000) != Status::MissingReference || result != nullptr ||
        diagnostics.Iterations != 0 || diagnostics.MaximumAbsoluteResidual.has_value())
    {
        return false;
    }

    for (int row = 0; row < 2; ++row)
    {
        electrodes[row * 9] = 4.0;
        electrodes[row * 9 + 8] = 0.0;
    }
    if (solve(Mode::Electrostatic, {}, 5000) != Status::Converged ||
        std::abs(result->Potential[4] - 2.0) > 1.0e-8)
    {
        return false;
    }

    std::vector<double> charge(18);
    charge[4] = 0.125;
    charge[13] = 0.125;
    if (solve(Mode::Electrostatic, charge, 5000) != Status::Converged)
    {
        return false;
    }
    const double expectedCharge = 0.125 * 0.25;
    const double chargeError = std::abs(result->NetOutwardFlux[4] - expectedCharge);
    if (chargeError > 1.0e-8 || std::abs(result->NetOutwardFlux[13] - expectedCharge) > 1.0e-8 ||
        std::abs(result->NetOutwardFlux[0] + result->NetOutwardFlux[8] +
            result->NetOutwardFlux[9] + result->NetOutwardFlux[17] + 2.0 * expectedCharge) > 1.0e-8)
    {
        return false;
    }

    // 片方に有効な電極があっても、絶縁セルを挟んだ隣の導体には個別の電位基準が必要。
    const ElectromagneticMaterialGrid islands{
        DenseSDFGrid{ {}, { 1.0f, 1.0f, 1.0f }, { 5, 1, 1 } },
        { materials[0], materials[1] }, { 1, 1, 0, 1, 1 }
    };
    std::array<std::optional<double>, 5> islandElectrodes{ 2.0 };
    std::shared_ptr<const ElectromagneticPotentialResult> islandResult;
    if (SolveElectromagneticPotential(islands, Mode::SteadyCurrent, islandElectrodes, {}, 100, 1.0e-12,
            islandResult) != Status::MissingReference || islandResult != nullptr)
    {
        return false;
    }
    islandElectrodes[4] = -3.0;
    if (SolveElectromagneticPotential(islands, Mode::SteadyCurrent, islandElectrodes, {}, 100, 1.0e-12,
            islandResult) != Status::Converged || islandResult == nullptr ||
        std::abs(islandResult->Potential[1] - 2.0) > 1.0e-12 ||
        std::abs(islandResult->Potential[3] + 3.0) > 1.0e-12 ||
        islandResult->Potential[2] != 0.0 || islandResult->PositiveFaceFlux[1][0] != 0.0 ||
        islandResult->PositiveFaceFlux[2][0] != 0.0 || islandResult->JouleHeat[2] != 0.0)
    {
        return false;
    }

    std::array<math::Vec3, 128> coil{};
    for (std::size_t i = 0; i < coil.size(); ++i)
    {
        const double angle = 2.0 * std::numbers::pi * static_cast<double>(i) / coil.size();
        coil[i] = probe + math::Vec3{ static_cast<float>(std::cos(angle)), static_cast<float>(std::sin(angle)), -0.5f };
    }
    const auto magnetic = CoilMagneticField::Create(coil, 2.0, materials[2].Permeability, 0.001);
    if (magnetic.has_value() == false)
    {
        return false;
    }
    const auto field = magnetic->Evaluate(probe);
    const double referenceB = 1.0 / std::pow(1.25, 1.5);
    const double magneticError = std::abs(field.z - referenceB) / referenceB;
    if (magneticError > 0.001 || std::abs(field.x) > 1.0e-6f || std::abs(field.y) > 1.0e-6f)
    {
        return false;
    }

    // Registry の非所有参照より先に Field を構築し、Scene の fixed-step で力の向きと大きさを確認する。
    Scene scene;
    auto body = CreateChargedSphere(scene, "Grid Lorentz", probe, 2.0);
    auto& rigidBody = body.GetComponent<RigidBodyComponent>();
    rigidBody.LinearVelocity = { 1.0f, 0.0f, 0.0f };
    auto& world = scene.GetPhysicsSimulationWorld();
    auto& system = world.GetElectromagneticSystem();
    if (system.RegisterElectricField(electric) == false ||
        system.RegisterMagneticField(*magnetic) == false)
    {
        return false;
    }
    rigidBody.LinearDamping = 0.0f;
    const auto initialVelocity = rigidBody.LinearVelocity;
    const auto force = electric.Evaluate(probe) * 2.0f + math::Vec3::Cross(initialVelocity, field) * 2.0f;
    constexpr float dt = 1.0f / 60.0f;
    world.StepSimulation(scene, dt);
    if ((rigidBody.LinearVelocity - (initialVelocity + force * dt)).Length() > 1.0e-5f)
    {
        return false;
    }
    std::printf("Phase 08: current error=%.9g A, balance error=%.9g A, charge error=%.9g C, coil relative error=%.9g\n",
        currentError, conservationError, chargeError, magneticError);
    return true;
}


namespace
{
using namespace numerical;

template <typename TSample>
YeeField MakeYeeField(const GridGeometry& geometry, GridPlacement placement, const TSample& sample)
{
    YeeField field;
    for (std::size_t axis = 0; axis < field.size(); ++axis)
    {
        const auto layout = *GridLayout::Create(geometry, placement, static_cast<GridAxis>(axis));
        const auto& extent = layout.GetExtent();
        const auto& offset = layout.GetSampleOffset();
        field[axis].resize(layout.GetSampleCount());
        for (std::uint32_t z = 0; z < extent[2]; ++z)
        {
            for (std::uint32_t y = 0; y < extent[1]; ++y)
            {
                for (std::uint32_t x = 0; x < extent[0]; ++x)
                {
                    field[axis][*layout.FindIndex({ x, y, z })] = sample(axis,
                        geometry.GridToWorld({ x + offset[0], y + offset[1], z + offset[2] }));
                }
            }
        }
    }
    return field;
}

bool VerifyYeeWave()
{
    constexpr std::uint32_t length = 300;
    constexpr double center = 80.0;
    constexpr double dt = 0.8;
    const auto geometry = *GridGeometry::Create({}, { 1.0, 1.0, 1.0 }, { length, 1, 1 });
    const auto pulse = [](double x)
    {
        const double width = (x - center) / 10.0;
        return std::exp(-0.5 * width * width);
    };
    const auto electric = MakeYeeField(geometry, GridPlacement::EdgeCentered,
        [&](std::size_t axis, GridPosition p) { return axis == 1 ? pulse(p[0]) : 0.0; });
    const auto magnetic = MakeYeeField(geometry, GridPlacement::FaceCentered,
        [&](std::size_t axis, GridPosition p) { return axis == 2 ? pulse(p[0] + dt / 2.0) : 0.0; });
    YeeBoundarySettings boundary{};
    boundary.m_Axes[0] = YeeBoundary::PerfectConductor;
    auto conductor = YeeFDTD::Create(geometry, {}, boundary, electric, magnetic);
    boundary.m_Axes[0] = YeeBoundary::Absorbing;
    boundary.m_AbsorbingCells = 32;
    boundary.m_MaxDampingPerSecond = 0.25;
    auto absorbing = YeeFDTD::Create(geometry, {}, boundary, electric, magnetic);
    if (conductor.has_value() == false || absorbing.has_value() == false || conductor->GetMaximumTimeStep() != 1.0)
    {
        return false;
    }
    const auto initialElectric = conductor->GetElectric();
    const auto initialMagnetic = conductor->GetMagnetic();
    if (conductor->Step(1.01) || conductor->GetTime() != 0.0 ||
        conductor->GetElectric() != initialElectric || conductor->GetMagnetic() != initialMagnetic)
    {
        return false;
    }
    double waveSpeed = 0.0;
    for (int step = 0; step < 400; ++step)
    {
        if (conductor->Step(dt) == false || absorbing->Step(dt) == false)
        {
            return false;
        }
        if (step == 99)
        {
            const auto& values = conductor->GetElectric()[1];
            const auto peak = std::max_element(values.begin(), values.begin() + length + 1) - values.begin();
            waveSpeed = (static_cast<double>(peak) - center) / conductor->GetTime();
        }
    }
    const auto& reflected = conductor->GetElectric()[1];
    const auto& damped = absorbing->GetElectric()[1];
    const double reflection = *std::min_element(reflected.begin(), reflected.begin() + length + 1);
    const double reflectedEnergy = std::inner_product(reflected.begin(), reflected.end(), reflected.begin(), 0.0);
    const double dampedEnergy = std::inner_product(damped.begin(), damped.end(), damped.begin(), 0.0);
    const double ratio = dampedEnergy / reflectedEnergy;
    std::printf("Yee wave: speed=%.9g PEC_reflected_peak=%.9g absorbing_electric_ratio=%.9g\n", waveSpeed, reflection, ratio);
    const auto previousElectric = conductor->GetElectric();
    const auto previousMagnetic = conductor->GetMagnetic();
    const auto previousTime = conductor->GetTime();
    return std::abs(waveSpeed - 1.0) < 0.02 && reflection < -0.9 && ratio < 0.15 &&
        reflected.front() == 0.0 && reflected[length] == 0.0 && conductor->Step(1.01) == false &&
        conductor->Step(dt / 2.0) == false && conductor->GetTime() == previousTime &&
        conductor->GetElectric() == previousElectric && conductor->GetMagnetic() == previousMagnetic;
}

bool VerifyYeeConservation(GridIndex extent)
{
    const GridPosition width{ 0.2, 0.3, 0.4 };
    const auto geometry = *GridGeometry::Create({}, width, extent);
    auto electric = MakeYeeField(geometry, GridPlacement::EdgeCentered, [&](std::size_t axis, GridPosition p)
    {
        const auto first = (axis + 1) % 3;
        const auto second = (axis + 2) % 3;
        return std::sin(2.0 * std::numbers::pi * p[first] / (width[first] * extent[first])) *
            std::cos(2.0 * std::numbers::pi * p[second] / (width[second] * extent[second]));
    });
    auto magnetic = MakeYeeField(geometry, GridPlacement::FaceCentered,
        [](std::size_t, GridPosition) { return 0.0; });
    auto solver = YeeFDTD::Create(geometry, { 2.0, 1.5 }, {}, std::move(electric), std::move(magnetic));
    if (solver.has_value() == false)
    {
        return false;
    }
    const double dt = 0.6 * solver->GetMaximumTimeStep();
    if (solver->Step(dt) == false)
    {
        return false;
    }
    const auto initial = solver->GetPeriodicDiagnostics();
    if (initial.has_value() == false || initial->m_Energy <= 0.0)
    {
        return false;
    }
    double energyError = 0.0;
    double electricError = 0.0;
    double magneticError = 0.0;
    for (int step = 0; step < 60; ++step)
    {
        if (solver->Step(dt) == false)
        {
            return false;
        }
        const auto sample = solver->GetPeriodicDiagnostics();
        if (sample.has_value() == false)
        {
            return false;
        }
        energyError = std::max(energyError, std::abs(sample->m_Energy / initial->m_Energy - 1.0));
        electricError = std::max(electricError, sample->m_MaxElectricDivergence);
        magneticError = std::max(magneticError, sample->m_MaxMagneticDivergence);
    }
    std::printf("Yee periodic %ux%ux%u: energy_error=%.9g divD=%.9g divB=%.9g\n",
        extent[0], extent[1], extent[2], energyError, electricError, magneticError);
    return energyError < 1e-11 && electricError < 1e-11 && magneticError < 1e-11;
}
} // namespace

bool RunYeeFDTDSelfTests()
{
    return VerifyYeeWave() && VerifyYeeConservation({ 8, 6, 1 }) && VerifyYeeConservation({ 8, 6, 4 });
}

int RunElectrostaticGridBenchmark(std::string_view sizeArgument)
{
    std::uint32_t size = 0;
    if (sizeArgument.empty() == false)
    {
        const auto* pEnd = sizeArgument.data() + sizeArgument.size();
        const auto parsed = std::from_chars(sizeArgument.data(), pEnd, size);
        if (parsed.ec != std::errc{} || parsed.ptr != pEnd)
        {
            size = 0;
        }
    }
    if (size != 32 && size != 64 && size != 128 && size != 256)
    {
        std::fprintf(stderr, "Usage: --benchmark-electrostatic-grid <32|64|128|256>\n");
        return 2;
    }

    using Clock = std::chrono::steady_clock;
    constexpr std::uint32_t electrodeInterval = 4;
    constexpr std::uint32_t maxIterations = 500;
    constexpr double relativeTolerance = 1.0e-8;
    constexpr double potentialTolerance = 1.0e-6;
    constexpr std::size_t sampleCount = 5;
    const DenseSDFGrid grid{ {}, { 0.25f, 0.25f, 0.25f }, { size, size, size } };
    const std::array materials{ ElectromagneticMaterial{} };
    const auto material = ElectromagneticMaterialGrid::Build(grid, materials, 0, {});
    if (material.has_value() == false)
    {
        return 1;
    }

    // 電極間隔と解析解を固定して、格子規模を変えても同じ局所問題を解く。
    const auto expectedPotential = [](std::uint32_t x)
    {
        const auto phase = x % (2 * electrodeInterval);
        return static_cast<double>(std::min(phase, 2 * electrodeInterval - phase)) / electrodeInterval;
    };
    std::vector<std::optional<double>> electrodes(grid.GetVoxelCount());
    for (std::size_t index = 0; index < electrodes.size(); ++index)
    {
        const auto x = static_cast<std::uint32_t>(index % size);
        if (x % electrodeInterval == 0 || x == size - 1)
        {
            electrodes[index] = expectedPotential(x);
        }
    }

    std::array<double, sampleCount> elapsedMs{};
    ElectromagneticSolveDiagnostics diagnostics;
    double maximumPotentialError = 0.0;
    for (std::size_t run = 0; run <= sampleCount; ++run)
    {
        std::shared_ptr<const ElectromagneticPotentialResult> result;
        const auto start = Clock::now();
        const auto status = SolveElectromagneticPotential(*material, ElectromagneticPotentialMode::Electrostatic,
            electrodes, {}, maxIterations, relativeTolerance, result, &diagnostics);
        const auto elapsed = Clock::now() - start;
        if (status != ElectromagneticSolveStatus::Converged || diagnostics.MaximumAbsoluteResidual.has_value() == false)
        {
            std::fprintf(stderr, "Electrostatic grid did not converge (status=%d).\n", static_cast<int>(status));
            return 1;
        }
        if (run > 0)
        {
            elapsedMs[run - 1] = std::chrono::duration<double, std::milli>(elapsed).count();
        }
        for (std::size_t index = 0; index < result->Potential.size(); ++index)
        {
            const auto x = static_cast<std::uint32_t>(index % size);
            maximumPotentialError = std::max(maximumPotentialError,
                std::abs(result->Potential[index] - expectedPotential(x)));
        }
    }

    std::sort(elapsedMs.begin(), elapsedMs.end());
    std::printf("electrostatic_grid=%u, warmup=1, samples=%zu, cpu_median_ms=%.6f, cpu_min_ms=%.6f, cpu_max_ms=%.6f, "
        "iterations=%u, residual_C=%.9g, potential_error_V=%.9g\n", size, sampleCount, elapsedMs[sampleCount / 2],
        elapsedMs.front(), elapsedMs.back(), diagnostics.Iterations, *diagnostics.MaximumAbsoluteResidual, maximumPotentialError);
#ifdef _WIN32
    PROCESS_MEMORY_COUNTERS counters{};
    if (K32GetProcessMemoryInfo(GetCurrentProcess(), &counters, sizeof(counters)) != FALSE)
    {
        std::printf("peak_process_working_set_bytes=%zu\n", static_cast<std::size_t>(counters.PeakWorkingSetSize));
    }
#endif
    return maximumPotentialError <= potentialTolerance ? 0 : 1;
}

namespace
{
constexpr float MagneticStep = 1.0f / 60.0f;

bool CheckMagnetic(bool success, const char* pDescription)
{
    std::printf("%s %s\n", success ? "[PASS]" : "[FAIL]", pDescription);
    return success;
}

// 質量0.7 kg、電荷2 Cの荷電粒子を、+Y方向の一様磁場の中で動かします。
struct GyrationScene
{
    // Fieldは登録先のSceneより長く生存させるため、先に宣言します。
    UniformMagneticField m_First;
    UniformMagneticField m_Second;
    UniformElectricField m_Electric;
    Scene m_Scene;
    Entity m_Body;
    double m_AngularSpeed = 0.0;

    // turnPerStepは1ステップで旋回する角度(rad)です。
    explicit GyrationScene(double turnPerStep, MagneticForceMode mode)
    {
        m_AngularSpeed = turnPerStep / MagneticStep;
        const float field = static_cast<float>(m_AngularSpeed * 0.7 / 2.0);
        // 磁場を2つに分けて登録し、重ね合わせを通した結果を確認します。
        m_First.SetMagneticFluxDensity({ 0.0f, 0.25f * field, 0.0f });
        m_Second.SetMagneticFluxDensity({ 0.0f, 0.75f * field, 0.0f });
        m_Body = CreateChargedSphere(m_Scene, "Gyration", {}, 2.0);
        auto& body = m_Body.GetComponent<RigidBodyComponent>();
        body.SetMass(0.7f);
        body.LinearDamping = 0.0f;
        body.AngularDamping = 0.0f;
        body.LinearVelocity = { 1.0f, 0.0f, 0.0f };
        auto& system = GetSystem();
        system.SetMagneticForceMode(mode);
        system.RegisterMagneticField(m_First);
        system.RegisterMagneticField(m_Second);
    }

    ElectromagneticSystem& GetSystem()
    {
        return m_Scene.GetPhysicsSimulationWorld().GetElectromagneticSystem();
    }

    void Step()
    {
        m_Scene.GetPhysicsSimulationWorld().StepSimulation(m_Scene, MagneticStep);
    }

    double GetSpeed()
    {
        const math::Vec3& velocity = m_Body.GetComponent<RigidBodyComponent>().LinearVelocity;
        return std::sqrt(static_cast<double>(velocity.LengthSq()));
    }
};

bool VerifyDefaultMagneticForce()
{
    constexpr double turn = 0.1;
    const int steps = static_cast<int>(std::lround(2.0 * std::numbers::pi / turn));
    GyrationScene gyration(turn, ElectromagneticSystem{}.GetMagneticForceMode());
    for (int step = 0; step < steps; ++step)
    {
        gyration.Step();
    }
    // 従来の更新式では、速さが毎ステップ sqrt(1 + turn^2) 倍になります。
    const double expected = std::pow(1.0 + turn * turn, 0.5 * steps);
    std::printf("Magnetic default: speed_after_one_turn=%.6g expected=%.6g\n", gyration.GetSpeed(), expected);
    return CheckMagnetic(std::abs(gyration.GetSpeed() / expected - 1.0) < 1.0e-4,
        "Default mode keeps the existing magnetic force");
}

bool VerifyBorisGyration()
{
    constexpr double turn = 0.1;
    constexpr int turns = 1000;
    const int steps = static_cast<int>(std::lround(turns * 2.0 * std::numbers::pi / turn));
    GyrationScene gyration(turn, MagneticForceMode::Boris);
    double speedError = 0.0;
    float minimum = 0.0f;
    float maximum = 0.0f;
    for (int step = 0; step < steps; ++step)
    {
        gyration.Step();
        speedError = std::max(speedError, std::abs(gyration.GetSpeed() - 1.0));
        const float x = gyration.m_Body.GetComponent<TransformComponent>().Position.x;
        minimum = std::min(minimum, x);
        maximum = std::max(maximum, x);
    }
    // 速さ1 m/sの旋回半径 mv / (|q|B) は、角速度の逆数です。
    const double radiusError = std::abs(0.5 * (maximum - minimum) * gyration.m_AngularSpeed - 1.0);
    std::printf("Magnetic Boris: turns=%d speed_error=%.6g radius_error=%.6g\n", turns, speedError, radiusError);
    return CheckMagnetic(speedError <= 1.0e-3 && radiusError <= 1.0e-2,
        "Boris mode keeps the speed and the radius for 1000 turns");
}

// 磁場に垂直な一定の加速度aを加えたときの、旋回中心の移動速度を確認します。
bool VerifyBorisDrift(bool usesGravity)
{
    constexpr double turn = 0.1;
    constexpr float acceleration = 0.3f;
    const int steps = static_cast<int>(std::lround(200.0 * 2.0 * std::numbers::pi / turn));
    GyrationScene gyration(turn, MagneticForceMode::Boris);
    auto& body = gyration.m_Body.GetComponent<RigidBodyComponent>();
    if (usesGravity == true)
    {
        body.UseGravity = true;
        gyration.m_Scene.GetPhysicsWorld().SetGravity({ 0.0f, 0.0f, acceleration });
    }
    else
    {
        gyration.m_Electric.SetField({ 0.0f, 0.0f, acceleration * 0.7f / 2.0f });
        gyration.GetSystem().RegisterElectricField(gyration.m_Electric);
    }
    // 旋回の途中の位置が誤差にならないよう、粒子の位置ではなく旋回の中心を比べます。
    const auto getCenter = [&]()
    {
        const math::Vec3 toCenter = math::Vec3::Cross(body.LinearVelocity, { 0.0f, 1.0f, 0.0f })
            * static_cast<float>(1.0 / gyration.m_AngularSpeed);
        return gyration.m_Body.GetComponent<TransformComponent>().Position + toCenter;
    };
    const math::Vec3 initialCenter = getCenter();
    for (int step = 0; step < steps; ++step)
    {
        gyration.Step();
    }
    const math::Vec3 movement = getCenter() - initialCenter;
    const double time = static_cast<double>(steps) * MagneticStep;
    // 移動速度は (a x B) / (qB^2 / m) です。aが+Z、Bが+Yなので-X方向へ a / omega で動きます。
    const double expected = -acceleration / gyration.m_AngularSpeed;
    const double measured = movement.x / time;
    std::printf("Magnetic drift: gravity=%d measured=%.6g expected=%.6g\n", usesGravity ? 1 : 0, measured, expected);
    return CheckMagnetic(std::abs(measured / expected - 1.0) < 1.0e-2 && std::abs(movement.z / time) < 1.0e-2 * -expected,
        usesGravity ? "Boris mode includes gravity in the drift" : "Boris mode includes the electric force in the drift");
}

bool VerifyBorisSleep()
{
    GyrationScene gyration(0.1, MagneticForceMode::Boris);
    auto& body = gyration.m_Body.GetComponent<RigidBodyComponent>();
    body.UseGravity = true;
    body.AllowSleep = true;
    body.LinearVelocity = {};
    body.IsSleeping = true;
    gyration.Step();
    return CheckMagnetic(body.IsSleeping == true && body.LinearVelocity.LengthSq() == 0.0f,
        "Boris mode does not wake a sleeping body at rest");
}
}

bool RunMagneticForceModeSelfTests()
{
    bool success = VerifyDefaultMagneticForce();
    success = VerifyBorisGyration() && success;
    success = VerifyBorisDrift(false) && success;
    success = VerifyBorisDrift(true) && success;
    return VerifyBorisSleep() && success;
}

void RunElectromagnetismSelfTests()
{
    constexpr double microCoulomb = 1.0e-6;

    // 一様GravityFieldは位置に依存せず重力加速度を返します。
    const UniformGravityField gravityField({ 0.0f, -3.5f, 1.0f });
    const math::Vec3 gravityAtOrigin = gravityField.Evaluate({ 0.0f, 0.0f, 0.0f });
    const math::Vec3 gravityFarAway = gravityField.Evaluate({ 100.0f, 50.0f, -20.0f });
    assert(NearlyEqual(gravityAtOrigin.x, 0.0f));
    assert(NearlyEqual(gravityAtOrigin.y, -3.5f));
    assert(NearlyEqual(gravityAtOrigin.z, 1.0f));
    assert(NearlyEqual(gravityFarAway.x, gravityAtOrigin.x));
    assert(NearlyEqual(gravityFarAway.y, gravityAtOrigin.y));
    assert(NearlyEqual(gravityFarAway.z, gravityAtOrigin.z));

    // PointGravityFieldは中心へ向かう逆二乗則の加速度を返します。
    // 1mと2mで加速度比が1:1/4になること、中心を跨いだとき方向が反転することを確認します。
    const PointGravityField pointGravityField({ 0.0f, 0.0f, 0.0f }, 12.0f);
    const math::Vec3 pointGravityAtOneMeter = pointGravityField.Evaluate({ 1.0f, 0.0f, 0.0f });
    const math::Vec3 pointGravityAtTwoMeters = pointGravityField.Evaluate({ 2.0f, 0.0f, 0.0f });
    const math::Vec3 pointGravityAtNegativeX = pointGravityField.Evaluate({ -1.0f, 0.0f, 0.0f });
    assert(pointGravityAtOneMeter.x < 0.0f);
    assert(pointGravityAtNegativeX.x > 0.0f);
    assert(NearlyEqual(pointGravityAtOneMeter.x, -12.0f));
    assert(NearlyEqual(pointGravityAtTwoMeters.x / pointGravityAtOneMeter.x, 0.25f, 1.0e-3f));

    // 点質量中心では方向が定義できないため、SimulationへNaN/Infを流さずゼロを返します。
    const math::Vec3 pointGravityAtCenter = pointGravityField.Evaluate({ 0.0f, 0.0f, 0.0f });
    assert(pointGravityAtCenter.LengthSq() <= 1.0e-12f);

    // MinDistance内では距離をClampし、中心近傍でも有限な加速度を維持します。
    const PointGravityField softenedPointGravity({ 0.0f, 0.0f, 0.0f }, 10.0f, 0.5f);
    const math::Vec3 softenedGravity = softenedPointGravity.Evaluate({ 0.25f, 0.0f, 0.0f });
    assert(NearlyEqual(softenedGravity.x, -40.0f));

    // 既存SetGravity()/GetGravity()はFieldが所有する同じ値へ接続されます。
    Scene gravityScene;
    PhysicsWorld& gravityWorld = gravityScene.GetPhysicsSimulationWorld().GetRigidBodyWorld();
    const math::Vec3 defaultGravity = gravityWorld.GetGravity();
    assert(NearlyEqual(defaultGravity.x, 0.0f));
    assert(NearlyEqual(defaultGravity.y, -9.80665f));
    assert(NearlyEqual(defaultGravity.z, 0.0f));

    gravityWorld.SetGravity({ 0.0f, -4.0f, 0.0f });
    const math::Vec3 legacyGravity = gravityWorld.GetGravity();
    const math::Vec3 fieldGravity = gravityWorld.GetGravityField().Evaluate({ 10.0f, 20.0f, 30.0f });
    assert(NearlyEqual(legacyGravity.x, fieldGravity.x));
    assert(NearlyEqual(legacyGravity.y, fieldGravity.y));
    assert(NearlyEqual(legacyGravity.z, fieldGravity.z));

    // RigidBodyはFieldが返した加速度だけをfixed-stepで速度へ積分し、UseGravityを尊重します。
    // Dampingを0に固定し、1 step後の差分を重力加速度 * dtとして直接検証します。
    Entity gravityEnabledBody = CreateGravityTestSphere(
        gravityScene, "Gravity Enabled", { -10.0f, 0.0f, 0.0f }, true);
    Entity gravityDisabledBody = CreateGravityTestSphere(
        gravityScene, "Gravity Disabled", { 10.0f, 0.0f, 0.0f }, false);
    constexpr float gravityFixedDeltaTime = 1.0f / 60.0f;
    gravityWorld.Step(gravityScene, gravityFixedDeltaTime);

    const math::Vec3 enabledVelocity =
        gravityEnabledBody.GetComponent<RigidBodyComponent>().LinearVelocity;
    const math::Vec3 disabledVelocity =
        gravityDisabledBody.GetComponent<RigidBodyComponent>().LinearVelocity;
    assert(NearlyEqual(enabledVelocity.x, 0.0f));
    assert(NearlyEqual(enabledVelocity.y, -4.0f * gravityFixedDeltaTime));
    assert(NearlyEqual(enabledVelocity.z, 0.0f));
    assert(NearlyEqual(disabledVelocity.x, 0.0f));
    assert(NearlyEqual(disabledVelocity.y, 0.0f));
    assert(NearlyEqual(disabledVelocity.z, 0.0f));

    const UniformElectricField uniformField({ 2.0f, -3.0f, 4.0f });
    const math::Vec3 uniformAtOrigin = uniformField.Evaluate({ 0.0f, 0.0f, 0.0f });
    const math::Vec3 uniformFarAway = uniformField.Evaluate({ 100.0f, -50.0f, 25.0f });
    assert(NearlyEqual(uniformAtOrigin.x, 2.0f));
    assert(NearlyEqual(uniformAtOrigin.y, -3.0f));
    assert(NearlyEqual(uniformAtOrigin.z, 4.0f));
    assert(NearlyEqual(uniformFarAway.x, uniformAtOrigin.x));
    assert(NearlyEqual(uniformFarAway.y, uniformAtOrigin.y));
    assert(NearlyEqual(uniformFarAway.z, uniformAtOrigin.z));

    const math::Vec3 positiveElectricForce = ComputeElectricForce(2.0, { 3.0f, 0.0f, 0.0f });
    const math::Vec3 negativeElectricForce = ComputeElectricForce(-2.0, { 3.0f, 0.0f, 0.0f });
    assert(NearlyEqual(positiveElectricForce.x, 6.0f));
    assert(NearlyEqual(negativeElectricForce.x, -6.0f));

    const PointChargeElectricField pointField({ 0.0f, 0.0f, 0.0f }, microCoulomb);
    const math::Vec3 electricFieldAtOneMeter = pointField.Evaluate({ 1.0f, 0.0f, 0.0f });
    const math::Vec3 electricFieldAtTwoMeters = pointField.Evaluate({ 2.0f, 0.0f, 0.0f });
    assert(electricFieldAtOneMeter.x > 0.0f);
    assert(NearlyEqual(electricFieldAtTwoMeters.x / electricFieldAtOneMeter.x, 0.25f, 1.0e-3f));

    // Coulomb Octreeは正負電荷を相殺せず別々に集約します。
    // 総電荷が0になるdipoleでも両極性の電荷量と中心を保持し、将来の近似評価で情報を失いません。
    std::vector<CoulombOctreeBody> coulombTreeBodies{
        { { -2.0, 0.0, 0.0 }, 2.0 },
        { { 2.0, 0.0, 0.0 }, -2.0 },
        { { 4.0, 0.0, 0.0 }, 1.0 }
    };
    CoulombOctree coulombOctree;
    coulombOctree.Build(coulombTreeBodies);
    assert(coulombOctree.GetRootIndex() >= 0);
    const CoulombOctreeNode& coulombRoot =
        coulombOctree.GetNodes()[static_cast<std::size_t>(coulombOctree.GetRootIndex())];
    assert(std::abs(coulombRoot.PositiveCharge - 3.0) < 1.0e-12);
    assert(std::abs(coulombRoot.NegativeChargeMagnitude - 2.0) < 1.0e-12);
    assert(std::abs(coulombRoot.PositiveCenter[0]) < 1.0e-12);
    assert(std::abs(coulombRoot.NegativeCenter[0] - 2.0) < 1.0e-12);

    // 完全な正負相殺でも各極性のaggregateは消えません。
    std::vector<CoulombOctreeBody> neutralTreeBodies{
        { { -1.0, 0.0, 0.0 }, 1.0 },
        { { 1.0, 0.0, 0.0 }, -1.0 }
    };
    coulombOctree.Build(neutralTreeBodies);
    const CoulombOctreeNode& neutralRoot =
        coulombOctree.GetNodes()[static_cast<std::size_t>(coulombOctree.GetRootIndex())];
    assert(std::abs(neutralRoot.PositiveCharge - 1.0) < 1.0e-12);
    assert(std::abs(neutralRoot.NegativeChargeMagnitude - 1.0) < 1.0e-12);
    assert(std::abs(neutralRoot.PositiveCenter[0] + 1.0) < 1.0e-12);
    assert(std::abs(neutralRoot.NegativeCenter[0] - 1.0) < 1.0e-12);

    // Barnes-Hut CoulombをDirect法と比較します。小さいthetaでは誤差を抑え、
    // thetaを緩めるとaggregate受理によってpair candidateが減ることを確認します。
    std::vector<CoulombOctreeBody> coulombSolverBodies;
    for (int z = 0; z < 3; ++z)
    {
        for (int y = 0; y < 3; ++y)
        {
            for (int x = 0; x < 4; ++x)
            {
                CoulombOctreeBody body{};
                body.Position = {
                    static_cast<double>(x) * 1.7 - 2.5,
                    static_cast<double>(y) * 1.3 - 1.2,
                    static_cast<double>(z) * 1.9 - 1.8
                };
                body.ChargeCoulombs = ((x + y + z) % 2 == 0) ? 1.0e-6 : -0.75e-6;
                coulombSolverBodies.push_back(body);
            }
        }
    }

    std::vector<math::Vec3> directCoulombForces(coulombSolverBodies.size(), math::Vec3{});
    for (std::size_t targetIndex = 0u; targetIndex < coulombSolverBodies.size(); ++targetIndex)
    {
        for (std::size_t sourceIndex = 0u; sourceIndex < coulombSolverBodies.size(); ++sourceIndex)
        {
            if (sourceIndex == targetIndex)
            {
                continue;
            }
            directCoulombForces[targetIndex] += ComputeCoulombForce(
                math::Vec3(
                    static_cast<float>(coulombSolverBodies[sourceIndex].Position[0]),
                    static_cast<float>(coulombSolverBodies[sourceIndex].Position[1]),
                    static_cast<float>(coulombSolverBodies[sourceIndex].Position[2])),
                coulombSolverBodies[sourceIndex].ChargeCoulombs,
                math::Vec3(
                    static_cast<float>(coulombSolverBodies[targetIndex].Position[0]),
                    static_cast<float>(coulombSolverBodies[targetIndex].Position[1]),
                    static_cast<float>(coulombSolverBodies[targetIndex].Position[2])),
                coulombSolverBodies[targetIndex].ChargeCoulombs);
        }
    }

    BarnesHutCoulombSolver coulombBarnesHutSolver;
    coulombBarnesHutSolver.SetTheta(0.25);
    CoulombBarnesHutStatistics tightCoulombStatistics{};
    std::vector<math::Vec3> tightCoulombForces;
    coulombBarnesHutSolver.ComputeForces(
        coulombSolverBodies,
        CoulombForceSettings{},
        tightCoulombForces,
        &tightCoulombStatistics);

    double maximumCoulombRelativeError = 0.0;
    for (std::size_t i = 0u; i < directCoulombForces.size(); ++i)
    {
        const double directLength = static_cast<double>(directCoulombForces[i].Length());
        if (directLength <= 1.0e-12)
        {
            continue;
        }
        const double error = static_cast<double>((tightCoulombForces[i] - directCoulombForces[i]).Length());
        maximumCoulombRelativeError = std::max(maximumCoulombRelativeError, error / directLength);
    }
    assert(maximumCoulombRelativeError < 0.1);

    coulombBarnesHutSolver.SetTheta(0.9);
    CoulombBarnesHutStatistics looseCoulombStatistics{};
    std::vector<math::Vec3> looseCoulombForces;
    coulombBarnesHutSolver.ComputeForces(
        coulombSolverBodies,
        CoulombForceSettings{},
        looseCoulombForces,
        &looseCoulombStatistics);
    assert(looseCoulombStatistics.AcceptedAggregateNodeCount > 0u);
    assert(looseCoulombStatistics.PairCandidateCount < tightCoulombStatistics.PairCandidateCount);

    // Coulomb Solver選択設定は不正thetaとhysteresis閾値を正規化します。
    ElectromagneticSystem coulombSelectionSystem;
    CoulombSolverSelectionSettings coulombSelectionSettings{};
    coulombSelectionSettings.Mode = CoulombSolverMode::Automatic;
    coulombSelectionSettings.BarnesHutBodyThreshold = 100u;
    coulombSelectionSettings.DirectBodyThreshold = 120u;
    coulombSelectionSettings.BarnesHutTheta = 0.0;
    coulombSelectionSystem.SetCoulombSolverSelectionSettings(coulombSelectionSettings);
    const CoulombSolverSelectionSettings& normalizedCoulombSelection =
        coulombSelectionSystem.GetCoulombSolverSelectionSettings();
    assert(normalizedCoulombSelection.DirectBodyThreshold == 100u);
    assert(std::abs(normalizedCoulombSelection.BarnesHutTheta - 0.25) < 1.0e-12);

    const math::Vec3 repulsiveForce = ComputeCoulombForce(
        { 0.0f, 0.0f, 0.0f }, microCoulomb,
        { 1.0f, 0.0f, 0.0f }, microCoulomb);
    assert(repulsiveForce.x > 0.0f);

    const math::Vec3 forceFromField = ComputeElectricForce(microCoulomb, electricFieldAtOneMeter);
    assert(NearlyEqual(forceFromField.x, repulsiveForce.x, 1.0e-5f));

    const math::Vec3 attractiveForce = ComputeCoulombForce(
        { 0.0f, 0.0f, 0.0f }, microCoulomb,
        { 1.0f, 0.0f, 0.0f }, -microCoulomb);
    assert(attractiveForce.x < 0.0f);

    const math::Vec3 forceAtTwoMeters = ComputeCoulombForce(
        { 0.0f, 0.0f, 0.0f }, microCoulomb,
        { 2.0f, 0.0f, 0.0f }, microCoulomb);
    assert(NearlyEqual(forceAtTwoMeters.x / repulsiveForce.x, 0.25f, 1.0e-3f));

    // 一様磁場は位置に依存せず、F=q(v x B)の向きは右手系の外積に従います。
    const UniformMagneticField uniformMagneticField({ 0.0f, 0.0f, 4.0f });
    const math::Vec3 magneticFieldAtOrigin =
        uniformMagneticField.Evaluate({ 0.0f, 0.0f, 0.0f });
    const math::Vec3 magneticFieldFarAway =
        uniformMagneticField.Evaluate({ 100.0f, -50.0f, 25.0f });
    assert(NearlyEqual(magneticFieldFarAway.x, magneticFieldAtOrigin.x));
    assert(NearlyEqual(magneticFieldFarAway.y, magneticFieldAtOrigin.y));
    assert(NearlyEqual(magneticFieldFarAway.z, magneticFieldAtOrigin.z));

    // z軸向きの磁気双極子は、軸上では+z、赤道面では-zの磁場を作ります。
    // 軸上の磁場強度は赤道面の2倍になり、距離を2倍にすると1/8へ減衰します。
    const DipoleMagneticField dipoleMagneticField(
        { 0.0f, 0.0f, 0.0f }, { 0.0f, 0.0f, 1.0e7f }, 0.1f);
    const math::Vec3 dipoleAxisField =
        dipoleMagneticField.Evaluate({ 0.0f, 0.0f, 1.0f });
    const math::Vec3 dipoleEquatorField =
        dipoleMagneticField.Evaluate({ 1.0f, 0.0f, 0.0f });
    const math::Vec3 dipoleAxisFieldAtTwoMeters =
        dipoleMagneticField.Evaluate({ 0.0f, 0.0f, 2.0f });
    assert(dipoleAxisField.z > 0.0f);
    assert(dipoleEquatorField.z < 0.0f);
    assert(NearlyEqual(dipoleAxisField.z / -dipoleEquatorField.z, 2.0f, 1.0e-3f));
    assert(NearlyEqual(dipoleAxisFieldAtTwoMeters.z / dipoleAxisField.z, 0.125f, 1.0e-3f));

    // 双極子中心は方向が定義できないためゼロを返し、MinimumDistance内では有限値を維持します。
    const math::Vec3 dipoleCenterField =
        dipoleMagneticField.Evaluate({ 0.0f, 0.0f, 0.0f });
    const math::Vec3 dipoleSoftenedField =
        dipoleMagneticField.Evaluate({ 0.0f, 0.0f, 0.05f });
    assert(dipoleCenterField.LengthSq() <= 1.0e-12f);
    assert(std::isfinite(dipoleSoftenedField.x));
    assert(std::isfinite(dipoleSoftenedField.y));
    assert(std::isfinite(dipoleSoftenedField.z));

    const math::Vec3 positiveMagneticForce = ComputeMagneticForce(
        2.0, { 3.0f, 0.0f, 0.0f }, magneticFieldAtOrigin);
    const math::Vec3 negativeMagneticForce = ComputeMagneticForce(
        -2.0, { 3.0f, 0.0f, 0.0f }, magneticFieldAtOrigin);
    assert(NearlyEqual(positiveMagneticForce.x, 0.0f));
    assert(NearlyEqual(positiveMagneticForce.y, -24.0f));
    assert(NearlyEqual(positiveMagneticForce.z, 0.0f));
    assert(NearlyEqual(negativeMagneticForce.y, 24.0f));

    Scene scene;
    Entity a = CreateChargedSphere(scene, "Positive Charge A", { -0.5f, 0.0f, 0.0f }, microCoulomb);
    Entity b = CreateChargedSphere(scene, "Positive Charge B", { 0.5f, 0.0f, 0.0f }, microCoulomb);

    ElectromagneticSystem system;
    system.ApplyCoulombForces(scene);

    const math::Vec3 forceA = a.GetComponent<RigidBodyComponent>().Force;
    const math::Vec3 forceB = b.GetComponent<RigidBodyComponent>().Force;
    assert(forceA.x < 0.0f);
    assert(forceB.x > 0.0f);
    assert(NearlyEqual(forceA.x + forceB.x, 0.0f, 1.0e-5f));

    // 外部Field Registryは同一Fieldの二重登録を拒否し、複数Fieldを線形に重ね合わせます。
    UniformElectricField fieldX({ 10.0f, 0.0f, 0.0f });
    UniformElectricField fieldY({ 0.0f, 20.0f, 0.0f });
    ElectromagneticSystem externalFieldSystem;
    assert(externalFieldSystem.RegisterElectricField(fieldX) == true);
    assert(externalFieldSystem.RegisterElectricField(fieldX) == false);
    assert(externalFieldSystem.RegisterElectricField(fieldY) == true);
    assert(externalFieldSystem.GetRegisteredElectricFieldCount() == 2u);

    Scene externalFieldScene;
    Entity positiveCharge = CreateChargedSphere(
        externalFieldScene, "External Field Positive", { 0.0f, 0.0f, 0.0f }, 2.0);
    Entity negativeCharge = CreateChargedSphere(
        externalFieldScene, "External Field Negative", { 1.0f, 0.0f, 0.0f }, -3.0);
    externalFieldSystem.ApplyElectricFieldForces(externalFieldScene);

    const math::Vec3 positiveForce = positiveCharge.GetComponent<RigidBodyComponent>().Force;
    const math::Vec3 negativeForce = negativeCharge.GetComponent<RigidBodyComponent>().Force;
    assert(NearlyEqual(positiveForce.x, 20.0f));
    assert(NearlyEqual(positiveForce.y, 40.0f));
    assert(NearlyEqual(negativeForce.x, -30.0f));
    assert(NearlyEqual(negativeForce.y, -60.0f));

    assert(externalFieldSystem.UnregisterElectricField(fieldX) == true);
    assert(externalFieldSystem.UnregisterElectricField(fieldX) == false);
    assert(externalFieldSystem.ContainsElectricField(fieldY) == true);
    externalFieldSystem.ClearElectricFields();
    assert(externalFieldSystem.GetRegisteredElectricFieldCount() == 0u);

    constexpr float fixedDeltaTime = 1.0f / 60.0f;

    // PhysicsSimulationWorldがElectromagneticSystemを永続所有し、外部Fieldと設定を
    // 複数fixed-step間で保持しながら、毎stepのForceだけを再計算することを確認します。
    UniformElectricField persistentField({ 3.0f, 0.0f, 0.0f });
    Scene persistentFieldScene;
    PhysicsSimulationWorld& persistentSimulationWorld =
        persistentFieldScene.GetPhysicsSimulationWorld();
    ElectromagneticSystem& persistentSystem =
        persistentSimulationWorld.GetElectromagneticSystem();
    const PhysicsSimulationWorld& constPersistentSimulationWorld = persistentSimulationWorld;
    assert(&persistentSystem
        == &constPersistentSimulationWorld.GetElectromagneticSystem());
    assert(persistentSystem.RegisterElectricField(persistentField) == true);
    assert(persistentSystem.RegisterMagneticField(uniformMagneticField) == true);
    assert(persistentSystem.RegisterMagneticField(uniformMagneticField) == false);

    CoulombForceSettings persistentSettings{};
    persistentSettings.CoulombConstant = 1234.0;
    persistentSettings.MinimumDistance = 0.25f;
    persistentSystem.SetCoulombForceSettings(persistentSettings);

    Entity persistentCharge = CreateChargedSphere(
        persistentFieldScene, "Persistent External Field Charge", { 0.0f, 0.0f, 0.0f }, 2.0);
    RigidBodyComponent& persistentBody = persistentCharge.GetComponent<RigidBodyComponent>();
    persistentBody.LinearDamping = 0.0f;
    persistentBody.AngularDamping = 0.0f;

    persistentSimulationWorld.StepSimulation(persistentFieldScene, fixedDeltaTime);
    assert(NearlyEqual(persistentBody.LinearVelocity.x, 6.0f * fixedDeltaTime));
    assert(persistentBody.Force.LengthSq() <= 1.0e-12f);
    assert(persistentSystem.GetRegisteredElectricFieldCount() == 1u);

    persistentSimulationWorld.StepSimulation(persistentFieldScene, fixedDeltaTime);
    assert(NearlyEqual(persistentBody.LinearVelocity.x, 12.0f * fixedDeltaTime));
    assert(NearlyEqual(persistentBody.LinearVelocity.y, -0.8f * fixedDeltaTime));
    assert(persistentBody.Force.LengthSq() <= 1.0e-12f);
    assert(persistentSystem.ContainsElectricField(persistentField) == true);
    assert(persistentSystem.GetCoulombForceSettings().CoulombConstant == 1234.0);
    assert(NearlyEqual(persistentSystem.GetCoulombForceSettings().MinimumDistance, 0.25f));
    assert(persistentSystem.UnregisterElectricField(persistentField) == true);
    assert(persistentSystem.UnregisterMagneticField(uniformMagneticField) == true);
    assert(persistentSystem.UnregisterMagneticField(uniformMagneticField) == false);

    // 磁気ローレンツ力もPhysicsSimulationWorldのfixed-step入口からForceとして積分されます。
    UniformMagneticField integratedMagneticField({ 0.0f, 0.0f, 4.0f });
    Scene magneticScene;
    ElectromagneticSystem& magneticSystem =
        magneticScene.GetPhysicsSimulationWorld().GetElectromagneticSystem();
    assert(magneticSystem.RegisterMagneticField(integratedMagneticField) == true);
    Entity magneticCharge = CreateChargedSphere(
        magneticScene, "Magnetic Field Charge", { 0.0f, 0.0f, 0.0f }, 2.0);
    RigidBodyComponent& magneticBody = magneticCharge.GetComponent<RigidBodyComponent>();
    magneticBody.LinearVelocity = { 3.0f, 0.0f, 0.0f };
    magneticBody.LinearDamping = 0.0f;
    magneticBody.AngularDamping = 0.0f;

    magneticScene.GetPhysicsSimulationWorld().StepSimulation(magneticScene, fixedDeltaTime);
    assert(NearlyEqual(magneticBody.LinearVelocity.x, 3.0f));
    assert(NearlyEqual(magneticBody.LinearVelocity.y, -24.0f * fixedDeltaTime));
    assert(NearlyEqual(magneticBody.LinearVelocity.z, 0.0f));
    assert(magneticBody.Force.LengthSq() <= 1.0e-12f);
    assert(magneticSystem.ContainsMagneticField(integratedMagneticField) == true);
    magneticSystem.ClearMagneticFields();
    assert(magneticSystem.GetRegisteredMagneticFieldCount() == 0u);

    // DipoleMagneticFieldも既存の非所有Registryからfixed-stepへ入り、Lorentz力として積分されます。
    DipoleMagneticField integratedDipoleField(
        { 0.0f, 0.0f, 0.0f }, { 0.0f, 0.0f, 1.0e7f }, 0.1f);
    Scene dipoleScene;
    ElectromagneticSystem& dipoleSystem =
        dipoleScene.GetPhysicsSimulationWorld().GetElectromagneticSystem();
    assert(dipoleSystem.RegisterMagneticField(integratedDipoleField) == true);
    Entity dipoleCharge = CreateChargedSphere(
        dipoleScene, "Dipole Magnetic Field Charge", { 1.0f, 0.0f, 0.0f }, 2.0);
    RigidBodyComponent& dipoleBody = dipoleCharge.GetComponent<RigidBodyComponent>();
    dipoleBody.LinearVelocity = { 0.0f, 1.0f, 0.0f };
    dipoleBody.LinearDamping = 0.0f;
    dipoleBody.AngularDamping = 0.0f;

    const math::Vec3 dipoleFieldAtBody = integratedDipoleField.Evaluate({ 1.0f, 0.0f, 0.0f });
    const math::Vec3 expectedDipoleForce =
        ComputeMagneticForce(2.0, dipoleBody.LinearVelocity, dipoleFieldAtBody);
    dipoleScene.GetPhysicsSimulationWorld().StepSimulation(dipoleScene, fixedDeltaTime);
    assert(NearlyEqual(
        dipoleBody.LinearVelocity.x,
        expectedDipoleForce.x * fixedDeltaTime,
        1.0e-4f));
    assert(NearlyEqual(dipoleBody.LinearVelocity.y, 1.0f, 1.0e-4f));
    assert(dipoleBody.Force.LengthSq() <= 1.0e-12f);
    assert(dipoleSystem.UnregisterMagneticField(integratedDipoleField) == true);

    // Phase 7の外力合成契約を検証します。Astro重力・Electric・Magnetic・Coulombは
    // いずれもRigid積分前の同じForce accumulatorへ加算され、優先順位を持ちません。
    Scene combinedForceScene;
    PhysicsSimulationWorld& combinedSimulationWorld =
        combinedForceScene.GetPhysicsSimulationWorld();
    AstroGravitySolverSelectionSettings combinedGravitySelection{};
    combinedGravitySelection.Mode = AstroGravitySolverMode::Direct;
    combinedSimulationWorld.GetAstroWorld().SetGravitySolverSelectionSettings(combinedGravitySelection);
    GravitySolverSettings combinedGravitySettings{};
    combinedGravitySettings.GravitationalConstant = 1.0;
    combinedGravitySettings.MinimumDistance = 0.01;
    combinedSimulationWorld.GetAstroWorld().SetGravitySolverSettings(combinedGravitySettings);

    UniformElectricField combinedElectricField({ 0.0f, 2.0f, 0.0f });
    UniformMagneticField combinedMagneticField({ 0.0f, 0.0f, 1.0f });
    ElectromagneticSystem& combinedElectromagneticSystem =
        combinedSimulationWorld.GetElectromagneticSystem();
    assert(combinedElectromagneticSystem.RegisterElectricField(combinedElectricField) == true);
    assert(combinedElectromagneticSystem.RegisterMagneticField(combinedMagneticField) == true);
    CoulombForceSettings combinedCoulombSettings{};
    combinedCoulombSettings.CoulombConstant = 1.0;
    combinedCoulombSettings.MinimumDistance = 0.01f;
    combinedElectromagneticSystem.SetCoulombForceSettings(combinedCoulombSettings);

    Entity combinedA = CreateChargedSphere(
        combinedForceScene, "Combined Force A", { 0.0f, 0.0f, 0.0f }, 1.0);
    Entity combinedB = CreateChargedSphere(
        combinedForceScene, "Combined Force B", { 2.0f, 0.0f, 0.0f }, 1.0);
    RigidBodyComponent& combinedBodyA = combinedA.GetComponent<RigidBodyComponent>();
    RigidBodyComponent& combinedBodyB = combinedB.GetComponent<RigidBodyComponent>();
    combinedBodyA.LinearVelocity = { 1.0f, 0.0f, 0.0f };
    combinedBodyB.LinearVelocity = { 1.0f, 0.0f, 0.0f };
    combinedBodyA.LinearDamping = 0.0f;
    combinedBodyB.LinearDamping = 0.0f;
    combinedBodyA.AngularDamping = 0.0f;
    combinedBodyB.AngularDamping = 0.0f;
    combinedA.AddComponent<CelestialBodyComponent>(CelestialBodyComponent{});
    combinedB.AddComponent<CelestialBodyComponent>(CelestialBodyComponent{});

    // mass=1, G=1, r=2なのでGravityはAへ+xに0.25、Coulombは同符号なので-xに0.25で相殺します。
    // Electricは+yに2、v=(1,0,0), B=(0,0,1)のLorentz力は-yに1なので、合成加速度は+yに1です。
    combinedSimulationWorld.StepSimulation(combinedForceScene, fixedDeltaTime);
    assert(NearlyEqual(combinedBodyA.LinearVelocity.x, 1.0f, 1.0e-4f));
    assert(NearlyEqual(combinedBodyA.LinearVelocity.y, fixedDeltaTime, 1.0e-4f));
    assert(NearlyEqual(combinedBodyA.LinearVelocity.z, 0.0f, 1.0e-4f));
    assert(NearlyEqual(combinedBodyB.LinearVelocity.x, 1.0f, 1.0e-4f));
    assert(NearlyEqual(combinedBodyB.LinearVelocity.y, fixedDeltaTime, 1.0e-4f));
    assert(combinedBodyA.Force.LengthSq() <= 1.0e-12f);
    assert(combinedBodyB.Force.LengthSq() <= 1.0e-12f);

    // 天体Dipole BindingはEntityのworld位置とlocal-space磁気モーメントの回転を
    // Magnetic Force評価直前にFieldへ同期します。表示Scaleは磁気モーメントへ影響させません。
    Scene movingDipoleScene;
    PhysicsSimulationWorld& movingDipoleWorld = movingDipoleScene.GetPhysicsSimulationWorld();
    Entity dipoleSource = movingDipoleScene.CreateEntity("Moving Dipole Source");
    TransformComponent& dipoleSourceTransform = dipoleSource.GetComponent<TransformComponent>();
    dipoleSourceTransform.Position = { 3.0f, 4.0f, 5.0f };
    dipoleSourceTransform.Rotation = { 0.0f, 0.0f, 1.57079632679f };
    dipoleSourceTransform.Scale = { 10.0f, 20.0f, 30.0f };

    DipoleMagneticField movingDipoleField;
    CelestialDipoleMagneticFieldBinding movingDipoleBinding{};
    movingDipoleBinding.SourceEntity = dipoleSource.GetHandle();
    movingDipoleBinding.TargetField = &movingDipoleField;
    movingDipoleBinding.LocalDipoleMoment = { 2.0f, 0.0f, 0.0f };
    assert(movingDipoleWorld.RegisterCelestialDipoleMagneticFieldBinding(movingDipoleBinding) == true);
    assert(movingDipoleWorld.RegisterCelestialDipoleMagneticFieldBinding(movingDipoleBinding) == false);
    assert(movingDipoleWorld.GetCelestialDipoleMagneticFieldBindingCount() == 1u);
    assert(movingDipoleWorld.GetElectromagneticSystem().RegisterMagneticField(movingDipoleField) == true);

    movingDipoleWorld.StepSimulation(movingDipoleScene, fixedDeltaTime);
    assert(NearlyEqual(movingDipoleField.GetCenter().x, 3.0f));
    assert(NearlyEqual(movingDipoleField.GetCenter().y, 4.0f));
    assert(NearlyEqual(movingDipoleField.GetCenter().z, 5.0f));
    assert(NearlyEqual(movingDipoleField.GetDipoleMoment().x, 0.0f, 1.0e-4f));
    assert(NearlyEqual(movingDipoleField.GetDipoleMoment().y, 2.0f, 1.0e-4f));
    assert(NearlyEqual(movingDipoleField.GetDipoleMoment().z, 0.0f, 1.0e-4f));
    movingDipoleScene.DestroyEntity(dipoleSource);
    movingDipoleWorld.StepSimulation(movingDipoleScene, fixedDeltaTime);
    assert(movingDipoleField.GetDipoleMoment().LengthSq() <= 1.0e-12f);
    assert(movingDipoleWorld.UnregisterCelestialDipoleMagneticFieldBinding(movingDipoleField) == true);
    assert(movingDipoleWorld.UnregisterCelestialDipoleMagneticFieldBinding(movingDipoleField) == false);
    assert(movingDipoleWorld.GetElectromagneticSystem().UnregisterMagneticField(movingDipoleField) == true);

    // 天体姿勢の変更が次fixed-stepのLorentz力へ反映されることまで統合検証します。
    // local +Z momentを初回はworld +Z、Y軸90度回転後はworld +Xへ向けます。
    Scene orbitingChargeScene;
    PhysicsSimulationWorld& orbitingChargeWorld = orbitingChargeScene.GetPhysicsSimulationWorld();
    Entity rotatingMagneticBody = orbitingChargeScene.CreateEntity("Rotating Magnetic Body");
    rotatingMagneticBody.GetComponent<TransformComponent>().Position = { 0.0f, 0.0f, 0.0f };

    DipoleMagneticField rotatingDipoleField(
        { 0.0f, 0.0f, 0.0f }, { 0.0f, 0.0f, 1.0e7f }, 0.1f);
    CelestialDipoleMagneticFieldBinding rotatingDipoleBinding{};
    rotatingDipoleBinding.SourceEntity = rotatingMagneticBody.GetHandle();
    rotatingDipoleBinding.TargetField = &rotatingDipoleField;
    rotatingDipoleBinding.LocalDipoleMoment = { 0.0f, 0.0f, 1.0e7f };
    assert(orbitingChargeWorld.RegisterCelestialDipoleMagneticFieldBinding(rotatingDipoleBinding) == true);
    assert(orbitingChargeWorld.GetElectromagneticSystem().RegisterMagneticField(rotatingDipoleField) == true);

    Entity orbitingCharge = CreateChargedSphere(
        orbitingChargeScene, "Orbiting Test Charge", { 1.0f, 0.0f, 0.0f }, 1.0);
    RigidBodyComponent& orbitingBody = orbitingCharge.GetComponent<RigidBodyComponent>();
    orbitingBody.LinearVelocity = { 0.0f, 1.0f, 0.0f };
    orbitingBody.LinearDamping = 0.0f;
    orbitingBody.AngularDamping = 0.0f;

    orbitingChargeWorld.StepSimulation(orbitingChargeScene, fixedDeltaTime);
    const float firstStepVelocityX = orbitingBody.LinearVelocity.x;
    assert(firstStepVelocityX < 0.0f);

    // Rigid積分でCharge位置も変化するため、Field方向だけを比較できるよう初期状態へ戻します。
    orbitingCharge.GetComponent<TransformComponent>().Position = { 1.0f, 0.0f, 0.0f };
    orbitingBody.LinearVelocity = { 0.0f, 1.0f, 0.0f };
    // orbitingCharge生成時にTransform格納vectorが再確保される可能性があるため、
    // 生成前の参照を保持せず、回転を書き込む時点でComponentを再取得します。
    rotatingMagneticBody.GetComponent<TransformComponent>().Rotation =
        { 0.0f, 1.57079632679f, 0.0f };
    orbitingChargeWorld.StepSimulation(orbitingChargeScene, fixedDeltaTime);

    assert(NearlyEqual(rotatingDipoleField.GetDipoleMoment().x, 1.0e7f, 1.0f));
    assert(NearlyEqual(rotatingDipoleField.GetDipoleMoment().y, 0.0f, 1.0e-3f));
    assert(NearlyEqual(rotatingDipoleField.GetDipoleMoment().z, 0.0f, 1.0f));
    assert(NearlyEqual(orbitingBody.LinearVelocity.x, 0.0f, 1.0e-4f));
    assert(NearlyEqual(orbitingBody.LinearVelocity.y, 1.0f, 1.0e-4f));
    assert(orbitingBody.LinearVelocity.z < 0.0f);

    assert(orbitingChargeWorld.GetElectromagneticSystem().UnregisterMagneticField(rotatingDipoleField) == true);
    assert(orbitingChargeWorld.UnregisterCelestialDipoleMagneticFieldBinding(rotatingDipoleField) == true);

    Scene integratedScene;
    Entity integratedA = CreateChargedSphere(
        integratedScene, "Integrated Charge A", { -0.5f, 0.0f, 0.0f }, microCoulomb);
    Entity integratedB = CreateChargedSphere(
        integratedScene, "Integrated Charge B", { 0.5f, 0.0f, 0.0f }, microCoulomb);

    integratedScene.GetPhysicsSimulationWorld().StepSimulation(integratedScene, fixedDeltaTime);

    const RigidBodyComponent& integratedBodyA = integratedA.GetComponent<RigidBodyComponent>();
    const RigidBodyComponent& integratedBodyB = integratedB.GetComponent<RigidBodyComponent>();
    assert(integratedBodyA.LinearVelocity.x < 0.0f);
    assert(integratedBodyB.LinearVelocity.x > 0.0f);
    assert(NearlyEqual(integratedBodyA.LinearVelocity.x + integratedBodyB.LinearVelocity.x, 0.0f, 1.0e-5f));
    assert(integratedBodyA.Force.LengthSq() <= 1.0e-12f);
    assert(integratedBodyB.Force.LengthSq() <= 1.0e-12f);
}

} // namespace Raven::ph::tests
