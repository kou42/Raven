#include "Raven/Physics/Fluid/Debug/FluidSurfaceRenderer.h"

#include <algorithm>
#include <string>

#include <glad/glad.h>

#include "Raven/Physics/Fluid/FluidParticle.h"
#include "Raven/Renderer/Shader/Shader.h"

namespace Raven::ph
{
namespace
{
// Drawが変更するGL状態を保存し、スコープを抜けるときに戻します。
// 他の描画はPipelineの状態を前提にしているため、変更を残すと次の描画が崩れます。
class ScopedGLState
{
public:
    ScopedGLState()
    {
        glGetIntegerv(GL_DRAW_FRAMEBUFFER_BINDING, &m_DrawFramebuffer);
        glGetIntegerv(GL_READ_FRAMEBUFFER_BINDING, &m_ReadFramebuffer);
        glGetIntegerv(GL_VIEWPORT, m_Viewport);
        glGetIntegerv(GL_CURRENT_PROGRAM, &m_Program);
        glGetIntegerv(GL_VERTEX_ARRAY_BINDING, &m_VertexArray);
        glGetIntegerv(GL_ARRAY_BUFFER_BINDING, &m_ArrayBuffer);
        glGetIntegerv(GL_ACTIVE_TEXTURE, &m_ActiveTexture);
        for (int slot = 0; slot < 2; ++slot)
        {
            glActiveTexture(GL_TEXTURE0 + slot);
            glGetIntegerv(GL_TEXTURE_BINDING_2D, &m_Textures[slot]);
            glGetIntegerv(GL_SAMPLER_BINDING, &m_Samplers[slot]);
            glBindSampler(slot, 0u);
        }
        glGetIntegerv(GL_BLEND_SRC_RGB, &m_BlendSourceColor);
        glGetIntegerv(GL_BLEND_DST_RGB, &m_BlendDestinationColor);
        glGetIntegerv(GL_BLEND_SRC_ALPHA, &m_BlendSourceAlpha);
        glGetIntegerv(GL_BLEND_DST_ALPHA, &m_BlendDestinationAlpha);
        glGetIntegerv(GL_BLEND_EQUATION_RGB, &m_BlendEquationColor);
        glGetIntegerv(GL_BLEND_EQUATION_ALPHA, &m_BlendEquationAlpha);
        glGetIntegerv(GL_DEPTH_FUNC, &m_DepthFunction);
        glGetBooleanv(GL_DEPTH_WRITEMASK, &m_DepthMask);
        for (std::size_t index = 0u; index < s_Capabilities.size(); ++index)
        {
            m_IsEnabled[index] = glIsEnabled(s_Capabilities[index]) == GL_TRUE;
        }
    }

    ~ScopedGLState()
    {
        glBindFramebuffer(GL_DRAW_FRAMEBUFFER, m_DrawFramebuffer);
        glBindFramebuffer(GL_READ_FRAMEBUFFER, m_ReadFramebuffer);
        glViewport(m_Viewport[0], m_Viewport[1], m_Viewport[2], m_Viewport[3]);
        glUseProgram(m_Program);
        glBindVertexArray(m_VertexArray);
        glBindBuffer(GL_ARRAY_BUFFER, m_ArrayBuffer);
        for (int slot = 0; slot < 2; ++slot)
        {
            glActiveTexture(GL_TEXTURE0 + slot);
            glBindTexture(GL_TEXTURE_2D, m_Textures[slot]);
            glBindSampler(slot, m_Samplers[slot]);
        }
        glActiveTexture(m_ActiveTexture);
        glBlendFuncSeparate(m_BlendSourceColor, m_BlendDestinationColor, m_BlendSourceAlpha, m_BlendDestinationAlpha);
        glBlendEquationSeparate(m_BlendEquationColor, m_BlendEquationAlpha);
        glDepthFunc(m_DepthFunction);
        glDepthMask(m_DepthMask);
        for (std::size_t index = 0u; index < s_Capabilities.size(); ++index)
        {
            if (m_IsEnabled[index] == true)
            {
                glEnable(s_Capabilities[index]);
            }
            else
            {
                glDisable(s_Capabilities[index]);
            }
        }
    }

