#include "Raven/Assets/TextureAsset.h"

#include "Raven/Assets/TextureAssetImporter.h"
#include "Raven/Renderer/RHI/RHIDevice.h"
#include "Raven/Renderer/RenderCommand.h"

#include <algorithm>
#include <iostream>

#include <utility>

namespace Raven
{
bool TextureAssetPixelData::IsValid() const
{
    const auto size = GetRHITextureDataSize(Format, Width, Height);
    return size != 0 && Pixels.size() == size;
}

TextureAsset::TextureAsset(std::string sourcePath, const Ref<Texture>& texture)
    : m_SourcePath(std::move(sourcePath)), m_Texture(texture)
{
}

TextureAsset::TextureAsset(std::string sourcePath, const Ref<Texture>& texture,
    TextureAssetPixelData pixelData)
    : m_SourcePath(std::move(sourcePath)), m_Texture(texture),
      m_PixelData(std::move(pixelData))
{
}

const std::string& TextureAsset::GetSourcePath() const
{
    return m_SourcePath;
}

const Ref<Texture>& TextureAsset::GetTexture() const
{
    return m_Texture;
}

bool TextureAsset::FinalizeRuntimeTexture()
{
    if (m_Texture != nullptr && m_Texture->IsValid() == true)
    {
        return true;
    }
    if (m_PixelData.IsValid() == false)
    {
        return false;
    }

    auto* pDevice = RenderCommand::GetDevice();
    if (pDevice == nullptr || pDevice->GetBackend() != RHIBackend::OpenGL)
    {
        return false;
    }

    auto texture = Texture::FromRHITexture(CreateRHITexture(*pDevice));
    if (texture == nullptr)
    {
        return false;
    }
    m_Texture = std::move(texture);
    return true;
}

bool TextureAsset::IsValid() const
{
    // Explicit BackendではLegacy Textureを生成せず、decode済みPixelから
    // 各RHI Deviceがnative Textureを生成します。どちらか一方が有効ならAssetとして扱います。
    return (m_Texture != nullptr && m_Texture->IsValid() == true) ||
        m_PixelData.IsValid();
}

bool TextureAsset::HasPixelData() const
{
    return m_PixelData.IsValid();
}

const TextureAssetPixelData& TextureAsset::GetPixelData() const
{
    return m_PixelData;
}

Ref<RHITexture> TextureAsset::CreateRHITexture(RHIDevice& device) const
{
    if (m_PixelData.IsValid() == false)
    {
        return nullptr;
    }

    const RHIContextIdentity identity = device.GetIdentity();
    const auto domain = identity.SharingDomain.lock();
    std::erase_if(m_DeviceTextures, [&identity, &domain](const CachedTexture& entry)
    {
        const auto existing = entry.SharingDomain.lock();
        return existing == nullptr || entry.Slot->Texture == nullptr ||
            (existing == domain && entry.Slot->Texture->IsCompatibleWith(identity) == false);
    });
    if (domain != nullptr)
    {
        for (const auto& entry : m_DeviceTextures)
        {
            if (entry.SharingDomain.lock() == domain)
            {
                return entry.Slot->Texture;
            }
        }
    }

    RHITextureSpecification specification{};
    specification.Width = m_PixelData.Width;
    specification.Height = m_PixelData.Height;
    specification.Format = m_PixelData.Format;
    specification.Usage = RHITextureUsage::Sampled;
    specification.GenerateMips = m_PixelData.GenerateMips;
    specification.DebugName = m_SourcePath;
    specification.ColorSpace = m_PixelData.ColorSpace;
    if (device.SupportsTexture(specification) == false &&
        specification.GenerateMips == true && m_PixelData.AllowBaseLevelFallback == true)
    {
        specification.GenerateMips = false;
        if (device.SupportsTexture(specification) == true)
        {
            std::cerr << "[TextureAsset] Using base mip level: " << m_SourcePath << '\n';
        }
    }
    if (device.SupportsTexture(specification) == false)
    {
        std::cerr << "[TextureAsset] Unsupported texture specification: " << m_SourcePath << '\n';
        return nullptr;
    }

    // Font Atlas等がLegacy Bridgeを先に作った場合も互換Resourceを再利用します。
    Ref<RHITexture> texture;
    if (m_Texture != nullptr && domain != nullptr)
    {
        auto existing = m_Texture->GetRHITexture();
        if (existing != nullptr && existing->HasLifetime() == true &&
            existing->IsCompatibleWith(identity) == true)
        {
            const auto& current = existing->GetSpecification();
            if (current.Width == specification.Width && current.Height == specification.Height &&
                current.Format == specification.Format && current.Usage == specification.Usage &&
                current.GenerateMips == specification.GenerateMips &&
                current.ColorSpace == specification.ColorSpace)
            {
                texture = std::move(existing);
            }
        }
    }
    if (texture == nullptr)
    {
        texture = device.CreateTexture(
            specification, m_PixelData.Pixels.data(), m_PixelData.Pixels.size());
    }
    if (texture != nullptr && domain != nullptr)
    {
        auto slot = CreateRef<RHITextureCacheSlot>();
        slot->Texture = texture;
        RegisterRHITextureCacheSlot(domain, slot);
        m_DeviceTextures.push_back({domain, std::move(slot)});
    }
    return texture;
}

Ref<TextureAsset> TextureAssetManager::Load(const std::string& sourcePath)
{
    auto it = m_Assets.find(sourcePath);
    if (it != m_Assets.end())
    {
        return it->second;
    }

    return Reload(sourcePath);
}

Ref<TextureAsset> TextureAssetManager::Reload(const std::string& sourcePath)
{
    Ref<TextureAsset> asset = TextureAssetImporter::Import(sourcePath);
    if (asset == nullptr)
    {
        return nullptr;
    }

    m_Assets[sourcePath] = asset;
    return asset;
}

Ref<TextureAsset> TextureAssetManager::RegisterDecoded(
    const std::string& sourcePath, TextureAssetPixelData pixelData)
{
    auto it = m_Assets.find(sourcePath);
    if (it != m_Assets.end())
    {
        return it->second;
    }

    if (sourcePath.empty() == true || pixelData.IsValid() == false)
    {
        return nullptr;
    }

    // WorkerでdecodeしたPixelだけを受け取り、Manager自身はGPU Resourceを生成しません。
    Ref<TextureAsset> asset = CreateRef<TextureAsset>(
        sourcePath, Ref<Texture>{}, std::move(pixelData));
    m_Assets[sourcePath] = asset;
    return asset;
}

Ref<TextureAsset> TextureAssetManager::Get(const std::string& sourcePath) const
{
    auto it = m_Assets.find(sourcePath);
    if (it == m_Assets.end())
    {
        return nullptr;
    }

    return it->second;
}

bool TextureAssetManager::Exists(const std::string& sourcePath) const
{
    return m_Assets.find(sourcePath) != m_Assets.end();
}

void TextureAssetManager::Clear()
{
    m_Assets.clear();
}

}
