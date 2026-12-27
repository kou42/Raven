#pragma once

#include <algorithm>
#include <array>
#include <cstdint>
#include <string>
#include <vector>

#include "Raven/Renderer/Buffer/BufferLayout.h"
#include "Raven/Renderer/Pipeline/Pipeline.h"
#include "Raven/Renderer/RHI/RHITypes.h"

namespace Raven
{

// Shaderのバイナリ形式はBackendごとに異なるため、同一バイト列を
// VulkanとDirectX12の両方へ渡せるものとして扱わない。
enum class RHIShaderBinaryFormat
{
    None = 0,
    SPIRV,
    DXIL,
    GLSL
};

inline RHIShaderBinaryFormat GetRHIShaderFormat(RHIBackend backend)
{
    switch (backend)
    {
    case RHIBackend::OpenGL: return RHIShaderBinaryFormat::GLSL;
    case RHIBackend::DirectX12: return RHIShaderBinaryFormat::DXIL;
    case RHIBackend::Vulkan: return RHIShaderBinaryFormat::SPIRV;
    default: return RHIShaderBinaryFormat::None;
    }
}

struct RHIShaderBinary
{
    RHIShaderBinaryFormat Format = RHIShaderBinaryFormat::None;
    std::vector<uint8_t> Code;
    std::string EntryPoint = "main";
    // Assetは論理Pathと読込世代を持ちます。直接指定されたShaderもbyte列で識別します。
    std::string AssetPath;
    uint64_t Revision = 0;

    bool operator==(const RHIShaderBinary&) const = default;
    bool IsValidFor(RHIBackend backend) const
    {
        return Format != RHIShaderBinaryFormat::None && Format == GetRHIShaderFormat(backend) &&
            Code.empty() == false && EntryPoint.empty() == false &&
            (Format != RHIShaderBinaryFormat::GLSL ||
                (EntryPoint == "main" && std::find(Code.begin(), Code.end(), uint8_t{0}) == Code.end()));
    }
};

// VertexBufferのBufferLayoutとは独立した、Pipeline作成時に固定する入力宣言。
// LocationはShaderの入力位置、BindingはVertexBufferのスロットを表す。
struct RHIVertexAttribute
{
    uint32_t Location = 0;
    uint32_t Binding = 0;
    ShaderDataType Type = ShaderDataType::None;
    uint32_t Offset = 0;

    bool operator==(const RHIVertexAttribute&) const = default;
};

struct RHIVertexBinding
{
    uint32_t Binding = 0;
    uint32_t Stride = 0;

    bool operator==(const RHIVertexBinding&) const = default;
};

enum class RHIColorFormat
{
    None = 0,
    RGBA8Unorm,
    BGRA8Unorm,
    RGBA8Srgb,
    BGRA8Srgb,
    // Entity Picking用の符号付き整数Attachmentです。通常ColorやUI Textureには使用しません。
    R32Sint,
    // 描画途中の値を保持するoff-screen Target用です。RHITextureFormatのR16F/R32Fに対応します。
    R16Float,
    R32Float
};

inline bool IsRHIFloatColorFormat(RHIColorFormat format)
{
    return format == RHIColorFormat::R16Float || format == RHIColorFormat::R32Float;
}

enum class RHIDepthFormat
{
    None = 0,
    D24UnormS8Uint,
    D32Float
};

// 現在のScene Render Targetと互換なPipeline Attachment情報です。
// native FormatはBackend内で変換し、Rendererへ公開しません。
struct RHIGraphicsPipelineTarget
{
    RHIColorFormat ColorFormat = RHIColorFormat::None;
    RHIDepthFormat DepthFormat = RHIDepthFormat::None;
    uint32_t SampleCount = 1;

    bool operator==(const RHIGraphicsPipelineTarget&) const = default;
    bool IsValid() const
    {
        const bool colorValid = ColorFormat == RHIColorFormat::RGBA8Unorm ||
            ColorFormat == RHIColorFormat::BGRA8Unorm || ColorFormat == RHIColorFormat::RGBA8Srgb ||
            ColorFormat == RHIColorFormat::BGRA8Srgb || ColorFormat == RHIColorFormat::R32Sint ||
            IsRHIFloatColorFormat(ColorFormat) == true;
        const bool depthValid = DepthFormat == RHIDepthFormat::None ||
            DepthFormat == RHIDepthFormat::D24UnormS8Uint || DepthFormat == RHIDepthFormat::D32Float;
        return colorValid && depthValid && SampleCount > 0;
    }
};

// Blendが有効な場合の合成方法です。Additiveは全channelをSource + Destinationで加算します。
enum class RHIBlendMode
{
    Alpha = 0,
    Additive
};

// RGBは従来どおりSrcAlpha合成。Alpha出力の既存Backend差だけを明示します。
// SourceOver: As + Ad*(1-As)、SourceAlphaWeighted: As*As + Ad*(1-As)。
// UIのOpenGL互換では後者、既存Scene Pipelineの既定値は前者です。
enum class RHIAlphaBlendMode
{
    SourceOver = 0,
    SourceAlphaWeighted
};

// 既存Backendが固定で実装しているBinding契約です。任意のDescriptor Layoutは後続RUで扱います。
enum class RHIGraphicsBindingLayout
{
    SceneTextureAndConstants,
    OpenGLNamedUniforms,
    // SceneTextureAndConstantsへRHISceneMaterialConstantsを加えたDX12/Vulkan用の契約です。
    SceneMaterialConstants,
    // 画面単位の処理用です。Texture 2枚とRHIScreenPassConstantsだけを、全Backendが同じ形で受け取ります。
    ScreenPass
};

// ScreenPass契約でVertex/Fragmentの両方から読む定数です。Shader側はvec4[5]として宣言します。
// VulkanのPush Constant、DX12のRoot Constantへそのまま記録できる大きさに限ります。
using RHIScreenPassConstants = std::array<float, 20>;

inline RHIGraphicsBindingLayout GetRHIGraphicsBindingLayout(RHIBackend backend)
{
    return backend == RHIBackend::OpenGL ? RHIGraphicsBindingLayout::OpenGLNamedUniforms :
        RHIGraphicsBindingLayout::SceneTextureAndConstants;
}

// Directional Lit/Maskedの標準Materialを描画するPipelineのBinding契約です。
// OpenGLは名前付きUniformで同じ値を受け取るため、契約を分けません。
inline RHIGraphicsBindingLayout GetRHIMaterialBindingLayout(RHIBackend backend)
{
    return backend == RHIBackend::OpenGL ? RHIGraphicsBindingLayout::OpenGLNamedUniforms :
        RHIGraphicsBindingLayout::SceneMaterialConstants;
}

// Sceneの描画先とShader入力を含むGraphics Pipelineの共通作成情報。
// ColorFormatは実際のScene RenderTargetと一致させる必要がある。
// VulkanのRenderPass互換性やDX12のRoot Signature等のnative詳細は
// Backend実装側で解決し、この構造体へnative handleを持ち込まない。
struct RHIGraphicsPipelineSpecification
{
    RHIShaderBinary VertexShader;
    RHIShaderBinary FragmentShader;

