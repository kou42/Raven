// Material.h
#pragma once
#include <array>
#include <memory>
#include <string>
#include <optional>
#include <unordered_map>
#include <utility>
#include <variant>

#include "Raven/Renderer/RHI/RHIMaterialProperties.h"

#include "Raven/Renderer/Shader/ShaderTypes.h"
#include "Raven/Math/Math.h"
#include "Raven/Math/MathVector.h"
#include "Raven/Math/MathMatrix.h"

namespace Raven {

class Pipeline;
class Shader;
class Texture;

class Material {

public:

    // Explicit RHIのRenderer QueueではMaterial値だけをSnapshot化するため、
    // Legacy Pipelineを生成しないMaterialを明示的に構築できます。
    Material() = default;

    explicit Material(Ref<Pipeline> pipeline) {
        m_pipeline = std::move(pipeline);
    }
    explicit Material(Ref<Shader> shader) {
        m_shader = std::move(shader);
    }

    void SetPipeline(Ref<Pipeline> pipeline);
    const Ref<Pipeline>& GetPipeline() const;
    bool HasLegacyPipeline() const { return m_pipeline != nullptr; }

    void SetSurfaceType(MaterialSurfaceType surfaceType);
    MaterialSurfaceType GetSurfaceType() const;

    void SetTexture(const std::string& name, Ref<Texture> texture, int slot);

    // Explicit API向けの最小Materialデータ。Legacy Texture Bindとは独立して保持します。
    // Texture未設定時はScene側の既定Textureを使用します。
    void SetRHITexture(Ref<RHITexture> texture) { m_RHITexture = std::move(texture); }
    const Ref<RHITexture>& GetRHITexture() const { return m_RHITexture; }
    void SetBaseColorTextureAsset(Ref<TextureAsset> asset)
    {
        m_BaseColorTextureAsset = std::move(asset);
    }
    void SetBaseColor(const std::array<float, 4>& color);
    const std::array<float, 4>& GetBaseColor() const { return m_BaseColor; }
    void SetAlpha(float alpha);
    float GetAlpha() const { return m_BaseColor[3]; }

    void SetRHITint(const std::array<float, 4>& tint) { SetBaseColor(tint); }
    const std::array<float, 4>& GetRHITint() const { return GetBaseColor(); }
    RHIMaterialProperties GetRHIProperties(
        const std::optional<std::array<float, 4>>& colorOverride = std::nullopt) const;

    void SetShader(Ref<Shader> shader);
    Ref<Shader> GetShader() const;

    // RHI移行後の標準Bind経路です。MaterialはGraphics API objectを受け取らず、
    // RenderCommandを通して現在のRHICommandListへPipeline / Texture / Uniformを設定します。
    void Bind() const;

    // 通常SceneのRender Passから利用するBindです。
    // MaterialSurfaceTypeに応じてAPI非依存のPipelineSpecificationを派生させるため、
    // OpenGL固有のDepthMask切り替えを上位Rendererへ漏らしません。
    void BindForSurface() const;
    void BindForSurface(const RHIMaterialProperties& properties) const;
    void Bind(const RHIMaterialProperties& properties) const;

    template<class T>
    void SetUniform(const std::string& name, const T& value)
    {
        SetUniformValue(name, value);
    }

private:
    void SetUniformValue(const std::string& name, UniformValue value);
    Ref<Pipeline> ResolveSurfacePipeline(MaterialSurfaceType surface) const;
    MaterialSurfaceType ResolveSurfaceType(float alpha) const;
    MaterialColorUniforms GetMaterialColorUniforms() const;
    void BindResources(const Ref<Pipeline>& pipeline, const RHIMaterialProperties& properties) const;

    struct TextureBinding {
        //std::shared_ptr<Texture2D> texture;
        Ref<Texture> texture;
        int slot = 0;
    };

private:
    Ref<Pipeline> m_pipeline;
    Ref<Shader> m_shader;
    std::unordered_map<std::string, TextureBinding> m_textures;
    std::unordered_map<std::string, UniformValue> m_uniforms;
    // 色はLegacyの組み込みShaderとExplicit RHIで共有します。
    Ref<RHITexture> m_RHITexture;
    Ref<TextureAsset> m_BaseColorTextureAsset;
    std::array<float, 4> m_BaseColor = {1.0f, 1.0f, 1.0f, 1.0f};

    MaterialSurfaceType m_SurfaceType = MaterialSurfaceType::Opaque;
    bool m_SurfaceTypeExplicit = false;

    // Explicit API(D3D12/Vulkan)でも同じ設計を使えるよう、Surfaceごとの差分は
    // PipelineSpecificationから派生Pipelineとしてキャッシュします。
    mutable std::array<Ref<Pipeline>, 2> m_SurfacePipelines;
};

}
