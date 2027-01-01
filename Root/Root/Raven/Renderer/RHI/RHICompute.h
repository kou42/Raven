#pragma once

#include "Raven/Core/Base.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <span>
#include <string>
#include <vector>

namespace Raven
{

using RHIComputeExtent = std::array<std::uint32_t, 3>;

enum class RHIComputeBindingType { StorageBuffer, StorageImage3D };
enum class RHIComputeAccess { Read, Write, ReadWrite };
enum class RHIComputeConsumer { Storage, TextureSampling, BufferReadback, GraphicsStorage };
enum class RHIIndirectCommand { Dispatch, Draw };
constexpr std::size_t RHIIndirectCommandBytes(RHIIndirectCommand command)
{
    return (command == RHIIndirectCommand::Dispatch ? 3u : 4u) * sizeof(std::uint32_t);
}
enum class RHIComputeReadbackStatus { Pending, Ready, Failed };

struct RHIComputeCapabilities
{
    bool Supported = false;
    RHIComputeExtent MaxGroups{};
    RHIComputeExtent MaxLocalSize{};
    std::uint32_t MaxInvocations = 0;
    std::uint32_t MaxStorageBufferSlots = 0;
    std::uint32_t MaxStorageImageSlots = 0;
    std::uint32_t MaxStorageTexture3DSize = 0;
    std::uint64_t MaxStorageBufferBytes = 0;
    bool SupportsIndirectDispatch = false;
    bool SupportsIndirectDraw = false;
    // Shaderで倍精度を使えるか。可変刻みのSPHが必要とします。
    bool SupportsShaderFloat64 = false;
};

struct RHIComputeBindingLayout
{
    std::uint32_t Slot = 0;
    RHIComputeBindingType Type = RHIComputeBindingType::StorageBuffer;
    RHIComputeAccess Access = RHIComputeAccess::Read;
    bool operator==(const RHIComputeBindingLayout&) const = default;
};

struct RHIComputePipelineSpecification
{
    std::string OpenGLSource;
    RHIComputeExtent LocalSize{1, 1, 1};
    std::vector<RHIComputeBindingLayout> Layout;
    std::vector<std::byte> DirectX12Bytecode;
    std::vector<std::uint32_t> VulkanSpirv;
    std::string VulkanEntryPoint = "main";
    bool operator==(const RHIComputePipelineSpecification&) const = default;
};

class RHIComputePipeline
{
public:
    virtual ~RHIComputePipeline() = default;
};

class RHIComputeResource
{
public:
    virtual ~RHIComputeResource() = default;
};

struct RHIComputeBinding
{
    std::uint32_t Slot = 0;
    Ref<RHIComputeResource> Resource;
};

class RHIComputeTimestamp
{
public:
    virtual ~RHIComputeTimestamp() = default;
    // GPU 完了を待機せず、Ready の場合だけ ns を返す。
    virtual RHIComputeReadbackStatus Poll(double& nanoseconds) = 0;
};

class RHIComputeCompletion
{
public:
    virtual ~RHIComputeCompletion() = default;
    virtual RHIComputeReadbackStatus Poll() const = 0;
};

// 成功した操作の累積。Bytes は論理ペイロードで、ドライバの配置・常駐量とは異なる。
struct RHIComputeStatistics
{
    std::uint64_t Dispatches = 0;
    std::uint64_t Pipelines = 0;
    std::uint64_t Buffers = 0;
    std::uint64_t BufferBytes = 0;
    std::uint64_t Images = 0;
    std::uint64_t ImageBytes = 0;
    std::uint64_t Readbacks = 0;
    std::uint64_t ReadbackBytes = 0;
    std::uint64_t DescriptorAllocations = 0;
    std::uint64_t DescriptorReuses = 0;
    // 成功した RHI Barrier 呼び出し数。Backend 内部の状態遷移や Indirect 準備は別。
    std::uint64_t BarrierCalls = 0;
};

struct RHIComputeCpuTimings
{
    struct Sample
    {
        std::uint64_t Calls = 0;
        double Nanoseconds = 0.0;
    };
    Sample Dispatch;
    Sample Barrier;
    Sample Flush;
    Sample ReadbackRequest;
};

class RHIComputeReadback
{
public:
    virtual ~RHIComputeReadback() = default;
    // Readyになった場合だけCPU所有のコピーを返します。Pending中は出力を変更しません。
    virtual RHIComputeReadbackStatus Poll(std::vector<std::byte>& data) = 0;
};

// 次のExplicit Scene FrameのRender Pass開始前に記録する仕事です。
// Contextは記録済みの仕事と所属リソースをFrameのGPU完了まで保持します。
class RHIComputeFrameWork
{
public:
    virtual ~RHIComputeFrameWork() = default;
    virtual bool Record() = 0;
    virtual void Complete(bool gpuCompleted) noexcept = 0;
};

class RHIComputeCommandEncoder
{
public:
    RHIComputeCommandEncoder() = default;
    RHIComputeCommandEncoder(const RHIComputeCommandEncoder&) = delete;
    RHIComputeCommandEncoder& operator=(const RHIComputeCommandEncoder&) = delete;
    virtual ~RHIComputeCommandEncoder() = default;
    // OpenGLの初期実装では同じContext上で操作し、Context破棄前に全ハンドルを解放します。
    // Dispatch/Barrier/ReadbackはGraphics Passの外で呼び出してください。
    virtual Ref<RHIComputePipeline> CreatePipeline(const RHIComputePipelineSpecification& spec) = 0;
    virtual Ref<RHIComputeResource> CreateStorageBuffer(std::size_t size, const void* initialData) = 0;
    // Phase 03では単一MipのR32F 3D TextureをStorage/Sampled両用途で作成します。
    virtual Ref<RHIComputeResource> CreateStorageImage3D(const RHIComputeExtent& size) = 0;
    virtual bool Dispatch(const Ref<RHIComputePipeline>& pipeline,
        std::span<const RHIComputeBinding> bindings, const RHIComputeExtent& groups) = 0;
    virtual bool Barrier(RHIComputeConsumer consumer) = 0;
    // 引数専用の Storage Buffer。1コマンド、offset 0 に固定する。
    virtual Ref<RHIComputeResource> CreateIndirectBuffer(RHIIndirectCommand) { return nullptr; }
    virtual bool PrepareIndirect(const Ref<RHIComputeResource>&) { return false; }
    virtual bool DispatchIndirect(const Ref<RHIComputePipeline>&, std::span<const RHIComputeBinding>,
        const Ref<RHIComputeResource>&) { return false; }
    // 呼び出し側が Triangle List の描画 Pipeline を bind する。Explicit は同じ Frame 内で利用する。
    virtual bool DrawIndirect(const Ref<RHIComputeResource>&) { return false; }
    virtual bool DrawInstanced(std::uint32_t, std::uint32_t) { return false; }
    virtual Ref<RHIComputeReadback> RequestBufferReadback(
        const Ref<RHIComputeResource>& resource, std::size_t offset, std::size_t size) = 0;
    // 直前までの GPU 利用を非同期で追跡する。Explicit Backend では記録中の Frame を対象とする。
    virtual Ref<RHIComputeCompletion> TrackCompletion() { return nullptr; }
    virtual bool CanPrepareResources() const { return false; }
    // trueなら、更新中に呼んだDispatch等をその場で実行します。falseならQueueFrameで予約します。
    virtual bool RecordsImmediately() const { return false; }
    // Explicit Backendでは、リソース準備後に次Frameの描画前に記録を予約します。
    // CaptureしたリソースはContextが完了を観測するまで保持されます。
    using FrameRecorder = std::function<bool(RHIComputeCommandEncoder&)>;
    virtual bool QueueFrame(FrameRecorder recorder) { (void)recorder; return false; }
    // work は同期的に一度記録される。タイムスタンプ非対応時も work を実行する。
    virtual bool MeasureGpuWork(const FrameRecorder& work, Ref<RHIComputeTimestamp>& timestamp)
    { timestamp.reset(); return work(*this); }
    RHIComputeStatistics GetStatistics() const { return m_Statistics; }
    // Backendが対応する場合、CPU呼び出し時間をこのEncoder単位で集計します。
    virtual void SetCpuTimingEnabled(bool enabled) { (void)enabled; }
    virtual RHIComputeCpuTimings GetCpuTimings() const { return {}; }
    std::weak_ptr<const std::byte> GetIdentity() const { return m_Identity; }

private:
    const Ref<const std::byte> m_Identity = CreateRef<const std::byte>();

protected:
    RHIComputeStatistics m_Statistics;
};

} // namespace Raven
