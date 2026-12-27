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
#include "Raven/Renderer/Camera/Camera.h"
#include "Raven/Renderer/Mesh/Mesh.h"
#include "Raven/Renderer/Renderer.h"
#include "Raven/Renderer/RHI/RHIDevice.h"
#include "Raven/Renderer/RHI/RHIOffscreenRenderTarget.h"
#include "Raven/Renderer/RHI/RHISceneEffect.h"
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

class SurfaceTestTexture final : public RHITexture
{
public:
    void SetData(const void*, std::size_t) override {}
    const RHITextureSpecification& GetSpecification() const override { return m_Specification; }

private:
    RHITextureSpecification m_Specification;
};

class SurfaceTestTarget final : public RHIOffscreenRenderTarget
{
public:
    explicit SurfaceTestTarget(const RHIOffscreenRenderTargetSpecification& specification)
        : m_Specification(specification)
    {
    }
    const RHIOffscreenRenderTargetSpecification& GetSpecification() const override { return m_Specification; }
    const Ref<RHITexture>& GetColorAttachment() const override { return m_Color; }
    bool IsValid() const override { return true; }

private:
    RHIOffscreenRenderTargetSpecification m_Specification;
    Ref<RHITexture> m_Color = CreateRef<SurfaceTestTexture>();
};

class SurfaceTestBuffer final : public RHIBuffer
{
public:
    explicit SurfaceTestBuffer(const RHIBufferSpecification& specification) : m_Specification(specification) {}
    bool TrySetData(const void*, std::size_t, std::size_t) override { return false; }
    bool TryResize(std::size_t, const void*) override { return false; }
    const RHIBufferSpecification& GetSpecification() const override { return m_Specification; }

private:
    RHIBufferSpecification m_Specification;
};

class SurfaceTestPipeline final : public RHIGraphicsPipeline
{
public:
    explicit SurfaceTestPipeline(const RHIGraphicsPipelineSpecification& specification)
        : m_Specification(specification)
    {
    }
    const RHIGraphicsPipelineSpecification& GetSpecification() const override { return m_Specification; }

private:
    RHIGraphicsPipelineSpecification m_Specification;
};

// 形式への非対応と生成の失敗を、GPUを使わずに再現します。
class SurfaceTestDevice final : public RHIDevice
{
public:
    RHIBackend GetBackend() const override { return RHIBackend::Vulkan; }
    RHIContextIdentity GetIdentity() const override { return { m_Lifetime, m_Lifetime }; }
    bool GetGraphicsPipelineTarget(RHIGraphicsPipelineTarget& target) const override
    {
        target.ColorFormat = RHIColorFormat::BGRA8Unorm;
        target.DepthFormat = RHIDepthFormat::D32Float;
        target.SampleCount = 1u;
        return true;
    }
    bool SupportsOffscreenRenderTarget(const RHIOffscreenRenderTargetSpecification& specification) const override
    {
        return specification.ColorFormat != UnsupportedFormat;
    }
    Ref<RHIOffscreenRenderTarget> CreateOffscreenRenderTarget(
        const RHIOffscreenRenderTargetSpecification& specification) override
    {
        ++Targets;
        if (Targets == FailingTarget)
        {
            return nullptr;
        }
        auto target = CreateRef<SurfaceTestTarget>(specification);
        target->SetLifetime(GetIdentity());
        return target;
    }
    Ref<RHITexture> CreateTexture(const RHITextureSpecification&, const void*, std::size_t) override { return nullptr; }
    Ref<RHIBuffer> CreateBuffer(const RHIBufferSpecification& specification, const void*) override
    {
        if (CanCreateBuffer == false)
        {
            return nullptr;
        }
        auto buffer = CreateRef<SurfaceTestBuffer>(specification);
        buffer->SetLifetime(GetIdentity());
        return buffer;
    }
    Ref<RHIGraphicsPipeline> CreateGraphicsPipeline(const RHIGraphicsPipelineSpecification& specification) override
    {
        return CanCreatePipeline == true ? CreateRef<SurfaceTestPipeline>(specification) : nullptr;
    }
    bool PrepareSceneTextures(const std::vector<Ref<RHITexture>>&, const Ref<RHIGraphicsPipeline>&) override
    {
        return true;
    }

    RHITextureFormat UnsupportedFormat = RHITextureFormat::RGBA8;
    int Targets = 0;
    int FailingTarget = 0;
    bool CanCreateBuffer = true;
    bool CanCreatePipeline = true;

private:
    RHILifetimeToken m_Lifetime = CreateRHILifetimeToken();
};

struct SurfaceTestCamera final : Camera
{
    const math::Mat4& GetViewMatrix() const override { return View; }
    const math::Mat4& GetProjectionMatrix() const override { return Projection; }
    math::Mat4 View = math::Mat4::Identity();
    math::Mat4 Projection = math::Mat4::Perspective(1.0f, 1.0f, 0.1f, 10.0f);
};

