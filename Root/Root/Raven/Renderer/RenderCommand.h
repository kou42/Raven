#pragma once

//RenderCommand は「描画APIへの命令窓口」です。
//Application 側から glClear() などを直接呼ばないための薄いラッパーです。
//RHI移行中は公開APIを維持しつつ、描画命令をRHICommandListへ転送する互換層として機能します。

#include "Raven/Core/Base.h"
#include "Raven/Renderer/RHI/RHICommandList.h"
#include "Raven/Renderer/RHI/RHITypes.h"
#include "Raven/Renderer/Shader/ShaderTypes.h"

#include <functional>

namespace Raven
{

class Framebuffer;
class Pipeline;
class RHIDevice;
class RHIOffscreenRenderTarget;
class RHISceneCommandList;
class RHISceneFrameLifecycle;
struct RHIEntityPickingRequest;
class Texture;
class VertexArray;

class RenderCommand
{
public:

    static void Init();

    // Windowが選択したBackendを明示的に受け取り、未対応時はfalseを返します。
    // 引数なし版は既存互換用としてGetRHIBackend()を使用します。
    static bool TryInit(RHIBackend backend);

    // Windowのdefault render targetを選択します。UI Overlay等で使用します。
    static void BindDefaultRenderTarget();
    static void BindRenderTarget(const Framebuffer& framebuffer);

    // Legacy Queueの描画を共通off-screen Targetへ向けます。失敗時は描画先を変更しません。
    static bool BeginOffscreenRenderTarget(
        const Ref<RHIOffscreenRenderTarget>& renderTarget, const float clearColor[4]);
    static bool EndOffscreenRenderTarget(const Ref<RHIOffscreenRenderTarget>& renderTarget);
    static bool BeginEntityPickingPass(
        const Ref<RHIOffscreenRenderTarget>& renderTarget, const RHIEntityPickingRequest& request);
    static bool EndEntityPickingPass(
        const Ref<RHIOffscreenRenderTarget>& renderTarget, const RHIEntityPickingRequest& request);
    static bool IsOffscreenRenderTargetActive();
    static RHIRenderTargetState CaptureRenderTargetState();
    static void RestoreRenderTargetState(const RHIRenderTargetState& state);
    static void SetViewport(int32_t x, int32_t y, uint32_t width, uint32_t height);
    static RHIViewport GetViewport();

    // Scissor矩形はFramebuffer左下原点のPixel座標です。
    static void SetScissor(bool enabled, int32_t x, int32_t y, uint32_t width, uint32_t height);
    static RHIScissor GetScissor();

    static RHIOverlayRasterState CaptureOverlayRasterState();
    static void SetOverlayRasterState();
    static void RestoreOverlayRasterState(const RHIOverlayRasterState& state);

    static RHIOverlayBindingState CaptureOverlayBindingState();
    static void RestoreOverlayBindingState(const RHIOverlayBindingState& state);

    static void SetClearColor(float r, float g, float b, float a);

    static void Clear();

    static void BindPipeline(const Ref<Pipeline>& pipeline);
    static Ref<Pipeline> GetBoundPipeline();
    static void RestorePipelineBinding(const Ref<Pipeline>& pipeline);
    static void BindTexture(const std::string& name, const Ref<Texture>& texture, uint32_t slot);
    static void UploadUniform(const std::string& name, const UniformValue& value);

    // firstIndexはIndexBufferの要素単位offset。0 countは指定位置から末尾までです。
    static void DrawIndexed(const Ref<VertexArray>& vertexArray, uint32_t indexCount = 0, uint32_t firstIndex = 0);

    // GPU Resource生成はCommandListとは責務が異なるためDeviceを経由します。
    // Legacy Renderer/Texture層がBackend実装を直接生成しないための段階移行用窓口です。
    static RHIDevice* GetDevice();
    static Scope<RHISceneCommandList> CreateSceneCommandList(RHISceneFrameLifecycle& frame);

    // OpenGLの通常Sceneを共通Scene命令で描くため、Applicationが所有するFrameを借用します。
    // Frameの開始・終了・Presentは所有者だけが行います。破棄前にnullptrを設定してください。
    static void SetSceneFrame(RHISceneFrameLifecycle* pFrame);
    // 開始済みのFrameと、現在の描画先へ共通Scene命令を記録できる場合だけtrueです。
    static bool CanRecordScene();
    // 共通Scene命令を記録し、終了時にLegacy描画用の状態へ戻します。失敗したFrameは破棄します。
    static bool RecordScene(const std::function<bool(RHISceneCommandList&)>& record);
    // 描画準備に失敗したFrameを破棄し、描きかけの内容をPresentしないようにします。
    static void AbortSceneFrame();

private:
    static Scope<RHIDevice> s_Device;
    static Scope<RHICommandList> s_CommandList;
    static RHISceneFrameLifecycle* s_pSceneFrame;

    // Draw統計は実際にbindされているPipelineのTopologyを基準に集計します。
    // Backend固有stateをRendererへ問い合わせず、RenderCommandが発行した命令列と同じ状態を保持します。
    static Ref<Pipeline> s_CurrentPipeline;
};

}
