#include "Raven/Platform/OpenGL/RHI/OpenGLRHICommandList.h"

#include <algorithm>
#include <cmath>
#include <iostream>
#include <limits>
#include <type_traits>
#include <utility>

#include <glad/glad.h>
#include <GLFW/glfw3.h>

#include "Raven/Platform/OpenGL/RHI/OpenGLCompute.h"
#include "Raven/Platform/OpenGL/RHI/OpenGLRHIDevice.h"
#include "Raven/Platform/OpenGL/RHI/OpenGLRHIBuffer.h"
#include "Raven/Platform/OpenGL/RHI/OpenGLRHITexture.h"

#include "Raven/Renderer/Buffer/IndexBuffer.h"
#include "Raven/Renderer/Framebuffer.h"
#include "Raven/Renderer/Buffer/VertexArray.h"
#include "Raven/Renderer/Pipeline/Pipeline.h"
#include "Raven/Renderer/Shader/Shader.h"
#include "Raven/Renderer/Texture/Texture.h"

namespace Raven
{
namespace
{

GLenum ToOpenGLPrimitiveTopology(PrimitiveTopology topology)
{
    switch (topology)
    {
    case PrimitiveTopology::Triangles:
        return GL_TRIANGLES;
    case PrimitiveTopology::Lines:
        return GL_LINES;
    case PrimitiveTopology::Points:
        return GL_POINTS;
    case PrimitiveTopology::None:
    default:
        return GL_NONE;
    }
}

} // namespace

void OpenGLRHICommandList::Init()
{
    // 旧OpenGLRendererAPI::Init()が担当していた既定stateです。
    // Backend固有stateをRHI側へ集約し、Renderer上位層がLegacy RendererAPI objectを
    // 初期化のためだけに保持しなくても同じ描画条件から開始できるようにします。
    glEnable(GL_DEPTH_TEST);
    glDepthFunc(GL_LESS);
    glClearDepth(1.0);

    glEnable(GL_BLEND);
    glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
}

void OpenGLRHICommandList::BindRenderTarget(const Framebuffer& framebuffer)
{
    // 既存Framebuffer::BindがFBO選択とAttachmentサイズへのViewport同期を担当します。
    // RHI側でnative IDを再取得せず、既存のMRT/Picking構成をそのまま利用します。
    framebuffer.Bind();
}

bool OpenGLRHICommandList::BeginOffscreenRenderTarget(
    const Ref<RHIOffscreenRenderTarget>& renderTarget, const float clearColor[4])
{
    return m_OffscreenPass->Begin(renderTarget, clearColor);
}

bool OpenGLRHICommandList::EndOffscreenRenderTarget(const Ref<RHIOffscreenRenderTarget>& renderTarget)
{
    return m_OffscreenPass->End(renderTarget);
}

bool OpenGLRHICommandList::BeginEntityPickingPass(
    const Ref<RHIOffscreenRenderTarget>& renderTarget, const RHIEntityPickingRequest& request)
{
    return m_OffscreenPass->BeginEntityPicking(renderTarget, request);
}

bool OpenGLRHICommandList::EndEntityPickingPass(
    const Ref<RHIOffscreenRenderTarget>& renderTarget, const RHIEntityPickingRequest& request)
{
    return m_OffscreenPass->EndEntityPicking(renderTarget, request);
}

bool OpenGLRHICommandList::IsOffscreenRenderTargetActive() const
{
    return m_OffscreenPass->IsActive();
}

void OpenGLRHICommandList::BindDefaultRenderTarget()
{
    // UI OverlayはEditorのScene/Game offscreen targetではなくWindowへ描画します。
    // Draw/Readの両方を切り替え、外部stateの復元は呼び出し側の既存契約に従います。
    glBindFramebuffer(GL_FRAMEBUFFER, 0);

    // Windowの表示先を明示します。Single Buffer contextではFrontへ描画します。
    GLboolean doubleBuffered = GL_FALSE;
    glGetBooleanv(GL_DOUBLEBUFFER, &doubleBuffered);
    glDrawBuffer(doubleBuffered == GL_TRUE ? GL_BACK : GL_FRONT);
}

RHIRenderTargetState OpenGLRHICommandList::CaptureRenderTargetState() const
{
    GLint drawTarget = 0;
    GLint readTarget = 0;
    GLint readBuffer = 0;
    glGetIntegerv(GL_DRAW_FRAMEBUFFER_BINDING, &drawTarget);
    glGetIntegerv(GL_READ_FRAMEBUFFER_BINDING, &readTarget);
    glGetIntegerv(GL_READ_BUFFER, &readBuffer);

    RHIRenderTargetState state{};
    state.DrawTarget = static_cast<uint32_t>(drawTarget);
    state.ReadTarget = static_cast<uint32_t>(readTarget);
    state.ReadBuffer = static_cast<uint32_t>(readBuffer);

    // MRTの複数color attachmentへの出力先はGL_DRAW_BUFFERだけでは復元できません。
    // FBOごとに保持される全slotを退避し、未使用slotのGL_NONEも含めて保存します。
    GLint maxDrawBuffers = 0;
    glGetIntegerv(GL_MAX_DRAW_BUFFERS, &maxDrawBuffers);
    for (GLint index = 0; index < maxDrawBuffers; ++index)
    {
        GLint buffer = GL_NONE;
        glGetIntegerv(GL_DRAW_BUFFER0 + index, &buffer);
        state.DrawBuffers.push_back(static_cast<uint32_t>(buffer));
    }
    return state;
}

void OpenGLRHICommandList::RestoreRenderTargetState(const RHIRenderTargetState& state)
{
    glBindFramebuffer(GL_DRAW_FRAMEBUFFER, static_cast<GLuint>(state.DrawTarget));
    if (state.DrawBuffers.empty() == false)
    {
        if (state.DrawTarget == 0u)
        {
            // Default framebufferはglDrawBuffersへ複数のbufferを指定できません。
            glDrawBuffer(static_cast<GLenum>(state.DrawBuffers.front()));
        }
        else
        {
            std::vector<GLenum> buffers;
            buffers.reserve(state.DrawBuffers.size());
            for (uint32_t buffer : state.DrawBuffers)
            {
                buffers.push_back(static_cast<GLenum>(buffer));
            }
            glDrawBuffers(static_cast<GLsizei>(buffers.size()), buffers.data());
        }
    }

    // Read targetとRead bufferはDraw側と独立して復元します。
    glBindFramebuffer(GL_READ_FRAMEBUFFER, static_cast<GLuint>(state.ReadTarget));
    glReadBuffer(static_cast<GLenum>(state.ReadBuffer));
}

void OpenGLRHICommandList::SetViewport(int32_t x, int32_t y, uint32_t width, uint32_t height)
{
    glViewport(
        static_cast<GLint>(x),
        static_cast<GLint>(y),
        static_cast<GLsizei>(width),
        static_cast<GLsizei>(height));
}

RHIViewport OpenGLRHICommandList::GetViewport() const
{
    GLint viewport[4] = {};
    glGetIntegerv(GL_VIEWPORT, viewport);

    RHIViewport result{};
    result.X = viewport[0];
    result.Y = viewport[1];
    result.Width = viewport[2] > 0 ? static_cast<uint32_t>(viewport[2]) : 0u;
    result.Height = viewport[3] > 0 ? static_cast<uint32_t>(viewport[3]) : 0u;
    return result;
}

void OpenGLRHICommandList::SetScissor(bool enabled, int32_t x, int32_t y, uint32_t width, uint32_t height)
{
    if (enabled == false)
    {
        glDisable(GL_SCISSOR_TEST);
        return;
    }

    // glScissorは左下原点のPixel矩形を受け取ります。座標変換は上位UI層の責務です。
    glScissor(static_cast<GLint>(x), static_cast<GLint>(y),
        static_cast<GLsizei>(width), static_cast<GLsizei>(height));
    glEnable(GL_SCISSOR_TEST);
}

RHIScissor OpenGLRHICommandList::GetScissor() const
{
    GLint box[4] = {};
    glGetIntegerv(GL_SCISSOR_BOX, box);

    RHIScissor result{};
    result.Enabled = glIsEnabled(GL_SCISSOR_TEST) == GL_TRUE;
    result.X = box[0];
    result.Y = box[1];
    result.Width = box[2] > 0 ? static_cast<uint32_t>(box[2]) : 0u;
    result.Height = box[3] > 0 ? static_cast<uint32_t>(box[3]) : 0u;
    return result;
}

RHIOverlayRasterState OpenGLRHICommandList::CaptureOverlayRasterState() const
{
    RHIOverlayRasterState state{};
    state.DepthTest = glIsEnabled(GL_DEPTH_TEST) == GL_TRUE;
    state.Blend = glIsEnabled(GL_BLEND) == GL_TRUE;
    state.CullFace = glIsEnabled(GL_CULL_FACE) == GL_TRUE;

    GLboolean depthWrite = GL_TRUE;
    GLboolean colorWrite[4] = {};
    GLint polygonMode[2] = {};
    GLint blendSrcRGB = 0;
    GLint blendDstRGB = 0;
    GLint blendSrcAlpha = 0;
    GLint blendDstAlpha = 0;
    GLint blendEquationRGB = 0;
    GLint blendEquationAlpha = 0;
    glGetBooleanv(GL_DEPTH_WRITEMASK, &depthWrite);
    glGetBooleanv(GL_COLOR_WRITEMASK, colorWrite);
    glGetIntegerv(GL_POLYGON_MODE, polygonMode);
    glGetIntegerv(GL_BLEND_SRC_RGB, &blendSrcRGB);
    glGetIntegerv(GL_BLEND_DST_RGB, &blendDstRGB);
    glGetIntegerv(GL_BLEND_SRC_ALPHA, &blendSrcAlpha);
    glGetIntegerv(GL_BLEND_DST_ALPHA, &blendDstAlpha);
    glGetIntegerv(GL_BLEND_EQUATION_RGB, &blendEquationRGB);
    glGetIntegerv(GL_BLEND_EQUATION_ALPHA, &blendEquationAlpha);

    state.DepthWrite = depthWrite == GL_TRUE;
    for (int index = 0; index < 4; ++index)
    {
        state.ColorWrite[index] = colorWrite[index] == GL_TRUE;
    }
    state.PolygonMode[0] = polygonMode[0];
    state.PolygonMode[1] = polygonMode[1];
    state.BlendSrcRGB = blendSrcRGB;
    state.BlendDstRGB = blendDstRGB;
    state.BlendSrcAlpha = blendSrcAlpha;
    state.BlendDstAlpha = blendDstAlpha;
    state.BlendEquationRGB = blendEquationRGB;
    state.BlendEquationAlpha = blendEquationAlpha;
    return state;
}

void OpenGLRHICommandList::RestoreOverlayRasterState(const RHIOverlayRasterState& state)
{
    // Pipeline::Bind()が上書きするstateもUI開始時の実際のGL値へ戻します。
    // RavenのOpenGL 3.3 Core ContextではfaceはGL_FRONT_AND_BACKだけが有効です。
    // FRONT/BACK個別指定はGL_INVALID_ENUMになり、後続のGPU診断まで汚染します。
    // Coreでは両面のmodeは共通なので、取得済みの先頭値で一度だけ復元します。
    glPolygonMode(GL_FRONT_AND_BACK, static_cast<GLenum>(state.PolygonMode[0]));
    glColorMask(state.ColorWrite[0] ? GL_TRUE : GL_FALSE,
        state.ColorWrite[1] ? GL_TRUE : GL_FALSE,
        state.ColorWrite[2] ? GL_TRUE : GL_FALSE,
        state.ColorWrite[3] ? GL_TRUE : GL_FALSE);
    glDepthMask(state.DepthWrite ? GL_TRUE : GL_FALSE);
    glBlendFuncSeparate(static_cast<GLenum>(state.BlendSrcRGB),
        static_cast<GLenum>(state.BlendDstRGB),
        static_cast<GLenum>(state.BlendSrcAlpha),
        static_cast<GLenum>(state.BlendDstAlpha));
    glBlendEquationSeparate(static_cast<GLenum>(state.BlendEquationRGB),
        static_cast<GLenum>(state.BlendEquationAlpha));
    if (state.DepthTest == true) { glEnable(GL_DEPTH_TEST); }
    else { glDisable(GL_DEPTH_TEST); }
    if (state.Blend == true) { glEnable(GL_BLEND); }
    else { glDisable(GL_BLEND); }
    if (state.CullFace == true) { glEnable(GL_CULL_FACE); }
    else { glDisable(GL_CULL_FACE); }
}

RHIOverlayBindingState OpenGLRHICommandList::CaptureOverlayBindingState() const
{
    RHIOverlayBindingState state{};
    GLint vertexArray = 0;
    GLint arrayBuffer = 0;
    GLint program = 0;
    GLint activeTexture = GL_TEXTURE0;
    GLint texture2DUnit0 = 0;
    glGetIntegerv(GL_VERTEX_ARRAY_BINDING, &vertexArray);
    glGetIntegerv(GL_ARRAY_BUFFER_BINDING, &arrayBuffer);
    glGetIntegerv(GL_CURRENT_PROGRAM, &program);
    glGetIntegerv(GL_ACTIVE_TEXTURE, &activeTexture);

    // Unit 0のbindingはactive unitとは独立です。問い合わせ後に元のunitへ戻します。
    glActiveTexture(GL_TEXTURE0);
    glGetIntegerv(GL_TEXTURE_BINDING_2D, &texture2DUnit0);
    glActiveTexture(static_cast<GLenum>(activeTexture));

    state.VertexArray = static_cast<uint32_t>(vertexArray);
    state.ArrayBuffer = static_cast<uint32_t>(arrayBuffer);
    state.Program = static_cast<uint32_t>(program);
    state.ActiveTexture = static_cast<uint32_t>(activeTexture);
    state.Texture2DUnit0 = static_cast<uint32_t>(texture2DUnit0);
    return state;
}

void OpenGLRHICommandList::RestoreOverlayBindingState(const RHIOverlayBindingState& state)
{
    // VAOを先に戻すことで、VAOごとに異なるElement Buffer bindingも元に戻ります。
    // GL_ARRAY_BUFFERはVAOに属さないため別途復元します。
    glBindVertexArray(static_cast<GLuint>(state.VertexArray));
    glBindBuffer(GL_ARRAY_BUFFER, static_cast<GLuint>(state.ArrayBuffer));
    glUseProgram(static_cast<GLuint>(state.Program));
    glActiveTexture(GL_TEXTURE0);
    glBindTexture(GL_TEXTURE_2D, static_cast<GLuint>(state.Texture2DUnit0));
    glActiveTexture(static_cast<GLenum>(state.ActiveTexture));
}

void OpenGLRHICommandList::SetClearColor(float r, float g, float b, float a)
{
    glClearColor(r, g, b, a);
}

void OpenGLRHICommandList::Clear()
{
    // 直前のTransparent pass等でDepth Writeが無効化されている可能性があります。
    // Depth Bufferを確実にclearするため、既存OpenGLRendererAPIと同じく明示的に有効化します。
    glDepthMask(GL_TRUE);
    glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
}

void OpenGLRHICommandList::BindPipeline(const Ref<Pipeline>& pipeline)
{
    if (pipeline == nullptr)
    {
        return;
    }

    // 現段階ではLegacy PipelineがOpenGL stateとShader bindingを適用します。
    // CommandList側で現在Pipelineを保持することで、DrawIndexed / Texture / Uniformは
    // RendererAPIへ戻らず同じPipeline stateを基準に処理できます。
    pipeline->Bind();
    m_CurrentPipeline = pipeline;
}

void OpenGLRHICommandList::BindTexture(const std::string& name, const Ref<Texture>& texture, uint32_t slot)
{
    if (texture == nullptr || m_CurrentPipeline == nullptr)
    {
        return;
    }

    const Ref<Shader> shader = m_CurrentPipeline->GetShader();
    if (shader == nullptr)
    {
        return;
    }

    // Texture objectのnative bindingは現行Texture abstractionへ委譲します。
    // Sampler / DescriptorをRHI化する段階で、このLegacy Texture依存をRHI Resourceへ置き換えます。
    texture->Bind(slot);
    shader->SetInt(name, static_cast<int>(slot));
}

void OpenGLRHICommandList::UploadUniform(const std::string& name, const UniformValue& value)
{
    if (m_CurrentPipeline == nullptr)
    {
        return;
    }

    const Ref<Shader> shader = m_CurrentPipeline->GetShader();
    if (shader == nullptr)
    {
        return;
    }

    // 現行UniformValueをOpenGL Shader setterへ変換する互換Bridgeです。
    // 将来Constant/Uniform BufferとDescriptor bindingを導入した後は、Material parameterを
    // BufferへpackしてCommandListからResource bindingする経路へ置き換えます。
    std::visit([&](const auto& uniform)
    {
        using T = std::decay_t<decltype(uniform)>;

        if constexpr (std::is_same_v<T, int>)
        {
            shader->SetInt(name, uniform);
        }
        else if constexpr (std::is_same_v<T, float>)
        {
            shader->SetFloat(name, uniform);
        }
        else if constexpr (std::is_same_v<T, math::Vec2>)
        {
            shader->SetVec2(name, uniform);
        }
        else if constexpr (std::is_same_v<T, math::Vec3>)
        {
            shader->SetVec3(name, uniform);
        }
        else if constexpr (std::is_same_v<T, math::Vec4>)
        {
            shader->SetVec4(name, uniform);
        }
        else if constexpr (std::is_same_v<T, math::Mat4>)
        {
            shader->SetMat4(name, uniform);
        }
    }, value);
}

void OpenGLRHICommandList::DrawIndexed(const Ref<VertexArray>& vertexArray, uint32_t indexCount, uint32_t firstIndex)
{
    if (vertexArray == nullptr || vertexArray->IsUsable() == false)
    {
        return;
    }

    const Ref<IndexBuffer>& indexBuffer = vertexArray->GetIndexBuffer();
    if (indexBuffer == nullptr)
    {
        return;
    }

    // UIのCommand別描画に備え、IndexBufferの部分範囲を安全に扱います。
    if (firstIndex > indexBuffer->GetCount())
    {
        return;
    }

    const uint32_t remainingCount = indexBuffer->GetCount() - firstIndex;
    const uint32_t resolvedIndexCount = indexCount == 0 ? remainingCount : indexCount;
    if (resolvedIndexCount == 0 || resolvedIndexCount > remainingCount)
    {
        return;
    }

    // 明示Index数がBuffer容量を超えるDrawはOpenGLへ送らないようにします。
    if (resolvedIndexCount > indexBuffer->GetCount())
    {
        return;
    }

    PrimitiveTopology topology = PrimitiveTopology::Triangles;
    if (m_CurrentPipeline != nullptr)
    {
        topology = m_CurrentPipeline->GetSpecification().Topology;
    }

    const GLenum primitive = ToOpenGLPrimitiveTopology(topology);
    if (primitive == GL_NONE)
    {
        return;
    }

    vertexArray->Bind();
    glDrawElements(
        primitive,
        static_cast<GLsizei>(resolvedIndexCount),
        GL_UNSIGNED_INT,
        reinterpret_cast<const void*>(static_cast<std::size_t>(firstIndex) * sizeof(uint32_t)));
}

namespace
{
struct OpenGLSceneState
{
    RHIViewport Viewport;
    RHIScissor Scissor;
    RHIOverlayBindingState Bindings;
    RHIOverlayRasterState Raster;
    GLint DepthFunction = GL_LESS;
    GLint CullMode = GL_BACK;
    GLint FrontFace = GL_CCW;
    // ScreenPass契約だけが使うUnit 1のBindingです。Unit 0はBindingsに含まれます。
    GLint TextureUnit1 = 0;
};

GLint GetTextureUnit1Binding()
{
    GLint activeUnit = GL_TEXTURE0;
    GLint texture = 0;
    glGetIntegerv(GL_ACTIVE_TEXTURE, &activeUnit);
    glActiveTexture(GL_TEXTURE1);
    glGetIntegerv(GL_TEXTURE_BINDING_2D, &texture);
    glActiveTexture(static_cast<GLenum>(activeUnit));
    return texture;
}

GLint VertexComponentCount(ShaderDataType type)
{
    switch (type)
    {
    case ShaderDataType::Float:
    case ShaderDataType::Int: return 1;
    case ShaderDataType::Float2:
    case ShaderDataType::Int2: return 2;
    case ShaderDataType::Float3:
    case ShaderDataType::Int3: return 3;
    case ShaderDataType::Float4:
    case ShaderDataType::Int4: return 4;
    default: return 0;
    }
}
} // namespace

OpenGLSceneCommandList::OpenGLSceneCommandList(OpenGLSceneFrameLifecycle& frame, OpenGLRHIDevice& device,
    Ref<OpenGLOffscreenPass> offscreenPass)
    : m_Frame(frame), m_Device(device),
      m_OffscreenPass(offscreenPass != nullptr ? std::move(offscreenPass) : CreateRef<OpenGLOffscreenPass>())
{
}

bool OpenGLSceneCommandList::IsExpectedFramebufferBound() const
{
    GLint framebuffer = 0;
    glGetIntegerv(GL_DRAW_FRAMEBUFFER_BINDING, &framebuffer);
    const GLuint expected = m_OffscreenPass->IsActive() == true ?
        m_OffscreenPass->GetTarget()->GetFramebufferID() : 0u;
    return static_cast<GLuint>(framebuffer) == expected;
}

bool OpenGLSceneCommandList::CanBeginRecording() const
{
    if (m_Frame.GetRecordingSerial() == 0 || glfwGetCurrentContext() == nullptr ||
        glfwGetCurrentContext() != m_Frame.GetWindow().GetNativeWindow() || glGetIntegerv == nullptr)
    {
        return false;
    }
    // Contextを失った状態ではエラーが返り続けるため、回数を制限します。
    constexpr int maxPendingErrors = 16;
    int errors = 0;
    while (errors < maxPendingErrors && glGetError() != GL_NO_ERROR)
    {
        ++errors;
    }
    if (errors > 0)
    {
        std::cerr << "[OpenGL Scene] Discarded " << errors << " GL error(s) left by earlier drawing.\n";
    }
    return errors < maxPendingErrors && IsExpectedFramebufferBound();
}

bool OpenGLSceneCommandList::Fail()
{
    if (m_Frame.GetRecordingSerial() != 0)
    {
        std::cerr << "[OpenGL Scene] Rejected graphics command; discarding this frame.\n";
        m_Frame.AbortFrame();
    }
    // Frame開始処理の失敗等で終了処理が登録されていない場合も、描画先を残しません。
    m_OffscreenPass->Abort();
    ResetPipeline();
    return false;
}

void OpenGLSceneCommandList::ResetPipeline()
{
    m_Pipeline.reset();
    m_Program = 0;
    m_UniformLocations.clear();
    m_MaterialReady = false;
    m_TransformReady = false;
    m_NormalReady = false;
    m_EntityReady = false;
    m_ScreenPassReady = false;
}

RHIScenePixelRect OpenGLSceneCommandList::GetActiveRenderRect() const
{
    if (m_OffscreenPass->IsActive() == true)
    {
        const auto& specification = m_OffscreenPass->GetTarget()->GetSpecification();
        return {0, 0, specification.Width, specification.Height};
    }
    const auto& window = m_Frame.GetWindow();
    return {0, 0, window.GetFramebufferWidth(), window.GetFramebufferHeight()};
}

bool OpenGLSceneCommandList::CheckNativeResult()
{
    return glGetError() == GL_NO_ERROR || Fail();
}

bool OpenGLSceneCommandList::PrepareRecording()
{
    const uint64_t serial = m_Frame.GetRecordingSerial();
    if (serial == 0 || glfwGetCurrentContext() == nullptr ||
        glfwGetCurrentContext() != m_Frame.GetWindow().GetNativeWindow() ||
        glGetIntegerv == nullptr || glGetError() != GL_NO_ERROR)
    {
        return Fail();
    }

    if (IsExpectedFramebufferBound() == false)
    {
        return Fail();
    }
    if (m_Serial == serial)
    {
        return true;
    }

    OpenGLRHICommandList legacyState;
    OpenGLSceneState saved;
    saved.Viewport = legacyState.GetViewport();
    saved.Scissor = legacyState.GetScissor();
    saved.Bindings = legacyState.CaptureOverlayBindingState();
    saved.Raster = legacyState.CaptureOverlayRasterState();
    glGetIntegerv(GL_DEPTH_FUNC, &saved.DepthFunction);
    glGetIntegerv(GL_CULL_FACE_MODE, &saved.CullMode);
    glGetIntegerv(GL_FRONT_FACE, &saved.FrontFace);
    saved.TextureUnit1 = GetTextureUnit1Binding();
    GLuint vertexArray = 0;
    glGenVertexArrays(1, &vertexArray);
    if (vertexArray == 0 || glGetError() != GL_NO_ERROR ||
        m_Frame.SetRecordingCleanup([saved, vertexArray, offscreenPass = m_OffscreenPass,
            initialTarget = m_OffscreenPass->GetTarget()]()
        {
            // 記録中に開始してEndされていないoff-screen Passが残るFrameは、描画先を戻したうえで
            // 失敗とします。記録前から開いているPassは、開始した側が閉じるため変更しません。
            const bool passClosed = offscreenPass->IsSequenceActive() == false &&
                offscreenPass->GetTarget() == initialTarget;
            if (passClosed == false)
            {
                offscreenPass->Abort();
            }
            OpenGLRHICommandList restore;
            glActiveTexture(GL_TEXTURE1);
            glBindTexture(GL_TEXTURE_2D, static_cast<GLuint>(saved.TextureUnit1));
            restore.RestoreOverlayBindingState(saved.Bindings);
            restore.RestoreOverlayRasterState(saved.Raster);
            restore.SetViewport(saved.Viewport.X, saved.Viewport.Y, saved.Viewport.Width, saved.Viewport.Height);
            glScissor(saved.Scissor.X, saved.Scissor.Y, saved.Scissor.Width, saved.Scissor.Height);
            if (saved.Scissor.Enabled)
            {
                glEnable(GL_SCISSOR_TEST);
            }
            else
            {
                glDisable(GL_SCISSOR_TEST);
            }
            glDepthFunc(static_cast<GLenum>(saved.DepthFunction));
            glCullFace(static_cast<GLenum>(saved.CullMode));
            glFrontFace(static_cast<GLenum>(saved.FrontFace));
            glDeleteVertexArrays(1, &vertexArray);
            return glGetError() == GL_NO_ERROR && passClosed == true;
        }) == false)
    {
        if (vertexArray != 0)
        {
            glDeleteVertexArrays(1, &vertexArray);
        }
        return Fail();
    }

    m_Serial = serial;
    m_VertexArray = vertexArray;
    m_EnabledLocations.clear();
    ResetPipeline();
    glDisable(GL_SCISSOR_TEST);
    glColorMask(GL_TRUE, GL_TRUE, GL_TRUE, GL_TRUE);
    glPolygonMode(GL_FRONT_AND_BACK, GL_FILL);
    return CheckNativeResult();
}

void OpenGLSceneCommandList::ApplyScissor(const RHIScenePixelRect& rect)
{
    const auto top = static_cast<uint32_t>(rect.Y);
    const auto targetHeight = GetActiveRenderRect().Height;
    glScissor(rect.X, static_cast<GLint>(targetHeight - top - rect.Height),
        static_cast<GLsizei>(rect.Width), static_cast<GLsizei>(rect.Height));
    glEnable(GL_SCISSOR_TEST);
}

bool OpenGLSceneCommandList::SetViewport(int32_t x, int32_t y, uint32_t width, uint32_t height)
{
    const auto target = GetActiveRenderRect();
    const RHIScenePixelRect rect{x, y, width, height};
    if (IsSceneViewportInBounds(rect, target.Width, target.Height) == false ||
        PrepareRecording() == false)
    {
        return Fail();
    }
    glViewport(x, static_cast<GLint>(target.Height - static_cast<uint32_t>(y) - height),
        static_cast<GLsizei>(width), static_cast<GLsizei>(height));
    ApplyScissor(rect);
    return CheckNativeResult();
}

bool OpenGLSceneCommandList::SetScissor(int32_t x, int32_t y, uint32_t width, uint32_t height)
{
    const auto target = GetActiveRenderRect();
    if (IsSceneViewportInBounds(target, target.Width, target.Height) == false ||
        PrepareRecording() == false)
    {
        return Fail();
    }
    ApplyScissor(ClipSceneScissor({x, y, width, height}, target.Width, target.Height));
    return CheckNativeResult();
}

bool OpenGLSceneCommandList::DisableScissor()
{
    if (PrepareRecording() == false)
    {
        return false;
    }
    glDisable(GL_SCISSOR_TEST);
    return CheckNativeResult();
}

bool OpenGLSceneCommandList::ClearColor(const float color[4])
{
    if (color == nullptr ||
        std::all_of(color, color + 4, [](float channel) { return std::isfinite(channel); }) == false ||
        // Picking中の出力先は整数Attachmentなので、Color用のClearを受け付けません。
        m_OffscreenPass->IsEntityPickingActive() == true ||
        (m_OffscreenPass->IsSequenceActive() == true && m_OffscreenPass->IsActive() == false) ||
        PrepareRecording() == false)
    {
        return Fail();
    }

    // DX12/VulkanのClearColorと同じくViewport/Scissorとは独立してAttachment全体をclearします。
    const bool scissor = glIsEnabled(GL_SCISSOR_TEST) == GL_TRUE;
    glDisable(GL_SCISSOR_TEST);
    glClearBufferfv(GL_COLOR, 0, color);
    if (scissor)
    {
        glEnable(GL_SCISSOR_TEST);
    }
    return CheckNativeResult();
}

bool OpenGLSceneCommandList::BindPipeline(const Ref<RHIGraphicsPipeline>& pipeline)
{
    // 連続するoff-screen Passの間は、閉じているMain描画先へ描きません。
    if (PrepareRecording() == false ||
        (m_OffscreenPass->IsSequenceActive() == true && m_OffscreenPass->IsActive() == false) ||
        m_Device.BindGraphicsPipeline(pipeline) == false)
    {
        return Fail();
    }
    GLint program = 0;
    glGetIntegerv(GL_CURRENT_PROGRAM, &program);
    if (program <= 0 || CheckNativeResult() == false)
    {
        return Fail();
    }

    ResetPipeline();
    m_Program = static_cast<uint32_t>(program);
    m_Pipeline = pipeline;
    return true;
}

bool OpenGLSceneCommandList::HasBoundProgram() const
{
    GLint program = 0;
    glGetIntegerv(GL_CURRENT_PROGRAM, &program);
    return m_Pipeline != nullptr && m_Program != 0 && static_cast<uint32_t>(program) == m_Program;
}

bool OpenGLSceneCommandList::BindMaterial(const RHIMaterialProperties& material)
{
    if (PrepareRecording() == false || HasBoundProgram() == false ||
        material.ShadingModel == MaterialShadingModel::Custom ||
        (material.Texture == nullptr &&
            (material.BaseColorAsset != nullptr || material.HasBaseColorTexture == true)) ||
        std::all_of(material.Tint.begin(), material.Tint.end(),
            [](float channel) { return std::isfinite(channel); }) == false)
    {
        return Fail();
    }

    // 標準UnlitはTintとAlpha、Directional LitはBase Color Factorを受け取ります。
    // 種別とProgramが食い違うMaterialを、別のShaderで描画しません。
    const bool lit = material.ShadingModel == MaterialShadingModel::DirectionalLit;
    const bool masked = material.SurfaceType == MaterialSurfaceType::Masked;
    // Picking用Programは種別によらず、切り抜き条件と整数値だけを受け取ります。
    const bool picking = m_OffscreenPass->IsEntityPickingActive();
    const bool colorProgramMatches = lit == true ?
        GetUniformLocation("u_BaseColorFactor") >= 0 :
        GetUniformLocation("u_Tint") >= 0 &&
            GetUniformLocation("u_Alpha") >= 0;
    const bool programMatches = picking == true ?
        GetUniformLocation("u_EntityID") >= 0 : colorProgramMatches;
    if (programMatches == false ||
        (masked == true && (GetUniformLocation("u_AlphaMaskEnabled") < 0 ||
            GetUniformLocation("u_AlphaCutoff") < 0)))
    {
        return Fail();
    }

    if (material.Texture != nullptr)
    {
        const auto texture = std::dynamic_pointer_cast<OpenGLRHITexture>(material.Texture);
        // GetRendererIDは、現在のContextから使用できないTextureでは0を返します。
        const GLuint textureID = texture != nullptr ? texture->GetRendererID() : 0;
        const GLint sampler = GetUniformLocation("u_BaseColorTexture");
        // 書き込み中のColor Attachmentを同じPassで読む描画は、結果が定義されません。
        const bool feedback = m_OffscreenPass->IsActive() == true &&
            m_OffscreenPass->GetTarget()->GetColorAttachment() == material.Texture;
        if (textureID == 0 || feedback == true || sampler < 0 ||
            GetUniformLocation("u_HasBaseColorTexture") < 0)
        {
            return Fail();
        }
        // Unit 0のBindingはFrame終了時に、記録開始前の値へ復元されます。
        glActiveTexture(GL_TEXTURE0);
        glBindTexture(GL_TEXTURE_2D, textureID);
        glUniform1i(sampler, 0);
    }

    UploadMaterialUniforms(material);
    m_NormalReady = lit == false || picking == true;
    m_MaterialReady = CheckNativeResult();
    return m_MaterialReady;
}

int32_t OpenGLSceneCommandList::GetUniformLocation(const char* pName)
{
    // Drawごとに10件以上を参照するため、Driverへの問い合わせをProgramにつき1回に抑えます。
    const auto found = m_UniformLocations.find(pName);
    if (found != m_UniformLocations.end())
    {
        return found->second;
    }
    const GLint location = glGetUniformLocation(m_Program, pName);
    m_UniformLocations.emplace(pName, location);
    return location;
}

void OpenGLSceneCommandList::UploadMaterialUniforms(const RHIMaterialProperties& material)
{
    // glUniform*はlocation -1を無視するため、Shaderが宣言しない値は更新されません。
    const auto location = [this](const char* pName)
    {
        return GetUniformLocation(pName);
    };
    glUniform3fv(location("u_Tint"), 1, material.Tint.data());
    glUniform1f(location("u_Alpha"), material.Tint[3]);
    glUniform1f(location("u_BaseAlpha"), material.Tint[3]);
    glUniform4fv(location("u_BaseColorFactor"), 1, material.Tint.data());
    glUniform1i(location("u_HasBaseColorTexture"), material.Texture != nullptr ? 1 : 0);
    glUniform1i(location("u_AlphaMaskEnabled"),
        material.SurfaceType == MaterialSurfaceType::Masked ? 1 : 0);
    glUniform1f(location("u_AlphaCutoff"), material.AlphaCutoff);
    glUniform3f(location("u_LightDirection"),
        material.Light.Direction.x, material.Light.Direction.y, material.Light.Direction.z);
    glUniform3f(location("u_LightColor"),
        material.Light.Color.x, material.Light.Color.y, material.Light.Color.z);
    glUniform1f(location("u_LightIntensity"), material.Light.Intensity);
    glUniform1f(location("u_AmbientIntensity"), material.Light.AmbientIntensity);
}

bool OpenGLSceneCommandList::SetNormalTransform(
    const std::array<float, RHISceneMaterialConstants::NormalTransformFloatCount>& transform)
{
    if (PrepareRecording() == false || HasBoundProgram() == false ||
        std::all_of(transform.begin(), transform.end(), [](float value) { return std::isfinite(value); }) == false)
    {
        return Fail();
    }
    // 各rowの4要素目は整列用です。GLSLのmat3へはrow-majorとして転置しながら渡します。
    // 法線を使わないUnlitのProgramではlocationが-1となり、値は無視されます。
    const std::array<float, 9> rows{
        transform[0], transform[1], transform[2],
        transform[4], transform[5], transform[6],
        transform[8], transform[9], transform[10]
    };
    glUniformMatrix3fv(GetUniformLocation("u_NormalMatrix"), 1, GL_TRUE, rows.data());
    glUniform1i(GetUniformLocation("u_UseNormalMatrix"), 1);
    m_NormalReady = CheckNativeResult();
    return m_NormalReady;
}

bool OpenGLSceneCommandList::SetClipTransform(const std::array<float, 16>& transform)
{
    if (PrepareRecording() == false || HasBoundProgram() == false ||
        std::all_of(transform.begin(), transform.end(), [](float value) { return std::isfinite(value); }) == false)
    {
        return Fail();
    }

    const GLint model = GetUniformLocation("u_Model");
    const GLint view = GetUniformLocation("u_View");
    const GLint projection = GetUniformLocation("u_Projection");
    if (model < 0 || view < 0 || projection < 0)
    {
        return Fail();
    }
    // 共通Snapshotのcolumn-major Clip変換をModelへ渡し、標準UnlitのView/Projectionは単位行列にします。
    constexpr std::array<float, 16> identity{1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1};
    glUniformMatrix4fv(model, 1, GL_FALSE, transform.data());
    glUniformMatrix4fv(view, 1, GL_FALSE, identity.data());
    glUniformMatrix4fv(projection, 1, GL_FALSE, identity.data());
    m_TransformReady = CheckNativeResult();
    return m_TransformReady;
}

bool OpenGLSceneCommandList::UsesScreenPass() const
{
    return m_Pipeline != nullptr &&
        m_Pipeline->GetSpecification().BindingLayout == RHIGraphicsBindingLayout::ScreenPass;
}

bool OpenGLSceneCommandList::AreDrawInputsReady() const
{
    if (UsesScreenPass() == true)
    {
        return m_ScreenPassReady;
    }
    return m_MaterialReady == true && m_TransformReady == true && m_NormalReady == true &&
        m_OffscreenPass->IsEntityPickingActive() == m_EntityReady;
}

bool OpenGLSceneCommandList::BindScreenPass(const Ref<RHITexture>& first,
    const Ref<RHITexture>& second, const RHIScreenPassConstants& constants)
{
    if (PrepareRecording() == false || HasBoundProgram() == false || UsesScreenPass() == false ||
        std::all_of(constants.begin(), constants.end(),
            [](float value) { return std::isfinite(value); }) == false)
    {
        return Fail();
    }
    m_ScreenPassReady = false;
    const std::array<const Ref<RHITexture>*, 2> textures{ &first, &second };
    constexpr std::array<const char*, 2> samplers{ "u_Texture0", "u_Texture1" };
    for (std::size_t unit = 0; unit < textures.size(); ++unit)
    {
        const Ref<RHITexture>& texture = *textures[unit];
        const GLint sampler = GetUniformLocation(samplers[unit]);
        if (texture == nullptr)
        {
            if (sampler >= 0)
            {
                // Shaderが読むTextureを、前の描画が残したBindingで代用しません。
                return Fail();
            }
            continue;
        }
        const auto native = std::dynamic_pointer_cast<OpenGLRHITexture>(texture);
        const GLuint textureID = native != nullptr ? native->GetRendererID() : 0;
        const bool feedback = m_OffscreenPass->IsActive() == true &&
            m_OffscreenPass->GetTarget()->GetColorAttachment() == texture;
        if (textureID == 0 || feedback == true || sampler < 0)
        {
            return Fail();
        }
        glActiveTexture(GL_TEXTURE0 + static_cast<GLenum>(unit));
        glBindTexture(GL_TEXTURE_2D, textureID);
        glUniform1i(sampler, static_cast<GLint>(unit));
    }
    glUniform4fv(GetUniformLocation("u_PassConstants"),
        static_cast<GLsizei>(constants.size() / 4u), constants.data());
    m_ScreenPassReady = CheckNativeResult();
    return m_ScreenPassReady;
}

bool OpenGLSceneCommandList::Draw(uint32_t vertexCount)
{
    if (PrepareRecording() == false || HasBoundProgram() == false || UsesScreenPass() == false ||
        AreDrawInputsReady() == false ||
        m_Pipeline->GetSpecification().VertexBindings.empty() == false ||
        vertexCount > static_cast<uint32_t>((std::numeric_limits<GLsizei>::max)()) ||
        IsSceneVertexCountValid(vertexCount, m_Pipeline->GetSpecification().Topology) == false)
    {
        return Fail();
    }
    glBindVertexArray(m_VertexArray);
    for (const uint32_t location : m_EnabledLocations)
    {
        glDisableVertexAttribArray(location);
    }
    m_EnabledLocations.clear();
    glDrawArrays(ToOpenGLPrimitiveTopology(m_Pipeline->GetSpecification().Topology),
        0, static_cast<GLsizei>(vertexCount));
    return CheckNativeResult();
}

bool OpenGLSceneCommandList::BeginOffscreenSequence()
{
    if (PrepareRecording() == false || m_OffscreenPass->BeginSequence() == false)
    {
        return Fail();
    }
    ResetPipeline();
    return CheckNativeResult();
}

bool OpenGLSceneCommandList::EndOffscreenSequence()
{
    if (PrepareRecording() == false || m_OffscreenPass->EndSequence() == false)
    {
        return Fail();
    }
    ResetPipeline();
    return CheckNativeResult();
}

bool OpenGLSceneCommandList::MeasureGpuTime(
    const std::function<bool(RHISceneCommandList&)>& work, Ref<RHIComputeTimestamp>& timestamp)
{
    timestamp.reset();
    if (work == nullptr || PrepareRecording() == false)
    {
        return Fail();
    }
    const auto result = BeginOpenGLTimestamp(m_Device.GetIdentity());
    const bool success = work(*this);
    EndOpenGLTimestamp(result);
    if (success == false || CheckNativeResult() == false)
    {
        return false;
    }
    timestamp = result;
    return true;
}

bool OpenGLSceneCommandList::DrawIndexed(const Ref<RHIBuffer>& vertexBuffer,
    const Ref<RHIBuffer>& indexBuffer, uint32_t indexCount, uint32_t firstIndex)
{
    if (PrepareRecording() == false || HasBoundProgram() == false || AreDrawInputsReady() == false)
    {
        return Fail();
    }
    const auto vertex = std::dynamic_pointer_cast<OpenGLRHIBuffer>(vertexBuffer);
    const auto index = std::dynamic_pointer_cast<OpenGLRHIBuffer>(indexBuffer);
    const auto& specification = m_Pipeline->GetSpecification();
    if (vertex == nullptr || index == nullptr || specification.VertexBindings.size() != 1 ||
        specification.VertexBindings[0].Binding != 0 ||
        vertex->GetSpecification().Usage != RHIBufferUsage::Vertex ||
        index->GetSpecification().Usage != RHIBufferUsage::Index)
    {
        return Fail();
    }
    const auto stride = specification.VertexBindings[0].Stride;
    const auto indices = index->GetSpecification().Size;
    if (vertex->CanBindInScene() == false || index->CanBindInScene() == false)
    {
        return Fail();
    }
    const GLuint vertexID = vertex->GetRendererID();
    const GLuint indexID = index->GetRendererID();
    if (vertexID == 0 || indexID == 0 || stride == 0 || vertex->GetSpecification().Size < stride ||
        vertex->GetSpecification().Size % stride != 0 || indices % sizeof(uint32_t) != 0 ||
        indexCount > static_cast<uint32_t>((std::numeric_limits<GLsizei>::max)()) ||
        IsSceneIndexRangeValid(indices / sizeof(uint32_t), firstIndex, indexCount, specification.Topology) == false)
    {
        return Fail();
    }

    // VAOはContext/Frameローカルです。Legacy VAOや共有Contextの属性/EBO関連付けを変更しません。
    glBindVertexArray(m_VertexArray);
    glBindBuffer(GL_ARRAY_BUFFER, vertexID);
    glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, indexID);
    for (const uint32_t location : m_EnabledLocations)
    {
        glDisableVertexAttribArray(location);
    }
    m_EnabledLocations.clear();
    for (const auto& attribute : specification.VertexAttributes)
    {
        const GLint components = VertexComponentCount(attribute.Type);
        const auto* pOffset = reinterpret_cast<const void*>(static_cast<uintptr_t>(attribute.Offset));
        if (attribute.Type >= ShaderDataType::Int && attribute.Type <= ShaderDataType::Int4)
        {
            glVertexAttribIPointer(attribute.Location, components, GL_INT, static_cast<GLsizei>(stride), pOffset);
        }
        else
        {
            glVertexAttribPointer(attribute.Location, components, GL_FLOAT, GL_FALSE, static_cast<GLsizei>(stride), pOffset);
        }
        glEnableVertexAttribArray(attribute.Location);
        m_EnabledLocations.push_back(attribute.Location);
    }
    if (CheckNativeResult() == false)
    {
        return false;
    }

