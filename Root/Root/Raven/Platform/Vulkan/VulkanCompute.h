#pragma once

#include "Raven/Renderer/RHI/RHICompute.h"
#include "Raven/Renderer/RHI/RHIResource.h"

#include "VulkanInstance.h"

namespace Raven
{

class RHIExplicitComputeFrame;

// Vulkanの計算Encoderが、命令の記録先に求める機能です。Encoderは描画用のContextを直接参照しません。
// Scene描画用のContextが実装します。描画を持たない実行環境も、同じEncoderを使うためにこれを実装します。
// EncoderはHostを借用します。Hostの無効化は、GetIdentityのLifetimeで検出します。
class VulkanComputeHost
{
public:
    virtual RHIContextIdentity GetIdentity() const = 0;
    // Resourceの破棄までDeviceを保持するため、InstanceとDeviceの所有者を返します。
    virtual const Ref<VulkanInstance>& GetComputeDeviceOwner() const = 0;

    // PipelineとResourceを今作成できるか。命令の記録中に許すかは、Hostが決めます。
    virtual bool CanPrepareComputeResources() const = 0;
    // 次のFrameの描画前に1件だけ予約します。予約を受け付けないHostはfalseを返します。
    virtual bool QueueComputeWork(const Ref<RHIComputeFrameWork>& work) = 0;
    // QueueFrameを使わずに記録する場合の、現在のFrameです。ない場合は必要に応じて開始します。
    // 予約だけを受け付けるHostはnullptrを返します。その場合、QueueFrameの外のDispatch等は失敗します。
    virtual RHIExplicitComputeFrame* GetImmediateComputeFrame() = 0;
    // 計算の命令を記録できる間だけ、記録先を返します。それ以外はVK_NULL_HANDLEです。
    virtual VkCommandBuffer GetComputeCommandBuffer() const = 0;

    // 間接描画用です。描画を持たないHostは、CanDrawComputeIndirectでfalseを返します。
    virtual bool CanDrawComputeIndirect(const RHIComputeFrameWork* pWork) const = 0;
    virtual VkCommandBuffer GetActiveCommandBuffer() const = 0;

protected:
    // Host経由では破棄しません。所有者は実装側の型で管理します。
    ~VulkanComputeHost() = default;
};

RHIComputeCapabilities QueryVulkanComputeCapabilities(const Ref<VulkanInstance>& instance);
// 計算に対応しないDeviceではnullptrを返します。
Ref<RHIComputeCommandEncoder> CreateVulkanComputeCommandEncoder(VulkanComputeHost& host);
VkImageView GetVulkanComputeTexture(const Ref<RHIComputeResource>& resource, VkDevice device);

} // namespace Raven
