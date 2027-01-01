#include "DX12ComputeContext.h"

#include "DX12Compute.h"
#include "Raven/Renderer/RHI/RHIExplicitComputeFrame.h"

#include <d3d12sdklayers.h>
#include <dxgi1_6.h>
#include <wrl/client.h>

#include <algorithm>
#include <cstdio>
#include <deque>
#include <limits>
#include <utility>
#include <vector>

namespace Raven
{
namespace
{
using Microsoft::WRL::ComPtr;

// Debug Layerが保存したメッセージを、溜まるたびに取り出して渡します。
class ValidationReporter
{
public:
    ValidationReporter() = default;
    ValidationReporter(ComPtr<ID3D12InfoQueue> queue, std::function<void(std::string_view)> callback)
        : m_Queue(std::move(queue)), m_Callback(std::move(callback))
    {
    }

    void Report() const
    {
        if (m_Queue == nullptr)
        {
            return;
        }
        const UINT64 count = m_Queue->GetNumStoredMessagesAllowedByRetrievalFilter();
        for (UINT64 index = 0; index < count; ++index)
        {
            SIZE_T size = 0;
            if (FAILED(m_Queue->GetMessage(index, nullptr, &size)) || size < sizeof(D3D12_MESSAGE))
            {
                continue;
            }
            std::vector<std::max_align_t> storage(size / sizeof(std::max_align_t) + 1);
            auto* pMessage = reinterpret_cast<D3D12_MESSAGE*>(storage.data());
            if (FAILED(m_Queue->GetMessage(index, pMessage, &size)) || IsReported(pMessage->Severity) == false)
            {
                continue;
            }
            const char* pText = pMessage->pDescription != nullptr ? pMessage->pDescription : "";
            if (m_Callback != nullptr)
            {
                m_Callback(pText);
            }
            else
            {
                std::fprintf(stderr, "[DX12 Validation] %s\n", pText);
            }
        }
        m_Queue->ClearStoredMessages();
    }

private:
    static bool IsReported(D3D12_MESSAGE_SEVERITY severity)
    {
        return severity == D3D12_MESSAGE_SEVERITY_CORRUPTION || severity == D3D12_MESSAGE_SEVERITY_ERROR ||
            severity == D3D12_MESSAGE_SEVERITY_WARNING;
    }

