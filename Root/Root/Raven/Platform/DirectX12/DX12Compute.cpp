#include "DX12Compute.h"

#include "Raven/Renderer/RHI/RHIExplicitComputeFrame.h"

#include <wrl/client.h>

#include <algorithm>
#include <cstring>
#include <limits>
#include <optional>

namespace Raven
{
namespace
{
using Microsoft::WRL::ComPtr;
struct ComputeOwner {};

struct Pipeline final : RHIComputePipeline
{
    ComPtr<ID3D12RootSignature> Root;
    ComPtr<ID3D12PipelineState> State;
    std::vector<RHIComputeBindingLayout> Layout;
    Ref<ComputeOwner> Owner;
};

struct Resource final : RHIComputeResource
{
    ComPtr<ID3D12Resource> Native;
    ComPtr<ID3D12Resource> Upload;
    D3D12_RESOURCE_STATES State = D3D12_RESOURCE_STATE_UNORDERED_ACCESS;
    RHIComputeBindingType Type = RHIComputeBindingType::StorageBuffer;
    std::size_t Size = 0;
    Ref<ComputeOwner> Owner;
    std::optional<RHIIndirectCommand> m_IndirectType;
    ComPtr<ID3D12CommandSignature> m_IndirectSignature;
    std::weak_ptr<RHIExplicitComputeFrame> m_PreparedFrame;
};

struct Readback final : RHIComputeReadback
{
    ComPtr<ID3D12Resource> Staging;
    std::size_t Size = 0;
    std::weak_ptr<RHIComputeProgress> Progress;
    RHIComputeReadbackStatus Status = RHIComputeReadbackStatus::Pending;