// 水面を1回登録し、描画の準備まで進めます。準備できた描画の数を返します。
std::size_t PrepareSurface(FluidSurfaceRenderer& surface, RHIDevice& device,
    const std::vector<FluidParticle>& particles, const SurfaceTestCamera& camera = {}, std::uint32_t size = 64u)
{
    Renderer::SetExplicitSceneMode(true);
    const RHIViewport previous = Renderer::GetFrameViewport();
    Renderer::SetFrameViewport(size, size);
    Renderer::BeginScene(camera);
    surface.Submit(particles, camera.View, camera.Projection);
    Renderer::EndScene();
    const std::size_t count = Renderer::PrepareRHISceneEffects(device).size();
    Renderer::BeginScene();
    Renderer::SetFrameViewport(previous.Width, previous.Height);
    Renderer::SetExplicitSceneMode(false);
    return count;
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

    // 水面の可否をBackend名ではなく、形式への対応と生成の結果から決めることを確認します。
    static bool RunSurfaceAvailability()
    {
        std::vector<FluidParticle> particles(3u);
        particles[0].Position = { 0.0f, 0.0f, -2.0f };
        const auto fails = [&particles](SurfaceTestDevice& device)
        {
            FluidSurfaceRenderer surface(0.1f);
            const bool isFailed = PrepareSurface(surface, device, particles) == 0u &&
                surface.GetState() == FluidSurfaceState::Unavailable && surface.GetFailureReason().empty() == false;
            // 失敗を毎Frame繰り返さず、やり直しを求められたときだけ再び生成します。
            const int targets = device.Targets;
            const bool isStopped = PrepareSurface(surface, device, particles) == 0u && device.Targets == targets;
            device.UnsupportedFormat = RHITextureFormat::RGBA8;
            device.FailingTarget = 0;
            device.CanCreateBuffer = true;
            device.CanCreatePipeline = true;
            surface.Retry();
            return isFailed && isStopped && surface.GetState() == FluidSurfaceState::Pending &&
                PrepareSurface(surface, device, particles) == 1u && surface.GetState() == FluidSurfaceState::Ready &&
                surface.GetFailureReason().empty() == true;
        };
        bool success = true;
        for (const RHITextureFormat format : { RHITextureFormat::R16F, RHITextureFormat::R32F })
        {
            SurfaceTestDevice device;
            device.UnsupportedFormat = format;
            success = Check(fails(device), "Unsupported surface format falls back and can be retried") && success;
        }
        SurfaceTestDevice target;
        target.FailingTarget = 3;
        success = Check(fails(target), "Failed render target falls back and can be retried") && success;
        SurfaceTestDevice buffer;
        buffer.CanCreateBuffer = false;
        success = Check(fails(buffer), "Failed particle buffer falls back and can be retried") && success;
        SurfaceTestDevice pipeline;
        pipeline.CanCreatePipeline = false;
        success = Check(fails(pipeline), "Failed pipeline falls back and can be retried") && success;

        SurfaceTestDevice device;
        FluidSurfaceRenderer surface(0.1f);
        const bool isEmptySkipped = PrepareSurface(surface, device, {}) == 0u && device.Targets == 0 &&
            surface.GetState() == FluidSurfaceState::Pending;
        success = Check(isEmptySkipped, "No particles need no GPU resources") && success;
        const bool isReused = PrepareSurface(surface, device, particles) == 1u &&
            PrepareSurface(surface, device, particles) == 1u && device.Targets == 4;
        const bool isResized = PrepareSurface(surface, device, particles, {}, 32u) == 1u && device.Targets == 8 &&
            PrepareSurface(surface, device, particles) == 1u && device.Targets == 8;
        success = Check(isReused && isResized, "Render targets are reused for each view size") && success;
        SurfaceTestCamera shifted;
        shifted.Projection.m[0][2] = 0.5f;
        success = Check(PrepareSurface(surface, device, particles, shifted) == 0u &&
            surface.GetState() == FluidSurfaceState::Unavailable, "Unsupported projection falls back") && success;

        // Sceneは次の描画で粒子の表示へ切り替え、Vキーで水面をやり直します。
        DamBreakScene scene;
        Create(scene);
        scene.m_Surface = CreateScope<FluidSurfaceRenderer>(0.1f);
        scene.SetSurfaceVisible(true);
        SurfaceTestDevice unsupported;
        unsupported.UnsupportedFormat = RHITextureFormat::R32F;
        static_cast<void>(PrepareSurface(*scene.m_Surface, unsupported, particles));
        const auto lines = scene.BuildStatusLines();
        scene.SetSurfaceVisible(false);
        Press(scene, Key::V);
        return Check(lines.empty() == false && scene.m_IsSurfaceVisible == true &&
            scene.m_Surface->GetState() == FluidSurfaceState::Pending, "V retries an unavailable surface") && success;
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
    success = DamBreakSceneTests::RunSurfaceAvailability() && success;
    return DamBreakSceneTests::RunStatus() && success;
}
}
