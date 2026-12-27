// Material.cpp
#include "Raven/Renderer/RenderCommand.h"
#include "Raven/Renderer/Material/Material.h"
#include "Raven/Renderer/Shader/Shader.h"
#include "Raven/Renderer/Texture/Texture.h"
#include "Raven/Assets/TextureAsset.h"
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

constexpr const char* BaseColorTextureName = "u_BaseColorTexture";
constexpr int BaseColorTextureSlot = 0;

bool IsFinite(const math::Vec3& value)
{
    return std::isfinite(value.x) && std::isfinite(value.y) && std::isfinite(value.z);
}

// Camera/Model行列はRendererがDrawごとに設定する値で、任意ShaderのParameterではありません。
bool IsTransformUniform(const std::string& name)
{
    return name == "u_Model" || name == "u_View" || name == "u_Projection";
}

template<class T>
bool ReadUniform(const std::string& name, const UniformValue& value, T& output)
{
    const T* pValue = std::get_if<T>(&value);
    if (pValue == nullptr)
    {
        std::cerr << "[Material] Unexpected type for standard uniform: " << name << '\n';
        return false;
    }
    output = *pValue;
    return true;
}
} // namespace

bool Material::SetTexture(const std::string& name, Ref<Texture> texture, int slot)
{
    if (slot < 0)
    {
        std::cerr << "[Material] Negative texture slot ignored: " << name << '\n';
        return false;
    }
    if (texture != nullptr)
    {
        for (const auto& [boundName, binding] : m_textures)
        {
            if (boundName != name && binding.texture != nullptr && binding.slot == slot)
            {
                std::cerr << "[Material] Texture slot " << slot << " is already used by "
                    << boundName << "; ignored " << name << '\n';
                return false;
            }
        }
    }
    if (GetMaterialColorUniforms() == MaterialColorUniforms::Custom || name != BaseColorTextureName)
    {
        m_HasCustomParameters = true;
    }
    m_textures[name] = TextureBinding{ std::move(texture), slot };
    m_uniforms[name] = slot;
    return true;
}

