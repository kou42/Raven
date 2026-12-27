#pragma once

#include <cstddef>
#include <cstdint>
#include <limits>
#include <string>

#include "Raven/Renderer/RHI/RHIResource.h"

namespace Raven
{

// GPU Textureのピクセル形式をRHI共通値として表します。
// Graphics API固有のGLenum / DXGI_FORMAT / VkFormatはBackend実装側で変換します。
enum class RHITextureFormat
{
    None = 0,
    R8,
    RGB8,
    RGBA8,
    R32I,
    // 描画途中の値を保持する1 channelの浮動小数点形式です。off-screen Targetだけで使用します。
    R16F,
    R32F,
    Depth24Stencil8
};

inline bool IsRHIFloatTextureFormat(RHITextureFormat format)
{
    return format == RHITextureFormat::R16F || format == RHITextureFormat::R32F;
}

// CPU画像は密に詰めた行を持ちます。GPU行Pitchへの展開は各Backendが行います。
inline std::size_t GetRHITextureDataSize(RHITextureFormat format,
    std::uint32_t width, std::uint32_t height)
{
    std::size_t bytesPerPixel = 0;
    switch (format)
    {
    case RHITextureFormat::R8: bytesPerPixel = 1; break;
    case RHITextureFormat::RGB8: bytesPerPixel = 3; break;
    case RHITextureFormat::R16F: bytesPerPixel = 2; break;
    case RHITextureFormat::RGBA8:
    case RHITextureFormat::R32I:
    case RHITextureFormat::R32F:
    case RHITextureFormat::Depth24Stencil8: bytesPerPixel = 4; break;
    default: return 0;
    }

    const auto pixelCount = static_cast<std::uint64_t>(width) * height;
    return pixelCount <= (std::numeric_limits<std::size_t>::max)() / bytesPerPixel
        ? static_cast<std::size_t>(pixelCount) * bytesPerPixel : 0;
}

enum class RHITextureColorSpace
{
    Linear,
    SRGB
};

// Textureの利用目的を明示し、Backendが適切な生成方法やstateを選択できるようにします。
enum class RHITextureUsage
{
    None = 0,
    Sampled,
    RenderTarget,
    DepthStencil
};

struct RHITextureSpecification
{
    std::uint32_t Width = 1;
    std::uint32_t Height = 1;
    RHITextureFormat Format = RHITextureFormat::RGBA8;
    RHITextureUsage Usage = RHITextureUsage::Sampled;
    bool GenerateMips = true;
    std::string DebugName;
    RHITextureColorSpace ColorSpace = RHITextureColorSpace::Linear;
};

inline bool SupportsBaseLevelRGBA8SampledTexture(const RHITextureSpecification& specification)
{
    return specification.Format == RHITextureFormat::RGBA8 &&
        specification.Usage == RHITextureUsage::Sampled &&
        specification.ColorSpace == RHITextureColorSpace::Linear &&
        specification.GenerateMips == false &&
        GetRHITextureDataSize(specification.Format, specification.Width, specification.Height) != 0;
}

// TextureのGPU Resource本体をGraphics APIから分離するためのRHI境界です。
// 現段階では2D Texture全体の更新を対象とし、Samplerや部分更新は後続実装で追加します。
class RHITexture : public RHIResource
{
public:
    ~RHITexture() override = default;

    virtual void SetData(const void* data, std::size_t dataSize) = 0;
    // 明示診断経路です。既存のvoid SetData呼び出しは維持します。
    virtual bool TrySetData(const void* data, std::size_t dataSize)
    {
        (void)data;
        (void)dataSize;
        return false;
    }
    virtual const RHITextureSpecification& GetSpecification() const = 0;
};

struct RHITextureCacheSlot
{
    std::shared_ptr<RHITexture> Texture;
};

} // namespace Raven
