#pragma once

#include "Raven/Renderer/RHI/RHISceneFrameLifecycle.h"
#include "Raven/Math/MathVector.h"

namespace Raven
{

class RHIComputeCommandEncoder;
class RHIOffscreenRenderTarget;
class Scene;
class UIDrawList;
struct PipelineSpecification;
struct RHIOffscreenRenderTargetSpecification;
struct RHIShaderAssetSpecification;

// 全Backend共通のScene実行境界です。Applicationはこの契約だけでFrameを進めます。
// WindowとSceneは呼び出し側が所有し、RuntimeはGPU ResourceとFrame準備状態を所有します。
//
// 1 Frameの順序と担当:
//   1. BeginUpdate       更新前。RecordsDuringUpdate()がtrueのBackendだけがここでFrameを開始します。
//   2. Scene/Layer/UI更新 Application。描画要求はCPU Queueへ積むか、開始済みFrameへ記録します。
//   3. SubmitUIFrame     Main WindowのUI DrawListを渡します。
//   4. PrepareFrame      GPU Resourceの生成。未開始のBackendはAcquireより前に行います。
//   5. BeginFrame        未開始のBackendだけ、Acquireと予約済みComputeの記録を行います。
//   6. DrawPreparedFrame 残りの記録とEnd/Present。1 Frameに一度だけ呼びます。
//   7. RenderAuxiliaryUIWindow  Main WindowのPresent後、補助WindowごとにFrameを完結させます。
// Scene切替・Resize・補助Windowの生成と破棄は、どのFrameも開始していない間に行います。
// FatalErrorを返したRuntimeは再使用せず、Shutdownします。
//
// Scene用のRHISceneFrameLifecycleは、このRuntimeが所有するWindow別のFrame境界です。
// Clear DemoのRHIFrameLifecycleは単体確認用で、ApplicationとRuntimeは使用しません。
// Shutdownより前にScene側のMesh/Material参照を解放してください。
class ISceneRuntime
{
public:
    virtual ~ISceneRuntime() = default;

    // Shader Assetは選択Backend用のPathを指定します。Windowの所有権は移しません。
    // OpenGLはMaterialごとにPipelineを選ぶため、Pipeline/Shaderの指定を参照しません。
    // 初期化失敗時は各Runtimeが部分生成Resourceを解放します。
    virtual bool Init(Window& window,
        const PipelineSpecification& pipelineSpecification,
        const RHIShaderAssetSpecification& vertexShader,
        const RHIShaderAssetSpecification& fragmentShader) = 0;

    // Init成功後にのみFrame境界を借用できます。Shutdown後の参照は無効です。
    virtual RHISceneFrameLifecycle* GetFrameLifecycle() = 0;
    virtual bool PrepareScene(Scene& scene) = 0;

    // Main SceneとEditor Viewを、描画先別に分けて描けるかを返します。
    virtual bool SupportsSceneFrameCapture() const;
    // 未対応Backendはnullptrを返し、SwapChain描画や別Backendへ暗黙fallbackしません。
    virtual Ref<RHIOffscreenRenderTarget> CreateOffscreenRenderTarget(
        const RHIOffscreenRenderTargetSpecification& specification);
    // Applicationが積んだMain Scene QueueをEditor Layerが上書きする前にSnapshot化します。
    // 更新中に描くBackendはEndSceneで描き終えているため、何もせず成功を返します。
    virtual bool CaptureMainSceneFrame();
    // Editor Viewの描画を始めます。成功後は、CaptureかDiscardのどちらか一方で必ず閉じます。
    // 更新中に描くBackendはここで描画先を切り替え、それ以外は何もせず成功を返します。
    virtual bool BeginOffscreenSceneFrame(const Ref<RHIOffscreenRenderTarget>& renderTarget);
    virtual void DiscardOffscreenSceneFrame(const Ref<RHIOffscreenRenderTarget>& renderTarget);
    // 直前のScene描画Queueを指定Target用SnapshotとしてFrame終了まで保持します。
    // 更新中に描くBackendは、選択OutlineとEntity Pickingを描いて描画先を戻します。
    // selectedEntityID=0では選択Outlineを描かず、Game Viewはこの既定値を使います。
    virtual bool CaptureOffscreenSceneFrame(
        const Ref<RHIOffscreenRenderTarget>& renderTarget, uint32_t selectedEntityID = 0u);

    // Scene更新で使うCompute Encoderです。未対応Backendはnullptrを返します。
    // Computeの記録位置はEncoderが管理し、Graphics Passの途中には記録しません。
    // OpenGLはその場で実行し、DX12とVulkanはEncoderへ予約した処理をBeginFrameの描画Pass開始前に記録します。
    virtual Ref<RHIComputeCommandEncoder> CreateComputeCommandEncoder();

    // 補助Windowは借用します。CloseはNative Window破棄前に必ず呼び、GPU完了を待ちます。
    // 未対応Backendは生成/描画を拒否し、別DeviceへTextureを暗黙転送しません。
    virtual bool CreateAuxiliaryUIWindow(Window& window);
    virtual void DestroyAuxiliaryUIWindow(Window& window);
    // Successだけを描画完了へ計上します。ResizeRequiredは再生成/復帰待ちでCloseせず、
    // FatalErrorだけをClose対象にします。Main/補助は同じThreadから直列に呼びます。
    virtual RHIFrameResult RenderAuxiliaryUIWindow(Window& window, const UIDrawList& drawList);

    // Scene/Layerの更新中に描画命令を発行するBackendはtrueです。
    // falseのBackendは更新中にCPU Queueだけを積み、更新後にAcquireと記録を行います。
    virtual bool RecordsDuringUpdate() const;
    // 更新中に記録するBackendは、ここでMain WindowのFrameを開始します。それ以外は何もしません。
    virtual RHIFrameResult BeginUpdate();

    // UIContext::EndFrame後のCPU DrawListを次のPrepareFrameへ渡します。
    // GPU Resource生成はAcquire前のPrepareFrame内で行います。
    // viewportWidth/Heightは実Pixel、logicalSizeはDrawList単位。省略時だけ1:1を使用します。
    virtual void SubmitUIFrame(const UIDrawList& drawList,
        uint32_t viewportWidth, uint32_t viewportHeight, const math::Vec2& logicalSize = {}) = 0;
    // PrepareはAcquireより前、DrawPreparedはBeginFrame成功後に呼びます。
    // DrawPreparedはEnd/Presentまで行うため、呼び出し側は重ねてEnd/Presentしません。
    virtual bool PrepareFrame() = 0;
    virtual RHIFrameResult DrawPreparedFrame() = 0;
    // Acquire失敗・Resize・終了時に準備済みSnapshotを解放します。
    virtual void DiscardPreparedFrame() = 0;
    virtual bool Resize(uint32_t width, uint32_t height) = 0;
    virtual uint32_t GetWidth() const = 0;
    virtual uint32_t GetHeight() const = 0;
    virtual bool IsInitialized() const = 0;
    // 初期化の途中で失敗した状態や、二度目以降の呼び出しでも安全に完了します。
    virtual void Shutdown() = 0;
};

} // namespace Raven
