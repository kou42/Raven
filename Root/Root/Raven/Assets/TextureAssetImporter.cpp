#define STB_IMAGE_IMPLEMENTATION
#include "stb_image.h"

#include "Raven/Assets/TextureAssetImporter.h"

#include "Raven/Assets/TextureAsset.h"
#include "Raven/Renderer/Texture/Texture.h"
#include "Raven/Renderer/RHI/RHITypes.h"

#include <algorithm>
#include <cctype>
#include <filesystem>
#include <iostream>
#include <limits>
#include <cstring>
#include <utility>

namespace Raven
{

namespace
{

std::string NormalizeExtension(const std::string& extension)
{
    std::string normalized = extension;
    std::transform(normalized.begin(), normalized.end(), normalized.begin(), [](unsigned char value)
    {
        return static_cast<char>(std::tolower(value));
    });

    if (normalized.empty() == false && normalized.front() != '.')
    {
        normalized.insert(normalized.begin(), '.');
    }

    return normalized;
}

TextureFormat TextureFormatFromChannels(int channels)
{
    switch (channels)
    {
    case 1:
        return TextureFormat::R8;
    case 3:
        return TextureFormat::RGB8;
    case 4:
        return TextureFormat::RGBA8;
    default:
        return TextureFormat::None;
    }
}

Ref<Texture> CreateRuntimeTextureFromDecodedPixels(
    const unsigned char* data,
    int width,
    int height,
    int channels,
    const std::string& sourceIdentifier)
{
    if (data == nullptr)
    {
        return nullptr;
    }

    // stb_imageの戻り値をそのままunsignedへ変換すると異常値を巨大Textureとして扱う可能性があるため、
    // Runtime Specificationへ移す前に正の画像サイズであることを保証します。
    if (width <= 0 || height <= 0)
    {
        std::cerr << "Texture source decode failed. Invalid image size: "
                  << width << "x" << height << " source: " << sourceIdentifier << std::endl;
        return nullptr;
    }

    const TextureFormat format = TextureFormatFromChannels(channels);
    if (format == TextureFormat::None)
    {
        std::cerr << "Texture source decode failed. Unsupported channel count: "
                  << channels << " source: " << sourceIdentifier << std::endl;
        return nullptr;
    }

    TextureSpecification specification;
    specification.Width = static_cast<std::uint32_t>(width);
    specification.Height = static_cast<std::uint32_t>(height);
    specification.Format = format;
    specification.Usage = TextureUsage::Sampled;
    specification.GenerateMips = true;

    const std::size_t dataSize = GetRHITextureDataSize(specification.Format, specification.Width, specification.Height);
    if (dataSize == 0u)
    {
        std::cerr << "Texture runtime data size calculation failed. source: "
                  << sourceIdentifier << std::endl;
        return nullptr;
    }

    // RendererにはSource pathやPNG/JPEG等の形式を渡さず、decode済みpixelと共通Specificationだけを渡します。
    return Texture::Create(specification, data, dataSize);
}

TextureAssetPixelData CreateAssetPixelData(
    const unsigned char* data,
    int width,
    int height,
    int channels)
{
    TextureAssetPixelData result{};
    if (data == nullptr || width <= 0 || height <= 0)
    {
        return result;
    }

    result.Width = static_cast<uint32_t>(width);
    result.Height = static_cast<uint32_t>(height);
    result.Format = TextureFormatFromChannels(channels);
    result.GenerateMips = true;
    result.AllowBaseLevelFallback = true;

    TextureSpecification specification{};
    specification.Width = result.Width;
    specification.Height = result.Height;
    specification.Format = result.Format;
    const std::size_t dataSize = GetRHITextureDataSize(specification.Format, specification.Width, specification.Height);
    if (dataSize == 0u)
    {
        return {};
    }

    result.Pixels.resize(dataSize);
    std::memcpy(result.Pixels.data(), data, dataSize);
    return result;
}

} // namespace

Ref<Texture> TextureAssetImporter::ImportTexture(const std::string& sourcePath)
{
    if (sourcePath.empty())
    {
        std::cerr << "TextureAssetImporter::ImportTexture failed. Source path is empty." << std::endl;
        return nullptr;
    }

    const std::string extension = std::filesystem::path(sourcePath).extension().string();
    if (SupportsExtension(extension) == false)
    {
        std::cerr << "TextureAssetImporter::ImportTexture failed. Unsupported source format: "
                  << extension << " path: " << sourcePath << std::endl;
        return nullptr;
    }

    // ImporterはOpenGL等のRenderer API都合でSource画像を上下反転しません。
    // decode結果のrow順をそのままRuntime Textureへ渡し、UV原点・座標系の差は
    // UI / Meshなど各RuntimeデータのUV規約とRenderer backendの境界で扱います。
    // これにより同じSource Assetから生成される内容がRenderer APIによって変化することを防ぎます。
    int width = 0;
    int height = 0;
    int channels = 0;
    unsigned char* data = stbi_load(sourcePath.c_str(), &width, &height, &channels, 0);
    if (data == nullptr)
    {
        std::cerr << "Texture source decode failed: " << sourcePath << std::endl;
        return nullptr;
    }

    Ref<Texture> texture = CreateRuntimeTextureFromDecodedPixels(
        data,
        width,
        height,
        channels,
        sourcePath);

    stbi_image_free(data);
    return texture;
}

Ref<Texture> TextureAssetImporter::ImportTextureMemory(
    const void* encodedData,
    std::size_t encodedSize,
    const std::string& sourceIdentifier)
{
    if (encodedData == nullptr || encodedSize == 0u)
    {
        std::cerr << "TextureAssetImporter::ImportTextureMemory failed. Encoded image is empty. source: "
                  << sourceIdentifier << std::endl;
        return nullptr;
    }

    // stb_imageのMemory APIはbyte長をintで受け取ります。
    // size_tを無条件castすると2GB超Sourceで切り詰めが起きるため、境界で明示的に拒否します。
    if (encodedSize > static_cast<std::size_t>((std::numeric_limits<int>::max)()))
    {
        std::cerr << "TextureAssetImporter::ImportTextureMemory failed. Encoded image is too large. source: "
                  << sourceIdentifier << std::endl;
        return nullptr;
    }

    int width = 0;
    int height = 0;
    int channels = 0;
    const stbi_uc* bytes = static_cast<const stbi_uc*>(encodedData);
    unsigned char* data = stbi_load_from_memory(
        bytes,
        static_cast<int>(encodedSize),
        &width,
        &height,
        &channels,
        0);

    if (data == nullptr)
    {
        std::cerr << "Texture memory decode failed. source: " << sourceIdentifier << std::endl;
        return nullptr;
    }

    Ref<Texture> texture = CreateRuntimeTextureFromDecodedPixels(
        data,
        width,
        height,
        channels,
        sourceIdentifier);

    stbi_image_free(data);
    return texture;
}

TextureAssetPixelData TextureAssetImporter::DecodePixelData(const std::string& sourcePath)
{
    TextureAssetPixelData result{};
    if (sourcePath.empty() == true)
    {
        return result;
    }

    const std::string extension = std::filesystem::path(sourcePath).extension().string();
    if (SupportsExtension(extension) == false)
    {
        return result;
    }

    int width = 0;
    int height = 0;
    int channels = 0;
    unsigned char* data = stbi_load(sourcePath.c_str(), &width, &height, &channels, 0);
    if (data == nullptr)
    {
        return result;
    }

    result = CreateAssetPixelData(data, width, height, channels);
    stbi_image_free(data);
    return result;
}

Ref<TextureAsset> TextureAssetImporter::Import(const std::string& sourcePath,
    TextureAssetDecodeFormat format)
{
    int width = 0;
    int height = 0;
    int channels = 0;
    const int requestedChannels = format == TextureAssetDecodeFormat::RGBA8 ? STBI_rgb_alpha : 0;
    unsigned char* data = stbi_load(sourcePath.c_str(), &width, &height, &channels, requestedChannels);
    if (data == nullptr)
    {
        std::cerr << "TextureAssetImporter::Import failed. Source decode failed: "
                  << sourcePath << std::endl;
        return nullptr;
    }

    auto pixels = CreateAssetPixelData(data, width, height,
        requestedChannels != 0 ? requestedChannels : channels);
    stbi_image_free(data);
    if (pixels.IsValid() == false)
    {
        return nullptr;
    }

    auto asset = CreateRef<TextureAsset>(sourcePath, Ref<Texture>{}, std::move(pixels));
    if (GetRHIBackend() == RHIBackend::OpenGL && asset->FinalizeRuntimeTexture() == false)
    {
        std::cerr << "TextureAssetImporter::Import failed. Runtime texture creation failed: "
                  << sourcePath << std::endl;
        return nullptr;
    }
    return asset;
}

Ref<TextureAsset> TextureAssetImporter::ImportMemory(
    const void* encodedData,
    std::size_t encodedSize,
    const std::string& sourceIdentifier,
    TextureAssetDecodeFormat format)
{
    if (encodedData == nullptr || encodedSize == 0u ||
        encodedSize > static_cast<std::size_t>((std::numeric_limits<int>::max)()))
    {
        return nullptr;
    }

    int width = 0;
    int height = 0;
    int channels = 0;
    const int requestedChannels = format == TextureAssetDecodeFormat::RGBA8 ? STBI_rgb_alpha : 0;
    const stbi_uc* bytes = static_cast<const stbi_uc*>(encodedData);
    unsigned char* data = stbi_load_from_memory(
        bytes, static_cast<int>(encodedSize), &width, &height, &channels, requestedChannels);
    if (data == nullptr)
    {
        return nullptr;
    }

    auto pixels = CreateAssetPixelData(data, width, height,
        requestedChannels != 0 ? requestedChannels : channels);
    stbi_image_free(data);
    if (pixels.IsValid() == false)
    {
        return nullptr;
    }

    // SourceIdentifierには埋め込み画像の論理識別子も保持します。
    auto asset = CreateRef<TextureAsset>(sourceIdentifier, Ref<Texture>{}, std::move(pixels));
    if (GetRHIBackend() == RHIBackend::OpenGL && asset->FinalizeRuntimeTexture() == false)
    {
        std::cerr << "TextureAssetImporter::ImportMemory failed. Runtime texture creation failed: "
                  << sourceIdentifier << std::endl;
        return nullptr;
    }
    return asset;
}

bool TextureAssetImporter::SupportsExtension(const std::string& extension)
{
    const std::string normalized = NormalizeExtension(extension);

    // stb_imageで現在扱うSource Formatだけを明示します。
    // SVG/Rive/VideoはTextureへ押し込まず、将来それぞれ専用ImporterとRuntime Assetへ分離します。
    return normalized == ".png" || normalized == ".jpg" || normalized == ".jpeg" ||
           normalized == ".bmp" || normalized == ".tga" || normalized == ".gif" ||
           normalized == ".psd" || normalized == ".hdr" || normalized == ".pic" ||
           normalized == ".pnm";
}

}
