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

    // 負slotと、別名のTextureが使用中のslotは設定せずfalseを返します。
    bool SetTexture(const std::string& name, Ref<Texture> texture, int slot);

    // Explicit API向けの最小Materialデータ。Legacy Texture Bindとは独立して保持します。
    // Texture未設定時はScene側の既定Textureを使用します。
    void SetRHITexture(Ref<RHITexture> texture) { m_RHITexture = std::move(texture); }
    const Ref<RHITexture>& GetRHITexture() const { return m_RHITexture; }
    void SetBaseColorTextureAsset(Ref<TextureAsset> asset)
    {
        m_BaseColorTextureAsset = std::move(asset);
    }
    // Legacy描画で使うBase Color Textureです。直接指定を優先し、なければAssetから解決します。
    Ref<Texture> GetBaseColorTexture() const;

    // Shaderを持たないMaterialの標準Shader種別です。標準Shader設定後はShader側の契約を優先します。
    void SetShadingModel(MaterialShadingModel shadingModel) { m_ShadingModel = shadingModel; }
    MaterialShadingModel GetShadingModel() const;
    // MaskedだけがCutoffを参照します。非有限・負値は無視して直前の有効値を維持します。
    void SetAlphaCutoff(float cutoff);
    float GetAlphaCutoff() const { return m_AlphaCutoff; }
    // 非有限値と長さ0の方向は無視して直前の有効値を維持します。
    void SetDirectionalLight(const DirectionalLightSettings& light);
    const DirectionalLightSettings& GetDirectionalLight() const { return m_Light; }

    // Editor専用Shader(Picking/Outline)へ、描画対象Materialの切り抜き条件だけを写します。
    void SetAlphaMaskUniformsFrom(const Material& source);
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
    // 標準Shaderの正規値へ写す名前ならtrueを返します。型不一致も診断済みとしてtrueです。
    bool TrySetStandardUniform(const std::string& name, const UniformValue& value);
    void UploadStandardUniforms(const RHIMaterialProperties& properties) const;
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

    MaterialShadingModel m_ShadingModel = MaterialShadingModel::Unlit;
    float m_AlphaCutoff = 0.5f;
    DirectionalLightSettings m_Light;
    // 標準Shaderの対応表にないUniform/Textureを受け取った場合、任意Shader用Materialとして扱います。
    bool m_HasCustomParameters = false;

    MaterialSurfaceType m_SurfaceType = MaterialSurfaceType::Opaque;
    bool m_SurfaceTypeExplicit = false;

    // Explicit API(D3D12/Vulkan)でも同じ設計を使えるよう、Surfaceごとの差分は
    // PipelineSpecificationから派生Pipelineとしてキャッシュします。
    mutable std::array<Ref<Pipeline>, 2> m_SurfacePipelines;
};

}
