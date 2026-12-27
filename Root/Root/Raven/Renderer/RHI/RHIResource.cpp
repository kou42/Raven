#include "Raven/Renderer/RHI/RHIResource.h"
#include "Raven/Renderer/RHI/RHITexture.h"

#include <algorithm>
#include <vector>
#include <atomic>

namespace Raven
{
struct RHILifetimeMarker
{
    ~RHILifetimeMarker()
    {
        for (const auto& weakSlot : TextureCacheSlots)
        {
            if (const auto slot = weakSlot.lock(); slot != nullptr)
            {
                slot->Texture.reset();
            }
        }
    }

    mutable std::vector<std::weak_ptr<RHITextureCacheSlot>> TextureCacheSlots;
};

namespace
{
// 診断発行から独立したRHI統計。constructor失敗時もbase destructorで差し引かれます。
// 所有権を追加せず、最後のC++ラッパー参照が消える時点だけを数えます。
std::atomic<std::uint64_t> s_LiveWrappers{ 0 };
}
RHILifetimeToken CreateRHILifetimeToken()
{
    return std::make_shared<const RHILifetimeMarker>();
}

void RegisterRHITextureCacheSlot(const RHILifetimeToken& domain,
    const std::shared_ptr<RHITextureCacheSlot>& slot)
{
    std::erase_if(domain->TextureCacheSlots,
        [](const auto& existing) { return existing.expired(); });
    domain->TextureCacheSlots.push_back(slot);
}

bool RHIContextIdentity::IsLive() const noexcept
{
    return SharingDomain.expired() == false && Context.expired() == false;
}

void RHIResource::SetLifetime(const RHIContextIdentity& owner,
    bool requiresLiveContext, bool requiresSameContext) noexcept
{
    if (m_HasLifetime == false && owner.IsLive() == true)
    {
        m_Owner = owner;
        m_HasLifetime = true;
        m_RequiresLiveContext = requiresLiveContext || requiresSameContext;
        m_RequiresSameContext = requiresSameContext;
    }
}

bool RHIResource::IsCompatibleWith(const RHIContextIdentity& consumer) const noexcept
{
    if (consumer.IsLive() == false)
    {
        return false;
    }
    if (m_HasLifetime == false)
    {
        return true;
    }

    const auto domain = m_Owner.SharingDomain.lock();
    return domain != nullptr && domain == consumer.SharingDomain.lock() &&
        (m_RequiresLiveContext == false || m_Owner.Context.expired() == false) &&
        (m_RequiresSameContext == false || m_Owner.Context.lock() == consumer.Context.lock());
}

RHIResource::RHIResource()
{
    s_LiveWrappers.fetch_add(1, std::memory_order_relaxed);
}
RHIResource::~RHIResource()
{
    s_LiveWrappers.fetch_sub(1, std::memory_order_relaxed);
}
std::uint64_t RHIResource::GetLiveWrapperCount() noexcept
{
    return s_LiveWrappers.load(std::memory_order_relaxed);
}
}
