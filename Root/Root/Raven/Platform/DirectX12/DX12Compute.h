#pragma once

#include "Raven/Renderer/RHI/RHICompute.h"
#include "Raven/Renderer/RHI/RHIResource.h"

#include <d3d12.h>

#include <cstdint>

namespace Raven
{

class RHIExplicitComputeFrame;

// DirectX 12の計算Encoderが、命令の記録先に求める機能です。Encoderは描画用のContextを直接参照しません。
// Scene描画用のContextが実装します。描画を持たない実行環境も、同じEncoderを使うためにこれを実装します。
// EncoderはHostを借用します。Hostの無効化は、GetIdentityのLifetimeで検出します。
class DX12ComputeHost
{
public:
    virtual RHIContextIdentity GetIdentity() const = 0;
    virtual ID3D12Device* GetNativeDevice() const = 0;
    virtual bool GetGraphicsTimestampFrequency(std::uint64_t& frequency) const = 0;

    // PipelineとResourceを今作成できるか。命令の記録中に許すかは、Hostが決めます。
    virtual bool CanPrepareComputeResources() const = 0;
    // 次のFrameの描画前に1件だけ予約します。予約を受け付けないHostはfalseを返します。
    virtual bool QueueComputeWork(const Ref<RHIComputeFrameWork>& work) = 0;
    // QueueFrameを使わずに記録する場合の、現在のFrameです。ない場合は必要に応じて開始します。
    // 予約だけを受け付けるHostはnullptrを返します。その場合、QueueFrameの外のDispatch等は失敗します。
    virtual RHIExplicitComputeFrame* GetImmediateComputeFrame() = 0;
    // 計算の命令を記録できる間だけ、記録先を返します。それ以外はnullptrです。
    virtual ID3D12GraphicsCommandList* GetComputeCommandList() const = 0;
    // trueなら、QueueFrameを使わず、呼ばれた順に記録します。Encoderの作成時に1回だけ参照します。
    virtual bool RecordsComputeImmediately() const { return false; }
    // Dispatchを1件記録した後に呼びます。この中で送信できます。
    virtual void OnComputeDispatched() {}
    // この間は、記録中の命令を送信してはいけません。入れ子で呼ばれる場合があります。
    virtual void BeginComputeMeasurement() {}
    virtual void EndComputeMeasurement() {}

    // 間接描画用です。描画を持たないHostは、CanDrawComputeIndirectでfalseを返します。
    virtual bool CanDrawComputeIndirect(const RHIComputeFrameWork* pWork) const = 0;
    virtual ID3D12GraphicsCommandList* GetActiveCommandList() const = 0;

protected:
    // Host経由では破棄しません。所有者は実装側の型で管理します。
    ~DX12ComputeHost() = default;
};

RHIComputeCapabilities QueryDX12ComputeCapabilities(ID3D12Device* pDevice);
// 計算に対応しないDeviceではnullptrを返します。
Ref<RHIComputeCommandEncoder> CreateDX12ComputeCommandEncoder(DX12ComputeHost& host);
ID3D12Resource* GetDX12ComputeTexture(const Ref<RHIComputeResource>& resource, ID3D12Device* device);

} // namespace Raven