    ScopedGLState(const ScopedGLState&) = delete;
    ScopedGLState& operator=(const ScopedGLState&) = delete;

    const GLint* GetViewport() const { return m_Viewport; }
    GLint GetDrawFramebuffer() const { return m_DrawFramebuffer; }

private:
    static constexpr std::array<GLenum, 5u> s_Capabilities{
        GL_BLEND, GL_DEPTH_TEST, GL_CULL_FACE, GL_SCISSOR_TEST, GL_PROGRAM_POINT_SIZE };

    GLint m_DrawFramebuffer = 0;
    GLint m_ReadFramebuffer = 0;
    GLint m_Viewport[4]{};
    GLint m_Program = 0;
    GLint m_VertexArray = 0;
    GLint m_ArrayBuffer = 0;
    GLint m_ActiveTexture = 0;
    GLint m_Textures[2]{};
    GLint m_Samplers[2]{};
    GLint m_BlendSourceColor = 0;
    GLint m_BlendDestinationColor = 0;
    GLint m_BlendSourceAlpha = 0;
    GLint m_BlendDestinationAlpha = 0;
    GLint m_BlendEquationColor = 0;
    GLint m_BlendEquationAlpha = 0;
    GLint m_DepthFunction = 0;
    GLboolean m_DepthMask = GL_TRUE;
    std::array<bool, s_Capabilities.size()> m_IsEnabled{};
};

Ref<Shader> LoadShader(const char* pVertexName, const char* pFragmentName)
{
    const Ref<Shader> shader = Shader::Create(std::string("Raven/Assets/Shaders/Vertex/") + pVertexName,
        std::string("Raven/Assets/Shaders/Fragment/") + pFragmentName);
    if (shader == nullptr)
    {
        return nullptr;
    }
    // Shaderはコンパイルの失敗を返さないため、使えるProgramがあるかをBindして確認します。
    shader->Bind();
    GLint program = 0;
    glGetIntegerv(GL_CURRENT_PROGRAM, &program);
    return program != 0 ? shader : nullptr;
}

GLuint CreateTexture(GLint format, std::uint32_t width, std::uint32_t height, GLint filter)
{
    GLuint texture = 0u;
    glGenTextures(1, &texture);
    glBindTexture(GL_TEXTURE_2D, texture);
    glTexImage2D(GL_TEXTURE_2D, 0, format, static_cast<GLsizei>(width), static_cast<GLsizei>(height), 0,
        GL_RED, GL_FLOAT, nullptr);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, filter);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, filter);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    return texture;
}

// depthStencilが0なら色だけの描画先を作ります。
GLuint CreateTarget(GLuint texture, GLuint depthStencil)
{
    GLuint target = 0u;
    glGenFramebuffers(1, &target);
    glBindFramebuffer(GL_FRAMEBUFFER, target);
    glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, texture, 0);
    if (depthStencil != 0u)
    {
        glFramebufferRenderbuffer(GL_FRAMEBUFFER, GL_DEPTH_STENCIL_ATTACHMENT, GL_RENDERBUFFER, depthStencil);
    }
    return target;
}

bool IsTargetComplete(GLuint target)
{
    glBindFramebuffer(GL_FRAMEBUFFER, target);
    return glCheckFramebufferStatus(GL_FRAMEBUFFER) == GL_FRAMEBUFFER_COMPLETE;
}
}

FluidSurfaceRenderer::FluidSurfaceRenderer(float particleRadius)
    : m_ParticleRadius(particleRadius), m_DepthLimit(particleRadius * 4.0f)
{
}

FluidSurfaceRenderer::~FluidSurfaceRenderer()
{
    // 初期化していない場合はOpenGL Contextがない可能性があるため、GL関数を呼びません。
    if (m_ParticleArray == 0u)
    {
        return;
    }
    ReleaseTargets();
    glDeleteQueries(static_cast<GLsizei>(s_QueryCount), m_Queries.data());
    glDeleteBuffers(1, &m_ParticleBuffer);
    glDeleteVertexArrays(1, &m_ParticleArray);
    glDeleteVertexArrays(1, &m_ScreenArray);
}