Ref<Texture> Material::GetBaseColorTexture() const
{
    const auto found = m_textures.find(BaseColorTextureName);
    if (found != m_textures.end() && found->second.texture != nullptr)
    {
        return found->second.texture;
    }
    return m_BaseColorTextureAsset != nullptr ? m_BaseColorTextureAsset->GetTexture() : nullptr;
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

void Material::SetAlphaCutoff(float cutoff)
{
    if (std::isfinite(cutoff) == false || cutoff < 0.0f)
    {
        std::cerr << "[Material] Invalid alpha cutoff ignored.\n";
        return;
    }
    // glTFは1より大きいCutoffも許可します。その場合は全Fragmentを破棄します。
    m_AlphaCutoff = cutoff;
}

void Material::SetDirectionalLight(const DirectionalLightSettings& light)
{
    const math::Vec3& direction = light.Direction;
    const float lengthSquared =
        direction.x * direction.x + direction.y * direction.y + direction.z * direction.z;
    if (IsFinite(direction) == false || std::isfinite(lengthSquared) == false || lengthSquared <= 0.0f ||
        IsFinite(light.Color) == false || std::isfinite(light.Intensity) == false ||
        std::isfinite(light.AmbientIntensity) == false)
    {
        // 長さ0の方向をShaderで正規化するとNaNになるため、直前の有効値を維持します。
        std::cerr << "[Material] Invalid directional light ignored.\n";
        return;
    }
    m_Light = light;
}

MaterialShadingModel Material::GetShadingModel() const
{
    switch (GetMaterialColorUniforms())
    {
    case MaterialColorUniforms::TintAndAlpha:
        return m_HasCustomParameters == true ? MaterialShadingModel::Custom : MaterialShadingModel::Unlit;
    case MaterialColorUniforms::BaseColorFactor:
        return m_HasCustomParameters == true ? MaterialShadingModel::Custom : MaterialShadingModel::DirectionalLit;
    case MaterialColorUniforms::Custom:
    default:
        return MaterialShadingModel::Custom;
    }
}

RHIMaterialProperties Material::GetRHIProperties(
    const std::optional<std::array<float, 4>>& colorOverride) const
{
    auto color = colorOverride.value_or(m_BaseColor);
    if (colorOverride.has_value() && NormalizeColor(color) == false)
    {
        color = m_BaseColor;
    }
    RHIMaterialProperties properties;
    properties.Tint = color;
    properties.Texture = m_RHITexture;
    if (properties.Texture == nullptr)
    {
        // Legacy Textureも実体はRHI Textureです。同じGPU Resourceを共通Draw Itemで使用します。
        const Ref<Texture> texture = GetBaseColorTexture();
        properties.Texture = texture != nullptr ? texture->GetRHITexture() : nullptr;
    }
    properties.SurfaceType = ResolveSurfaceType(color[3]);
    properties.BaseColorAsset = m_BaseColorTextureAsset;
    properties.ShadingModel = GetShadingModel();
    properties.AlphaCutoff = m_AlphaCutoff;
    properties.Light = m_Light;
    properties.HasBaseColorTexture = m_RHITexture != nullptr ||
        m_BaseColorTextureAsset != nullptr || GetBaseColorTexture() != nullptr;
    return properties;
}

MaterialColorUniforms Material::GetMaterialColorUniforms() const
{
    const auto shader = m_pipeline != nullptr ? GetShader() : m_shader;
    if (shader != nullptr)
    {
        return shader->GetMaterialColorUniforms();
    }
    // Explicit BackendではLegacy Shaderを生成しません。種別から同じ名前の対応表を選び、
    // Backendごとに別のAPIで色を設定する必要をなくします。
    switch (m_ShadingModel)
    {
    case MaterialShadingModel::Unlit: return MaterialColorUniforms::TintAndAlpha;
    case MaterialShadingModel::DirectionalLit: return MaterialColorUniforms::BaseColorFactor;
    default: return MaterialColorUniforms::Custom;
    }
}

void Material::SetUniformValue(const std::string& name, UniformValue value)
{
    if (TrySetStandardUniform(name, value) == true)
    {
        return;
    }
    if (IsTransformUniform(name) == false)
    {
        m_HasCustomParameters = true;
    }
    m_uniforms.insert_or_assign(name, std::move(value));
}

bool Material::TrySetStandardUniform(const std::string& name, const UniformValue& value)
{
    const auto uniforms = GetMaterialColorUniforms();
    if (uniforms == MaterialColorUniforms::Custom)
    {
        return false;
    }

    // Texture有無とMasked有効化は正規値から導出します。別々に設定できると両経路の表示がずれます。
    if (name == "u_HasBaseColorTexture" || name == "u_AlphaMaskEnabled")
    {
        std::cerr << "[Material] Derived standard uniform ignored: " << name << '\n';
        return true;
    }
    if (name == "u_AlphaCutoff")
    {
        float cutoff = 0.0f;
        if (ReadUniform(name, value, cutoff) == true)
        {
            SetAlphaCutoff(cutoff);
        }
        return true;
    }

    if (uniforms == MaterialColorUniforms::TintAndAlpha)
    {
        if (name == "u_Tint")
        {
            math::Vec3 tint{};
            if (ReadUniform(name, value, tint) == true)
            {
                SetBaseColor({tint.x, tint.y, tint.z, GetAlpha()});
            }
            return true;
        }
        if (name == "u_Alpha")
        {
            float alpha = 0.0f;
            if (ReadUniform(name, value, alpha) == true)
            {
                SetAlpha(alpha);
            }
            return true;
        }
        return false;
    }

    if (name == "u_BaseColorFactor")
    {
        math::Vec4 color{};
        if (ReadUniform(name, value, color) == true)
        {
            SetBaseColor({color.x, color.y, color.z, color.w});
        }
        return true;
    }

    DirectionalLightSettings light = m_Light;
    bool valid = false;
    if (name == "u_LightDirection")
    {
        valid = ReadUniform(name, value, light.Direction);
    }
    else if (name == "u_LightColor")
    {
        valid = ReadUniform(name, value, light.Color);
    }
    else if (name == "u_LightIntensity")
    {
        valid = ReadUniform(name, value, light.Intensity);
    }
    else if (name == "u_AmbientIntensity")
    {
        valid = ReadUniform(name, value, light.AmbientIntensity);
    }
    else
    {
        return false;
    }
    if (valid == true)
    {
        SetDirectionalLight(light);
    }
    return true;
}

void Material::SetAlphaMaskUniformsFrom(const Material& source)
{
    const RHIMaterialProperties properties = source.GetRHIProperties();
    const Ref<Texture> texture = source.GetBaseColorTexture();
    // 任意Shaderでは切り抜き条件を取得できないため、従来どおりGeometry全体を対象にします。
    const bool masked = properties.SurfaceType == MaterialSurfaceType::Masked &&
        properties.ShadingModel != MaterialShadingModel::Custom;
    SetUniform("u_AlphaMaskEnabled", masked == true ? 1 : 0);
    SetUniform("u_AlphaCutoff", properties.AlphaCutoff);
    SetUniform("u_BaseAlpha", properties.Tint[3]);
    SetUniform("u_HasBaseColorTexture", texture != nullptr ? 1 : 0);
    SetTexture(BaseColorTextureName, texture, BaseColorTextureSlot);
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

    UploadStandardUniforms(properties);
}

void Material::UploadStandardUniforms(const RHIMaterialProperties& properties) const
{
    const auto uniforms = GetMaterialColorUniforms();
    if (uniforms == MaterialColorUniforms::Custom)
    {
        return;
    }

    const auto& color = properties.Tint;
    if (uniforms == MaterialColorUniforms::TintAndAlpha)
    {
        RenderCommand::UploadUniform("u_Tint", math::Vec3{color[0], color[1], color[2]});
        RenderCommand::UploadUniform("u_Alpha", color[3]);
    }
    else
    {
        RenderCommand::UploadUniform("u_BaseColorFactor",
            math::Vec4{color[0], color[1], color[2], color[3]});
        RenderCommand::UploadUniform("u_LightDirection", properties.Light.Direction);
        RenderCommand::UploadUniform("u_LightColor", properties.Light.Color);
        RenderCommand::UploadUniform("u_LightIntensity", properties.Light.Intensity);
        RenderCommand::UploadUniform("u_AmbientIntensity", properties.Light.AmbientIntensity);
    }

    const auto bound = m_textures.find(BaseColorTextureName);
    const bool directlyBound = bound != m_textures.end() && bound->second.texture != nullptr;
    const Ref<Texture> texture = GetBaseColorTexture();
    if (texture != nullptr && directlyBound == false)
    {
        // Assetだけを持つMaterialです。直接指定したTextureはBindResourcesでBind済みです。
        RenderCommand::BindTexture(BaseColorTextureName, texture, BaseColorTextureSlot);
    }
    RenderCommand::UploadUniform("u_HasBaseColorTexture", texture != nullptr ? 1 : 0);
    RenderCommand::UploadUniform("u_AlphaMaskEnabled",
        properties.SurfaceType == MaterialSurfaceType::Masked ? 1 : 0);
    RenderCommand::UploadUniform("u_AlphaCutoff", properties.AlphaCutoff);
}

}
