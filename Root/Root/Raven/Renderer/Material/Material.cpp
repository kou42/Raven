// Material.cpp
#include "Raven/Renderer/Material/Material.h"
#include "Raven/Renderer/Texture/Texture.h"
#include "Raven/Assets/TextureAsset.h"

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

bool IsFinite(const math::Vec3& value)
{
    return std::isfinite(value.x) && std::isfinite(value.y) && std::isfinite(value.z);
}

// Camera/Model行列はRendererがDrawごとに設定する値で、標準Shaderの対応表にないParameterとは区別します。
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
    if (m_ShadingModel == MaterialShadingModel::Custom || name != BaseColorTextureName)
    {
        m_HasCustomParameters = true;
    }
    m_textures[name] = TextureBinding{ std::move(texture), slot };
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

void Material::SetPipeline(Ref<Pipeline> pipeline)
{
    m_pipeline = std::move(pipeline);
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
    return m_HasCustomParameters == true ? MaterialShadingModel::Custom : m_ShadingModel;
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
    const Ref<Texture> texture = GetBaseColorTexture();
    properties.Texture = texture != nullptr ? texture->GetRHITexture() : nullptr;
    properties.SurfaceType = ResolveSurfaceType(color[3]);
    properties.BaseColorAsset = m_BaseColorTextureAsset;
    properties.ShadingModel = GetShadingModel();
    properties.AlphaCutoff = m_AlphaCutoff;
    properties.Light = m_Light;
    properties.HasBaseColorTexture = m_BaseColorTextureAsset != nullptr || texture != nullptr;
    return properties;
}

void Material::SetUniformValue(const std::string& name, const UniformValue& value)
{
    if (TrySetStandardUniform(name, value) == true)
    {
        return;
    }
    if (IsTransformUniform(name) == false)
    {
        m_HasCustomParameters = true;
    }
}

bool Material::TrySetStandardUniform(const std::string& name, const UniformValue& value)
{
    if (m_ShadingModel == MaterialShadingModel::Custom)
    {
        return false;
    }

    // Texture有無とMasked有効化は正規値から導出します。別々に設定できると表示がずれます。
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

    if (m_ShadingModel == MaterialShadingModel::Unlit)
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

}