bool FluidSurfaceRenderer::Initialize()
{
    if (m_ParticleArray != 0u)
    {
        return m_IsReady;
    }
    ScopedGLState state;
    glGenVertexArrays(1, &m_ParticleArray);
    glGenVertexArrays(1, &m_ScreenArray);
    glGenBuffers(1, &m_ParticleBuffer);
    glGenQueries(static_cast<GLsizei>(s_QueryCount), m_Queries.data());
    glBindVertexArray(m_ParticleArray);
    glBindBuffer(GL_ARRAY_BUFFER, m_ParticleBuffer);
    glEnableVertexAttribArray(0u);
    glVertexAttribPointer(0u, 3, GL_FLOAT, GL_FALSE, sizeof(math::Vec3), nullptr);

    m_DepthShader = LoadShader("FluidSurfaceParticle.vert", "FluidSurfaceDepth.frag");
    m_ThicknessShader = LoadShader("FluidSurfaceParticle.vert", "FluidSurfaceThickness.frag");
    m_SmoothShader = LoadShader("FluidSurfaceScreen.vert", "FluidSurfaceSmooth.frag");
    m_CompositeShader = LoadShader("FluidSurfaceScreen.vert", "FluidSurfaceComposite.frag");
    m_IsReady = m_DepthShader != nullptr && m_ThicknessShader != nullptr && m_SmoothShader != nullptr
        && m_CompositeShader != nullptr;
    return m_IsReady;
}

void FluidSurfaceRenderer::ReleaseTargets()
{
    glDeleteFramebuffers(static_cast<GLsizei>(m_DepthTargets.size()), m_DepthTargets.data());
    glDeleteFramebuffers(1, &m_ThicknessTarget);
    glDeleteTextures(static_cast<GLsizei>(m_DepthTextures.size()), m_DepthTextures.data());
    glDeleteTextures(1, &m_ThicknessTexture);
    glDeleteRenderbuffers(1, &m_DepthStencil);
    m_DepthTargets = {};
    m_DepthTextures = {};
    m_ThicknessTarget = 0u;
    m_ThicknessTexture = 0u;
    m_DepthStencil = 0u;
    m_Width = 0u;
    m_Height = 0u;
}

bool FluidSurfaceRenderer::ResizeTargets(std::uint32_t width, std::uint32_t height)
{
    if (width == m_Width && height == m_Height)
    {
        return true;
    }
    ReleaseTargets();

    GLint renderbuffer = 0;
    glGetIntegerv(GL_RENDERBUFFER_BINDING, &renderbuffer);
    glGenRenderbuffers(1, &m_DepthStencil);
    glBindRenderbuffer(GL_RENDERBUFFER, m_DepthStencil);
    glRenderbufferStorage(GL_RENDERBUFFER, GL_DEPTH24_STENCIL8, static_cast<GLsizei>(width),
        static_cast<GLsizei>(height));
    glBindRenderbuffer(GL_RENDERBUFFER, renderbuffer);

    glActiveTexture(GL_TEXTURE0);
    bool isComplete = true;
    for (std::size_t index = 0u; index < m_DepthTargets.size(); ++index)
    {
        // 奥行きは補間すると水のない部分と混ざるため、最も近い画素だけを読みます。
        m_DepthTextures[index] = CreateTexture(GL_R32F, width, height, GL_NEAREST);
        m_DepthTargets[index] = CreateTarget(m_DepthTextures[index], index == 0u ? m_DepthStencil : 0u);
        isComplete = isComplete && IsTargetComplete(m_DepthTargets[index]);
    }
    m_ThicknessTexture = CreateTexture(GL_R16F, width, height, GL_LINEAR);
    m_ThicknessTarget = CreateTarget(m_ThicknessTexture, 0u);
    isComplete = isComplete && IsTargetComplete(m_ThicknessTarget);
    if (isComplete == false)
    {
        ReleaseTargets();
        return false;
    }
    m_Width = width;
    m_Height = height;
    return true;
}

