// Backendを使わない例。GPUを渡さなければ、同じコードがCPUで動く。GLFW、Vulkan SDK、Windows SDKは不要。
#include "ExampleSimulation.h"

int main()
{
    return RunExampleSimulation(nullptr, Raven::ph::SPHExecution::Backend::CPU) ? 0 : 1;
}
