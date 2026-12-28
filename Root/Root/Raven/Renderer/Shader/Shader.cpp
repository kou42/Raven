#include "Raven/Renderer/Shader/Shader.h"

#include "Raven/Renderer/RHI/RHITypes.h"
#include "Raven/Platform/OpenGL/OpenGLShader.h"

namespace Raven
{

Ref<Shader> Shader::Create(const std::string& filepath)
{
    switch (GetRHIBackend())
    {
    case RHIBackend::OpenGL:
    {
        auto shader = CreateRef<OpenGLShader>(filepath);
        return shader->IsUsable() ? shader : nullptr;
    }

    case RHIBackend::DirectX11:
        // return CreateRef<DirectX11Shader>(filepath);
        return nullptr;
    case RHIBackend::DirectX12:
        // return CreateRef<DirectX12Shader>(filepath);
        return nullptr;
    case RHIBackend::Vulkan:
    case RHIBackend::None:
    default:
        return nullptr;
    }
}

Ref<Shader> Shader::Create(const std::string& vertFilePath, const std::string& fragFilePath)
{
    switch (GetRHIBackend())
    {
    case RHIBackend::OpenGL:
    {
        auto shader = CreateRef<OpenGLShader>(vertFilePath, fragFilePath);
        return shader->IsUsable() ? shader : nullptr;
    }

    case RHIBackend::DirectX11:
        // return CreateRef<DirectX11Shader>(vertFilePath, fragFilePath);
        return nullptr;
    case RHIBackend::DirectX12:
        // return CreateRef<DirectX12Shader>(vertFilePath, fragFilePath);
        return nullptr;
    case RHIBackend::Vulkan:
    case RHIBackend::None:
    default:
        return nullptr;
    }
}

}
