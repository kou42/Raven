#include "Raven/Physics/Tests/DamBreakSceneSelfTests.h"

#include <algorithm>
#include <cmath>
#include <iostream>
#include <string>
#include <vector>

#include "Raven/Core/Event.h"
#include "Raven/Core/KeyCodes.h"
#include "Raven/Physics/Debug/PhysicsDebugOverlayFont.h"
#include "Raven/Physics/Fluid/Debug/DamBreakScene.h"
#include "Raven/Physics/Fluid/SPHSolver.h"
#include "Raven/Renderer/Mesh/Mesh.h"
#include "Raven/Scene/Components.h"

namespace Raven::ph::tests
{
namespace
{
constexpr int SimulationSteps = 600; // 1/60秒で10秒。
// Lobovskyらの表1にある、初期水深300 mmのt* > 1での先端の平均速度です。速度は sqrt(gH) で割った値です。
constexpr double MeasuredFrontSpeed = 1.56;

bool Check(bool success, const char* pDescription)
{
    std::cout << (success ? "[PASS] " : "[FAIL] ") << pDescription << '\n';
    return success;
}
}

struct DamBreakSceneTests
{
    static void Create(DamBreakScene& scene)
    {
        scene.CreateTank(nullptr, nullptr, nullptr);
        scene.ResetFluid();
    }

    static void Press(DamBreakScene& scene, int key)
    {
        KeyPressedEvent event(key, 0, false);
        scene.OnEvent(event);
    }

    static void Advance(DamBreakScene& scene, int steps)
    {
        for (int step = 0; step < steps; ++step)
        {
            scene.OnUpdate(scene.GetFixedPhysicsDeltaTime());
        }
    }

    static bool HasSamePositions(const std::vector<FluidParticle>& a, const std::vector<FluidParticle>& b)
    {
        return std::ranges::equal(a, b, [](const FluidParticle& left, const FluidParticle& right)
        {
            return left.Position.x == right.Position.x && left.Position.y == right.Position.y
                && left.Position.z == right.Position.z && left.Velocity.x == right.Velocity.x
                && left.Velocity.y == right.Velocity.y && left.Velocity.z == right.Velocity.z;
        });
    }

    // 粒子数と質量が変わらず、値が有限で、中心が水槽の内側にあることを確認します。
    static bool IsValid(DamBreakScene& scene, std::size_t particleCount, float particleMass)
    {
        const auto& particles = scene.m_Simulation.GetCpuParticles();
        return particles.size() == particleCount && std::ranges::all_of(particles, [&](const FluidParticle& particle)
        {
            const math::Vec3& position = particle.Position;
            return particle.Mass == particleMass && std::isfinite(particle.Velocity.LengthSq())
                && std::abs(position.x) <= 8.05f && position.y >= 0.0f && position.y <= 6.0f
                && std::abs(position.z) <= 0.75f;
        });
    }

    static bool RunDensity()
    {
        DamBreakScene scene;
        Create(scene);
        std::vector<FluidParticle> particles = scene.m_Simulation.GetCpuParticles();
        SPHSettings settings{};
        settings.SmoothingRadius = 1.8f * 1.5f / 7.0f;
        SPHSolver solver(settings);
        solver.ComputeDensity(particles);
        double mass = 0.0;
        double density = 0.0;
        double maximum = 0.0;
        for (const FluidParticle& particle : particles)
        {
            mass += particle.Mass;
            density += particle.Density;
            maximum = std::max(maximum, static_cast<double>(particle.Density));
        }
        density /= static_cast<double>(particles.size());
        std::cout << "dam_density: particles=" << particles.size() << " mass=" << mass << " meanDensity=" << density
            << " maximumDensity=" << maximum << " targetDensity=1000\n";
        // 水柱は6 x 3 x 1.5 mなので、全質量は27000 kgです。
        return Check(particles.size() == 2744u && std::abs(mass / 27000.0 - 1.0) < 1.0e-4,
            "Water column has the mass of its volume");
    }

