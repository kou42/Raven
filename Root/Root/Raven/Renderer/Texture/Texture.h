#pragma once

#include <cstddef>
#include <cstdint>
#include <string>
#include <unordered_map>

#include "Raven/Core/Base.h"
#include "Raven/Renderer/RHI/RHITexture.h"

// Spriteは「画像」ではない
// →Texture + Transform + Render情報などの組み合わせ

// 要検討
// Sprite　
//↓
//RenderComponent
//↓
//Renderer2D
//↓
//BatchRenderer
//↓
//GPU
//という設計になることが多いらしいです。

namespace Raven
{

// TextureのピクセルフォーマットをRenderer共通の値として表します。
// OpenGLのGL_RGB8 / GL_R32I / GL_DEPTH24_STENCIL8などを上位層へ公開せず、
// 各RendererAPI実装側でネイティブ形式へ変換します。
using TextureFormat = RHITextureFormat;

// Textureがどの用途で利用されるかをRenderer共通の値で明示します。
// 同じRGBA8でも通常の画像TextureとFramebuffer Attachmentでは、
// wrap/filter/mipmap方針などが異なるため、Formatとは別軸で用途を保持します。
enum class TextureUsage
{
    Sampled = 0,
    RenderTarget,
    DepthStencil
};

// ファイル由来・動的生成・Framebuffer Attachmentなど、Textureの生成方法が増えても
// 共通の生成情報として扱えるようにSpecificationへまとめます。
struct TextureSpecification
{
    std::uint32_t Width = 1;
    std::uint32_t Height = 1;
    TextureFormat Format = TextureFormat::RGBA8;
    TextureUsage Usage = TextureUsage::Sampled;
    bool GenerateMips = true;
};

// Texture生成と初期Pixel転送の失敗箇所を区別する診断です。
enum class TextureCreationFailure
{
    None,
    DeviceUnavailable,
    ResourceUnavailable,
    UploadFailed
};

// Textureは描画APIに依存しないインターフェースです。
// OpenGL固有のGLuintやglBindTextureなどは派生クラス側へ閉じ込めます。
// これにより、Textureを利用する上位層はOpenGL / DirectXなどの違いを意識せずに扱えます。
//
// Source画像由来のSampled TextureはImporterで上下反転せず、decodeされたrow順を維持します。
// 上位層の論理UVは左上(0, 0)・右下(1, 1)をRaven共通規約とし、
// native APIのTexture座標系との差はRenderer backend境界で吸収します。
// RenderTarget / DepthStencilの画面座標・readback規約とは分けて考え、Source Assetの向きを
// Renderer APIの都合で変更しないことをこの境界の基本方針とします。
class Texture
{
public:
    virtual ~Texture() = default;

    // 画像ファイルからTextureを生成する既存コード互換APIです。
    // Source Formatの判定とdecodeはAssets層のTextureAssetImporterへ委譲します。
    // 新しいUI/RuntimeコードはTextureAssetImporter / TextureAssetManagerを直接利用してください。
    static Ref<Texture> Create(const std::string& path);

    // サイズ・フォーマット・用途を明示して空Textureを生成します。
    // RenderTarget / DepthStencil用途もこの生成経路を利用します。
    static Ref<Texture> Create(const TextureSpecification& specification);

    // 初期ピクセルデータ付きでTextureを生成します。
    // dataSizeはバイト数です。実装側でSpecificationから必要サイズを検証します。
    static Ref<Texture> Create(
        const TextureSpecification& specification,
        const void* data,
        std::size_t dataSize
    );

    // 既存APIは維持し、診断が必要な呼び出し元だけ失敗理由を取得します。
    static Ref<Texture> Create(
        const TextureSpecification& specification,
        const void* data,
        std::size_t dataSize,
        TextureCreationFailure* outFailure
    );

    // Bridgeは既存GPU Resourceを借用し、別のnative Textureを作りません。
    static Ref<Texture> FromRHITexture(const Ref<RHITexture>& texture);
    virtual Ref<RHITexture> GetRHITexture() const { return nullptr; }

    virtual void Bind(unsigned int slot = 0) const = 0;
    virtual void Unbind() const = 0;

    // Texture全体のピクセルデータを更新します。
    // 現段階ではSampled用途のColor Texture更新を対象とします。
    // DepthStencil用途はGPUの描画先として利用するため、通常のSetData経路では更新しません。
    virtual void SetData(const void* data, std::size_t dataSize) = 0;
    // 診断付き生成経路で使用。既存のTexture派生クラスはSetDataを維持できます。
    virtual bool TrySetData(const void* data, std::size_t dataSize)
    {
        (void)data;
        (void)dataSize;
        return false;
    }

    // 既存コードとの互換性を維持するためRenderer側のIDを公開しています。
    // 現在のFramebufferの互換API整理後に、上位層からのRendererID直接参照を削除予定です。
    virtual unsigned int GetID() const = 0;
    bool IsValid() const { return GetID() != 0; }

    virtual int GetWidth() const = 0;
    virtual int GetHeight() const = 0;
    virtual const TextureSpecification& GetSpecification() const = 0;
};

class TextureLibrary
{
public:
    void Add(const std::string& name, const Ref<Texture>& texture);

    Ref<Texture> Load(const std::string& name, const std::string& path);

    Ref<Texture> Get(const std::string& name);
    bool Exists(const std::string& name) const;

private:
    std::unordered_map<std::string, Ref<Texture>> m_Textures;
};

}