    std::vector<RHIVertexBinding> VertexBindings;
    std::vector<RHIVertexAttribute> VertexAttributes;

    PrimitiveTopology Topology = PrimitiveTopology::Triangles;
    CullMode Cull = CullMode::Back;
    FrontFace FrontFaceMode = FrontFace::CounterClockwise;

    DepthCompareOperator DepthCompare = DepthCompareOperator::Less;
    bool DepthTest = false;
    bool DepthWrite = false;
    bool Blend = false;
    RHIAlphaBlendMode AlphaBlend = RHIAlphaBlendMode::SourceOver;
    RHIBlendMode BlendMode = RHIBlendMode::Alpha;

    RHIColorFormat ColorFormat = RHIColorFormat::None;
    RHIDepthFormat DepthFormat = RHIDepthFormat::None;
    uint32_t SampleCount = 1;

    std::string DebugName = "Unnamed RHI Graphics Pipeline";
    RHIGraphicsBindingLayout BindingLayout = RHIGraphicsBindingLayout::SceneTextureAndConstants;

    RHIGraphicsPipelineTarget GetTarget() const { return {ColorFormat, DepthFormat, SampleCount}; }
    bool HasSamePipelineKey(const RHIGraphicsPipelineSpecification& other) const;

    // native API呼び出し前に共通の入力不備を検出します。
    // Format/RenderPass/Root SignatureなどBackend固有の互換性は別途確認が必要です。
    bool IsValidForBackend(RHIBackend backend) const
    {
        if ((AlphaBlend != RHIAlphaBlendMode::SourceOver && AlphaBlend != RHIAlphaBlendMode::SourceAlphaWeighted) ||
            (BlendMode != RHIBlendMode::Alpha && BlendMode != RHIBlendMode::Additive))
        {
            return false;
        }
        if (VertexShader.IsValidFor(backend) == false ||
            FragmentShader.IsValidFor(backend) == false ||
            (BindingLayout != GetRHIGraphicsBindingLayout(backend) &&
                BindingLayout != GetRHIMaterialBindingLayout(backend) &&
                BindingLayout != RHIGraphicsBindingLayout::ScreenPass) ||
            // 途中の値を持つTargetへ、Scene用の契約で描画しません。
            (IsRHIFloatColorFormat(ColorFormat) == true &&
                BindingLayout != RHIGraphicsBindingLayout::ScreenPass) ||
            GetTarget().IsValid() == false ||
            (Topology != PrimitiveTopology::Triangles && Topology != PrimitiveTopology::Lines) ||
            (Cull != CullMode::None && Cull != CullMode::Back && Cull != CullMode::Front) ||
            (FrontFaceMode != FrontFace::Clockwise && FrontFaceMode != FrontFace::CounterClockwise) ||
            DepthCompare < DepthCompareOperator::Never || DepthCompare > DepthCompareOperator::Always ||
            (ColorFormat == RHIColorFormat::R32Sint && Blend == true) ||
            (DepthTest == true && DepthFormat == RHIDepthFormat::None) ||
            (DepthWrite == true && DepthFormat == RHIDepthFormat::None))
        {
            return false;
        }

        for (std::size_t index = 0; index < VertexBindings.size(); ++index)
        {
            if (VertexBindings[index].Stride == 0)
            {
                return false;
            }
            for (std::size_t previous = 0; previous < index; ++previous)
            {
                if (VertexBindings[previous].Binding == VertexBindings[index].Binding)
                {
                    return false;
                }
            }
        }

        for (std::size_t index = 0; index < VertexAttributes.size(); ++index)
        {
            const RHIVertexAttribute& attribute = VertexAttributes[index];
            const uint32_t size = ShaderDataTypeSize(attribute.Type);
            bool bindingFound = false;
            for (const RHIVertexBinding& binding : VertexBindings)
            {
                if (binding.Binding == attribute.Binding)
                {
                    bindingFound = true;
                    if (size == 0 || attribute.Offset > binding.Stride ||
                        size > binding.Stride - attribute.Offset)
                    {
                        return false;
                    }
                    break;
                }
            }
            if (bindingFound == false)
            {
                return false;
            }
            for (std::size_t previous = 0; previous < index; ++previous)
            {
                if (VertexAttributes[previous].Location == attribute.Location)
                {
                    return false;
                }
            }
        }
        return true;
    }
};

} // namespace Raven
