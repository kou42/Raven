#pragma once

#include <chrono>
#include <optional>

#include "Raven/Physics/Fluid/GPUSPH.h"
#include "Raven/Physics/Fluid/SPHSolver.h"

namespace Raven::ph
{
enum class PhysicsExecutionMode { CPU, GPU, Auto };

// 時刻とCPUの確定状態を所有します。GPUを使う間は同じContext上で操作し、
// Encoder・描画用Buffer・実行インスタンスをContextより先に解放してください。
class SPHExecution
{
public:
    enum class Backend { None, CPU, GPU };
    enum class Timing { Fixed, Adaptive };
    enum class Reason
    {
        None, Unsupported, CapacityExceeded, PrepareFailed, DispatchFailed, ReadbackFailed,
        ReadbackTimedOut, InvalidSnapshot, UnsupportedFeature, InvalidArgument, CpuLowerMeasuredCost
    };

    // 同じ仕事量・Checkpoint頻度での測定値です。切り替え費用を回収できる区間で比較します。
    struct AutoCost
    {
        double m_CpuMilliseconds = 0.0;
        double m_GpuMilliseconds = 0.0;
        double m_TransitionMilliseconds = 0.0;
    };

    struct GpuDevice
    {
        Ref<RHIComputeCommandEncoder> m_Encoder;
        RHIComputeCapabilities m_Capabilities;
        std::string m_ShaderSource;
        std::optional<AutoCost> m_AutoCost;
        // VulkanとDirectX 12で使います。設定した場合、m_ShaderSourceは空でも構いません。
        Ref<const GPUSPHShaderBinaries> m_ShaderBinaries;
    };

    struct Requirements
    {
        Timing m_Timing = Timing::Fixed;
        // 連成そのものは呼び出し側の責務です。CPUの確定境界でだけ粒子を更新できます。
        bool m_RequiresExternalCoupling = false;
    };

    SPHExecution() = default;
    SPHExecution(const SPHExecution&) = delete;
    SPHExecution& operator=(const SPHExecution&) = delete;

    bool Initialize(std::span<const FluidParticle> particles, const SPHSettings& settings, float interval,
        PhysicsExecutionMode mode = PhysicsExecutionMode::CPU,
        const GpuDevice* pGpuDevice = nullptr, Requirements requirements = {Timing::Fixed, false});
    bool SwitchMode(PhysicsExecutionMode mode, const GpuDevice* pGpuDevice = nullptr,
        std::chrono::milliseconds timeout = std::chrono::seconds(5));
    bool Advance(uint32_t count, std::chrono::milliseconds timeout = std::chrono::seconds(5));
    // GPUへ記録するだけの経路です。描画はBufferを使用し、CPU状態と時刻はCheckpointまで確定しません。
    bool AdvanceResident(uint32_t count);
    bool Checkpoint(std::chrono::milliseconds timeout = std::chrono::seconds(5));
    // 粒子の順序を保ったまま、外部連成で更新したCPU状態を確定します。
    bool ReplaceCpuParticles(std::span<const FluidParticle> particles);

    PhysicsExecutionMode GetRequestedMode() const;
    Backend GetBackend() const;
    Reason GetSelectionReason() const;
    Reason GetLastError() const;
    // CPU側は最後の確定状態です。確定状態を変更する次の操作まで借用できます。
    std::span<const FluidParticle> GetConfirmedParticles() const;
    // 描画完了と次のCompute書き込みの同期は、このBufferを利用する側が行います。
    Ref<RHIComputeResource> GetParticleBuffer() const;
    uint64_t GetCompletedSteps() const;
    uint32_t GetPendingSteps() const;
    // Fixedでは刻み、AdaptiveではCPU/GPUへ渡したFrame区間の累計です。
    double GetElapsedSeconds() const;

private:
    static Reason PrepareGpu(GPUSPH& gpu, const GpuDevice* pDevice, std::span<const FluidParticle> particles,
        const SPHSettings& settings, float interval, Requirements requirements, PhysicsExecutionMode mode);
    Reason ReadCheckpoint(std::chrono::milliseconds timeout, std::span<FluidParticle> output);
    bool AdvanceCpu(std::vector<FluidParticle>& particles, uint32_t count);
    bool RecoverGpu(Reason reason, uint32_t count);

    SPHSolver m_Cpu;
    std::optional<GPUSPH> m_Gpu;
    std::vector<FluidParticle> m_ConfirmedParticles;
    Requirements m_Requirements;
    float m_Interval = 0.0f;
    uint64_t m_CompletedSteps = 0u;
    uint32_t m_PendingSteps = 0u;
    PhysicsExecutionMode m_RequestedMode = PhysicsExecutionMode::CPU;
    Backend m_Backend = Backend::None;
    Reason m_SelectionReason = Reason::None;
    Reason m_LastError = Reason::None;
};
} // namespace Raven::ph
