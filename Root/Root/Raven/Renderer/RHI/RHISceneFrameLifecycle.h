#pragma once

#include "Raven/Core/Base.h"
#include "Raven/Core/Window.h"
#include "Raven/Renderer/RHI/RHIClearContext.h"
#include "Raven/Renderer/RHI/RHIBuffer.h"
#include "Raven/Renderer/RHI/RHIGraphicsPipeline.h"
#include "Raven/Renderer/RHI/RHIMaterialProperties.h"

#include <algorithm>
#include <array>
#include <functional>
#include <limits>
#include <utility>

namespace Raven
{

class RHIComputeTimestamp;
class RHIOffscreenRenderTarget;
struct RHIEntityPickingRequest;

struct RHIScenePixelRect
{
    int32_t X = 0;
    int32_t Y = 0;
    uint32_t Width = 0;
    uint32_t Height = 0;
};

inline bool IsSceneViewportInBounds(const RHIScenePixelRect& rect,
    uint32_t targetWidth, uint32_t targetHeight)
{
    const auto maxPixel = static_cast<uint32_t>((std::numeric_limits<int32_t>::max)());
    return targetWidth <= maxPixel && targetHeight <= maxPixel &&
        rect.X >= 0 && rect.Y >= 0 && rect.Width > 0 && rect.Height > 0 &&
        static_cast<uint64_t>(rect.X) + rect.Width <= targetWidth &&
        static_cast<uint64_t>(rect.Y) + rect.Height <= targetHeight;
}

inline RHIScenePixelRect ClipSceneScissor(const RHIScenePixelRect& rect,
    uint32_t targetWidth, uint32_t targetHeight)
{
    const auto left = std::max<int64_t>(rect.X, 0);
    const auto top = std::max<int64_t>(rect.Y, 0);
    const auto right = std::min<int64_t>(static_cast<int64_t>(rect.X) + rect.Width, targetWidth);
    const auto bottom = std::min<int64_t>(static_cast<int64_t>(rect.Y) + rect.Height, targetHeight);
    if (right <= left || bottom <= top)
    {
        return {};
    }
    return {static_cast<int32_t>(left), static_cast<int32_t>(top),
        static_cast<uint32_t>(right - left), static_cast<uint32_t>(bottom - top)};
}

// 頂点Bufferを使わないDrawの頂点数です。Index付きと同じく、不完全なPrimitiveを拒否します。
inline bool IsSceneVertexCountValid(uint32_t count, PrimitiveTopology topology)
{
    const uint32_t primitiveSize =
        topology == PrimitiveTopology::Triangles ? 3u : topology == PrimitiveTopology::Lines ? 2u : 0u;
    return primitiveSize > 0 && count > 0 && count % primitiveSize == 0;
}

inline bool IsSceneIndexRangeValid(std::size_t available, uint32_t firstIndex,
    uint32_t count, PrimitiveTopology topology)
{
    const uint32_t primitiveSize =
        topology == PrimitiveTopology::Triangles ? 3u : topology == PrimitiveTopology::Lines ? 2u : 0u;
    return primitiveSize > 0 && count > 0 && count % primitiveSize == 0 &&
        firstIndex <= available && count <= available - firstIndex;
}

// API非依存のScene描画命令です。Frameの開始・終了はLifecycleが管理し、
// CommandListはそのFrame内でだけ描画命令を発行します。
// Legacy RHICommandListのOpenGL VertexArray/Shader APIとは独立させます。
class RHISceneCommandList
{
public:
    virtual ~RHISceneCommandList() = default;

    // 左上原点の実Pixel。Viewportは正サイズかつTarget内に収め、設定時のScissorはViewportと同じです。
    virtual bool SetViewport(int32_t x, int32_t y, uint32_t width, uint32_t height) = 0;
    // 負原点・Target外は交差矩形へ縮めます。空矩形は全断片をClipし、無効化とは区別します。
    virtual bool SetScissor(int32_t x, int32_t y, uint32_t width, uint32_t height) = 0;
    virtual bool DisableScissor() { return false; }
    virtual bool ClearColor(const float color[4]) = 0;
    virtual bool BindPipeline(const Ref<RHIGraphicsPipeline>& pipeline) = 0;
    virtual bool BindMaterial(const RHIMaterialProperties& material) = 0;
    // column-majorのclip-space変換行列を設定します。
    virtual bool SetClipTransform(const std::array<float, 16>& transform) = 0;
    // World Normal行列のrow 0..2(各4要素目は未使用)です。RequiresMaterialConstants()の
    // MaterialをBindした後、Drawごとに設定します。
    virtual bool SetNormalTransform(
        const std::array<float, RHISceneMaterialConstants::NormalTransformFloatCount>& transform)
    {
        (void)transform;
        return false;
    }
    // Entity Picking専用の整数値です。通常Surface Pipelineでは設定不要です。
    virtual bool SetEntityID(std::int32_t entityID)
    {
        (void)entityID;
        return false;
    }
    // firstIndexはuint32要素単位。countは明示必須で、0件や不完全なPrimitiveは不正です。
    // Index値自体の頂点範囲はCPU Meshの生成時に検証します。
    virtual bool DrawIndexed(const Ref<RHIBuffer>& vertexBuffer,
        const Ref<RHIBuffer>& indexBuffer, uint32_t indexCount,
        uint32_t firstIndex = 0) = 0;

