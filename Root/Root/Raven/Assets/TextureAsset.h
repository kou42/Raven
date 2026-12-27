#pragma once

#include <string>
#include <unordered_map>
#include <vector>
#include <cstddef>
#include <cstdint>

#include "Raven/Core/Base.h"
#include "Raven/Renderer/Texture/Texture.h"
#include "Raven/Renderer/RHI/RHITexture.h"

namespace Raven
{

// Source AssetのパスとRuntime Textureを結び付けるAsset層の型です。
// UIやゲーム側は.png/.jpg等のSource Formatを判定せず、このRuntime Assetを参照します。
class RHIDevice;

struct TextureAssetPixelData
{
    uint32_t Width = 0;
    uint32_t Height = 0;
    TextureFormat Format = TextureFormat::None;
    bool GenerateMips = true;
    std::vector<std::byte> Pixels;
    // 画像Importerのmipは品質上の希望です。手動生成Assetは既定で厳密な仕様を要求します。
    bool AllowBaseLevelFallback = false;
    RHITextureColorSpace ColorSpace = RHITextureColorSpace::Linear;

    bool IsValid() const;
};

class TextureAsset
{
public:
    TextureAsset(std::string sourcePath, const Ref<Texture>& texture);
    TextureAsset(std::string sourcePath, const Ref<Texture>& texture,
        TextureAssetPixelData pixelData);

    const std::string& GetSourcePath() const;
    const Ref<Texture>& GetTexture() const;

    // CPU decode済みPixelからLegacy Runtime TextureをMain Threadで生成します。
    // Explicit BackendはCreateRHITexture()を使用するため、この処理を要求しません。
    bool FinalizeRuntimeTexture();
    bool IsValid() const;
    bool HasPixelData() const;
    const TextureAssetPixelData& GetPixelData() const;

    // Render/Main ThreadでDeviceごとに解決します。Pixel内容はAsset instanceごとに不変です。
    // Reload時はManagerから置換された新Assetが別Cacheを持ち、旧Draw参照はそのまま生存します。
    Ref<RHITexture> CreateRHITexture(RHIDevice& device) const;

private:
    struct CachedTexture
    {
        std::weak_ptr<const RHILifetimeMarker> SharingDomain;
        Ref<RHITextureCacheSlot> Slot;
    };

    std::string m_SourcePath;
    Ref<Texture> m_Texture;
    TextureAssetPixelData m_PixelData;
    mutable std::vector<CachedTexture> m_DeviceTextures;
};

// 同じSource Assetを重複Importしないための最小Runtime Cacheです。
// Import処理そのものはTextureAssetImporterへ委譲し、ManagerはAssetの寿命と再利用だけを担当します。
class TextureAssetManager
{
public:
    Ref<TextureAsset> Load(const std::string& sourcePath);
    // 新しい内容の取得に失敗した場合、従来のAssetをCacheから外しません。
    Ref<TextureAsset> Reload(const std::string& sourcePath);

    // Async Preparation等でdecode済みのCPU PixelをMain Thread側Cacheへ登録します。
    // GPU Texture生成は必要なRenderer境界で別途行い、WorkerからGraphics APIへ触れません。
    Ref<TextureAsset> RegisterDecoded(
        const std::string& sourcePath, TextureAssetPixelData pixelData);
    Ref<TextureAsset> Get(const std::string& sourcePath) const;
    bool Exists(const std::string& sourcePath) const;
    void Clear();

private:
    std::unordered_map<std::string, Ref<TextureAsset>> m_Assets;
};

}