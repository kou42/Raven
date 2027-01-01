// OpenGLの例。OpenGL 4.3以上のContextは利用側が作る。ここでは、表示しないウィンドウをGLFWで作る。
// 引数には、GLSLを置いたフォルダ（Root/Root/Raven/Assets/Shaders）を渡す。
#include "ExampleSimulation.h"

#include "Raven/Physics/Standalone/GPUPhysicsShader.h"
#include "Raven/Platform/OpenGL/RHI/OpenGLCompute.h"

#include <glad/glad.h>
#include <GLFW/glfw3.h>

#include <cstdio>

int main(int argumentCount, char** pArguments)
{
    if (argumentCount != 2)
    {
        std::fprintf(stderr, "usage: %s <shader source directory>\n", pArguments[0]);
        return 1;
    }
    const auto shader = Raven::ph::LoadGPUPhysicsShader(pArguments[1], Raven::ph::GPUPhysicsShader::SPH);
    if (shader.has_value() == false || glfwInit() == GLFW_FALSE)
    {
        std::fprintf(stderr, "shader=%d; cannot start\n", shader.has_value());
        return 1;
    }
    glfwWindowHint(GLFW_VISIBLE, GLFW_FALSE);
    glfwWindowHint(GLFW_CONTEXT_VERSION_MAJOR, 4);
    glfwWindowHint(GLFW_CONTEXT_VERSION_MINOR, 3);
    glfwWindowHint(GLFW_OPENGL_PROFILE, GLFW_OPENGL_CORE_PROFILE);
    GLFWwindow* pWindow = glfwCreateWindow(64, 64, "Raven physics", nullptr, nullptr);
    if (pWindow == nullptr)
    {
        glfwTerminate();
        return 1;
    }
    glfwMakeContextCurrent(pWindow);
    bool isValid = gladLoadGLLoader(reinterpret_cast<GLADloadproc>(glfwGetProcAddress)) != 0;
    if (isValid)
    {
        // Encoderと計算は、Contextより先に破棄する。
        const Raven::ph::SPHExecution::GpuDevice device{Raven::CreateOpenGLComputeCommandEncoder(),
            Raven::QueryOpenGLComputeCapabilities(), shader->OpenGLSource, std::nullopt};
        isValid = RunExampleSimulation(&device, Raven::ph::SPHExecution::Backend::GPU);
    }
    glfwDestroyWindow(pWindow);
    glfwTerminate();
    return isValid ? 0 : 1;
}