void FluidSurfaceRenderer::UploadParticles(std::span<const FluidParticle> particles)
{
    m_Positions.clear();
    m_Positions.reserve(particles.size());
    for (const FluidParticle& particle : particles)
    {
        m_Positions.push_back(particle.Position);
    }
    glBindBuffer(GL_ARRAY_BUFFER, m_ParticleBuffer);
    glBufferData(GL_ARRAY_BUFFER, static_cast<GLsizeiptr>(m_Positions.size() * sizeof(math::Vec3)),
        m_Positions.data(), GL_STREAM_DRAW);
}

void FluidSurfaceRenderer::DrawParticlePasses(const math::Mat4& view, const math::Mat4& projection)
{
    constexpr GLfloat empty[4]{};
    constexpr GLfloat farthest = 1.0f;
    glBindVertexArray(m_ParticleArray);
    glEnable(GL_PROGRAM_POINT_SIZE);
    const auto drawParticles = [&](const Ref<Shader>& shader)
    {
        shader->Bind();
        shader->SetMat4("u_View", view);
        shader->SetMat4("u_Projection", projection);
        shader->SetFloat("u_ParticleRadius", m_ParticleRadius);
        shader->SetFloat("u_TargetHeight", static_cast<float>(m_Height));
        glDrawArrays(GL_POINTS, 0, static_cast<GLsizei>(m_Positions.size()));
    };

    glBindFramebuffer(GL_FRAMEBUFFER, m_DepthTargets[0]);
    glEnable(GL_DEPTH_TEST);
    glDepthFunc(GL_LESS);
    glDepthMask(GL_TRUE);
    glDisable(GL_BLEND);
    glClearBufferfv(GL_COLOR, 0, empty);
    glClearBufferfv(GL_DEPTH, 0, &farthest);
    drawParticles(m_DepthShader);

    glBindFramebuffer(GL_FRAMEBUFFER, m_ThicknessTarget);
    glDisable(GL_DEPTH_TEST);
    glEnable(GL_BLEND);
    glBlendEquation(GL_FUNC_ADD);
    glBlendFunc(GL_ONE, GL_ONE);
    glClearBufferfv(GL_COLOR, 0, empty);
    drawParticles(m_ThicknessShader);
}

std::uint32_t FluidSurfaceRenderer::SmoothDepth(const math::Mat4& projection)
{
    glDisable(GL_DEPTH_TEST);
    glDisable(GL_BLEND);
    glBindVertexArray(m_ScreenArray);
    glActiveTexture(GL_TEXTURE0);
    m_SmoothShader->Bind();
    m_SmoothShader->SetInt("u_Depth", 0);
    m_SmoothShader->SetMat4("u_Projection", projection);
    m_SmoothShader->SetFloat("u_DepthLimit", m_DepthLimit);
    std::size_t source = 0u;
    for (int iteration = 0; iteration < s_SmoothingIterations; ++iteration)
    {
        glBindFramebuffer(GL_FRAMEBUFFER, m_DepthTargets[1u - source]);
        glBindTexture(GL_TEXTURE_2D, m_DepthTextures[source]);
        glDrawArrays(GL_TRIANGLES, 0, 3);
        source = 1u - source;
    }
    return m_DepthTextures[source];
}

