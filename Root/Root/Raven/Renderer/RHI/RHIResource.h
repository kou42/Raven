#pragma once

#include <cstdint>
#include <memory>

namespace Raven
{

// Tokenはnative handleを保持しません。Context再作成時は新しいTokenへ交換するため、
// 同じアドレスに再生成されたDevice/Contextへ古いResourceを渡すことを防ぎます。
using RHILifetimeToken = std::shared_ptr<const struct RHILifetimeMarker>;

struct RHIContextIdentity
{
    std::weak_ptr<const RHILifetimeMarker> SharingDomain;
    std::weak_ptr<const RHILifetimeMarker> Context;

    bool IsLive() const noexcept;
};

RHILifetimeToken CreateRHILifetimeToken();

struct RHITextureCacheSlot;
// Render Threadで登録し、最後の共有Device/Context終了時にAsset側のGPU参照を外します。
void RegisterRHITextureCacheSlot(const RHILifetimeToken& domain,
    const std::shared_ptr<RHITextureCacheSlot>& slot);

// ============================================================================
// RHIResource
// ============================================================================
// Buffer / Texture / Shader等、GPU Resourceの共通基底です。
// native handleやGraphics API固有型はここへ公開せず、Backend実装内部へ閉じ込めます。
class RHIResource
{
public:
    virtual ~RHIResource();
    // 生存するC++ラッパー数です。native handle数・GPU解放完了数・byte数ではありません。
    static std::uint64_t GetLiveWrapperCount() noexcept;

    // 生成成功時に一度だけ呼びます。Contextがnative資源を破棄する場合は
    // Contextの寿命も要求し、RenderPass等を借用する資源は同一Contextに限定します。
    void SetLifetime(const RHIContextIdentity& owner, bool requiresLiveContext = false,
        bool requiresSameContext = false) noexcept;
    bool IsCompatibleWith(const RHIContextIdentity& consumer) const noexcept;

    // 直接生成する既存のSmoke/Mock用Resourceは従来のBackend検証を使用します。
    bool HasLifetime() const noexcept { return m_HasLifetime; }

protected:
    RHIResource();

    RHIResource(const RHIResource&) = delete;
    RHIResource& operator=(const RHIResource&) = delete;

private:
    RHIContextIdentity m_Owner;
    bool m_HasLifetime = false;
    bool m_RequiresLiveContext = false;
    bool m_RequiresSameContext = false;
};

} // namespace Raven
