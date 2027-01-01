#pragma once

#include "Raven/Renderer/RHI/RHICompute.h"

#include <chrono>
#include <cstdint>
#include <functional>
#include <string>
#include <string_view>

namespace Raven
{

enum class VulkanComputeError
{
    None,
    InstanceUnavailable,   // Vulkanを初期化できない
    ValidationUnavailable, // 検証レイヤーを要求したが、環境にない
    DeviceNotFound,        // 計算に対応するGPUがない
    CpuDeviceOnly,         // CPUで動くDeviceだけがあり、使用を許可していない
    DeviceUnavailable      // GPUは見つかったが、Deviceを作成できない
};

struct VulkanComputeContextSpecification
{
    // CPUで動くDevice（ソフトウェア描画）の使用を許すか。GPUがあれば、そちらを先に選びます。
    bool m_IsCpuDeviceAllowed = false;
    bool m_IsValidationEnabled = false;
    // 検証レイヤーの警告とエラーを受け取ります。設定しない場合は標準エラーへ出力します。
    // Vulkanの内部から呼ばれるため、例外を投げたり、このContextやEncoderを操作したりしないでください。
    std::function<void(std::string_view)> m_ValidationCallback;
};

// ウィンドウと描画を使わず、Vulkanで計算だけを実行するためのContextです。
//
// Encoderは呼んだ順に命令を記録し、次のときにGPUへ送ります。
// - 未送信のDispatchがMaximumPendingDispatches以上になったとき
// - 読み戻し、完了、時刻のPollを呼んだとき（待たずに、現在の状態を返します）
// - Submit()を呼んだとき
// - Contextを破棄するとき（完了を待ちます）
// MeasureGpuWorkの間は送りません。
//
// 送信の失敗、Deviceの喪失、待ち時間の超過が起きると、IsValid()がfalseになります。それ以後の作成と命令は失敗し、
// 未完了の結果はFailedになります。同じContextは復帰しないため、作り直してください。
// EncoderとResourceは、Contextより長く残っても安全に破棄できます。1つのContextは、1つのスレッドから使ってください。
class VulkanComputeContext
{
public:
    static constexpr std::uint32_t MaximumPendingDispatches = 64;
    // 完了を待っている送信の上限です。超える場合は、次の命令を記録する前に最も古い送信を待ちます。
    static constexpr std::size_t MaximumSubmissionsInFlight = 8;
    static constexpr std::chrono::nanoseconds WaitTimeout = std::chrono::seconds(5);

    // 使えない環境ではnullptrを返し、pErrorへ理由を書きます。
    static Ref<VulkanComputeContext> Create(const VulkanComputeContextSpecification& specification = {},
        VulkanComputeError* pError = nullptr);

    virtual ~VulkanComputeContext() = default;
    VulkanComputeContext(const VulkanComputeContext&) = delete;
    VulkanComputeContext& operator=(const VulkanComputeContext&) = delete;

    virtual bool IsValid() const = 0;
    virtual RHIComputeCapabilities GetCapabilities() const = 0;
    virtual const std::string& GetDeviceName() const = 0;
    virtual Ref<RHIComputeCommandEncoder> CreateCommandEncoder() = 0;
    // 未送信の命令をGPUへ送ります。完了は待ちません。MeasureGpuWorkの中ではfalseです。
    virtual bool Submit() = 0;

protected:
    VulkanComputeContext() = default;
};

} // namespace Raven
