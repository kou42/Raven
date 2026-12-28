#pragma once

// OpenGLのDeviceと、更新中に行う描画の記録を取り次ぎます。
// OpenGLは描画命令をその場で発行するため、Scene・Editor・UIはここから現在のFrameへ記録します。
// DX12/VulkanのDeviceと記録はScene Runtimeが所有し、このクラスを使用しません。

#include "Raven/Core/Base.h"
#include "Raven/Renderer/RHI/RHICommandList.h"
#include "Raven/Renderer/RHI/RHITypes.h"

#include <functional>

namespace Raven
{

class RHIDevice;
class RHIOffscreenRenderTarget;
class RHISceneCommandList;
class RHISceneFrameLifecycle;

class RenderCommand
{
public:

    // Windowが選択したBackendを明示的に受け取り、未対応時はfalseを返します。
    static bool TryInit(RHIBackend backend);
    // DeviceとCommandListを解放します。生成時のContextがCurrentの間に呼びます。
    static void Shutdown();

    // Windowのdefault render targetを選択します。UI Overlay等で使用します。
    static void BindDefaultRenderTarget();

    // 以降の描画を共通off-screen Targetへ向けます。失敗時は描画先を変更しません。
    static bool BeginOffscreenRenderTarget(
        const Ref<RHIOffscreenRenderTarget>& renderTarget, const float clearColor[4]);
    static bool EndOffscreenRenderTarget(const Ref<RHIOffscreenRenderTarget>& renderTarget);
    static bool IsOffscreenRenderTargetActive();
    static RHIRenderTargetState CaptureRenderTargetState();
    static void RestoreRenderTargetState(const RHIRenderTargetState& state);
    static void SetViewport(int32_t x, int32_t y, uint32_t width, uint32_t height);
    static RHIViewport GetViewport();

    static void SetClearColor(float r, float g, float b, float a);

    static void Clear();

    // GPU Resource生成はCommandListとは責務が異なるためDeviceを経由します。
    // Texture等の生成元がBackend実装を直接生成しないよう、非所有で公開します。
    static RHIDevice* GetDevice();
    static Scope<RHISceneCommandList> CreateSceneCommandList(RHISceneFrameLifecycle& frame);

    // OpenGLの通常Sceneを共通Scene命令で描くため、Applicationが所有するFrameを借用します。
    // Frameの開始・終了・Presentは所有者だけが行います。破棄前にnullptrを設定してください。
    // 補助Windowを描く間だけ切り替えられるよう、直前のFrameを返します。
    static RHISceneFrameLifecycle* SetSceneFrame(RHISceneFrameLifecycle* pFrame);
    // Frameを借用中で、描画要求をその場で記録するBackendならtrueです。Frameの開始前でもtrueです。
    static bool HasSceneFrame();
    // 借用中のFrameが描くWindowの、現在のFramebuffer全体です。Frameがない場合は0サイズです。
    static RHIViewport GetSceneFrameViewport();
    // 開始済みのFrameと、現在の描画先へ共通Scene命令を記録できる場合だけtrueです。
    static bool CanRecordScene();
    // 共通Scene命令を記録し、終了時に記録前の状態へ戻します。失敗したFrameは破棄します。
    static bool RecordScene(const std::function<bool(RHISceneCommandList&)>& record);
    // 描画準備に失敗したFrameを破棄し、描きかけの内容をPresentしないようにします。
    static void AbortSceneFrame();

private:
    static Scope<RHIDevice> s_Device;
    static Scope<RHICommandList> s_CommandList;
    static RHISceneFrameLifecycle* s_pSceneFrame;
};

}
