#include "Raven/Renderer/Shader/Shader.h"

#include "Raven/Renderer/RHI/RHITypes.h"
#include "Raven/Platform/OpenGL/OpenGLShader.h"

#include <filesystem>
#include <iostream>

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
        if (shader->IsUsable() == false)
        {
            return nullptr;
        }
        // Uniform名ではなく組み込みFragment Shaderのパスで契約を識別します。
        const auto fragment = std::filesystem::path(fragFilePath).lexically_normal().generic_string();
        const auto vertex = std::filesystem::path(vertFilePath).lexically_normal().generic_string();
        if (fragment == "Raven/Assets/Shaders/Fragment/test.frag")
        {
            shader->m_MaterialColorUniforms = MaterialColorUniforms::TintAndAlpha;
            shader->m_IsStandardMaterialShader = vertex == "Raven/Assets/Shaders/Vertex/test.vert";
        }
        else if (fragment == "Raven/Assets/Shaders/Fragment/lit.frag")
        {
            shader->m_MaterialColorUniforms = MaterialColorUniforms::BaseColorFactor;
            shader->m_IsStandardMaterialShader = vertex == "Raven/Assets/Shaders/Vertex/lit.vert";
        }
        return shader;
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

void ShaderLibrary::Add(const std::string& name, const Ref<Shader>& shader)
{
    if (shader == nullptr)
    {
        std::cerr << "ShaderLibrary::Add failed. Shader is null: " << name << std::endl;
        return;
    }

    if (Exists(name))
    {
        std::cerr << "Shader already exists: " << name << std::endl;
        return;
    }

    m_Shaders[name] = shader;
}

Ref<Shader> ShaderLibrary::Load(const std::string& name, const std::string& filepath)
{
    Ref<Shader> shader = Shader::Create(filepath);
    if (shader != nullptr)
    {
        Add(name, shader);
    }
    return shader;
}

Ref<Shader> ShaderLibrary::Load(const std::string& name, const std::string& vertexFilePath, const std::string& fragmentFilePath)
{
    Ref<Shader> shader = Shader::Create(vertexFilePath, fragmentFilePath);
    if (shader != nullptr)
    {
        Add(name, shader);
    }
    return shader;
}

Ref<Shader> ShaderLibrary::Get(const std::string& name)
{
    auto it = m_Shaders.find(name);
    if (it == m_Shaders.end())
    {
        std::cerr << "Shader not found: " << name << std::endl;
        return nullptr;
    }

    return it->second;
}

bool ShaderLibrary::Exists(const std::string& name) const
{
    return m_Shaders.find(name) != m_Shaders.end();
}

}