    static bool RunFlow()
    {
        DamBreakScene scene;
        Create(scene);
        const std::vector<FluidParticle> initial = scene.m_Simulation.GetCpuParticles();
        const float particleMass = initial.front().Mass;
        const double initialFront = scene.m_Front;

        bool isValid = true;
        double startTime = -1.0;
        double startFront = 0.0;
        double milliseconds = 0.0;
        double maximumMilliseconds = 0.0;
        for (int step = 1; step <= SimulationSteps; ++step)
        {
            Advance(scene, 1);
            isValid = isValid && IsValid(scene, initial.size(), particleMass);
            milliseconds += scene.m_Simulation.GetLastStepMilliseconds();
            maximumMilliseconds = std::max(maximumMilliseconds, scene.m_Simulation.GetLastStepMilliseconds());
            const double time = scene.GetDimensionlessTime(scene.GetTime());
            if (startTime < 0.0 && time > 1.0)
            {
                startTime = time;
                startFront = scene.m_Front;
            }
            if (scene.m_ArrivalTime < 0.0 && step % 10 == 0)
            {
                std::cout << "dam_front: scaledTime=" << time << " front=" << scene.m_Front << '\n';
            }
        }
        const double arrival = scene.GetDimensionlessTime(scene.m_ArrivalTime);
        const double speed = (16.1 / 3.0 - startFront) / (arrival - startTime);
        std::cout << "dam_arrival: scaledTime=" << arrival << " frontSpeed=" << speed << " measured="
            << MeasuredFrontSpeed << " difference=" << 100.0 * (speed / MeasuredFrontSpeed - 1.0) << "%\n"
            << "dam_step: averageMs=" << milliseconds / SimulationSteps << " maximumMs=" << maximumMilliseconds << '\n';

        bool success = Check(isValid, "Particles keep their count and mass and stay finite inside the tank");
        success = Check(std::abs(initialFront - 2.0) < 1.0e-5 && scene.m_ArrivalTime > 0.0,
            "Front starts at the column edge and reaches the opposite wall") && success;

        Press(scene, Key::Space);
        const std::vector<FluidParticle> paused = scene.m_Simulation.GetCpuParticles();
        const std::vector<std::string> pausedLines = scene.BuildStatusLines();
        Advance(scene, 30);
        success = Check(HasSamePositions(paused, scene.m_Simulation.GetCpuParticles())
            && scene.BuildStatusLines() == pausedLines, "Pause keeps the water and the time") && success;
        Press(scene, Key::Space);
        Press(scene, Key::R);
        success = Check(HasSamePositions(initial, scene.m_Simulation.GetCpuParticles()) && scene.m_StepCount == 0u
            && scene.m_ArrivalTime < 0.0 && scene.m_Front == initialFront, "Reset restores the water column") && success;

        // 描画用のデータを作っても計算が変わらないことを、別のSceneと比べて確認します。
        DamBreakScene drawn;
        Create(drawn);
        drawn.m_ParticleGeometry = drawn.CreateParticleGeometry();
        for (int step = 0; step < 60; ++step)
        {
            Advance(scene, 1);
            Advance(drawn, 1);
            drawn.UpdateParticleGeometry();
        }
        const auto& particles = drawn.m_Simulation.GetCpuParticles();
        const auto& vertices = drawn.m_ParticleGeometry->GetVertices();
        const std::size_t stride = drawn.m_ParticleTemplate.size();
        bool isFollowing = vertices.size() == particles.size() * stride;
        for (std::size_t index = 0u; isFollowing == true && index < vertices.size(); ++index)
        {
            isFollowing = (vertices[index].Position - particles[index / stride].Position).Length() < 0.11f;
        }
        return Check(isFollowing && HasSamePositions(particles, scene.m_Simulation.GetCpuParticles()),
            "Drawing follows the particles without changing them") && success;
    }