    // ScreenPass契約のPipelineへ、Texture 2枚と定数を渡します。BindPipelineの後、Drawより前に設定します。
    // Shaderが読まないTextureはnullptrにできます。描画中のTarget自身のColorは指定できません。
    virtual bool BindScreenPass(const Ref<RHITexture>& first, const Ref<RHITexture>& second,
        const RHIScreenPassConstants& constants)
    {
        (void)first;
        (void)second;
        (void)constants;
        return false;
    }
    // 頂点Bufferを使わず、Shaderが頂点番号から位置を求める描画です。
    // 頂点入力を持たないScreenPass契約のPipelineだけで使用します。
    virtual bool Draw(uint32_t vertexCount)
    {
        (void)vertexCount;
        return false;
    }

    // 連続するoff-screen Passの間、Main描画先を閉じたままにします。内容はEndで引き継ぎます。
    // 囲まない場合はPassごとにMain描画先へ復帰します。このBegin/End間でMain描画先へは描けません。
    // OpenGLは更新中に描くため、開いているoff-screen Passの内側でも使用でき、Endでそのパスへ戻ります。
    // DX12/VulkanはMain描画先を選択している間だけ使用できます。
    virtual bool BeginOffscreenSequence() { return false; }
    virtual bool EndOffscreenSequence() { return false; }

    // workを同期的に一度記録し、その区間のGPU時間を取得できるTimestampを返します。
    // GPUの完了は待ちません。計測できない場合もworkを記録し、timestampをnullptrにします。
    virtual bool MeasureGpuTime(const std::function<bool(RHISceneCommandList&)>& work,
        Ref<RHIComputeTimestamp>& timestamp)
    {
        timestamp.reset();
        return work(*this);
    }

    // off-screen描画先の選択とSample可能状態への復帰をBackendへ委譲します。
    // 未対応Backendはfalseを返し、SwapChainへ誤描画しないようにします。
    // BeginはColorを指定色、Depthを1.0でClearし、Viewport/ScissorをTarget全体へ設定します。
    // EndはColorをSampling可能にし、描画先をSwapChainへ戻します。Passは入れ子にできません。
    // BeginOffscreenSequence()の内側では、SwapChainへの復帰をEndOffscreenSequence()まで遅らせます。
    // Begin/Endが失敗したFrameは破棄し、Presentしません。
    virtual bool BeginOffscreenRenderTarget(
        const Ref<RHIOffscreenRenderTarget>& renderTarget,
        const float clearColor[4])
    {
        (void)renderTarget;
        (void)clearColor;
        return false;
    }
    virtual bool EndOffscreenRenderTarget(
        const Ref<RHIOffscreenRenderTarget>& renderTarget)
    {
        (void)renderTarget;
        return false;
    }

    // 通常Color描画済みDepthを再利用して整数AttachmentだけへEntityIndexを書き込みます。
    // Begin/End間ではColor Attachmentを変更せず、Endで要求PixelのReadbackを記録します。
    // DX12/Vulkanの結果はFence完了後、OpenGLの結果はEnd内の同期Readbackで公開します。
    virtual bool BeginEntityPickingPass(
        const Ref<RHIOffscreenRenderTarget>& renderTarget,
        const RHIEntityPickingRequest& request)
    {
        (void)renderTarget;
        (void)request;
        return false;
    }
    virtual bool EndEntityPickingPass(
        const Ref<RHIOffscreenRenderTarget>& renderTarget,
        const RHIEntityPickingRequest& request)
    {
        (void)renderTarget;
        (void)request;
        return false;
    }
};

// Scene / Layer / Raven UIを含むApplication Frameの、1 Window分の境界です。
// 生成と所有はBackend別のISceneRuntimeが担当します。
// Clear DemoのRHIFrameLifecycleと異なり、ClearFrameを必須としません。
// Scene描画のClearはRenderCommand / RHICommandList側の責務として維持します。
class RHISceneFrameLifecycle
{
public:
    virtual ~RHISceneFrameLifecycle() = default;

    virtual RHIFrameResult BeginFrame() = 0;
    virtual RHIFrameResult EndFrame() = 0;
    virtual RHIFrameResult Present() = 0;
    // 記録失敗時は未完了Frameを公開しません。明示APIの実Resource回収は既存Shutdownへ委譲します。
    virtual void AbortFrame() {}

