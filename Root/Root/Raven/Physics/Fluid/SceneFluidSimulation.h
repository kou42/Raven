#pragma once

#include <filesystem>

#include "Raven/Physics/Fluid/FluidSimulationParticipant.h"
#include "Raven/Physics/Fluid/GPUGridFluid.h"
#include "Raven/Physics/Fluid/SPHExecution.h"

namespace Raven::ph
{
enum class SceneFluidSolver { SPH, Grid };

struct SceneFluidSettings
{
    SceneFluidSolver m_Solver = SceneFluidSolver::SPH;
    PhysicsExecutionMode m_Mode = PhysicsExecutionMode::CPU;
    bool m_RequiresCoupling = true;
    bool m_IsPlaying = true;
    bool operator==(const SceneFluidSettings&) const = default;
};

std::string ReadFluidShader(const char* pName);
bool PrepareGridFluidShaders(RHIComputePipelineSpecification& sdf, RHIComputePipelineSpecification& grid,
    RHIComputePipelineSpecification& particles);
std::optional<SceneFluidSettings> LoadSceneFluidSettings(const std::filesystem::path& path);
bool SaveSceneFluidSettings(const std::filesystem::path& path, const SceneFluidSettings& settings);

class SceneFluidSimulation final : public FluidSimulationParticipant
{
public:
    using Backend = SPHExecution::Backend;
    using Reason = SPHExecution::Reason;
    ~SceneFluidSimulation() override;
    bool Configure(const SceneFluidSettings& settings, const SPHSettings& sphSettings,
        std::span<const FluidParticle> particles, float dt, const SPHExecution::GpuDevice* pDevice,
        const DenseSDFGrid& grid, const math::Vec3& obstacleCenter, float obstacleRadius);
    void Reset();
    void SetPlaying(bool isPlaying);
    void SetJobSystem(JobSystem* pJobSystem);
    void SetOutputCallback(std::function<void()> callback);
    void SimulateFluid(float dt) override;
    void SynchronizeFluidOutput() override;
    FluidCouplingBinding* GetFluidCouplingBinding() override;
    Ref<RHIComputeResource> GetParticleBuffer() const;
    Backend GetBackend() const;
    Reason GetReason() const;
    std::size_t GetParticleCount() const;
    double GetLastStepMilliseconds() const;
    uint64_t GetStepGeneration() const;
    const SceneFluidSettings& GetSettings() const;
    std::vector<FluidParticle>& GetCpuParticles();
    FluidCouplingBinding& GetCpuBinding();

private:
    SPHSolver m_Cpu;
    std::vector<FluidParticle> m_Particles;
    FluidCouplingBinding m_Binding;
    JobSystem* m_pJobSystem = nullptr;
    std::function<void()> m_OutputCallback;
    Scope<SPHExecution> m_Sph;
    Scope<DenseSDFGenerator> m_Boundary;
    Scope<GPUGridFluid> m_Grid;
    SceneFluidSettings m_Settings;
    Backend m_Backend = Backend::None;
    Reason m_Reason = Reason::None;
    double m_LastStepMilliseconds = 0.0;
    uint64_t m_StepGeneration = 0u;
};
}