void FluidSurfaceRenderer::BeginGpuTimer()
{
    while (m_QueryBegin < m_QueryEnd)
    {
        const GLuint query = m_Queries[m_QueryBegin % s_QueryCount];
        GLint isAvailable = GL_FALSE;
        glGetQueryObjectiv(query, GL_QUERY_RESULT_AVAILABLE, &isAvailable);
        if (isAvailable == GL_FALSE)
        {
            break;
        }
        GLuint64 nanoseconds = 0u;
        glGetQueryObjectui64v(query, GL_QUERY_RESULT, &nanoseconds);
        m_GpuMilliseconds = static_cast<double>(nanoseconds) * 1.0e-6;
        ++m_QueryBegin;
    }
    // 同じ種類の計測は入れ子にできません。外側で計測中か、すべて結果待ちなら今回は計測しません。
    GLint activeQuery = 0;
    glGetQueryiv(GL_TIME_ELAPSED, GL_CURRENT_QUERY, &activeQuery);
    m_IsTiming = activeQuery == 0 && m_QueryEnd - m_QueryBegin < s_QueryCount;
    if (m_IsTiming == true)
    {
        glBeginQuery(GL_TIME_ELAPSED, m_Queries[m_QueryEnd % s_QueryCount]);
    }
}

void FluidSurfaceRenderer::EndGpuTimer()
{
    if (m_IsTiming == true)
    {
        glEndQuery(GL_TIME_ELAPSED);
        ++m_QueryEnd;
        m_IsTiming = false;
    }
}

void FluidSurfaceRenderer::Draw(
    std::span<const FluidParticle> particles, const math::Mat4& view, const math::Mat4& projection)
{
    if (m_IsReady == false || particles.empty() == true)
    {
        return;
    }
    ScopedGLState state;
    const GLint* pViewport = state.GetViewport();
    // 最小化中はViewportの大きさが0になります。
    if (pViewport[2] <= 0 || pViewport[3] <= 0)
    {
        return;
    }
    const auto viewportWidth = static_cast<std::uint32_t>(pViewport[2]);
    const auto viewportHeight = static_cast<std::uint32_t>(pViewport[3]);
    const std::uint32_t height = std::min(viewportHeight, s_MaximumTargetHeight);
    const std::uint32_t width = std::max(1u, viewportWidth * height / viewportHeight);
    if (ResizeTargets(width, height) == false)
    {
        return;
    }

    BeginGpuTimer();
    glDisable(GL_CULL_FACE);
    glDisable(GL_SCISSOR_TEST);
    glViewport(0, 0, static_cast<GLsizei>(width), static_cast<GLsizei>(height));
    UploadParticles(particles);
    DrawParticlePasses(view, projection);
    const GLuint depth = SmoothDepth(projection);

    glBindFramebuffer(GL_DRAW_FRAMEBUFFER, state.GetDrawFramebuffer());
    glViewport(pViewport[0], pViewport[1], pViewport[2], pViewport[3]);
    glEnable(GL_DEPTH_TEST);
    glDepthFunc(GL_LESS);
    glDepthMask(GL_TRUE);
    glEnable(GL_BLEND);
    glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
    glActiveTexture(GL_TEXTURE1);
    glBindTexture(GL_TEXTURE_2D, m_ThicknessTexture);
    glActiveTexture(GL_TEXTURE0);
    glBindTexture(GL_TEXTURE_2D, depth);

    // 平行移動を含まない回転だけで、World空間の向きを視点座標へ移します。
    const auto toView = [&](const math::Vec3& direction)
    {
        const math::Vec4 result = view * math::Vec4{ direction.x, direction.y, direction.z, 0.0f };
        return math::Vec3{ result.x, result.y, result.z }.Normalized();
    };
    m_CompositeShader->Bind();
    m_CompositeShader->SetInt("u_Depth", 0);
    m_CompositeShader->SetInt("u_Thickness", 1);
    m_CompositeShader->SetMat4("u_Projection", projection);
    m_CompositeShader->SetFloat("u_DepthLimit", m_DepthLimit);
    const math::Vec3 light = toView({ 0.3f, 0.8f, 0.5f });
    const math::Vec3 up = toView({ 0.0f, 1.0f, 0.0f });
    m_CompositeShader->SetFloat3("u_LightDirection", light.x, light.y, light.z);
    m_CompositeShader->SetFloat3("u_UpDirection", up.x, up.y, up.z);
    glDrawArrays(GL_TRIANGLES, 0, 3);
    EndGpuTimer();
}
}