    ComPtr<ID3D12InfoQueue> m_Queue;
    std::function<void(std::string_view)> m_Callback;
};

// WARPは「Microsoft Basic Render Driver」として、ソフトウェアの印なしで列挙される場合もあります。
// 判別に使うIDは、Microsoftの説明（DXGI Overview）にある値です。
bool IsSoftwareAdapter(const DXGI_ADAPTER_DESC1& description)
{
    constexpr UINT MicrosoftVendorId = 0x1414;
    constexpr UINT BasicRenderDeviceId = 0x8c;
    return (description.Flags & DXGI_ADAPTER_FLAG_SOFTWARE) != 0 ||
        (description.VendorId == MicrosoftVendorId && description.DeviceId == BasicRenderDeviceId);
}

std::string ToUtf8(const wchar_t* pText)
{
    const int size = WideCharToMultiByte(CP_UTF8, 0, pText, -1, nullptr, 0, nullptr, nullptr);
    if (size <= 1)
    {
        return {};
    }
    std::string text(static_cast<std::size_t>(size), '\0');
    WideCharToMultiByte(CP_UTF8, 0, pText, -1, text.data(), size, nullptr, nullptr);
    text.pop_back();
    return text;
}

ComPtr<ID3D12Device> CreateDevice(IDXGIAdapter1* pAdapter)
{
    ComPtr<ID3D12Device> device;
    if (FAILED(D3D12CreateDevice(pAdapter, D3D_FEATURE_LEVEL_11_0, IID_PPV_ARGS(&device))))
    {
        return {};
    }
    D3D12_FEATURE_DATA_SHADER_MODEL model{D3D_SHADER_MODEL_6_0};
    if (FAILED(device->CheckFeatureSupport(D3D12_FEATURE_SHADER_MODEL, &model, sizeof(model))) ||
        model.HighestShaderModel < D3D_SHADER_MODEL_6_0)
    {
        return {};
    }
    return device;
}

struct SelectedDevice
{
    ComPtr<ID3D12Device> m_Device;
    std::string m_Name;
};

DX12ComputeError SelectDevice(IDXGIFactory6& factory, bool isWarpAllowed, SelectedDevice& selected)
{
    DX12ComputeError error = DX12ComputeError::SoftwareDeviceOnly;
    ComPtr<IDXGIAdapter1> adapter;
    for (UINT index = 0; SUCCEEDED(factory.EnumAdapterByGpuPreference(index, DXGI_GPU_PREFERENCE_HIGH_PERFORMANCE,
        IID_PPV_ARGS(adapter.ReleaseAndGetAddressOf()))); ++index)
    {
        DXGI_ADAPTER_DESC1 description{};
        if (FAILED(adapter->GetDesc1(&description)) || IsSoftwareAdapter(description))
        {
            continue;
        }
        selected.m_Device = CreateDevice(adapter.Get());
        if (selected.m_Device != nullptr)
        {
            selected.m_Name = ToUtf8(description.Description);
            return DX12ComputeError::None;
        }
        error = DX12ComputeError::DeviceUnavailable;
    }
    if (isWarpAllowed == false)
    {
        return error;
    }
    DXGI_ADAPTER_DESC1 description{};
    if (FAILED(factory.EnumWarpAdapter(IID_PPV_ARGS(adapter.ReleaseAndGetAddressOf()))) ||
        FAILED(adapter->GetDesc1(&description)))
    {
        return DX12ComputeError::DeviceUnavailable;
    }
    selected.m_Device = CreateDevice(adapter.Get());
    selected.m_Name = ToUtf8(description.Description);
    return selected.m_Device != nullptr ? DX12ComputeError::None : DX12ComputeError::DeviceUnavailable;
}

// 1回の送信に使う命令リストです。完了後に再利用します。
struct Submission
{
    ComPtr<ID3D12CommandAllocator> m_Allocator;
    ComPtr<ID3D12GraphicsCommandList> m_Commands;
    std::uint64_t m_FenceValue = 0;
    Ref<RHIExplicitComputeFrame> m_Frame;
};

class StandaloneContext final : public DX12ComputeContext, public DX12ComputeHost, public RHIComputeProgress,
    public std::enable_shared_from_this<StandaloneContext>
{
public:
    StandaloneContext(SelectedDevice selected, ValidationReporter reporter)
        : m_Device(std::move(selected.m_Device)), m_Name(std::move(selected.m_Name)), m_Reporter(std::move(reporter))
    {
    }

    ~StandaloneContext() override
    {
        if (m_Event != nullptr)
        {
            SubmitOpen();
            while (m_InFlight.empty() == false && CollectOldest(true))
            {
            }
            // Encoderは、ここから先の命令を受け付けません。
            m_Lifetime.reset();
            if (m_Abandoned.empty() == false)
            {
                // 完了を確認できなかった命令が、まだ参照しているResourceを先に解放しないようにします。
                WaitForIdle();
            }
            CloseHandle(m_Event);
        }
        m_Reporter.Report();
    }

    bool Initialize()
    {
        D3D12_COMMAND_QUEUE_DESC description{};
        description.Type = D3D12_COMMAND_LIST_TYPE_DIRECT;
        if (FAILED(m_Device->CreateCommandQueue(&description, IID_PPV_ARGS(&m_Queue))) ||
            FAILED(m_Device->CreateFence(0, D3D12_FENCE_FLAG_NONE, IID_PPV_ARGS(&m_Fence))))
        {
            return false;
        }
        m_Event = CreateEventW(nullptr, FALSE, FALSE, nullptr);
        return m_Event != nullptr;
    }

    // Deviceの喪失は、命令やResourceの作成の失敗として先に現れる場合があるため、送信を待たずに確認します。
    bool IsValid() const override { return m_Lifetime != nullptr && SUCCEEDED(m_Device->GetDeviceRemovedReason()); }
    const std::string& GetDeviceName() const override { return m_Name; }

    RHIComputeCapabilities GetCapabilities() const override
    {
        if (IsValid() == false)
        {
            return {};
        }
        auto capabilities = QueryDX12ComputeCapabilities(m_Device.Get());
        // 描画を持たないため、計算の結果を使う間接描画はできません。
        capabilities.SupportsIndirectDraw = false;
        return capabilities;
    }

    Ref<RHIComputeCommandEncoder> CreateCommandEncoder() override
    {
        return IsValid() ? CreateDX12ComputeCommandEncoder(*this) : nullptr;
    }

    bool Submit() override
    {
        if (m_MeasurementDepth != 0)
        {
            return false;
        }
        if (IsValid() == false)
        {
            Fail();
            return false;
        }
        return SubmitOpen();
    }

    // DX12ComputeHost
    RHIContextIdentity GetIdentity() const override { return {m_Lifetime, m_Lifetime}; }
    ID3D12Device* GetNativeDevice() const override { return m_Device.Get(); }
    bool CanPrepareComputeResources() const override { return IsValid(); }
    bool QueueComputeWork(const Ref<RHIComputeFrameWork>&) override { return false; }
    bool RecordsComputeImmediately() const override { return true; }
    bool CanDrawComputeIndirect(const RHIComputeFrameWork*) const override { return false; }
    ID3D12GraphicsCommandList* GetActiveCommandList() const override { return nullptr; }
    ID3D12GraphicsCommandList* GetComputeCommandList() const override { return m_Open.m_Commands.Get(); }

    bool GetGraphicsTimestampFrequency(std::uint64_t& frequency) const override
    {
        return SUCCEEDED(m_Queue->GetTimestampFrequency(&frequency));
    }

    RHIExplicitComputeFrame* GetImmediateComputeFrame() override
    {
        if (m_Open.m_Frame == nullptr && IsValid())
        {
            BeginRecording();
        }
        return m_Open.m_Frame.get();
    }

    void OnComputeDispatched() override
    {
        ++m_PendingDispatches;
        SubmitWhenFull();
    }

    void BeginComputeMeasurement() override { ++m_MeasurementDepth; }

    void EndComputeMeasurement() override
    {
        --m_MeasurementDepth;
        SubmitWhenFull();
    }

    // RHIComputeProgress
    void Advance() override
    {
        if (m_MeasurementDepth == 0)
        {
            SubmitOpen();
        }
        while (m_InFlight.empty() == false && CollectOldest(false))
        {
        }
        m_Reporter.Report();
    }

private:
    // Deviceが失われると、Fenceの値はこの値になります。
    static constexpr std::uint64_t RemovedFenceValue = std::numeric_limits<std::uint64_t>::max();

    void SubmitWhenFull()
    {
        if (m_MeasurementDepth == 0 && m_PendingDispatches >= MaximumPendingDispatches)
        {
            SubmitOpen();
        }
    }

    // 命令リストは、記録を始められる状態で返します。
    bool PrepareSubmission(Submission& submission)
    {
        if (m_Free.empty() == false)
        {
            submission = std::move(m_Free.back());
            m_Free.pop_back();
            return SUCCEEDED(submission.m_Allocator->Reset()) &&
                SUCCEEDED(submission.m_Commands->Reset(submission.m_Allocator.Get(), nullptr));
        }
        return SUCCEEDED(m_Device->CreateCommandAllocator(D3D12_COMMAND_LIST_TYPE_DIRECT, IID_PPV_ARGS(&submission.m_Allocator))) &&
            SUCCEEDED(m_Device->CreateCommandList(0, D3D12_COMMAND_LIST_TYPE_DIRECT, submission.m_Allocator.Get(), nullptr,
                IID_PPV_ARGS(&submission.m_Commands)));
    }

    void BeginRecording()
    {
        while (m_InFlight.empty() == false && CollectOldest(false))
        {
        }
        if (m_InFlight.size() >= MaximumSubmissionsInFlight)
        {
            CollectOldest(true);
        }
        if (IsValid() == false)
        {
            return;
        }
        Submission submission;
        if (PrepareSubmission(submission) == false)
        {
            Fail();
            return;
        }
        // 前の送信で書いた値が、この送信から必ず見えるようにします。送信をまたぐ順序は文書に記載がないため、明示します。
        D3D12_RESOURCE_BARRIER barrier{};
        barrier.Type = D3D12_RESOURCE_BARRIER_TYPE_UAV;
        submission.m_Commands->ResourceBarrier(1, &barrier);
        submission.m_Frame = CreateRef<RHIExplicitComputeFrame>(nullptr, weak_from_this());
        m_Open = std::move(submission);
    }

    bool SubmitOpen()
    {
        if (m_Open.m_Frame == nullptr)
        {
            return IsValid();
        }
        m_PendingDispatches = 0;
        if (FAILED(m_Open.m_Commands->Close()))
        {
            Fail();
            return false;
        }
        ID3D12CommandList* pCommands = m_Open.m_Commands.Get();
        m_Queue->ExecuteCommandLists(1, &pCommands);
        m_Open.m_FenceValue = ++m_LastFenceValue;
        if (FAILED(m_Queue->Signal(m_Fence.Get(), m_Open.m_FenceValue)))
        {
            Fail();
            return false;
        }
        m_InFlight.push_back(std::exchange(m_Open, {}));
        return true;
    }

    // 最も古い送信が完了していれば回収します。まだなら、shouldWaitのときだけ待ちます。回収した場合だけtrueです。
    bool CollectOldest(bool shouldWait)
    {
        const std::uint64_t value = m_InFlight.front().m_FenceValue;
        if (m_Fence->GetCompletedValue() < value)
        {
            if (shouldWait == false)
            {
                return false;
            }
            if (FAILED(m_Fence->SetEventOnCompletion(value, m_Event)) ||
                WaitForSingleObject(m_Event, static_cast<DWORD>(WaitTimeout.count())) != WAIT_OBJECT_0)
            {
                Fail();
                return false;
            }
        }
        if (m_Fence->GetCompletedValue() == RemovedFenceValue)
        {
            Fail();
            return false;
        }
        Submission submission = std::move(m_InFlight.front());
        m_InFlight.pop_front();
        std::exchange(submission.m_Frame, nullptr)->Complete(true);
        m_Free.push_back(std::move(submission));
        return true;
    }

    // 以後の作成と命令を止め、未完了の結果を失敗にします。GPUが使う可能性のあるResourceは、破棄まで保持します。
    void Fail()
    {
        m_Lifetime.reset();
        m_PendingDispatches = 0;
        if (m_Open.m_Frame != nullptr)
        {
            m_Abandoned.push_back(std::exchange(m_Open, {}));
        }
        while (m_InFlight.empty() == false)
        {
            m_Abandoned.push_back(std::move(m_InFlight.front()));
            m_InFlight.pop_front();
        }
        for (const auto& submission : m_Abandoned)
        {
            submission.m_Frame->Complete(false);
        }
        // 失敗の後は結果の確認が続かない場合があるため、原因のメッセージをここで渡します。
        m_Reporter.Report();
    }

    // 送った命令がすべて終わるまで待ちます。応答しないGPUはWindowsが止め、Deviceの喪失としてFenceが完了します。
    void WaitForIdle()
    {
        const std::uint64_t value = ++m_LastFenceValue;
        // 時間切れになった待機が残した通知を消してから待ちます。
        ResetEvent(m_Event);
        if (SUCCEEDED(m_Device->GetDeviceRemovedReason()) && SUCCEEDED(m_Queue->Signal(m_Fence.Get(), value)))
        {
            while (m_Fence->GetCompletedValue() < value && SUCCEEDED(m_Fence->SetEventOnCompletion(value, m_Event)))
            {
                WaitForSingleObject(m_Event, INFINITE);
            }
        }
    }

    ComPtr<ID3D12Device> m_Device;
    std::string m_Name;
    ValidationReporter m_Reporter;
    ComPtr<ID3D12CommandQueue> m_Queue;
    ComPtr<ID3D12Fence> m_Fence;
    HANDLE m_Event = nullptr;
    std::uint64_t m_LastFenceValue = 0;
    RHILifetimeToken m_Lifetime = CreateRHILifetimeToken();
    Submission m_Open;
    std::deque<Submission> m_InFlight;
    std::vector<Submission> m_Free;
    std::vector<Submission> m_Abandoned;
    std::uint32_t m_PendingDispatches = 0;
    std::uint32_t m_MeasurementDepth = 0;
};
} // namespace

Ref<DX12ComputeContext> DX12ComputeContext::Create(const DX12ComputeContextSpecification& specification,
    DX12ComputeError* pError)
{
    const auto fail = [&](DX12ComputeError error) -> Ref<DX12ComputeContext>
    {
        if (pError != nullptr)
        {
            *pError = error;
        }
        return nullptr;
    };
    if (specification.m_IsValidationEnabled)
    {
        // Deviceを作る前に有効にする必要があります。
        ComPtr<ID3D12Debug> debug;
        if (FAILED(D3D12GetDebugInterface(IID_PPV_ARGS(&debug))))
        {
            return fail(DX12ComputeError::ValidationUnavailable);
        }
        debug->EnableDebugLayer();
    }
    ComPtr<IDXGIFactory6> factory;
    if (FAILED(CreateDXGIFactory2(0, IID_PPV_ARGS(&factory))))
    {
        return fail(DX12ComputeError::FactoryUnavailable);
    }
    SelectedDevice selected;
    const DX12ComputeError error = SelectDevice(*factory.Get(), specification.m_IsWarpAllowed, selected);
    if (error != DX12ComputeError::None)
    {
        return fail(error);
    }
    ValidationReporter reporter;
    if (specification.m_IsValidationEnabled)
    {
        ComPtr<ID3D12InfoQueue> queue;
        if (FAILED(selected.m_Device.As(&queue)))
        {
            return fail(DX12ComputeError::ValidationUnavailable);
        }
        reporter = ValidationReporter(std::move(queue), specification.m_ValidationCallback);
    }
    auto context = CreateRef<StandaloneContext>(std::move(selected), std::move(reporter));
    if (context->Initialize() == false)
    {
        return fail(DX12ComputeError::DeviceUnavailable);
    }
    if (pError != nullptr)
    {
        *pError = DX12ComputeError::None;
    }
    return context;
}

} // namespace Raven
