// PGB05 / PGB06: Raven::PhysicsGPUDX12だけで、ウィンドウを使わずにGPU計算を実行する。
// GPUがない環境ではWARP（CPUで動くMicrosoftの実装）で実行する。GPU実機の確認の代わりにはならない。
#include "GPUBackendBenchmark.h"
#include "GPUBackendComparison.h"
#include "StandaloneContextTests.h"

#include "Raven/Platform/DirectX12/DX12ComputeContext.h"

#include <d3d12.h>
#include <dxgi.h>
#include <wrl/client.h>

#include <cstdio>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <limits>
#include <string>
#include <vector>

namespace Physics = Raven::ph;
using Shader = Physics::GPUPhysicsShader;
using Format = Physics::GPUPhysicsShaderFormat;
using Execution = Physics::SPHExecution;
using Mode = Physics::PhysicsExecutionMode;
using Microsoft::WRL::ComPtr;

namespace
{
struct DX12Backend
{
    using Context = Raven::DX12ComputeContext;
    static Raven::Ref<Context> CreateContext();
    static Execution::GpuDevice MakeSphDevice(const Raven::Ref<Context>& context);
    static Raven::RHIComputePipelineSpecification LoadTestShader(const char* pName);
    static std::vector<StandaloneContextTests::ContextFailure> GetFailures();

