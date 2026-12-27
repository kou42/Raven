#pragma once

#include "Raven/Core/Base.h"
#include "Raven/Math/MathVector.h"
#include "Raven/Renderer/RHI/RHITexture.h"

#include <array>
#include <cstddef>

namespace Raven
{

class TextureAsset;

// API非依存のSurface分類。MaskedはOpaqueと同じDepth/Blendを使い、Shaderのalpha cutoffで切り抜きます。
enum class MaterialSurfaceType
{
    Opaque = 0,
    Masked,
    Transparent
};

// 標準Shaderの種別です。Customは共通Binding契約へ写せないため、Explicit RHIでは明示的に拒否します。
enum class MaterialShadingModel
{
    Unlit = 0,
    DirectionalLit,
    Custom
};

// ============================================================================
// DirectionalLightSettings
// ============================================================================
// 最初のTerrain/Static Scene描画で使用する最小Directional Light設定です。
// Directionは「光がWorld Space内を進む方向」と定義し、Shader側でSurface->Light方向へ反転します。
struct DirectionalLightSettings
{
    math::Vec3 Direction{ -0.35f, -1.0f, -0.25f };
    math::Vec3 Color{ 1.0f, 0.96f, 0.90f };
    float Intensity = 0.85f;
    float AmbientIntensity = 0.20f;
};

// Submit時点で確定する描画用Material Snapshotです。正本はMaterialが保持します。
// TextureはBase Color用途です。未指定時の白Texture選択は描画側が担当します。
struct RHIMaterialProperties
{
    std::array<float, 4> Tint = {1.0f, 1.0f, 1.0f, 1.0f};
    Ref<RHITexture> Texture;
    MaterialSurfaceType SurfaceType = MaterialSurfaceType::Opaque;
    Ref<TextureAsset> BaseColorAsset;
    MaterialShadingModel ShadingModel = MaterialShadingModel::Unlit;
    float AlphaCutoff = 0.5f;
    DirectionalLightSettings Light;
    // 未設定とResource解決失敗を区別します。trueで解決できない場合は白Textureへ置換しません。
    bool HasBaseColorTexture = false;

    // Tint/Textureだけの標準Unlitでは表せない値(Cutoff、光源、Normal変換)を必要とするかを返します。
    bool RequiresMaterialConstants() const
    {
        return ShadingModel == MaterialShadingModel::DirectionalLit ||
            SurfaceType == MaterialSurfaceType::Masked;
    }
};

// SceneMaterial Shaderの定数Blockです。HLSL/GLSLの宣言と並びを一致させます(float4 x 6)。
// NormalTransformはWorld Normal行列のrow 0..2で、各rowの4要素目は未使用です。
struct RHISceneMaterialConstants
{
    static constexpr std::size_t NormalTransformFloatCount = 12;

    std::array<float, NormalTransformFloatCount> NormalTransform{};
    std::array<float, 4> LightDirectionIntensity{};
    std::array<float, 4> LightColorAmbient{};
    // x = alpha cutoff(Masked以外は0)、y = Directional Lit有効、z = Base Color Alpha、w = 未使用。
    // PickingはTint領域をEntity IDへ使うため、切り抜き用のAlphaをこのBlockにも保持します。
    std::array<float, 4> Parameters{};
};
static_assert(sizeof(RHISceneMaterialConstants) == sizeof(float) * 24);

// NormalTransform以外を設定します。NormalTransformはDraw単位の値としてCommandListが設定します。
RHISceneMaterialConstants BuildRHISceneMaterialConstants(const RHIMaterialProperties& material);

} // namespace Raven
