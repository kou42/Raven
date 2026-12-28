#pragma once

#include "Raven/Renderer/RHI/RHICommandList.h"
#include "Raven/Renderer/RHI/RHIOffscreenRenderTarget.h"

#include <array>
#include <cstdint>

namespace Raven
{

class OpenGLFramebuffer;

// 既存のOpenGLFramebufferを内部で使用するoff-screen描画先です。
//
// Framebuffer ObjectはContext間で共有されないため、描画は生成したContextだけで行います。
// Color Textureは共有Contextでも有効なので、補助WindowのRaven UIからSamplingできます。
// OpenGLのTextureは左下が原点です。描画命令とPickingの左上原点座標は、この層で変換します。
class OpenGLOffscreenRenderTarget final : public RHIOffscreenRenderTarget
{
public:
    static constexpr std::size_t ColorAttachmentIndex = 0u;
    static constexpr std::size_t PickingAttachmentIndex = 1u;

    OpenGLOffscreenRenderTarget();
    ~OpenGLOffscreenRenderTarget() override;

    // 現在のContextで生成できる仕様かを、Resourceを生成せずに調べます。
    static bool SupportsSpecification(const RHIOffscreenRenderTargetSpecification& specification);
    // 失敗時は部分生成したResourceを解放します。Contextの状態は変更しません。
    bool Init(const RHIContextIdentity& identity,
        const RHIOffscreenRenderTargetSpecification& specification);

    const RHIOffscreenRenderTargetSpecification& GetSpecification() const override;
    const Ref<RHITexture>& GetColorAttachment() const override;
    bool IsValid() const override;
    RHIRenderTargetOrigin GetColorOrigin() const override;

    bool SupportsEntityPicking() const override;
    bool RequestEntityPicking(std::uint32_t x, std::uint32_t y,
        std::uint64_t& outSequence) override;
    bool ConsumeEntityPickingResult(
        std::uint64_t& outSequence, std::int32_t& outEntityID) override;
    bool HasPendingEntityPickingRequest() const override;
    bool TakePendingEntityPickingRequest(RHIEntityPickingRequest& outRequest) override;

    // 現在のContextでFramebuffer Objectを使用できる場合だけtrueです。
    bool CanRenderInCurrentContext() const;
    std::uint32_t GetFramebufferID() const;
    void BindColorPass() const;
    // Color Attachmentへの出力を無効にし、整数Attachmentだけを書き込み対象にします。
    void BindEntityPickingPass() const;
    // GPUの完了を待って1 Pixelを読む同期Readbackです。要求があったFrameでだけ呼びます。
    bool ReadEntityPickingPixel(const RHIEntityPickingRequest& request);

private:
    void Shutdown();

    RHIOffscreenRenderTargetSpecification m_Specification{};
    Scope<OpenGLFramebuffer> m_Framebuffer;
    Ref<RHITexture> m_ColorAttachment;
    RHIEntityPickingReadbackState m_PickingState;
};

// off-screen Passの開始から終了までの状態を1か所で管理します。
// 共通Scene命令と、Viewを開閉するRenderCommandの両方が使用し、同じ制約を適用します。
// - Default Framebufferが選択されている間だけ開始でき、入れ子を許可しません。
//   開いているPassの途中で別のTargetへ描く場合は、BeginSequence()で一時的に閉じます。
// - 終了・中断時は必ずDefault Framebufferへ戻し、開始前のViewport等を復元します。
class OpenGLOffscreenPass final
{
public:
    OpenGLOffscreenPass() = default;
    OpenGLOffscreenPass(const OpenGLOffscreenPass&) = delete;
    OpenGLOffscreenPass& operator=(const OpenGLOffscreenPass&) = delete;

    bool Begin(const Ref<RHIOffscreenRenderTarget>& renderTarget, const float clearColor[4]);
    // 別のTargetを渡した場合は何も変更せず拒否します。Picking中、または描画中に
    // Framebufferが切り替えられていた場合は、描画先を戻したうえで失敗を返します。
    bool End(const Ref<RHIOffscreenRenderTarget>& renderTarget);
    bool BeginEntityPicking(const Ref<RHIOffscreenRenderTarget>& renderTarget,
        const RHIEntityPickingRequest& request);
    bool EndEntityPicking(const Ref<RHIOffscreenRenderTarget>& renderTarget,
        const RHIEntityPickingRequest& request);
    // Frame破棄用です。Passが開いていない場合は何もしません。
    void Abort();

    // off-screen Passを続けて記録する間、開いているPassを内容を保ったまま閉じます。
    // EndSequence()が元の描画先とViewport/Scissorへ戻します。入れ子にはできません。
    bool BeginSequence();
    bool EndSequence();
    bool IsSequenceActive() const { return m_SequenceActive; }

    bool IsActive() const { return m_Target != nullptr; }
    bool IsEntityPickingActive() const { return m_PickingActive; }
    const Ref<OpenGLOffscreenRenderTarget>& GetTarget() const { return m_Target; }

private:
    bool IsCurrentPass(const Ref<RHIOffscreenRenderTarget>& renderTarget) const;
    void Restore();
    static void ApplyViewportAndScissor(const RHIViewport& viewport, const RHIScissor& scissor);

    struct SavedState
    {
        std::int32_t ReadFramebuffer = 0;
        RHIViewport Viewport;
        RHIScissor Scissor;
        std::array<bool, 4> ColorWrite{ true, true, true, true };
        bool DepthWrite = true;
    };

    Ref<OpenGLOffscreenRenderTarget> m_Target;
    SavedState m_Saved;
    RHIEntityPickingRequest m_PickingRequest{};
    bool m_PickingActive = false;
    // 連続するPassの外側で開いていたPassと、その時点の状態です。
    Ref<OpenGLOffscreenRenderTarget> m_OuterTarget;
    SavedState m_OuterSaved;
    RHIViewport m_OuterViewport;
    RHIScissor m_OuterScissor;
    bool m_SequenceActive = false;
};

} // namespace Raven