    const auto* pOffset = reinterpret_cast<const void*>(static_cast<uintptr_t>(firstIndex) * sizeof(uint32_t));
    glDrawElements(ToOpenGLPrimitiveTopology(specification.Topology),
        static_cast<GLsizei>(indexCount), GL_UNSIGNED_INT, pOffset);
    if (m_EntityReady == true)
    {
        // 次のDrawへ整数値と切り抜き条件を持ち越しません。
        m_EntityReady = false;
        m_MaterialReady = false;
    }
    return CheckNativeResult();
}

bool OpenGLSceneCommandList::SetEntityID(int32_t entityID)
{
    const bool picking = m_OffscreenPass->IsEntityPickingActive();
    if (picking == false || PrepareRecording() == false || HasBoundProgram() == false ||
        m_Pipeline->GetSpecification().ColorFormat != RHIColorFormat::R32Sint)
    {
        return Fail();
    }
    const GLint location = GetUniformLocation("u_EntityID");
    if (location < 0)
    {
        return Fail();
    }
    glUniform1i(location, entityID);
    if (m_MaterialReady == false)
    {
        // Unlit OpaqueはMaterialをBindせずに描画されます。Programに残る切り抜き条件を無効化します。
        glUniform1i(GetUniformLocation("u_AlphaMaskEnabled"), 0);
        glUniform1i(GetUniformLocation("u_HasBaseColorTexture"), 0);
        m_MaterialReady = true;
        m_NormalReady = true;
    }
    m_EntityReady = CheckNativeResult();
    return m_EntityReady;
}