    inline static int s_Submissions = 0;
    inline static int s_Waits = 0;
    inline static bool s_IsCompletionHidden = false;
    inline static bool s_IsWaitTimingOut = false;
};
using Context = DX12Backend::Context;

// 送信と待機の関数を、このテストの関数で置き換える。通常は元の関数をそのまま呼び、必要なときだけ失敗を返す。
struct DX12Faults
{
    using Execute = void(STDMETHODCALLTYPE*)(ID3D12CommandQueue*, UINT, ID3D12CommandList* const*);
    using Signal = HRESULT(STDMETHODCALLTYPE*)(ID3D12CommandQueue*, ID3D12Fence*, UINT64);
    using GetCompletedValue = UINT64(STDMETHODCALLTYPE*)(ID3D12Fence*);
    using SetEventOnCompletion = HRESULT(STDMETHODCALLTYPE*)(ID3D12Fence*, UINT64, HANDLE);
    Execute m_pExecute = nullptr;
    Signal m_pSignal = nullptr;
    GetCompletedValue m_pGetCompletedValue = nullptr;
    SetEventOnCompletion m_pSetEventOnCompletion = nullptr;
    HRESULT m_SignalResult = S_OK;
    bool m_IsFenceRemoved = false;
};
DX12Faults g_Faults;

void STDMETHODCALLTYPE ExecuteCommandLists(ID3D12CommandQueue* pQueue, UINT count, ID3D12CommandList* const* ppLists)
{
    ++DX12Backend::s_Submissions;
    g_Faults.m_pExecute(pQueue, count, ppLists);
}

HRESULT STDMETHODCALLTYPE SignalQueue(ID3D12CommandQueue* pQueue, ID3D12Fence* pFence, UINT64 value)
{
    return FAILED(g_Faults.m_SignalResult) ? g_Faults.m_SignalResult : g_Faults.m_pSignal(pQueue, pFence, value);
}

UINT64 STDMETHODCALLTYPE GetFenceValue(ID3D12Fence* pFence)
{
    if (DX12Backend::s_IsCompletionHidden)
    {
        return 0;
    }
    return g_Faults.m_IsFenceRemoved ? std::numeric_limits<UINT64>::max() : g_Faults.m_pGetCompletedValue(pFence);
}

HRESULT STDMETHODCALLTYPE SetFenceEvent(ID3D12Fence* pFence, UINT64 value, HANDLE event)
{
    ++DX12Backend::s_Waits;
    // 時間切れは、通知を設定しないことで起こす。待つ側は、実際に上限の時間まで待つ。
    return DX12Backend::s_IsWaitTimingOut ? S_OK : g_Faults.m_pSetEventOnCompletion(pFence, value, event);
}

// 関数表の1項目を書き換え、元の関数を返す。関数表は同じ種類のオブジェクトで共有される。
template <typename Function>
void Replace(IUnknown* pObject, std::size_t slot, Function pReplacement, Function& pOriginal)
{
    void** pEntry = *reinterpret_cast<void***>(pObject) + slot;
    if (*pEntry == reinterpret_cast<void*>(pReplacement))
    {
        return;
    }
    DWORD protection = 0;
    Check(VirtualProtect(pEntry, sizeof(void*), PAGE_READWRITE, &protection) != FALSE, "patch a DirectX 12 function");
    pOriginal = reinterpret_cast<Function>(*pEntry);
    *pEntry = reinterpret_cast<void*>(pReplacement);
    VirtualProtect(pEntry, sizeof(void*), protection, &protection);
}

void ReplaceFunctions(ID3D12Device* pDevice)
{
    // d3d12.hの宣言の順に数えた位置。
    constexpr std::size_t ExecuteCommandListsSlot = 10;
    constexpr std::size_t SignalSlot = 14;
    constexpr std::size_t GetCompletedValueSlot = 8;
    constexpr std::size_t SetEventOnCompletionSlot = 9;
    D3D12_COMMAND_QUEUE_DESC description{};
    description.Type = D3D12_COMMAND_LIST_TYPE_DIRECT;
    ComPtr<ID3D12CommandQueue> queue;
    ComPtr<ID3D12Fence> fence;
    Check(SUCCEEDED(pDevice->CreateCommandQueue(&description, IID_PPV_ARGS(&queue))) &&
        SUCCEEDED(pDevice->CreateFence(0, D3D12_FENCE_FLAG_NONE, IID_PPV_ARGS(&fence))), "objects to patch");
    Replace(queue.Get(), ExecuteCommandListsSlot, &ExecuteCommandLists, g_Faults.m_pExecute);
    Replace(queue.Get(), SignalSlot, &SignalQueue, g_Faults.m_pSignal);
    Replace(fence.Get(), GetCompletedValueSlot, &GetFenceValue, g_Faults.m_pGetCompletedValue);
    Replace(fence.Get(), SetEventOnCompletionSlot, &SetFenceEvent, g_Faults.m_pSetEventOnCompletion);
}

const std::filesystem::path BinaryDirectory = RAVEN_PHYSICS_SHADER_BINARY_DIRECTORY;
const std::filesystem::path SourceDirectory = RAVEN_PHYSICS_SHADER_DIRECTORY;
int g_ValidationMessages = 0;
bool g_IsValidationAvailable = true;

Raven::Ref<Context> DX12Backend::CreateContext()
{
    Raven::DX12ComputeContextSpecification specification;
    specification.m_IsWarpAllowed = true;
    specification.m_IsValidationEnabled = g_IsValidationAvailable;
    specification.m_ValidationCallback = [](std::string_view message)
    {
        ++g_ValidationMessages;
        std::fprintf(stderr, "validation: %.*s\n", static_cast<int>(message.size()), message.data());
    };
    Raven::DX12ComputeError error = Raven::DX12ComputeError::None;
    auto context = Context::Create(specification, &error);
    if (error == Raven::DX12ComputeError::ValidationUnavailable)
    {
        std::printf("DirectX 12 debug layer is not available; continuing without it\n");
        g_IsValidationAvailable = false;
        specification.m_IsValidationEnabled = false;
        context = Context::Create(specification, &error);
    }
    Check(context != nullptr && error == Raven::DX12ComputeError::None && context->IsValid(), "create a DirectX 12 context");
    return context;
}

Raven::RHIComputePipelineSpecification Load(Shader shader)
{
    const auto specification = Physics::LoadGPUPhysicsShaderBinary(BinaryDirectory, shader, Format::DirectX12Bytecode, SourceDirectory);
    Check(specification.has_value(), "load a compiled shader");
    return *specification;
}

Execution::GpuDevice DX12Backend::MakeSphDevice(const Raven::Ref<Context>& context)
{
    return {context->CreateCommandEncoder(), context->GetCapabilities(), {}, std::nullopt,
        Physics::LoadGPUSPHShaderBinaries(BinaryDirectory, Format::DirectX12Bytecode, SourceDirectory)};
}

Raven::RHIComputePipelineSpecification DX12Backend::LoadTestShader(const char* pName)
{
    std::ifstream file(std::filesystem::path(RAVEN_PHYSICS_TEST_SHADER_DIRECTORY) / (std::string(pName) + ".dxil"), std::ios::binary);
    const std::string bytes{std::istreambuf_iterator<char>(file), std::istreambuf_iterator<char>()};
    Raven::RHIComputePipelineSpecification specification;
    specification.DirectX12Bytecode.resize(bytes.size());
    std::memcpy(specification.DirectX12Bytecode.data(), bytes.data(), bytes.size());
    specification.Layout = {{0, Raven::RHIComputeBindingType::StorageBuffer, Raven::RHIComputeAccess::ReadWrite}};
    return specification;
}

std::vector<StandaloneContextTests::ContextFailure> DX12Backend::GetFailures()
{
    const auto setSignalResult = [](HRESULT value)
    {
        return [value](bool isActive) { g_Faults.m_SignalResult = isActive ? value : S_OK; };
    };
    return {
        {"submission failure", setSignalResult(E_OUTOFMEMORY)},
        {"device removed on submission", setSignalResult(DXGI_ERROR_DEVICE_REMOVED)},
        {"device removed while polling", [](bool isActive) { g_Faults.m_IsFenceRemoved = isActive; }}};
}

void TestSelection()
{
    Raven::DX12ComputeContextSpecification specification;
    // Debug Layerは、プロセスで最初のDeviceより前に有効にする必要がある。
    DX12Backend::CreateContext();
    specification.m_IsValidationEnabled = g_IsValidationAvailable;
    Raven::DX12ComputeError error = Raven::DX12ComputeError::None;
    const auto context = Context::Create(specification, &error);
    // 既定では、WARPを選ばない。GPUのある環境では成功する。
    Check(context != nullptr ? error == Raven::DX12ComputeError::None : error == Raven::DX12ComputeError::SoftwareDeviceOnly,
        "WARP needs permission");
}

// テストと同じDeviceを取り出す。DirectX 12は、プロセス内では同じGPUへ同じDeviceを返す。
ComPtr<ID3D12Device> g_LastDevice;

// 関数の戻り値だけでなく、Deviceを実際に失わせた場合も確認する。
void TestRemovedDevice()
{
    Execution automatic;
    // Deviceを失わせると、そのことを知らせるメッセージが届く。失ったDeviceを破棄するまでの件数は検査しない。
    const int messages = g_ValidationMessages;
    {
        const auto context = DX12Backend::CreateContext();
        auto device = DX12Backend::MakeSphDevice(context);
        Check(automatic.Initialize(StandaloneContextTests::MakeParticles(), StandaloneContextTests::MakeSettings(),
            StandaloneContextTests::Step, Mode::Auto, &device) && automatic.Advance(2) &&
            automatic.GetBackend() == Execution::Backend::GPU, "removal setup");
        ComPtr<ID3D12Device5> removable;
        Check(SUCCEEDED(g_LastDevice.As(&removable)), "device removal is available");
        removable->RemoveDevice();
        removable.Reset();
        Check(automatic.Advance(3) && automatic.GetBackend() == Execution::Backend::CPU &&
            automatic.GetCompletedSteps() == 5, "continue on the CPU after the removal");
        StandaloneContextTests::CheckContextFailure<DX12Backend>(context, device, "removed device");
        g_LastDevice.Reset();
    }
    g_ValidationMessages = messages;
    // 失われたDeviceを使うものをすべて破棄すれば、同じプロセスで作り直せる。
    const auto next = DX12Backend::CreateContext();
    const auto nextDevice = DX12Backend::MakeSphDevice(next);
    Check(automatic.SwitchMode(Mode::GPU, &nextDevice) && automatic.Advance(1), "recreate after the removal");
    Check(g_ValidationMessages == messages, "no validation messages after the removal");
}
} // namespace

