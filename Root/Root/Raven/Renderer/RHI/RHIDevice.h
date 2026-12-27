#pragma once

#include <cstddef>
#include <vector>

#include "Raven/Core/Base.h"
#include "Raven/Renderer/RHI/RHIBuffer.h"
#include "Raven/Renderer/RHI/RHICompute.h"
#include "Raven/Renderer/RHI/RHIGraphicsPipeline.h"
#include "Raven/Renderer/RHI/RHITexture.h"
#include "Raven/Renderer/RHI/RHITypes.h"

namespace Raven
{

class RHIOffscreenRenderTarget;
struct RHIOffscreenRenderTargetSpecification;

// ============================================================================
// RHIDevice
// ============================================================================
// GPU Resource生成の入口をGraphics APIから分離します。
// 将来Shader / Pipeline等もこのDeviceへ集約し、上位RendererがOpenGL実装を
// 直接生成しない構造へ段階的に移行します。
class RHIDevice
{
public:
    virtual ~RHIDevice() = default;

    virtual RHIBackend GetBackend() const = 0;
    // native Backendは共有DeviceとContextの世代を上書きします。
    // CPU Device等の既定値は物理Device共有を主張せず、Adapter自身の寿命を使います。
    virtual RHIContextIdentity GetIdentity() const { return {m_AdapterLifetime, m_AdapterLifetime}; }

    virtual RHIComputeCapabilities QueryComputeCapabilities() const { return {}; }
    virtual Ref<RHIComputeCommandEncoder> CreateComputeCommandEncoder() { return nullptr; }

    virtual Ref<RHIBuffer> CreateBuffer(
        const RHIBufferSpecification& specification,
        const void* initialData = nullptr) = 0;

    // Graphics Pipeline生成時には現在のnative Device/RenderTargetと互換性を確認します。
    // 未対応のBackend/描画契約はnullptrで失敗を返します。
    virtual Ref<RHIGraphicsPipeline> CreateGraphicsPipeline(
        const RHIGraphicsPipelineSpecification& specification)
    {
        (void)specification;
        return nullptr;
    }

    // 現在のScene Render Targetと互換なAttachment情報を返します。
    // Legacy BackendやScene Pipeline未対応Backendはfalseを返します。
    virtual bool GetGraphicsPipelineTarget(
        RHIGraphicsPipelineTarget& target) const
    {
        (void)target;
        return false;
    }

    // Scene描画で参照するTexture BindingをFrame開始前に準備します。
    // Pipeline layoutとの互換性はBackend側で検証します。
    virtual bool PrepareSceneTextures(
        const std::vector<Ref<RHITexture>>& textures,
        const Ref<RHIGraphicsPipeline>& pipeline)
    {
        (void)textures;
        (void)pipeline;
        return false;
    }

    // 次のFrameで記録するMaterial定数Blockの件数を予約します。複数回の呼び出しは合算します。
    // 専用Bufferを必要としないBackendは何も確保しません。
    virtual bool PrepareSceneMaterialConstants(std::uint32_t drawCount)
    {
        (void)drawCount;
        return true;
    }

    // 仕様の対応範囲です。実際の生成は現在のDevice状態やnative制限でも失敗し得ます。
    virtual bool SupportsTexture(const RHITextureSpecification&) const { return false; }

    virtual Ref<RHITexture> CreateTexture(
        const RHITextureSpecification& specification,
        const void* initialData = nullptr,
        std::size_t initialDataSize = 0) = 0;

    // 生成前に、このDeviceが形式・寸法・Attachment構成に対応するかを調べます。
    // R16Fの加算合成など、共通契約で使う機能も含めて判定します。
    virtual bool SupportsOffscreenRenderTarget(
        const RHIOffscreenRenderTargetSpecification& specification) const
    {
        (void)specification;
        return false;
    }

    // SwapChainとは独立したScene/Game View用描画先を生成します。
    // Backend実装が揃うまではnullptrを返し、OpenGL等へ暗黙fallbackしません。
    virtual Ref<RHIOffscreenRenderTarget> CreateOffscreenRenderTarget(
        const RHIOffscreenRenderTargetSpecification& specification)
    {
        (void)specification;
        return nullptr;
    }
private:
    RHILifetimeToken m_AdapterLifetime = CreateRHILifetimeToken();
};

} // namespace Raven