    static bool RunBoxes()
    {
        DamBreakScene scene;
        Create(scene);
        const std::size_t particleCount = scene.m_Simulation.GetParticleCount();
        const float particleMass = scene.m_Simulation.GetCpuParticles().front().Mass;
        Advance(scene, 480);
        Press(scene, Key::B);
        bool isValid = scene.m_AreBoxesPlaced;
        for (int step = 0; step < SimulationSteps; ++step)
        {
            Advance(scene, 1);
            isValid = isValid && IsValid(scene, particleCount, particleMass);
        }
        const math::Vec3 light = scene.m_Boxes[DamBreakScene::s_LightBox].GetComponent<TransformComponent>().Position;
        const math::Vec3 heavy = scene.m_Boxes[DamBreakScene::s_HeavyBox].GetComponent<TransformComponent>().Position;
        std::cout << "dam_boxes: lightHeight=" << light.y << " heavyHeight=" << heavy.y << '\n';
        bool success = Check(isValid && std::abs(light.x) < 8.05f && std::abs(heavy.x) < 8.05f,
            "Water and boxes stay inside the tank");
        // 1辺0.7 mの箱が底に着いたときの中心の高さは0.35 mです。
        success = Check(light.y > 0.5f && heavy.y < 0.4f, "Light box floats and heavy box sinks") && success;
        Press(scene, Key::B);
        success = Check(scene.m_AreBoxesPlaced == false
            && scene.IsEntityAlive(scene.m_Boxes[DamBreakScene::s_LightBox]) == false, "Boxes can be removed") && success;
        Press(scene, Key::B);
        Press(scene, Key::R);
        return Check(scene.m_AreBoxesPlaced == false, "Reset removes the boxes") && success;
    }

    // 水面のShaderはGPUがないと動かせないため、ここでは表示の切り替えと計算結果だけを確認します。
    static bool RunView()
    {
        DamBreakScene surface;
        Create(surface);
        surface.m_ParticleGeometry = surface.CreateParticleGeometry();
        surface.m_ParticleMesh = CreateRef<Mesh>(
            surface.m_ParticleGeometry, LegacyMeshResourceCreation::Deferred);
        surface.m_Water = surface.CreateEntity("Water Particles");
        surface.m_Water.AddComponent<MeshRendererComponent>(MeshRendererComponent{ surface.m_ParticleMesh, nullptr });
        Press(surface, Key::V);
        bool success = Check(surface.m_IsSurfaceVisible == false,
            "Particles stay visible when the surface is unavailable");

        surface.m_Surface = CreateScope<FluidSurfaceRenderer>(0.1f);
        surface.SetSurfaceVisible(true);
        const auto& renderer = surface.m_Water.GetComponent<MeshRendererComponent>();
        bool isSwitched = surface.m_IsSurfaceVisible == true && renderer.Mesh == nullptr;

        DamBreakScene particles;
        Create(particles);
        for (int step = 0; step < 120; ++step)
        {
            Advance(surface, 1);
            Advance(particles, 1);
            if (step % 20 == 19)
            {
                Press(surface, Key::V);
            }
        }
        isSwitched = isSwitched && surface.m_IsSurfaceVisible == true && renderer.Mesh == nullptr;
        Press(surface, Key::V);
        isSwitched = isSwitched && surface.m_IsSurfaceVisible == false && renderer.Mesh == surface.m_ParticleMesh;
        success = Check(isSwitched, "V switches between surface and particles") && success;
        return Check(HasSamePositions(surface.m_Simulation.GetCpuParticles(), particles.m_Simulation.GetCpuParticles()),
            "Changing the view does not change the simulation") && success;
    }

    static bool RunStatus()
    {
        DamBreakScene scene;
        Create(scene);
        constexpr std::size_t maximumLength = 25u;
        const auto unknownGlyph = detail::GetPhysicsDebugGlyph('?');
        bool isReadable = true;
        for (int pass = 0; pass < 3; ++pass)
        {
            for (const std::string& line : scene.BuildStatusLines())
            {
                std::cout << "  " << line << '\n';
                isReadable = isReadable && line.size() <= maximumLength;
                for (char character : line)
                {
                    isReadable = isReadable && detail::GetPhysicsDebugGlyph(character) != unknownGlyph;
                }
            }
            scene.m_ArrivalTime = 1.7;
            scene.m_Surface = CreateScope<FluidSurfaceRenderer>(0.1f);
            scene.SetSurfaceVisible(pass == 0);
            Press(scene, Key::B);
            Press(scene, Key::Space);
        }
        return Check(isReadable, "Status text fits and uses only available glyphs");
    }
};

bool RunDamBreakSceneSelfTests()
{
    bool success = DamBreakSceneTests::RunDensity();
    success = DamBreakSceneTests::RunFlow() && success;
    success = DamBreakSceneTests::RunBoxes() && success;
    success = DamBreakSceneTests::RunView() && success;
    return DamBreakSceneTests::RunStatus() && success;
}
}
