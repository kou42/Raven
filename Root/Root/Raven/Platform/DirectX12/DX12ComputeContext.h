#pragma once

#include "Raven/Renderer/RHI/RHICompute.h"

#include <chrono>
#include <cstdint>
#include <functional>
#include <string>
#include <string_view>

namespace Raven
{

enum class DX12ComputeError
{
    None,
    FactoryUnavailable,    // DXGIを初期化できない
    ValidationUnavailable, // Debug Layerを要求したが、環境にない
    SoftwareDeviceOnly,    // GPUがなく、WARPの使用を許可していない
    DeviceUnavailable      // Feature Level 11_0とShader Model 6.0に対応するDeviceを作成できない
};

struct DX12ComputeContextSpecification
{
    // WARP（CPUで動くMicrosoftの実装）の使用を許すか。使えるGPUがあれば、そちらを先に選びます。
    bool m_IsWarpAllowed = false;
    // Debug Layerはプロセス全体に効きます。プロセス内で最初のDirect3D 12のDeviceを作る前に有効にしてください。
    // 後から有効にすると、既にあるDeviceが失われます。
    bool m_IsValidationEnabled = false;
    // Debug Layerの警告とエラーを受け取ります。設定しない場合は標準エラーへ出力します。
    // Deviceはプロセス内で共有されるため、同じGPUを使う別の処理のメッセージも届く場合があります。
    // このContextやEncoderを操作したり、例外を投げたりしないでください。
    std::function<void(std::string_view)> m_ValidationCallback;
};

// ウィンドウと描画を使わず、DirectX 12で計算だけを実行するためのContextです。Windowsだけで使えます。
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
// DirectX 12のDeviceは、同じGPUではプロセス内で共有されます。Deviceの喪失の後は、そのGPUを使うすべてのContext、
// Encoder、Resourceを破棄してから作り直してください。
// EncoderとResourceは、Contextより長く残っても安全に破棄できます。1つのContextは、1つのスレッドから使ってください。
class DX12ComputeContext
{
public:
    static constexpr std::uint32_t MaximumPendingDispatches = 64;
    // 完了を待っている送信の上限です。超える場合は、次の命令を記録する前に最も古い送信を待ちます。
    static constexpr std::size_t MaximumSubmissionsInFlight = 8;
    static constexpr std::chrono::milliseconds WaitTimeout = std::chrono::seconds(5);

    // 使えない環境ではnullptrを返し、pErrorへ理由を書きます。
    static Ref<DX12ComputeContext> Create(const DX12ComputeContextSpecification& specification = {},
        DX12ComputeError* pError = nullptr);

    virtual ~DX12ComputeContext() = default;
    DX12ComputeContext(const DX12ComputeContext&) = delete;
    DX12ComputeContext& operator=(const DX12ComputeContext&) = delete;

    virtual bool IsValid() const = 0;
    virtual RHIComputeCapabilities GetCapabilities() const = 0;
    virtual const std::string& GetDeviceName() const = 0;
    virtual Ref<RHIComputeCommandEncoder> CreateCommandEncoder() = 0;
    // 未送信の命令をGPUへ送ります。完了は待ちません。MeasureGpuWorkの中ではfalseです。
    virtual bool Submit() = 0;

protected:
    DX12ComputeContext() = default;
};

} // namespace Raven