    RHIComputeReadbackStatus Poll(std::vector<std::byte>& data) override
    {
        AdvancePendingCompute(Status, Progress);
        if (Status != RHIComputeReadbackStatus::Ready)
        {
            return Status;
        }
        std::vector<std::byte> copy(Size);
        void* mapped = nullptr;
        const D3D12_RANGE range{0, Size};
        if (FAILED(Staging->Map(0, &range, &mapped)))
        {
            Status = RHIComputeReadbackStatus::Failed;
            return Status;
        }
        std::memcpy(copy.data(), mapped, Size);
        const D3D12_RANGE written{0, 0};
        Staging->Unmap(0, &written);
        data = std::move(copy);
        return Status;
    }
};

bool Fits(const RHIComputeExtent& values, const RHIComputeExtent& limits)
{
    for (std::size_t i = 0; i < values.size(); ++i)
    {
        if (values[i] == 0 || values[i] > limits[i])
        {
            return false;
        }
    }
    return true;
}

RHIComputeCapabilities Capabilities(ID3D12Device* device)
{
    if (device == nullptr)
    {
        return {};
    }
    RHIComputeCapabilities caps{};
    caps.Supported = true;
    caps.SupportsIndirectDispatch = true;
    caps.SupportsIndirectDraw = true;
    caps.MaxGroups = {65535, 65535, 65535};
    caps.MaxLocalSize = {1024, 1024, 64};
    caps.MaxInvocations = 1024;
    caps.MaxStorageBufferSlots = 8;
    caps.MaxStorageBufferBytes = std::numeric_limits<UINT>::max();
    D3D12_FEATURE_DATA_D3D12_OPTIONS options{};
    caps.SupportsShaderFloat64 = SUCCEEDED(device->CheckFeatureSupport(D3D12_FEATURE_D3D12_OPTIONS,
        &options, sizeof(options))) && options.DoublePrecisionFloatShaderOps != FALSE;
    D3D12_FEATURE_DATA_FORMAT_SUPPORT format{DXGI_FORMAT_R32_FLOAT};
    if (SUCCEEDED(device->CheckFeatureSupport(D3D12_FEATURE_FORMAT_SUPPORT, &format, sizeof(format))) &&
        (format.Support1 & D3D12_FORMAT_SUPPORT1_TEXTURE3D) != 0 &&
        (format.Support1 & D3D12_FORMAT_SUPPORT1_SHADER_SAMPLE) != 0 &&
        (format.Support2 & D3D12_FORMAT_SUPPORT2_UAV_TYPED_STORE) != 0 &&
        (format.Support2 & D3D12_FORMAT_SUPPORT2_UAV_TYPED_LOAD) != 0)
    {
        caps.MaxStorageImageSlots = 8;
        caps.MaxStorageTexture3DSize = D3D12_REQ_TEXTURE3D_U_V_OR_W_DIMENSION;
    }
    return caps;
}

ComPtr<ID3D12Resource> Allocate(ID3D12Device& device, const D3D12_RESOURCE_DESC& description,
    D3D12_HEAP_TYPE type, D3D12_RESOURCE_STATES state)
{
    D3D12_HEAP_PROPERTIES heap{};
    heap.Type = type;
    heap.CreationNodeMask = 1;
    heap.VisibleNodeMask = 1;
    ComPtr<ID3D12Resource> resource;
    if (FAILED(device.CreateCommittedResource(&heap, D3D12_HEAP_FLAG_NONE, &description,
        state, nullptr, IID_PPV_ARGS(&resource))))
    {
        return {};
    }
    return resource;
}

D3D12_RESOURCE_DESC BufferDescription(std::size_t size, D3D12_RESOURCE_FLAGS flags)
{
    D3D12_RESOURCE_DESC description{};
    description.Dimension = D3D12_RESOURCE_DIMENSION_BUFFER;
    description.Width = size;
    description.Height = 1;
    description.DepthOrArraySize = 1;
    description.MipLevels = 1;
    description.SampleDesc.Count = 1;
    description.Layout = D3D12_TEXTURE_LAYOUT_ROW_MAJOR;
    description.Flags = flags;
    return description;
}

void Transition(ID3D12GraphicsCommandList& commands, Resource& resource, D3D12_RESOURCE_STATES state)
{
    if (resource.State == state)
    {
        return;
    }
    D3D12_RESOURCE_BARRIER barrier{};
    barrier.Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
    barrier.Transition = {resource.Native.Get(), D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES,
        resource.State, state};
    commands.ResourceBarrier(1, &barrier);
    resource.State = state;
}

struct DispatchResources
{
    ComPtr<ID3D12DescriptorHeap> Heap;
    std::vector<Ref<Resource>> Bindings;
};

// 計測の終了を、途中で戻る場合も含めて必ずHostへ伝えます。
class MeasurementScope
{
public:
    explicit MeasurementScope(DX12ComputeHost* pHost) : m_pHost(pHost)
    {
        if (m_pHost != nullptr)
        {
            m_pHost->BeginComputeMeasurement();
        }
    }
    MeasurementScope(const MeasurementScope&) = delete;
    MeasurementScope& operator=(const MeasurementScope&) = delete;
    ~MeasurementScope()
    {
        if (m_pHost != nullptr)
        {
            m_pHost->EndComputeMeasurement();
        }
    }

private:
    DX12ComputeHost* m_pHost = nullptr;
};

class DX12Encoder final : public RHIComputeCommandEncoder,
    public std::enable_shared_from_this<DX12Encoder>
{
public:
    explicit DX12Encoder(DX12ComputeHost& host)
        : m_Host(host), m_Identity(host.GetIdentity()), m_Device(host.GetNativeDevice()), m_Caps(Capabilities(m_Device.Get())),
          m_RecordsImmediately(host.RecordsComputeImmediately())
    {
    }

    bool MeasureGpuWork(const FrameRecorder& work, Ref<RHIComputeTimestamp>& timestamp) override
    {
        timestamp.reset();
        auto* commands = GetCommands();
        // 計測中は同じ命令リストを使い続けるため、Hostに送信を止めてもらいます。
        const MeasurementScope scope(commands != nullptr ? &m_Host : nullptr);
        std::uint64_t frequency = 0;
        if (commands == nullptr || m_Host.GetGraphicsTimestampFrequency(frequency) == false || frequency == 0)
        {
            return work(*this);
        }
        const D3D12_QUERY_HEAP_DESC description{ D3D12_QUERY_HEAP_TYPE_TIMESTAMP, 2, 0 };
        ComPtr<ID3D12QueryHeap> heap;
        if (FAILED(m_Device->CreateQueryHeap(&description, IID_PPV_ARGS(&heap))))
        {
            return work(*this);
        }
        constexpr auto size = sizeof(std::uint64_t) * 2;
        auto staging = Allocate(*m_Device.Get(), BufferDescription(size, D3D12_RESOURCE_FLAG_NONE),
            D3D12_HEAP_TYPE_READBACK, D3D12_RESOURCE_STATE_COPY_DEST);
        if (staging == nullptr)
        {
            return work(*this);
        }

        const auto result = CreateRef<RHICompletedComputeTimestamp>(GetFrame()->GetProgress());
        // Frame の完了通知まで Query Heap と resolve 先を保持する。
        GetFrame()->OnCompletion([result, heap, staging, frequency](bool completed) noexcept
        {
            std::uint64_t ticks[2]{};
            const D3D12_RANGE read{ 0, sizeof(ticks) };
            void* mapped = nullptr;
            if (completed && SUCCEEDED(staging->Map(0, &read, &mapped)))
            {
                std::memcpy(ticks, mapped, sizeof(ticks));
                const D3D12_RANGE written{};
                staging->Unmap(0, &written);
                result->Complete(true, static_cast<double>(ticks[1] - ticks[0]) * 1.0e9 / frequency);
                return;
            }
            result->Complete(false, 0.0);
        });
        commands->EndQuery(heap.Get(), D3D12_QUERY_TYPE_TIMESTAMP, 0);
        const bool success = work(*this);
        commands->EndQuery(heap.Get(), D3D12_QUERY_TYPE_TIMESTAMP, 1);
        commands->ResolveQueryData(heap.Get(), D3D12_QUERY_TYPE_TIMESTAMP, 0, 2, staging.Get(), 0);
        if (success)
        {
            timestamp = result;
        }
        return success;
    }

    bool CanPrepareResources() const override { return CanPrepare(); }
    bool RecordsImmediately() const override { return m_RecordsImmediately; }

    Ref<RHIComputeCompletion> TrackCompletion() override
    {
        return GetCommands() != nullptr ? GetFrame()->TrackCompletion() : nullptr;
    }

    bool QueueFrame(FrameRecorder recorder) override
    {
        if (recorder == nullptr || IsValid() == false)
        {
            return false;
        }
        auto frame = CreateRef<RHIExplicitComputeFrame>(
            [self = shared_from_this(), recorder = std::move(recorder)](RHIExplicitComputeFrame& work)
            {
                self->m_ActiveFrame = &work;
                const bool recorded = recorder(*self);
                self->m_ActiveFrame = nullptr;
                self->m_StorageImages.clear();
                self->m_UsedBuffers.clear();
                self->m_UsedFrame.reset();
                return recorded;
            });
        return m_Host.QueueComputeWork(frame);
    }

    Ref<RHIComputePipeline> CreatePipeline(const RHIComputePipelineSpecification& spec) override
    {
        if (CanPrepare() == false || spec.DirectX12Bytecode.empty() ||
            Fits(spec.LocalSize, m_Caps.MaxLocalSize) == false ||
            std::uint64_t(spec.LocalSize[0]) * spec.LocalSize[1] * spec.LocalSize[2] > m_Caps.MaxInvocations)
        {
            return nullptr;
        }
        std::vector<D3D12_DESCRIPTOR_RANGE> ranges;
        for (const auto& binding : spec.Layout)
        {
            const auto limit = binding.Type == RHIComputeBindingType::StorageBuffer
                ? m_Caps.MaxStorageBufferSlots : m_Caps.MaxStorageImageSlots;
            if (binding.Slot >= limit || std::any_of(ranges.begin(), ranges.end(), [&](const auto& range)
                { return range.BaseShaderRegister == binding.Slot; }))
            {
                return nullptr;
            }
            D3D12_DESCRIPTOR_RANGE range{};
            range.RangeType = D3D12_DESCRIPTOR_RANGE_TYPE_UAV;
            range.NumDescriptors = 1;
            range.BaseShaderRegister = binding.Slot;
            range.OffsetInDescriptorsFromTableStart = static_cast<UINT>(ranges.size());
            ranges.push_back(range);
        }
        D3D12_ROOT_PARAMETER parameter{};
        parameter.ParameterType = D3D12_ROOT_PARAMETER_TYPE_DESCRIPTOR_TABLE;
        parameter.DescriptorTable = {static_cast<UINT>(ranges.size()), ranges.data()};
        parameter.ShaderVisibility = D3D12_SHADER_VISIBILITY_ALL;
        D3D12_ROOT_SIGNATURE_DESC root{};
        if (ranges.empty() == false)
        {
            root.NumParameters = 1;
            root.pParameters = &parameter;
        }
        ComPtr<ID3DBlob> serialized;
        if (FAILED(D3D12SerializeRootSignature(&root, D3D_ROOT_SIGNATURE_VERSION_1, &serialized, nullptr)))
        {
            return nullptr;
        }
        auto pipeline = CreateRef<Pipeline>();
        pipeline->Layout = spec.Layout;
        pipeline->Owner = m_Owner;
        if (FAILED(m_Device->CreateRootSignature(0, serialized->GetBufferPointer(),
            serialized->GetBufferSize(), IID_PPV_ARGS(&pipeline->Root))))
        {
            return nullptr;
        }
        D3D12_COMPUTE_PIPELINE_STATE_DESC native{};
        native.pRootSignature = pipeline->Root.Get();
        native.CS = {spec.DirectX12Bytecode.data(), spec.DirectX12Bytecode.size()};
        if (FAILED(m_Device->CreateComputePipelineState(&native, IID_PPV_ARGS(&pipeline->State))))
        {
            return nullptr;
        }
        ++m_Statistics.Pipelines;
        return pipeline;
    }

    Ref<RHIComputeResource> CreateStorageBuffer(std::size_t size, const void* initialData) override
    {
        if (CanPrepare() == false || size == 0 || size % 4 != 0 || size > m_Caps.MaxStorageBufferBytes)
        {
            return nullptr;
        }
        auto resource = CreateRef<Resource>();
        resource->Owner = m_Owner;
        resource->Size = size;
        resource->State = D3D12_RESOURCE_STATE_COMMON;
        if (initialData != nullptr)
        {
            resource->Upload = Allocate(*m_Device.Get(), BufferDescription(size, D3D12_RESOURCE_FLAG_NONE),
                D3D12_HEAP_TYPE_UPLOAD, D3D12_RESOURCE_STATE_GENERIC_READ);
            void* mapped = nullptr;
            const D3D12_RANGE read{0, 0};
            if (resource->Upload == nullptr || FAILED(resource->Upload->Map(0, &read, &mapped)))
            {
                return nullptr;
            }
            std::memcpy(mapped, initialData, size);
            resource->Upload->Unmap(0, nullptr);
        }
        resource->Native = Allocate(*m_Device.Get(),
            BufferDescription(size, D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS),
            D3D12_HEAP_TYPE_DEFAULT, resource->State);
        if (resource->Native == nullptr)
        {
            return nullptr;
        }
        ++m_Statistics.Buffers;
        m_Statistics.BufferBytes += size;
        return resource;
    }

    Ref<RHIComputeResource> CreateStorageImage3D(const RHIComputeExtent& size) override
    {
        const auto limit = m_Caps.MaxStorageTexture3DSize;
        if (CanPrepare() == false || Fits(size, {limit, limit, limit}) == false)
        {
            return nullptr;
        }
        D3D12_RESOURCE_DESC description{};
        description.Dimension = D3D12_RESOURCE_DIMENSION_TEXTURE3D;
        description.Width = size[0];
        description.Height = size[1];
        description.DepthOrArraySize = static_cast<UINT16>(size[2]);
        description.MipLevels = 1;
        description.Format = DXGI_FORMAT_R32_FLOAT;
        description.SampleDesc.Count = 1;
        description.Flags = D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS;
        auto resource = CreateRef<Resource>();
        resource->Owner = m_Owner;
        resource->Type = RHIComputeBindingType::StorageImage3D;
        resource->Native = Allocate(*m_Device.Get(), description, D3D12_HEAP_TYPE_DEFAULT, resource->State);
        if (resource->Native == nullptr)
        {
            return nullptr;
        }
        ++m_Statistics.Images;
        m_Statistics.ImageBytes += static_cast<std::uint64_t>(size[0]) * size[1] * size[2] * sizeof(float);
        return resource;
    }

    Ref<RHIComputeResource> CreateIndirectBuffer(RHIIndirectCommand command) override
    {
        const auto size = RHIIndirectCommandBytes(command);
        auto resource = std::static_pointer_cast<Resource>(CreateStorageBuffer(size, nullptr));
        if (resource == nullptr)
        {
            return nullptr;
        }
        D3D12_INDIRECT_ARGUMENT_DESC argument{};
        argument.Type = command == RHIIndirectCommand::Dispatch ?
            D3D12_INDIRECT_ARGUMENT_TYPE_DISPATCH : D3D12_INDIRECT_ARGUMENT_TYPE_DRAW;
        D3D12_COMMAND_SIGNATURE_DESC description{};
        description.ByteStride = static_cast<UINT>(size);
        description.NumArgumentDescs = 1;
        description.pArgumentDescs = &argument;
        if (FAILED(m_Device->CreateCommandSignature(&description, nullptr, IID_PPV_ARGS(&resource->m_IndirectSignature))))
        {
            return nullptr;
        }
        resource->m_IndirectType = command;
        return resource;
    }

    bool PrepareIndirect(const Ref<RHIComputeResource>& arguments) override
    {
        auto* pCommands = GetCommands();
        const auto resource = std::dynamic_pointer_cast<Resource>(arguments);
        if (pCommands == nullptr || resource == nullptr || resource->Owner != m_Owner ||
            resource->m_IndirectType.has_value() == false)
        {
            return false;
        }
        BeginBufferUse(*resource);
        Transition(*pCommands, *resource, D3D12_RESOURCE_STATE_INDIRECT_ARGUMENT);
        resource->m_PreparedFrame = GetFrame()->weak_from_this();
        GetFrame()->Retain(resource);
        return true;
    }

    bool DrawIndirect(const Ref<RHIComputeResource>& arguments) override
    {
        const auto resource = std::dynamic_pointer_cast<Resource>(arguments);
        if (IsValid() == false || resource == nullptr || resource->Owner != m_Owner ||
            resource->m_IndirectType != RHIIndirectCommand::Draw || resource->State != D3D12_RESOURCE_STATE_INDIRECT_ARGUMENT)
        {
            return false;
        }
        const auto frame = resource->m_PreparedFrame.lock();
        if (frame == nullptr || m_Host.CanDrawComputeIndirect(frame.get()) == false)
        {
            return false;
        }
        auto* pCommands = m_Host.GetActiveCommandList();
        pCommands->IASetPrimitiveTopology(D3D_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
        pCommands->ExecuteIndirect(resource->m_IndirectSignature.Get(), 1, resource->Native.Get(), 0, nullptr, 0);
        return true;
    }

    bool DrawInstanced(std::uint32_t vertices, std::uint32_t instances) override
    {
        if (IsValid() == false || m_Host.CanDrawComputeIndirect(nullptr) == false)
        {
            return false;
        }
        auto* pCommands = m_Host.GetActiveCommandList();
        pCommands->IASetPrimitiveTopology(D3D_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
        pCommands->DrawInstanced(vertices, instances, 0, 0);
        return true;
    }

    bool Dispatch(const Ref<RHIComputePipeline>& pipeline, std::span<const RHIComputeBinding> bindings,
        const RHIComputeExtent& groups) override
    {
        return DispatchInternal(pipeline, bindings, groups, nullptr);
    }

    bool DispatchIndirect(const Ref<RHIComputePipeline>& pipeline, std::span<const RHIComputeBinding> bindings,
        const Ref<RHIComputeResource>& arguments) override
    {
        const auto resource = std::dynamic_pointer_cast<Resource>(arguments);
        return GetFrame() != nullptr && resource != nullptr && resource->Owner == m_Owner &&
            resource->m_IndirectType == RHIIndirectCommand::Dispatch && resource->State == D3D12_RESOURCE_STATE_INDIRECT_ARGUMENT &&
            (m_RecordsImmediately || resource->m_PreparedFrame.lock().get() == GetFrame()) &&
            DispatchInternal(pipeline, bindings, {}, resource);
    }

    bool DispatchInternal(const Ref<RHIComputePipeline>& pipeline, std::span<const RHIComputeBinding> bindings,
        const RHIComputeExtent& groups, const Ref<Resource>& arguments)
    {
        auto* commands = GetCommands();
        const auto native = std::dynamic_pointer_cast<Pipeline>(pipeline);
        if (commands == nullptr || native == nullptr || native->Owner != m_Owner ||
            bindings.size() != native->Layout.size() || (arguments == nullptr && Fits(groups, m_Caps.MaxGroups) == false))
        {
            return false;
        }
        auto work = CreateRef<DispatchResources>();
        for (const auto& layout : native->Layout)
        {
            const auto binding = std::find_if(bindings.begin(), bindings.end(),
                [&](const auto& entry) { return entry.Slot == layout.Slot; });
            if (binding == bindings.end())
            {
                return false;
            }
            const auto resource = std::dynamic_pointer_cast<Resource>(binding->Resource);
            if (resource == nullptr || resource == arguments || resource->Owner != m_Owner || resource->Type != layout.Type ||
                std::find(work->Bindings.begin(), work->Bindings.end(), resource) != work->Bindings.end())
            {
                return false;
            }
            work->Bindings.push_back(resource);
        }
        if (work->Bindings.empty() == false)
        {
            // 同一の順序・Resource を指す Heap は不変。完了待ちの Frame も共有できる。
            const auto cached = m_LastDescriptors.lock();
            if (cached != nullptr && cached->Bindings == work->Bindings)
            {
                work = cached;
                ++m_Statistics.DescriptorReuses;
            }
            else
            {
                if (PrepareDescriptors(*work) == false)
                {
                    return false;
                }
                m_LastDescriptors = work;
                ++m_Statistics.DescriptorAllocations;
            }
        }
        GetFrame()->Retain(native);
        GetFrame()->Retain(work);
        for (const auto& resource : work->Bindings)
        {
            BeginBufferUse(*resource);
            resource->m_PreparedFrame.reset();
            UploadInitialData(*commands, *resource);
            Transition(*commands, *resource, D3D12_RESOURCE_STATE_UNORDERED_ACCESS);
            if (resource->Type == RHIComputeBindingType::StorageImage3D)
            {
                std::erase_if(m_StorageImages, [&](const auto& image)
                {
                    const auto live = image.lock();
                    return live == nullptr || live == resource;
                });
                m_StorageImages.push_back(resource);
            }
        }
        commands->SetPipelineState(native->State.Get());
        commands->SetComputeRootSignature(native->Root.Get());
        if (work->Heap != nullptr)
        {
            ID3D12DescriptorHeap* heaps[] = {work->Heap.Get()};
            commands->SetDescriptorHeaps(1, heaps);
            commands->SetComputeRootDescriptorTable(0, work->Heap->GetGPUDescriptorHandleForHeapStart());
        }
        if (arguments != nullptr)
        {
            // 準備の後に送信されていると、Bufferの状態も、準備したときの保持も、この命令まで続かない。
            BeginBufferUse(*arguments);
            Transition(*commands, *arguments, D3D12_RESOURCE_STATE_INDIRECT_ARGUMENT);
            GetFrame()->Retain(arguments);
            commands->ExecuteIndirect(arguments->m_IndirectSignature.Get(), 1, arguments->Native.Get(), 0, nullptr, 0);
        }
        else
        {
            commands->Dispatch(groups[0], groups[1], groups[2]);
        }
        ++m_Statistics.Dispatches;
        m_Host.OnComputeDispatched();
        return true;
    }

    bool Barrier(RHIComputeConsumer consumer) override
    {
        auto* commands = GetCommands();
        if (commands == nullptr)
        {
            return false;
        }
        switch (consumer)
        {
        case RHIComputeConsumer::Storage:
        case RHIComputeConsumer::GraphicsStorage:
        {
            // UAV状態を維持するDispatch間でもShader書き込みを順序付けます。
            D3D12_RESOURCE_BARRIER barrier{};
            barrier.Type = D3D12_RESOURCE_BARRIER_TYPE_UAV;
            commands->ResourceBarrier(1, &barrier);
            break;
        }
        case RHIComputeConsumer::TextureSampling:
            for (const auto& image : m_StorageImages)
            {
                if (const auto resource = image.lock())
                {
                    Transition(*commands, *resource, D3D12_RESOURCE_STATE_ALL_SHADER_RESOURCE);
                }
            }
            m_StorageImages.clear();
            break;
        case RHIComputeConsumer::BufferReadback:
            // RequestBufferReadbackが指定したBufferだけをCOPY_SOURCEへ遷移します。
            break;
        default:
            return false;
        }
        ++m_Statistics.BarrierCalls;
        return true;
    }

    Ref<RHIComputeReadback> RequestBufferReadback(const Ref<RHIComputeResource>& resource,
        std::size_t offset, std::size_t size) override
    {
        auto* commands = GetCommands();
        const auto source = std::dynamic_pointer_cast<Resource>(resource);
        if (commands == nullptr || source == nullptr || source->Owner != m_Owner ||
            source->Type != RHIComputeBindingType::StorageBuffer ||
            size == 0 || offset > source->Size || size > source->Size - offset)
        {
            return nullptr;
        }
        auto ticket = CreateRef<Readback>();
        ticket->Size = size;
        ticket->Progress = GetFrame()->GetProgress();
        ticket->Staging = Allocate(*m_Device.Get(), BufferDescription(size, D3D12_RESOURCE_FLAG_NONE),
            D3D12_HEAP_TYPE_READBACK, D3D12_RESOURCE_STATE_COPY_DEST);
        if (ticket->Staging == nullptr)
        {
            return nullptr;
        }
        GetFrame()->Retain(source);
        GetFrame()->OnCompletion([ticket](bool completed)
        {
            ticket->Status = completed ? RHIComputeReadbackStatus::Ready : RHIComputeReadbackStatus::Failed;
        });
        BeginBufferUse(*source);
        UploadInitialData(*commands, *source);
        Transition(*commands, *source, D3D12_RESOURCE_STATE_COPY_SOURCE);
        commands->CopyBufferRegion(ticket->Staging.Get(), 0, source->Native.Get(), offset, size);
        ++m_Statistics.Readbacks;
        m_Statistics.ReadbackBytes += size;
        return ticket;
    }

private:
    // 初期データは、最初に使う命令の直前に1回だけ転送します。転送元は、そのFrameが完了まで所有します。
    void UploadInitialData(ID3D12GraphicsCommandList& commands, Resource& resource)
    {
        if (resource.Upload == nullptr)
        {
            return;
        }
        Transition(commands, resource, D3D12_RESOURCE_STATE_COPY_DEST);
        commands.CopyBufferRegion(resource.Native.Get(), 0, resource.Upload.Get(), 0, resource.Size);
        GetFrame()->Retain(CreateRef<ComPtr<ID3D12Resource>>(std::move(resource.Upload)));
    }

    void BeginBufferUse(Resource& resource)
    {
        // 送信の単位が変わると、それまでに使ったBufferの状態も失効します。
        const auto* pFrame = GetFrame();
        if (m_UsedFrame.lock().get() != pFrame)
        {
            m_UsedBuffers.clear();
            m_UsedFrame = pFrame->weak_from_this();
        }
        if (resource.Type == RHIComputeBindingType::StorageBuffer &&
            std::find(m_UsedBuffers.begin(), m_UsedBuffers.end(), &resource) == m_UsedBuffers.end())
        {
            // BufferはExecuteCommandListsの境界でCOMMONへdecayします。
            // 同じFrame内では直前に記録したStateから遷移を続けます。
            resource.State = D3D12_RESOURCE_STATE_COMMON;
            m_UsedBuffers.push_back(&resource);
        }
    }

    bool IsValid() const
    {
        return m_Identity.IsLive() && m_Host.GetIdentity().IsLive();
    }
    bool CanPrepare() const { return IsValid() && m_Host.CanPrepareComputeResources(); }
    ID3D12GraphicsCommandList* GetCommands() const
    {
        return GetFrame() != nullptr ? m_Host.GetComputeCommandList() : nullptr;
    }
    // QueueFrameの実行中は予約したFrame、それ以外はHostが直接記録を許すFrameです。
    RHIExplicitComputeFrame* GetFrame() const
    {
        if (IsValid() == false)
        {
            return nullptr;
        }
        return m_ActiveFrame != nullptr ? m_ActiveFrame : m_Host.GetImmediateComputeFrame();
    }

    bool PrepareDescriptors(DispatchResources& work)
    {
        D3D12_DESCRIPTOR_HEAP_DESC description{};
        description.Type = D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV;
        description.NumDescriptors = static_cast<UINT>(work.Bindings.size());
        description.Flags = D3D12_DESCRIPTOR_HEAP_FLAG_SHADER_VISIBLE;
        if (FAILED(m_Device->CreateDescriptorHeap(&description, IID_PPV_ARGS(&work.Heap))))
        {
            return false;
        }
        auto slot = work.Heap->GetCPUDescriptorHandleForHeapStart();
        const UINT stride = m_Device->GetDescriptorHandleIncrementSize(description.Type);
        for (const auto& resource : work.Bindings)
        {
            D3D12_UNORDERED_ACCESS_VIEW_DESC uav{};
            if (resource->Type == RHIComputeBindingType::StorageBuffer)
            {
                uav.Format = DXGI_FORMAT_R32_TYPELESS;
                uav.ViewDimension = D3D12_UAV_DIMENSION_BUFFER;
                uav.Buffer.NumElements = static_cast<UINT>(resource->Size / 4);
                uav.Buffer.Flags = D3D12_BUFFER_UAV_FLAG_RAW;
            }
            else
            {
                uav.Format = DXGI_FORMAT_R32_FLOAT;
                uav.ViewDimension = D3D12_UAV_DIMENSION_TEXTURE3D;
                uav.Texture3D.WSize = resource->Native->GetDesc().DepthOrArraySize;
            }
            m_Device->CreateUnorderedAccessView(resource->Native.Get(), nullptr, &uav, slot);
            slot.ptr += stride;
        }
        return true;
    }

    std::weak_ptr<DispatchResources> m_LastDescriptors;
    DX12ComputeHost& m_Host;
    RHIContextIdentity m_Identity;
    ComPtr<ID3D12Device> m_Device;
    RHIComputeCapabilities m_Caps;
    Ref<ComputeOwner> m_Owner = CreateRef<ComputeOwner>();
    RHIExplicitComputeFrame* m_ActiveFrame = nullptr;
    // 所有はしません。記録したFrameが、GPUの完了まで保持します。
    std::vector<std::weak_ptr<Resource>> m_StorageImages;
    std::vector<Resource*> m_UsedBuffers;
    std::weak_ptr<const RHIExplicitComputeFrame> m_UsedFrame;
    bool m_RecordsImmediately = false;
};
} // namespace

RHIComputeCapabilities QueryDX12ComputeCapabilities(ID3D12Device* pDevice)
{
    return Capabilities(pDevice);
}

ID3D12Resource* GetDX12ComputeTexture(const Ref<RHIComputeResource>& resource, ID3D12Device* device)
{
    const auto native = std::dynamic_pointer_cast<Resource>(resource);
    ComPtr<ID3D12Device> owner;
    if (native == nullptr || native->Type != RHIComputeBindingType::StorageImage3D ||
        FAILED(native->Native->GetDevice(IID_PPV_ARGS(&owner))) || owner.Get() != device)
    {
        return nullptr;
    }
    return native->Native.Get();
}

Ref<RHIComputeCommandEncoder> CreateDX12ComputeCommandEncoder(DX12ComputeHost& host)
{
    const bool isSupported = host.GetIdentity().IsLive() && Capabilities(host.GetNativeDevice()).Supported;
    return isSupported ? CreateRef<DX12Encoder>(host) : nullptr;
}
} // namespace Raven
