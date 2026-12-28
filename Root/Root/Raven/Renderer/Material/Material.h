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
class Texture;

class Material {

public:

    // 描画Stateを指定しないMaterialです。描画側の既定Stateを使います。
    Material() = default;

    explicit Material(Ref<Pipeline> pipeline) {
        m_pipeline = std::move(pipeline);
    }

    void SetPipeline(Ref<Pipeline> pipeline);
    const Ref<Pipeline>& GetPipeline() const;

    void SetSurfaceType(MaterialSurfaceType surfaceType);
    MaterialSurfaceType GetSurfaceType() const;

    // 負slotと、別名のTextureが使用中のslotは設定せずfalseを返します。
    bool SetTexture(const std::string& name, Ref<Texture> texture, int slot);

    void SetBaseColorTextureAsset(Ref<TextureAsset> asset)
    {
        m_BaseColorTextureAsset = std::move(asset);
    }
    // 生成済みのBase Color Textureです。直接指定を優先し、なければAssetが保持するTextureを返します。
    // どちらもない場合はnullptrです。AssetのPixelからの生成は、描画準備がDeviceごとに行います。
    Ref<Texture> GetBaseColorTexture() const;

    // 描画に使う標準Shaderの種別です。Customは描画に対応するShaderがなく、Sceneの準備で失敗します。
    void SetShadingModel(MaterialShadingModel shadingModel) { m_ShadingModel = shadingModel; }
    MaterialShadingModel GetShadingModel() const;
    // MaskedだけがCutoffを参照します。非有限・負値は無視して直前の有効値を維持します。
    void SetAlphaCutoff(float cutoff);
    float GetAlphaCutoff() const { return m_AlphaCutoff; }
    // 非有限値と長さ0の方向は無視して直前の有効値を維持します。
    void SetDirectionalLight(const DirectionalLightSettings& light);
    const DirectionalLightSettings& GetDirectionalLight() const { return m_Light; }

    void SetBaseColor(const std::array<float, 4>& color);
    const std::array<float, 4>& GetBaseColor() const { return m_BaseColor; }
    void SetAlpha(float alpha);
    float GetAlpha() const { return m_BaseColor[3]; }

    RHIMaterialProperties GetRHIProperties(
        const std::optional<std::array<float, 4>>& colorOverride = std::nullopt) const;

    template<class T>
    void SetUniform(const std::string& name, const T& value)
    {
        SetUniformValue(name, value);
    }

private:
    void SetUniformValue(const std::string& name, const UniformValue& value);
    // 標準Shaderの正規値へ写す名前ならtrueを返します。型不一致も診断済みとしてtrueです。
    bool TrySetStandardUniform(const std::string& name, const UniformValue& value);
    MaterialSurfaceType ResolveSurfaceType(float alpha) const;

    struct TextureBinding {
        //std::shared_ptr<Texture2D> texture;
        Ref<Texture> texture;
        int slot = 0;
    };

private:
    Ref<Pipeline> m_pipeline;
    std::unordered_map<std::string, TextureBinding> m_textures;
    Ref<TextureAsset> m_BaseColorTextureAsset;
    std::array<float, 4> m_BaseColor = {1.0f, 1.0f, 1.0f, 1.0f};

    MaterialShadingModel m_ShadingModel = MaterialShadingModel::Unlit;
    float m_AlphaCutoff = 0.5f;
    DirectionalLightSettings m_Light;
    // 標準Shaderの対応表にないUniform/Textureを受け取った場合、標準Shaderでは表せないMaterialとして扱います。
    bool m_HasCustomParameters = false;

    MaterialSurfaceType m_SurfaceType = MaterialSurfaceType::Opaque;
    bool m_SurfaceTypeExplicit = false;
};

}
