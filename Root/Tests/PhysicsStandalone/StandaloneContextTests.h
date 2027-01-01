#pragma once

// PGB03 / PGB05: ウィンドウを使わないContextの契約を、どのBackendでも同じ手順で確認する。
// 送信と待機の回数、失敗の発生はBackendごとに方法が違うため、次を持つ型を渡す。
// - Context、CreateContext()、MakeSphDevice(context)、LoadTestShader(名前)
// - s_Submissions、s_Waits: 送信と、完了の待機を始めた回数
// - s_IsCompletionHidden: trueの間、確認だけでは完了が分からない。待機すれば完了する
// - s_IsWaitTimingOut: trueの間、待機が時間切れになる
// - GetFailures(): 送信と確認で起こす失敗の一覧
#include "GPUBackendComparison.h"

#include <array>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <functional>
#include <thread>
#include <vector>

namespace StandaloneContextTests
{
namespace Physics = Raven::ph;
using Execution = Physics::SPHExecution;
using Mode = Physics::PhysicsExecutionMode;
using Status = Raven::RHIComputeReadbackStatus;

struct ContextFailure
{
    const char* m_pLabel = "";
    std::function<void(bool)> m_SetActive;
};

inline std::vector<Physics::FluidParticle> MakeParticles()
{
    std::vector<Physics::FluidParticle> particles(8);
    for (std::size_t index = 0; index < particles.size(); ++index)
    {
        particles[index].Position = {0.05f * static_cast<float>(index), 0.5f, 0.0f};
        particles[index].Mass = 0.1f;
    }
    return particles;
}

inline Physics::SPHSettings MakeSettings()
{
    Physics::SPHSettings settings;
    settings.BoundaryEnabled = true;
    return settings;
}

inline constexpr float Step = 0.002f;
// 固定刻みの1回は、5段階のDispatchになる。
inline constexpr int DispatchesPerStep = 5;

inline Status Wait(Raven::RHIComputeReadback& readback, std::vector<std::byte>& bytes)
{
    const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(20);
    auto status = readback.Poll(bytes);
    while (status == Status::Pending && std::chrono::steady_clock::now() < deadline)
    {
        std::this_thread::sleep_for(std::chrono::milliseconds(1));
        status = readback.Poll(bytes);
    }
    return status;
}

template <typename Backend>
void TestSubmission()
{
    const auto context = Backend::CreateContext();
    const auto device = Backend::MakeSphDevice(context);
    const auto& encoder = device.m_Encoder;
    Check(encoder->RecordsImmediately() && encoder->CanPrepareResources(), "records immediately");
    Check(encoder->QueueFrame([](Raven::RHIComputeCommandEncoder&) { return true; }) == false, "no frame queue");
    Check(context->GetCapabilities().SupportsIndirectDraw == false, "no drawing");

    // 64 Dispatchごとに送る。残りは、結果を確認するまで送らない。
    Execution execution;
    Check(execution.Initialize(MakeParticles(), MakeSettings(), Step, Mode::GPU, &device), "submission setup");
    Backend::s_Submissions = 0;
    constexpr int Steps = 40;
    Check(execution.AdvanceResident(Steps), "resident steps");
    Check(Backend::s_Submissions == Steps * DispatchesPerStep / static_cast<int>(Backend::Context::MaximumPendingDispatches), "automatic submissions");
    const int automatic = Backend::s_Submissions;
    // 記録の途中でも、別の計算を準備できる。
    Execution other;
    Check(other.Initialize(MakeParticles(), MakeSettings(), Step, Mode::GPU, &device) && other.AdvanceResident(1), "prepare while recording");
    Check(Backend::s_Submissions == automatic, "preparing does not submit");
    Check(execution.Checkpoint(std::chrono::seconds(20)) && other.Checkpoint(std::chrono::seconds(20)), "checkpoint");
    Check(Backend::s_Submissions > automatic, "polling submits");
    Execution cpu;
    Check(cpu.Initialize(MakeParticles(), MakeSettings(), Step) && cpu.Advance(Steps), "submission reference");
    for (std::size_t index = 0; index < cpu.GetConfirmedParticles().size(); ++index)
    {
        Check(std::abs(execution.GetConfirmedParticles()[index].Position.y - cpu.GetConfirmedParticles()[index].Position.y) < 1.0e-5f,
            "results across submissions");
    }

    // 何もなければ送らない。明示すれば、上限に達していなくても送る。
    Backend::s_Submissions = 0;
    Check(context->Submit() && Backend::s_Submissions == 0, "nothing to submit");
    Check(execution.AdvanceResident(1) && context->Submit() && Backend::s_Submissions == 1, "explicit submission");

    // 計測の間は送らない。終わった時点で、上限を超えていれば送る。
    Backend::s_Submissions = 0;
    Raven::Ref<Raven::RHIComputeTimestamp> timestamp;
    Raven::Ref<Raven::RHIComputeCompletion> completion;
    Check(encoder->MeasureGpuWork([&](Raven::RHIComputeCommandEncoder& commands)
    {
        const bool isRecorded = execution.AdvanceResident(20);
        completion = commands.TrackCompletion();
        return isRecorded && context->Submit() == false && completion->Poll() == Status::Pending && Backend::s_Submissions == 0;
    }, timestamp), "no submission while measuring");
    Check(Backend::s_Submissions == 1, "submission after measuring");
    const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(20);
    while (completion->Poll() == Status::Pending && std::chrono::steady_clock::now() < deadline)
    {
        std::this_thread::sleep_for(std::chrono::milliseconds(1));
    }
    Check(completion->Poll() == Status::Ready, "completion");
    if (timestamp != nullptr)
    {
        double nanoseconds = -1.0;
        Check(timestamp->Poll(nanoseconds) == Status::Ready && nanoseconds >= 0.0, "timestamp");
    }

    // 完了を確認できない送信が8件たまると、次を記録する前に最も古いものを待つ。
    Check(execution.Checkpoint(std::chrono::seconds(20)), "drain");
    Backend::s_IsCompletionHidden = true;
    Backend::s_Waits = 0;
    for (std::size_t index = 0; index < Backend::Context::MaximumSubmissionsInFlight; ++index)
    {
        Check(execution.AdvanceResident(1) && context->Submit(), "fill the submissions");
    }
    Check(Backend::s_Waits == 0, "no wait below the limit");
    Check(execution.AdvanceResident(1) && Backend::s_Waits == 1, "wait for the oldest submission");
    Backend::s_IsCompletionHidden = false;
    Check(execution.Checkpoint(std::chrono::seconds(20)), "continue after waiting");
}

template <typename Backend>
void TestIndirect()
{
    const auto context = Backend::CreateContext();
    const auto encoder = context->CreateCommandEncoder();
    const auto writer = encoder->CreatePipeline(Backend::LoadTestShader("PGB03IndirectWrite"));
    const auto counter = encoder->CreatePipeline(Backend::LoadTestShader("PGB03IndirectCount"));
    auto arguments = encoder->CreateIndirectBuffer(Raven::RHIIndirectCommand::Dispatch);
    const std::uint32_t zero = 0;
    const auto count = encoder->CreateStorageBuffer(sizeof(zero), &zero);
    const std::array<Raven::RHIComputeBinding, 1> countBinding{{{0, count}}};
    Check(encoder->Dispatch(writer, std::array<Raven::RHIComputeBinding, 1>{{{0, arguments}}}, {1, 1, 1}), "write the arguments");
    Check(encoder->DispatchIndirect(counter, countBinding, arguments) == false, "unprepared arguments");
    Check(encoder->PrepareIndirect(arguments), "prepare the arguments");
    // 準備した後に送信が入っても、そのまま使える。
    Check(context->Submit() && encoder->DispatchIndirect(counter, countBinding, arguments), "indirect dispatch");
    arguments.reset();
    std::vector<std::byte> bytes;
    const auto readback = encoder->RequestBufferReadback(count, 0, sizeof(zero));
    std::uint32_t result = 0;
    Check(readback != nullptr && Wait(*readback, bytes) == Status::Ready && bytes.size() == sizeof(result), "indirect readback");
    std::memcpy(&result, bytes.data(), sizeof(result));
    Check(result == 6, "indirect group count");
}

template <typename Backend>
void CheckContextFailure(const Raven::Ref<typename Backend::Context>& context, Execution::GpuDevice& device, const char* pLabel)
{
    Check(context->IsValid() == false && context->Submit() == false && context->CreateCommandEncoder() == nullptr &&
        context->GetCapabilities().Supported == false, pLabel);
    Check(device.m_Encoder->CanPrepareResources() == false && device.m_Encoder->CreateStorageBuffer(4, nullptr) == nullptr &&
        device.m_Encoder->TrackCompletion() == nullptr, pLabel);
}

template <typename Backend>
void TestFailures()
{
    Execution reference;
    constexpr std::uint32_t Count = 3;
    Check(reference.Initialize(MakeParticles(), MakeSettings(), Step) && reference.Advance(Count), "failure reference");
    // 送信の失敗、Deviceの喪失。どちらも読み戻しの失敗として届き、AutoはCPUで計算し直す。
    for (const ContextFailure& entry : Backend::GetFailures())
    {
        const auto context = Backend::CreateContext();
        auto device = Backend::MakeSphDevice(context);
        Execution automatic;
        Check(automatic.Initialize(MakeParticles(), MakeSettings(), Step, Mode::Auto, &device) &&
            automatic.GetBackend() == Execution::Backend::GPU, entry.m_pLabel);
        entry.m_SetActive(true);
        Check(automatic.Advance(Count), entry.m_pLabel);
        entry.m_SetActive(false);
        Check(automatic.GetBackend() == Execution::Backend::CPU &&
            automatic.GetSelectionReason() == Execution::Reason::ReadbackFailed && automatic.GetCompletedSteps() == Count, entry.m_pLabel);
        Check(automatic.GetConfirmedParticles()[0].Position.y == reference.GetConfirmedParticles()[0].Position.y, entry.m_pLabel);
        CheckContextFailure<Backend>(context, device, entry.m_pLabel);
        // 失敗したContextは戻らないが、作り直せば続けられる。
        const auto next = Backend::CreateContext();
        const auto nextDevice = Backend::MakeSphDevice(next);
        Check(automatic.SwitchMode(Mode::GPU, &nextDevice) && automatic.Advance(1), entry.m_pLabel);
    }

    // 8件たまった後の待機が時間切れになった場合は、次のDispatchが失敗する。
    const auto context = Backend::CreateContext();
    auto device = Backend::MakeSphDevice(context);
    Execution automatic;
    Check(automatic.Initialize(MakeParticles(), MakeSettings(), Step, Mode::Auto, &device), "timeout setup");
    Backend::s_IsCompletionHidden = true;
    const auto pending = device.m_Encoder->TrackCompletion();
    for (std::size_t index = 0; index < Backend::Context::MaximumSubmissionsInFlight; ++index)
    {
        Check(automatic.AdvanceResident(1) && context->Submit(), "timeout submissions");
    }
    Check(pending->Poll() == Status::Pending, "pending before the timeout");
    Backend::s_IsWaitTimingOut = true;
    Check(automatic.AdvanceResident(1), "recover from the timeout");
    Backend::s_IsWaitTimingOut = false;
    Backend::s_IsCompletionHidden = false;
    Check(automatic.GetBackend() == Execution::Backend::CPU &&
        automatic.GetSelectionReason() == Execution::Reason::DispatchFailed, "timeout reason");
    Check(pending->Poll() == Status::Failed, "pending results fail");
    CheckContextFailure<Backend>(context, device, "timeout");

    // 段階の欠けたShaderは、準備の時点で失敗する。
    const auto working = Backend::CreateContext();
    auto incomplete = Backend::MakeSphDevice(working);
    incomplete.m_ShaderBinaries = Raven::CreateRef<Physics::GPUSPHShaderBinaries>();
    Check(automatic.Initialize(MakeParticles(), MakeSettings(), Step, Mode::Auto, &incomplete) &&
        automatic.GetSelectionReason() == Execution::Reason::PrepareFailed, "missing stages");
}

template <typename Backend>
void TestLifetime()
{
    auto context = Backend::CreateContext();
    auto other = Backend::CreateContext();
    auto device = Backend::MakeSphDevice(context);
    const auto& encoder = device.m_Encoder;
    const float value = 42.0f;
    auto buffer = encoder->CreateStorageBuffer(sizeof(value), &value);
    Check(other->CreateCommandEncoder()->RequestBufferReadback(buffer, 0, sizeof(value)) == nullptr, "resource of another context");
    other.reset();

    // 送っていない読み戻しも、Contextの破棄で送られて完了する。
    const auto readback = encoder->RequestBufferReadback(buffer, 0, sizeof(value));
    Execution execution;
    Check(execution.Initialize(MakeParticles(), MakeSettings(), Step, Mode::Auto, &device) && execution.AdvanceResident(2), "pending work");
    context.reset();
    std::vector<std::byte> bytes;
    Check(readback->Poll(bytes) == Status::Ready && bytes.size() == sizeof(value), "readback outlives the context");
    Check(encoder->RecordsImmediately() && encoder->CanPrepareResources() == false && encoder->TrackCompletion() == nullptr &&
        encoder->Barrier(Raven::RHIComputeConsumer::Storage) == false, "encoder outlives the context");
    Check(execution.Checkpoint() && execution.GetBackend() == Execution::Backend::CPU && execution.GetCompletedSteps() == 2,
        "execution outlives the context");
}
// main()から1回だけ呼ぶ。失敗した項目があれば、その場で終了する。
template <typename Backend>
void Run()
{
    TestSubmission<Backend>();
    TestIndirect<Backend>();
    TestFailures<Backend>();
    TestLifetime<Backend>();
}
} // namespace StandaloneContextTests