// Ravenが呼ぶDeviceの作成を、このテストの実体で受け取る。
extern "C" HRESULT WINAPI D3D12CreateDevice(IUnknown* pAdapter, D3D_FEATURE_LEVEL level, REFIID identifier, void** ppDevice)
{
    static const auto s_pCreate = reinterpret_cast<PFN_D3D12_CREATE_DEVICE>(
        GetProcAddress(LoadLibraryW(L"d3d12.dll"), "D3D12CreateDevice"));
    const HRESULT result = s_pCreate(pAdapter, level, identifier, ppDevice);
    if (SUCCEEDED(result) && ppDevice != nullptr)
    {
        Check(SUCCEEDED(static_cast<IUnknown*>(*ppDevice)->QueryInterface(IID_PPV_ARGS(g_LastDevice.ReleaseAndGetAddressOf()))),
            "created device");
        ReplaceFunctions(g_LastDevice.Get());
    }
    return result;
}

// 計測では、検証による遅れを含めない。
int RunBenchmark()
{
    g_IsValidationAvailable = false;
    const auto context = DX12Backend::CreateContext();
    std::printf("device,DirectX 12,%s\n", context->GetDeviceName().c_str());
    const auto device = DX12Backend::MakeSphDevice(context);
    RunGPUBackendBenchmark({device.m_Encoder, nullptr, context->GetCapabilities(), Load, device},
        [&]() { Check(context->Submit(), "benchmark submit"); });
    return 0;
}

int main(int argumentCount, char** pArguments)
{
    // Shaderはカレントフォルダに依存しない。
    std::filesystem::current_path(std::filesystem::temp_directory_path());
    if (IsBenchmarkRequested(argumentCount, pArguments))
    {
        return RunBenchmark();
    }
    TestSelection();
    for (int pass = 0; pass < 2; ++pass)
    {
        // 2回目は、作り直したContextでも同じ結果になることを確認する。
        const auto context = DX12Backend::CreateContext();
        std::printf("DirectX 12: %s, double precision %d\n", context->GetDeviceName().c_str(),
            context->GetCapabilities().SupportsShaderFloat64);
        const auto device = DX12Backend::MakeSphDevice(context);
        Check(device.m_Encoder != nullptr && device.m_ShaderBinaries != nullptr, "DirectX 12 compute");
        RunGPUBackendComparison({device.m_Encoder, context->CreateCommandEncoder(), context->GetCapabilities(), Load, device});
    }
    StandaloneContextTests::Run<DX12Backend>();
    TestRemovedDevice();
    Check(g_ValidationMessages == 0, "no validation messages");
    std::printf("PGB05 DirectX 12 tests passed (validation %s)\n", g_IsValidationAvailable ? "on" : "off");
    return 0;
}
