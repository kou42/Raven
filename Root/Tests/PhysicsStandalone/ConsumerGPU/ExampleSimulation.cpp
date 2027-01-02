#include "ExampleSimulation.h"

#include <chrono>
#include <cstdio>
#include <vector>

namespace Physics = Raven::ph;
using Execution = Physics::SPHExecution;

bool RunExampleSimulation(const Execution::GpuDevice* pDevice, Execution::Backend expected)
{
    std::vector<Physics::FluidParticle> particles(8);
    for (std::size_t index = 0; index < particles.size(); ++index)
    {
        particles[index].Position = {0.05f * static_cast<float>(index), 0.5f, 0.0f};
        particles[index].Mass = 0.1f;
    }
    // GPUの近傍格子は開始時の範囲で固定される。箱の境界を有効にすると、格子が箱全体を含む。
    Physics::SPHSettings settings;
    settings.BoundaryEnabled = true;
    // Autoは、GPUを使えないときにCPUで始め、途中で失敗したときは最後に確定した状態からCPUで続ける。
    Execution execution;
    if (execution.Initialize(particles, settings, 0.002f, Physics::PhysicsExecutionMode::Auto, pDevice) == false ||
        execution.Advance(10, std::chrono::seconds(20)) == false)
    {
        std::fprintf(stderr, "simulation error=%d\n", static_cast<int>(execution.GetLastError()));
        return false;
    }
    const float height = execution.GetConfirmedParticles()[0].Position.y;
    std::printf("backend=%d reason=%d height=%f\n", static_cast<int>(execution.GetBackend()),
        static_cast<int>(execution.GetSelectionReason()), height);
    return execution.GetBackend() == expected && execution.GetCompletedSteps() == 10 && height < 0.5f;
}
