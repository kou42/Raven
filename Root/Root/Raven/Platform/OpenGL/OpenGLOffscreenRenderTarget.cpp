#include "Raven/Platform/OpenGL/OpenGLOffscreenRenderTarget.h"

#include "Raven/Platform/OpenGL/OpenGLContext.h"
#include "Raven/Platform/OpenGL/OpenGLFramebuffer.h"
#include "Raven/Platform/OpenGL/RHI/OpenGLRHICommandList.h"
#include "Raven/Renderer/Texture/Texture.h"

#include <glad/glad.h>

#include <algorithm>
#include <cmath>
#include <iostream>
#include <utility>

namespace Raven
{

namespace
{

// GLのエラーは後続の呼び出しまで残ります。Pass開始前のエラーをこのPassの失敗と
// 取り違えないよう読み捨てます。Context喪失時に終わらなくなるため回数を制限します。
void DiscardPreviousErrors()
{
    constexpr int maximumErrors = 16;
    for (int count = 0; count < maximumErrors; ++count)
    {
        const GLenum error = glGetError();
        if (error == GL_NO_ERROR)
        {
            return;
        }
        std::cerr << "[OpenGL Offscreen] Discarding an earlier GL error: " << error << '\n';
    }
}

} // namespace

// OpenGLFramebufferの完全な定義が必要なため、Headerでは生成しません。
OpenGLOffscreenRenderTarget::OpenGLOffscreenRenderTarget() = default;

OpenGLOffscreenRenderTarget::~OpenGLOffscreenRenderTarget()
{
    Shutdown();
}

bool OpenGLOffscreenRenderTarget::SupportsSpecification(
    const RHIOffscreenRenderTargetSpecification& specification)
{
    if (IsValidRHIOffscreenRenderTargetSpecification(specification) == false)
    {
        return false;
    }
    // R16F/R32FのColor AttachmentとBlendは、使用するOpenGL Coreの必須機能です。
    GLint maximumSize = 0;
    glGetIntegerv(GL_MAX_TEXTURE_SIZE, &maximumSize);
    return maximumSize > 0 &&
        specification.Width <= static_cast<std::uint32_t>(maximumSize) &&
        specification.Height <= static_cast<std::uint32_t>(maximumSize);
}

bool OpenGLOffscreenRenderTarget::Init(const RHIContextIdentity& identity,
    const RHIOffscreenRenderTargetSpecification& specification)
{
    if (m_Framebuffer != nullptr || SupportsSpecification(specification) == false)
    {
        return false;
    }

    FramebufferSpecification framebufferSpecification;
    framebufferSpecification.Width = specification.Width;
    framebufferSpecification.Height = specification.Height;
    framebufferSpecification.Attachments.Attachments = { specification.ColorFormat };
    if (specification.EnableEntityPicking == true)
    {
        framebufferSpecification.Attachments.Attachments.push_back(TextureFormat::R32I);
    }
    if (specification.EnableDepth == true)
    {
        framebufferSpecification.Attachments.Attachments.push_back(TextureFormat::Depth24Stencil8);
    }

    // 生成処理はFramebufferとTextureのBindingを変更するため、呼び出し前の値へ戻します。
    GLint previousDraw = 0;
    GLint previousRead = 0;
    GLint previousTexture = 0;
    glGetIntegerv(GL_DRAW_FRAMEBUFFER_BINDING, &previousDraw);
    glGetIntegerv(GL_READ_FRAMEBUFFER_BINDING, &previousRead);
    glGetIntegerv(GL_TEXTURE_BINDING_2D, &previousTexture);
    m_Framebuffer = CreateScope<OpenGLFramebuffer>(framebufferSpecification);
    glBindFramebuffer(GL_DRAW_FRAMEBUFFER, static_cast<GLuint>(previousDraw));
    glBindFramebuffer(GL_READ_FRAMEBUFFER, static_cast<GLuint>(previousRead));
    glBindTexture(GL_TEXTURE_2D, static_cast<GLuint>(previousTexture));

    SetLifetime(identity, true, true);
    m_Specification = specification;
    const std::size_t colorCount = specification.EnableEntityPicking == true ? 2u : 1u;
    if (m_Framebuffer->IsComplete() == true &&
        m_Framebuffer->GetColorAttachmentCount() == colorCount &&
        m_Framebuffer->GetColorAttachment(ColorAttachmentIndex) != nullptr)
    {
        m_ColorAttachment =
            m_Framebuffer->GetColorAttachment(ColorAttachmentIndex)->GetRHITexture();
    }
    if (m_ColorAttachment == nullptr || glGetError() != GL_NO_ERROR)
    {
        Shutdown();
        return false;
    }
    return true;
}

void OpenGLOffscreenRenderTarget::Shutdown()
{
    m_PickingState.Reset();
    m_ColorAttachment.reset();
    if (m_Framebuffer != nullptr)
    {
        const OpenGLResourceReleaseContext release(*this);
        if (release.IsUsable() == false)
        {
            // 生成したContextは破棄済みで、Framebuffer ObjectはGL側が回収しています。
            m_Framebuffer->AbandonNativeObject();
        }
        m_Framebuffer.reset();
    }
}

const RHIOffscreenRenderTargetSpecification&
OpenGLOffscreenRenderTarget::GetSpecification() const
{
    return m_Specification;
}

const Ref<RHITexture>& OpenGLOffscreenRenderTarget::GetColorAttachment() const
{
    return m_ColorAttachment;
}

bool OpenGLOffscreenRenderTarget::IsValid() const
{
    return m_Framebuffer != nullptr && m_ColorAttachment != nullptr;
}

RHIRenderTargetOrigin OpenGLOffscreenRenderTarget::GetColorOrigin() const
{
    return RHIRenderTargetOrigin::BottomLeft;
}

bool OpenGLOffscreenRenderTarget::SupportsEntityPicking() const
{
    return IsValid() == true && m_Specification.EnableEntityPicking == true;
}

bool OpenGLOffscreenRenderTarget::RequestEntityPicking(
    std::uint32_t x, std::uint32_t y, std::uint64_t& outSequence)
{
    return SupportsEntityPicking() == true &&
        m_PickingState.Request(m_Specification.Width, m_Specification.Height, x, y, outSequence);
}

bool OpenGLOffscreenRenderTarget::ConsumeEntityPickingResult(
    std::uint64_t& outSequence, std::int32_t& outEntityID)
{
    return m_PickingState.ConsumeResult(outSequence, outEntityID);
}

bool OpenGLOffscreenRenderTarget::HasPendingEntityPickingRequest() const
{
    return SupportsEntityPicking() == true && m_PickingState.HasPendingRequest();
}

bool OpenGLOffscreenRenderTarget::TakePendingEntityPickingRequest(
    RHIEntityPickingRequest& outRequest)
{
    return SupportsEntityPicking() == true && m_PickingState.TakePendingRequest(outRequest);
}

bool OpenGLOffscreenRenderTarget::CanRenderInCurrentContext() const
{
    return IsValid() == true && OpenGLContext::CanUseResource(*this) == true;
}

std::uint32_t OpenGLOffscreenRenderTarget::GetFramebufferID() const
{
    return m_Framebuffer != nullptr ? m_Framebuffer->GetRendererID() : 0u;
}

void OpenGLOffscreenRenderTarget::BindColorPass() const
{
    m_Framebuffer->Bind();
    m_Framebuffer->SelectDrawAttachment(ColorAttachmentIndex);
}

void OpenGLOffscreenRenderTarget::BindEntityPickingPass() const
{
    m_Framebuffer->Bind();
    m_Framebuffer->SelectDrawAttachment(PickingAttachmentIndex);
}

bool OpenGLOffscreenRenderTarget::ReadEntityPickingPixel(const RHIEntityPickingRequest& request)
{
    if (SupportsEntityPicking() == false ||
        request.X >= m_Specification.Width || request.Y >= m_Specification.Height)
    {
        return false;
    }
    const std::int32_t entityID = m_Framebuffer->ReadPixel(PickingAttachmentIndex,
        static_cast<int>(request.X), static_cast<int>(m_Specification.Height - 1u - request.Y));
    return glGetError() == GL_NO_ERROR &&
        m_PickingState.PublishResult(request.Sequence, entityID) == true;
}

bool OpenGLOffscreenPass::IsCurrentPass(const Ref<RHIOffscreenRenderTarget>& renderTarget) const
{
    return m_Target != nullptr && m_Target == renderTarget;
}

bool OpenGLOffscreenPass::Begin(
    const Ref<RHIOffscreenRenderTarget>& renderTarget, const float clearColor[4])
{
    const auto target = std::dynamic_pointer_cast<OpenGLOffscreenRenderTarget>(renderTarget);
    if (m_Target != nullptr || clearColor == nullptr || target == nullptr ||
        target->CanRenderInCurrentContext() == false ||
        std::all_of(clearColor, clearColor + 4,
            [](float channel) { return std::isfinite(channel); }) == false)
    {
        return false;
    }

    GLint drawFramebuffer = 0;
    glGetIntegerv(GL_DRAW_FRAMEBUFFER_BINDING, &drawFramebuffer);
    if (drawFramebuffer != 0)
    {
        return false;
    }
    DiscardPreviousErrors();

    const OpenGLRHICommandList state;
    m_Saved.Viewport = state.GetViewport();
    m_Saved.Scissor = state.GetScissor();
    glGetIntegerv(GL_READ_FRAMEBUFFER_BINDING, &m_Saved.ReadFramebuffer);
    GLboolean colorWrite[4]{};
    GLboolean depthWrite = GL_TRUE;
    glGetBooleanv(GL_COLOR_WRITEMASK, colorWrite);
    glGetBooleanv(GL_DEPTH_WRITEMASK, &depthWrite);
    for (std::size_t channel = 0u; channel < m_Saved.ColorWrite.size(); ++channel)
    {
        m_Saved.ColorWrite[channel] = colorWrite[channel] == GL_TRUE;
    }
    m_Saved.DepthWrite = depthWrite == GL_TRUE;

    m_Target = target;
    m_Target->BindColorPass();
    // 直前の描画が残したScissorとWrite MaskはClearの範囲にも影響します。
    glDisable(GL_SCISSOR_TEST);
    glColorMask(GL_TRUE, GL_TRUE, GL_TRUE, GL_TRUE);
    glClearBufferfv(GL_COLOR, 0, clearColor);
    if (m_Target->GetSpecification().EnableDepth == true)
    {
        glDepthMask(GL_TRUE);
        glClearBufferfi(GL_DEPTH_STENCIL, 0, 1.0f, 0);
        glDepthMask(depthWrite);
    }
    if (glGetError() != GL_NO_ERROR)
    {
        Restore();
        return false;
    }
    return true;
}

bool OpenGLOffscreenPass::End(const Ref<RHIOffscreenRenderTarget>& renderTarget)
{
    if (IsCurrentPass(renderTarget) == false)
    {
        return false;
    }
    GLint drawFramebuffer = 0;
    glGetIntegerv(GL_DRAW_FRAMEBUFFER_BINDING, &drawFramebuffer);
    const bool balanced = m_PickingActive == false &&
        static_cast<GLuint>(drawFramebuffer) == m_Target->GetFramebufferID();
    Restore();
    return balanced;
}

bool OpenGLOffscreenPass::BeginSequence()
{
    GLint drawFramebuffer = 0;
    glGetIntegerv(GL_DRAW_FRAMEBUFFER_BINDING, &drawFramebuffer);
    const GLuint expected = m_Target != nullptr ? m_Target->GetFramebufferID() : 0u;
    if (m_SequenceActive == true || m_PickingActive == true ||
        static_cast<GLuint>(drawFramebuffer) != expected)
    {
        return false;
    }
    const OpenGLRHICommandList state;
    m_OuterViewport = state.GetViewport();
    m_OuterScissor = state.GetScissor();
    m_OuterSaved = m_Saved;
    m_OuterTarget = std::move(m_Target);
    m_Target.reset();
    glBindFramebuffer(GL_DRAW_FRAMEBUFFER, 0);
    m_SequenceActive = true;
    return true;
}

bool OpenGLOffscreenPass::EndSequence()
{
    if (m_SequenceActive == false || m_Target != nullptr)
    {
        return false;
    }
    m_SequenceActive = false;
    m_Target = std::move(m_OuterTarget);
    m_OuterTarget.reset();
    m_Saved = m_OuterSaved;
    if (m_Target != nullptr)
    {
        m_Target->BindColorPass();
    }
    ApplyViewportAndScissor(m_OuterViewport, m_OuterScissor);
    return true;
}

bool OpenGLOffscreenPass::BeginEntityPicking(
    const Ref<RHIOffscreenRenderTarget>& renderTarget, const RHIEntityPickingRequest& request)
{
    if (IsCurrentPass(renderTarget) == false || m_PickingActive == true ||
        m_Target->SupportsEntityPicking() == false || request.Sequence == 0u ||
        request.X >= m_Target->GetSpecification().Width ||
        request.Y >= m_Target->GetSpecification().Height)
    {
        return false;
    }
    DiscardPreviousErrors();
    m_Target->BindEntityPickingPass();
    glDisable(GL_SCISSOR_TEST);
    glColorMask(GL_TRUE, GL_TRUE, GL_TRUE, GL_TRUE);
    // Entityが存在しないPixelは-1です。0(InvalidEntityIndex)とも区別できます。
    constexpr GLint emptyEntity[4]{ -1, -1, -1, -1 };
    glClearBufferiv(GL_COLOR,
        static_cast<GLint>(OpenGLOffscreenRenderTarget::PickingAttachmentIndex), emptyEntity);
    if (glGetError() != GL_NO_ERROR)
    {
        m_Target->BindColorPass();
        return false;
    }
    m_PickingRequest = request;
    m_PickingActive = true;
    return true;
}

bool OpenGLOffscreenPass::EndEntityPicking(
    const Ref<RHIOffscreenRenderTarget>& renderTarget, const RHIEntityPickingRequest& request)
{
    if (IsCurrentPass(renderTarget) == false || m_PickingActive == false ||
        request.Sequence != m_PickingRequest.Sequence ||
        request.X != m_PickingRequest.X || request.Y != m_PickingRequest.Y)
    {
        return false;
    }
    m_PickingActive = false;
    // 描画中にGLエラーが起きた場合は、誤った選択になり得る値を公開しません。
    const bool published = glGetError() == GL_NO_ERROR &&
        m_Target->ReadEntityPickingPixel(request) == true;
    m_Target->BindColorPass();
    return published;
}

void OpenGLOffscreenPass::Abort()
{
    if (m_Target != nullptr)
    {
        Restore();
    }
    if (m_SequenceActive == true)
    {
        // 一時的に閉じていた外側のPassも、開始前の描画先と状態へ戻します。
        m_SequenceActive = false;
        m_Target = std::move(m_OuterTarget);
        m_OuterTarget.reset();
        m_Saved = m_OuterSaved;
        if (m_Target != nullptr)
        {
            Restore();
        }
    }
}

void OpenGLOffscreenPass::ApplyViewportAndScissor(const RHIViewport& viewport, const RHIScissor& scissor)
{
    OpenGLRHICommandList state;
    state.SetViewport(viewport.X, viewport.Y, viewport.Width, viewport.Height);
    glScissor(scissor.X, scissor.Y,
        static_cast<GLsizei>(scissor.Width), static_cast<GLsizei>(scissor.Height));
    if (scissor.Enabled == true)
    {
        glEnable(GL_SCISSOR_TEST);
    }
    else
    {
        glDisable(GL_SCISSOR_TEST);
    }
}

void OpenGLOffscreenPass::Restore()
{
    glBindFramebuffer(GL_DRAW_FRAMEBUFFER, 0);
    glBindFramebuffer(GL_READ_FRAMEBUFFER, static_cast<GLuint>(m_Saved.ReadFramebuffer));
    ApplyViewportAndScissor(m_Saved.Viewport, m_Saved.Scissor);
    glColorMask(m_Saved.ColorWrite[0], m_Saved.ColorWrite[1],
        m_Saved.ColorWrite[2], m_Saved.ColorWrite[3]);
    glDepthMask(m_Saved.DepthWrite);
    m_PickingActive = false;
    m_PickingRequest = {};
    m_Target.reset();
}

} // namespace Raven