bool OpenGLSceneCommandList::BeginOffscreenRenderTarget(
    const Ref<RHIOffscreenRenderTarget>& renderTarget, const float clearColor[4])
{
    if (PrepareRecording() == false ||
        m_OffscreenPass->Begin(renderTarget, clearColor) == false)
    {
        return Fail();
    }
    ResetPipeline();
    return CheckNativeResult();
}

bool OpenGLSceneCommandList::EndOffscreenRenderTarget(const Ref<RHIOffscreenRenderTarget>& renderTarget)
{
    if (PrepareRecording() == false || m_OffscreenPass->End(renderTarget) == false)
    {
        return Fail();
    }
    ResetPipeline();
    return CheckNativeResult();
}

bool OpenGLSceneCommandList::BeginEntityPickingPass(
    const Ref<RHIOffscreenRenderTarget>& renderTarget, const RHIEntityPickingRequest& request)
{
    if (PrepareRecording() == false ||
        m_OffscreenPass->BeginEntityPicking(renderTarget, request) == false)
    {
        return Fail();
    }
    ResetPipeline();
    return true;
}

bool OpenGLSceneCommandList::EndEntityPickingPass(
    const Ref<RHIOffscreenRenderTarget>& renderTarget, const RHIEntityPickingRequest& request)
{
    if (PrepareRecording() == false ||
        m_OffscreenPass->EndEntityPicking(renderTarget, request) == false)
    {
        return Fail();
    }
    ResetPipeline();
    return CheckNativeResult();
}

} // namespace Raven