    // Frame外でのみ呼び出します。0サイズは最小化中として呼び出し側が保留します。
    // Vulkan/DX12は旧BackBufferへのGPU参照を完了させてから再生成します。
    // RenderTargetに依存するPipeline等の再生成は描画側の責務です。
    virtual bool Resize(uint32_t width, uint32_t height) = 0;
};

// 現行Scene描画はOpenGLのImmediate CommandListを使用します。
// GPU CommandBufferのAcquire / Submitを持たないため、Begin/Endは状態境界のみです。
// WindowはApplicationが所有し、このAdapterは借用します。
class OpenGLSceneFrameLifecycle final : public RHISceneFrameLifecycle
{
public:
    explicit OpenGLSceneFrameLifecycle(Window& window)
        : m_Window(window)
    {
    }

    ~OpenGLSceneFrameLifecycle() override { AbortFrame(); }

    uint64_t GetRecordingSerial() const
    {
        return m_FrameActive && m_FrameEnded == false ? m_FrameSerial : 0;
    }
    Window& GetWindow() const { return m_Window; }

    // Context固有の状態はBackend側で保存し、End/Abort時に一度だけ復元します。
    bool SetRecordingCleanup(std::function<bool()> cleanup)
    {
        if (GetRecordingSerial() == 0 || m_Cleanup != nullptr)
        {
            return false;
        }
        m_Cleanup = std::move(cleanup);
        return true;
    }

    // 共通Scene命令の記録だけを終え、記録前の状態へ戻します。Frameは継続するため、
    // 同じFrameでLegacy描画や次のSceneの記録を続けられます。復元に失敗したFrameは破棄します。
    bool FinishRecording()
    {
        if (GetRecordingSerial() == 0)
        {
            return false;
        }
        if (RestoreRecordingState() == false)
        {
            AbortFrame();
            return false;
        }
        // 番号を進め、終えた記録の状態を使い続けるCommandListが残らないようにします。
        ++m_FrameSerial;
        return true;
    }

    void AbortFrame() override
    {
        RestoreRecordingState();
        m_FrameActive = false;
        m_FrameEnded = false;
    }

    RHIFrameResult BeginFrame() override
    {
        if (m_Window.GetBackend() != RHIBackend::OpenGL || m_FrameActive == true)
        {
            return RHIFrameResult::FatalError;
        }

        // 各WindowのContextをFrame開始時にCurrentにします。
        // RendererのGPUリソース共有は別途扱い、ここでは描画先の切替だけを保証します。
        if (m_Window.MakeContextCurrent() == false)
        {
            return RHIFrameResult::FatalError;
        }
        // ContextごとにViewport状態は独立するため、切替直後に実Pixelサイズを設定します。
        // 最小化中は0サイズを渡さずFrame開始を保留します。
        if (m_Window.SetFramebufferViewport() == false)
        {
            return RHIFrameResult::FatalError;
        }
        m_FrameActive = true;
        m_FrameEnded = false;
        ++m_FrameSerial;
        return RHIFrameResult::Success;
    }

    RHIFrameResult EndFrame() override
    {
        if (m_FrameActive == false || m_FrameEnded == true)
        {
            return RHIFrameResult::FatalError;
        }

        if (RestoreRecordingState() == false)
        {
            AbortFrame();
            return RHIFrameResult::FatalError;
        }
        // OpenGLの描画命令は発行済み。ここではSwapBuffersを実行しません。
        m_FrameEnded = true;
        return RHIFrameResult::Success;
    }

    RHIFrameResult Present() override
    {
        if (m_FrameActive == false || m_FrameEnded == false)
        {
            return RHIFrameResult::FatalError;
        }

        // Presentは1 Frameに1回だけ。Window::OnUpdate()を併用しません。
        m_Window.Present();
        m_FrameActive = false;
        m_FrameEnded = false;
        return RHIFrameResult::Success;
    }

    bool Resize(uint32_t width, uint32_t height) override
    {
        if (m_Window.GetBackend() != RHIBackend::OpenGL ||
            m_FrameActive == true || width == 0 || height == 0)
        {
            return false;
        }

        // OpenGLはSwapChain/Framebufferの再生成を必要としません。
        // Viewportは既存のWindow Resize Event -> Renderer経路が更新します。
        return true;
    }

private:
    bool RestoreRecordingState()
    {
        auto cleanup = std::exchange(m_Cleanup, {});
        return cleanup == nullptr || (m_Window.MakeContextCurrent() && cleanup());
    }

    Window& m_Window;
    uint64_t m_FrameSerial = 0;
    std::function<bool()> m_Cleanup;
    bool m_FrameActive = false;
    bool m_FrameEnded = false;
};

} // namespace Raven
