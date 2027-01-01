// PHS08: Raven::PhysicsGPUOpenGLだけでOpenGLのContextを使い、実際のShaderの結果をCPUの計算と比べる。
// RendererとSceneは使わない。表示しないウィンドウを1つ作るため、画面のない環境ではX server等が必要。
#include "GPUBackendBenchmark.h"
#include "GPUBackendComparison.h"

#include "Raven/Platform/OpenGL/OpenGLContextRegistry.h"
#include "Raven/Platform/OpenGL/RHI/OpenGLCompute.h"

#include <glad/glad.h>
#include <GLFW/glfw3.h>

#include <cstdio>
#include <filesystem>
#include <vector>

namespace Physics = Raven::ph;
using Shader = Physics::GPUPhysicsShader;
using Execution = Physics::SPHExecution;
using Mode = Physics::PhysicsExecutionMode;

namespace
{
Raven::RHIComputePipelineSpecification Load(Shader shader)
{
    const auto specification = Physics::LoadGPUPhysicsShader(RAVEN_PHYSICS_SHADER_DIRECTORY, shader);
    Check(specification.has_value(), "load shader");
    return *specification;
}

GLFWwindow* CreateContext()
{
    glfwWindowHint(GLFW_VISIBLE, GLFW_FALSE);
    glfwWindowHint(GLFW_CONTEXT_VERSION_MAJOR, 4);
    glfwWindowHint(GLFW_CONTEXT_VERSION_MINOR, 3);
    glfwWindowHint(GLFW_OPENGL_PROFILE, GLFW_OPENGL_CORE_PROFILE);
    GLFWwindow* pWindow = glfwCreateWindow(64, 64, "PHS08", nullptr, nullptr);
    Check(pWindow != nullptr, "create an OpenGL 4.3 context");
    glfwMakeContextCurrent(pWindow);
    Check(gladLoadGLLoader(reinterpret_cast<GLADloadproc>(glfwGetProcAddress)) != 0, "load OpenGL functions");
    return pWindow;
}

// 1つのContextの開始から終了まで。登録の有無で、所属を持つResourceと持たないResourceの両方を通す。
void RunContext(bool shouldRegister)
{
    GLFWwindow* pWindow = CreateContext();
    std::printf("OpenGL: %s / %s\n", reinterpret_cast<const char*>(glGetString(GL_RENDERER)),
        reinterpret_cast<const char*>(glGetString(GL_VERSION)));
    const auto domain = Raven::CreateRHILifetimeToken();
    const auto context = Raven::CreateRHILifetimeToken();
    if (shouldRegister)
    {
        Raven::RegisterOpenGLContext(pWindow, {domain, context});
    }
    {
        const auto capabilities = Raven::QueryOpenGLComputeCapabilities();
        const auto encoder = Raven::CreateOpenGLComputeCommandEncoder();
        const auto other = Raven::CreateOpenGLComputeCommandEncoder();
        Check(capabilities.Supported && encoder != nullptr && other != nullptr, "OpenGL compute");
        RunGPUBackendComparison({encoder, other, capabilities, Load,
            {encoder, capabilities, Load(Shader::SPH).OpenGLSource, std::nullopt}});

        // コンパイルできないShaderは、Autoなら理由を残してCPUへ切り替わる。
        const Execution::GpuDevice broken{encoder, capabilities, "#version 430\nbroken", std::nullopt};
        Execution automatic;
        Check(automatic.Initialize(std::vector<Physics::FluidParticle>(1), {}, 0.01f, Mode::Auto, &broken), "broken shader");
        Check(automatic.GetBackend() == Execution::Backend::CPU &&
            automatic.GetSelectionReason() == Execution::Reason::PrepareFailed, "broken shader fallback");
        Check(glGetError() == GL_NO_ERROR, "no OpenGL error");
    }
    Check(Raven::RHIResource::GetLiveWrapperCount() == 0, "all OpenGL objects are released before the context");
    Raven::UnregisterOpenGLContext(pWindow);
    glfwDestroyWindow(pWindow);
}

void RunBenchmark()
{
    GLFWwindow* pWindow = CreateContext();
    std::printf("device,OpenGL,%s / %s\n", reinterpret_cast<const char*>(glGetString(GL_RENDERER)),
        reinterpret_cast<const char*>(glGetString(GL_VERSION)));
    {
        const auto capabilities = Raven::QueryOpenGLComputeCapabilities();
        const auto encoder = Raven::CreateOpenGLComputeCommandEncoder();
        RunGPUBackendBenchmark({encoder, nullptr, capabilities, Load,
            {encoder, capabilities, Load(Shader::SPH).OpenGLSource, std::nullopt}}, []() { glFlush(); });
    }
    glfwDestroyWindow(pWindow);
    glfwTerminate();
}
} // namespace

int main(int argumentCount, char** pArguments)
{
    // Shaderはカレントフォルダに依存しない。
    std::filesystem::current_path(std::filesystem::temp_directory_path());
    Check(glfwInit() == GLFW_TRUE, "initialize GLFW");
    if (IsBenchmarkRequested(argumentCount, pArguments))
    {
        RunBenchmark();
        return 0;
    }
    Check(Raven::QueryOpenGLComputeCapabilities().Supported == false &&
        Raven::CreateOpenGLComputeCommandEncoder() == nullptr, "no context");
    RunContext(false);
    // Contextを作り直しても、同じ手順で使える。
    RunContext(true);
    glfwTerminate();
    std::printf("PHS08 OpenGL tests passed\n");
    return 0;
}
