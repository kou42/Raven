// Material.cpp
#include "Raven/Renderer/RenderCommand.h"
#include "Raven/Renderer/Material/Material.h"
#include "Raven/Renderer/Shader/Shader.h"
#include "Raven/Renderer/Texture/Texture.h"
#include "Raven/Renderer/Pipeline/Pipeline.h"

#include <algorithm>
#include <cmath>
#include <iostream>

namespace Raven
{
namespace
{
bool NormalizeColor(std::array<float, 4>& color)
{
    if (std::all_of(color.begin(), color.end(), [](float channel)
        { return std::isfinite(channel); }) == false)
    {
        std::cerr << "[Material] Non-finite base color ignored.\n";
        return false;
    }
    // 有限RGBは頂点色補正やHDRで1を超えることがあります。Alphaだけを正規化します。
    color[3] = std::clamp(color[3], 0.0f, 1.0f);
    return true;
}
} // namespace

void Material::SetTexture(const std::string& name, Ref<Texture> texture, int slot) 
{
    m_textures[name] = TextureBinding{ std::move(texture), slot };
    m_uniforms[name] = slot;
}

void Material::SetShader(Ref<Shader> shader) 
{
    m_shader = std::move(shader);
}

Ref<Shader> Material::GetShader() const 
{
    return m_pipeline != nullptr ? m_pipeline->GetShader() : nullptr;
}

void Material::SetPipeline(Ref<Pipeline> pipeline)
{
    m_pipeline = std::move(pipeline);
    m_SurfacePipelines = {};
}

const Ref<Pipeline>& Material::GetPipeline() const
{
    return m_pipeline;
}

void Material::SetSurfaceType(MaterialSurfaceType surfaceType)
{
    m_SurfaceType = surfaceType;
    m_SurfaceTypeExplicit = true;
}

MaterialSurfaceType Material::GetSurfaceType() const
{
    return ResolveSurfaceType(GetAlpha());
}

MaterialSurfaceType Material::ResolveSurfaceType(float alpha) const
{
    if (m_SurfaceTypeExplicit == true)
    {
        return m_SurfaceType;
    }
    return alpha < 1.0f ? MaterialSurfaceType::Transparent : MaterialSurfaceType::Opaque;
}

void Material::SetBaseColor(const std::array<float, 4>& color)
{
    auto normalized = color;
    if (NormalizeColor(normalized) == true)
    {
        m_BaseColor = normalized;
    }
}

void Material::SetAlpha(float alpha)
{
    SetBaseColor({m_BaseColor[0], m_BaseColor[1], m_BaseColor[2], alpha});
}

RHIMaterialProperties Material::GetRHIProperties(
    const std::optional<std::array<float, 4>>& colorOverride) const
{
    auto color = colorOverride.value_or(m_BaseColor);
    if (colorOverride.has_value() && NormalizeColor(color) == false)
    {
        color = m_BaseColor;
    }
    return {color, m_RHITexture, ResolveSurfaceType(color[3]), m_BaseColorTextureAsset};
}

MaterialColorUniforms Material::GetMaterialColorUniforms() const
{
    const auto shader = m_pipeline != nullptr ? GetShader() : m_shader;
    return shader != nullptr ? shader->GetMaterialColorUniforms() : MaterialColorUniforms::Custom;
}

void Material::SetUniformValue(const std::string& name, UniformValue value)
{
    const auto uniforms = GetMaterialColorUniforms();
    if (uniforms == MaterialColorUniforms::TintAndAlpha && name == "u_Tint")
    {
        const auto* pTint = std::get_if<math::Vec3>(&value);
        if (pTint != nullptr)
        {
            SetBaseColor({pTint->x, pTint->y, pTint->z, GetAlpha()});
            return;
        }
    }
    else if (uniforms == MaterialColorUniforms::TintAndAlpha && name == "u_Alpha")
    {
        const auto* pAlpha = std::get_if<float>(&value);
        if (pAlpha != nullptr)
        {
            SetAlpha(*pAlpha);
            return;
        }
    }
    else if (uniforms == MaterialColorUniforms::BaseColorFactor && name == "u_BaseColorFactor")
    {
        const auto* pColor = std::get_if<math::Vec4>(&value);
        if (pColor != nullptr)
        {
            SetBaseColor({pColor->x, pColor->y, pColor->z, pColor->w});
            return;
        }
    }
    else
    {
        m_uniforms.insert_or_assign(name, std::move(value));
        return;
    }

    std::cerr << "[Material] Unexpected type for standard color uniform: " << name << '\n';
}

Ref<Pipeline> Material::ResolveSurfacePipeline(MaterialSurfaceType surface) const
{
    if (m_pipeline == nullptr)
    {
        return nullptr;
    }

    const PipelineSpecification& sourceSpecification = m_pipeline->GetSpecification();

    const bool transparent = surface == MaterialSurfaceType::Transparent;
    const bool desiredDepthWrite = transparent == false;
    const bool desiredBlend = transparent;

    // Materialが既にPass契約どおりのPipelineを持っている場合は、そのまま利用します。
    if (sourceSpecification.DepthWrite == desiredDepthWrite
        && sourceSpecification.Blend == desiredBlend)
    {
        return m_pipeline;
    }

    auto& cached = m_SurfacePipelines[transparent ? 1 : 0];
    if (cached != nullptr)
    {
        return cached;
    }

    // Surface分類はGraphics API固有stateではありません。
    // PipelineSpecificationを複製してDepthWrite/BlendだけをPass契約へ合わせることで、
    // OpenGLではglDepthMask/glBlend、D3D12/Vulkanでは対応PSO stateへ各Backendが変換できます。
    PipelineSpecification surfaceSpecification = sourceSpecification;
    surfaceSpecification.DepthWrite = desiredDepthWrite;
    surfaceSpecification.Blend = desiredBlend;

    cached = Pipeline::Create(surfaceSpecification);
    return cached;
}

void Material::BindForSurface() const
{
    BindForSurface(GetRHIProperties());
}

void Material::BindForSurface(const RHIMaterialProperties& properties) const
{
    // DepthWrite / BlendはSubmitで確定したSurface分類から選択します。
    BindResources(ResolveSurfacePipeline(properties.SurfaceType), properties);
}

void Material::Bind() const
{
    Bind(GetRHIProperties());
}

void Material::Bind(const RHIMaterialProperties& properties) const
{
    // 即時描画ではMaterial自身のPipeline stateを尊重します。
    BindResources(m_pipeline, properties);
}

void Material::BindResources(const Ref<Pipeline>& pipeline,
    const RHIMaterialProperties& properties) const
{
    if (pipeline == nullptr)
    {
        return;
    }

    RenderCommand::BindPipeline(pipeline);
    for (const auto& [name, binding] : m_textures)
    {
        if (binding.texture != nullptr)
        {
            RenderCommand::BindTexture(name, binding.texture, binding.slot);
        }
    }

    for (const auto& [name, value] : m_uniforms)
    {
        RenderCommand::UploadUniform(name, value);
    }

    const auto& color = properties.Tint;
    switch (GetMaterialColorUniforms())
    {
    case MaterialColorUniforms::TintAndAlpha:
        RenderCommand::UploadUniform("u_Tint", math::Vec3{color[0], color[1], color[2]});
        RenderCommand::UploadUniform("u_Alpha", color[3]);
        break;
    case MaterialColorUniforms::BaseColorFactor:
        RenderCommand::UploadUniform("u_BaseColorFactor",
            math::Vec4{color[0], color[1], color[2], color[3]});
        break;
    case MaterialColorUniforms::Custom:
        break;
    }
}

}
