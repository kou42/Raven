#include "Raven/Platform/OpenGL/RHI/OpenGLRHIDevice.h"
#include "Raven/Platform/OpenGL/RHI/OpenGLCompute.h"
#include "Raven/Platform/OpenGL/RHI/OpenGLRHIBuffer.h"
#include "Raven/Platform/OpenGL/RHI/OpenGLRHITexture.h"
#include "Raven/Platform/OpenGL/OpenGLContext.h"
#include "Raven/Platform/OpenGL/OpenGLOffscreenRenderTarget.h"
#include "Raven/Platform/OpenGL/OpenGLPipeline.h"
#include "Raven/Platform/OpenGL/OpenGLShader.h"

#include <glad/glad.h>
#include <GLFW/glfw3.h>

#include <algorithm>
#include <iostream>
#include <limits>
#include <string_view>

namespace Raven
{

namespace
{
class OpenGLGraphicsPipeline final : public RHIGraphicsPipeline
{
public:
    OpenGLGraphicsPipeline(const RHIGraphicsPipelineSpecification& specification,
        const Ref<OpenGLShader>& shader)
        : m_Specification(specification),
          m_State(MakeStateSpecification(specification), shader),
          m_pOwnerWindow(glfwGetCurrentContext())
    {
    }

    const RHIGraphicsPipelineSpecification& GetSpecification() const override { return m_Specification; }

    bool CanBind(const RHIContextIdentity& identity) const
    {
        // 外部GLFWのSmoke Testでも、異なるContextへPipelineを渡せないようにします。
        return HasLifetime() ? IsCompatibleWith(identity) :
            m_pOwnerWindow != nullptr && m_pOwnerWindow == glfwGetCurrentContext();
    }

    void Bind() const
    {
        m_State.BindWithAlpha(m_Specification.AlphaBlend);
        if (m_Specification.Blend == true && m_Specification.BlendMode == RHIBlendMode::Additive)
        {
            glBlendFunc(GL_ONE, GL_ONE);
        }
    }

private:
    static PipelineSpecification MakeStateSpecification(const RHIGraphicsPipelineSpecification& source)
    {
        PipelineSpecification specification;
        specification.Topology = source.Topology;
        specification.Cull = source.Cull;
        specification.FrontFaceMode = source.FrontFaceMode;
        specification.DepthCompare = source.DepthCompare;
        specification.DepthTest = source.DepthTest;
        specification.DepthWrite = source.DepthWrite;
        specification.Blend = source.Blend;
        return specification;
    }

    RHIGraphicsPipelineSpecification m_Specification;
    OpenGLPipeline m_State;
    GLFWwindow* m_pOwnerWindow = nullptr;
};

GLint ReadAttachment(GLenum attachment, GLenum property)
{
    GLint value = 0;
    glGetFramebufferAttachmentParameteriv(GL_DRAW_FRAMEBUFFER, attachment, property, &value);
    return value;
}

// Shader出力locationとAttachmentの対応が一意に決まる、出力先が1つの構成だけを扱います。
GLenum FindSingleDrawAttachment()
{
    GLint maximumDrawBuffers = 0;
    glGetIntegerv(GL_MAX_DRAW_BUFFERS, &maximumDrawBuffers);
    GLenum found = GL_NONE;
    for (GLint index = 0; index < maximumDrawBuffers; ++index)
    {
        GLint buffer = GL_NONE;
        glGetIntegerv(GL_DRAW_BUFFER0 + index, &buffer);
        if (buffer == GL_NONE)
        {
            continue;
        }
        if (found != GL_NONE)
        {
            return GL_NONE;
        }
        found = static_cast<GLenum>(buffer);
    }
    return found;
}

// off-screen Passの開始前にもPipelineを準備できるよう、CreateOffscreenRenderTarget()が
// 生成し得るAttachment構成を受理します。描画時の一致はBindGraphicsPipeline()が確認します。
bool IsOffscreenPipelineTarget(const RHIGraphicsPipelineTarget& target)
{
    if (target.SampleCount != 1u)
    {
        return false;
    }
    const bool hasDepth = target.DepthFormat == RHIDepthFormat::D24UnormS8Uint;
    return (target.ColorFormat == RHIColorFormat::RGBA8Unorm &&
            (hasDepth == true || target.DepthFormat == RHIDepthFormat::None)) ||
        (target.ColorFormat == RHIColorFormat::R32Sint && hasDepth == true) ||
        (IsRHIFloatColorFormat(target.ColorFormat) == true &&
            (hasDepth == true || target.DepthFormat == RHIDepthFormat::None));
}

GLenum ToOpenGLVertexType(ShaderDataType type)
{
    switch (type)
    {
    case ShaderDataType::Float: return GL_FLOAT;
    case ShaderDataType::Float2: return GL_FLOAT_VEC2;
    case ShaderDataType::Float3: return GL_FLOAT_VEC3;
    case ShaderDataType::Float4: return GL_FLOAT_VEC4;
    case ShaderDataType::Int: return GL_INT;
    case ShaderDataType::Int2: return GL_INT_VEC2;
    case ShaderDataType::Int3: return GL_INT_VEC3;
    case ShaderDataType::Int4: return GL_INT_VEC4;
    default: return GL_NONE;
    }
}

bool SupportsVertexLayout(const RHIGraphicsPipelineSpecification& specification)
{
    if (specification.VertexBindings.size() > 1 ||
        (specification.VertexBindings.empty() == false &&
            (specification.VertexBindings.front().Binding != 0 ||
                specification.VertexBindings.front().Stride >
                    static_cast<uint32_t>((std::numeric_limits<GLsizei>::max)()))))
    {
        return false;
    }
    GLint maxAttributes = 0;
    glGetIntegerv(GL_MAX_VERTEX_ATTRIBS, &maxAttributes);
    return std::all_of(specification.VertexAttributes.begin(), specification.VertexAttributes.end(),
        [maxAttributes](const RHIVertexAttribute& attribute)
        {
            return maxAttributes > 0 && attribute.Location < static_cast<uint32_t>(maxAttributes) &&
                attribute.Offset % sizeof(float) == 0 && ToOpenGLVertexType(attribute.Type) != GL_NONE;
        });
}

bool MatchesLinkedVertexInputs(GLuint program, const std::vector<RHIVertexAttribute>& layout)
{
    GLint inputCount = 0;
    GLint maxNameLength = 0;
    glGetProgramiv(program, GL_ACTIVE_ATTRIBUTES, &inputCount);
    glGetProgramiv(program, GL_ACTIVE_ATTRIBUTE_MAX_LENGTH, &maxNameLength);
    if (inputCount > 0 && maxNameLength <= 0)
    {
        return false;
    }

    std::vector<GLchar> name(static_cast<std::size_t>(std::max(maxNameLength, 1)));
    for (GLint index = 0; index < inputCount; ++index)
    {
        GLint elements = 0;
        GLenum type = GL_NONE;
        glGetActiveAttrib(program, static_cast<GLuint>(index), maxNameLength, nullptr,
            &elements, &type, name.data());
        if (std::string_view(name.data()).starts_with("gl_") == true)
        {
            // gl_VertexID等の組み込み入力を列挙するDriverがあります。Vertex Bufferの宣言は不要です。
            continue;
        }
        const GLint location = glGetAttribLocation(program, name.data());
        const auto expected = std::find_if(layout.begin(), layout.end(), [location](const auto& attribute)
        {
            return location >= 0 && attribute.Location == static_cast<uint32_t>(location);
        });
        if (elements != 1 || expected == layout.end() || ToOpenGLVertexType(expected->Type) != type)
        {
            return false;
        }
    }
    // MeshのUV/Normal等、リンク後に非アクティブな宣言は既存Packed Layoutを維持できます。
    return true;
}
} // namespace

RHIBackend OpenGLRHIDevice::GetBackend() const
{
    return RHIBackend::OpenGL;
}

RHIContextIdentity OpenGLRHIDevice::GetIdentity() const
{
    return OpenGLContext::GetCurrentIdentity();
}

RHIComputeCapabilities OpenGLRHIDevice::QueryComputeCapabilities() const
{
    return QueryOpenGLComputeCapabilities();
}

Ref<RHIComputeCommandEncoder> OpenGLRHIDevice::CreateComputeCommandEncoder()
{
    return CreateOpenGLComputeCommandEncoder();
}

bool OpenGLRHIDevice::GetGraphicsPipelineTarget(RHIGraphicsPipelineTarget& target) const
{
    target = {};
    if (glfwGetCurrentContext() == nullptr || glGetFramebufferAttachmentParameteriv == nullptr ||
        glGetError() != GL_NO_ERROR)
    {
        return false;
    }

    GLint framebuffer = 0;
    glGetIntegerv(GL_DRAW_FRAMEBUFFER_BINDING, &framebuffer);
    const bool offscreen = framebuffer != 0;
    GLenum color = GL_NONE;
    if (offscreen == true)
    {
        color = FindSingleDrawAttachment();
        if (color == GL_NONE)
        {
            return false;
        }
    }
    else
    {
        GLboolean doubleBuffered = GL_FALSE;
        glGetBooleanv(GL_DOUBLEBUFFER, &doubleBuffered);
        color = doubleBuffered == GL_TRUE ? GL_BACK_LEFT : GL_FRONT_LEFT;
    }

    const bool picking = offscreen == true &&
        ReadAttachment(color, GL_FRAMEBUFFER_ATTACHMENT_COMPONENT_TYPE) == GL_INT &&
        ReadAttachment(color, GL_FRAMEBUFFER_ATTACHMENT_RED_SIZE) == 32 &&
        ReadAttachment(color, GL_FRAMEBUFFER_ATTACHMENT_GREEN_SIZE) == 0;
    // R16F/R32Fのoff-screen Targetは、Redだけを持つ浮動小数点Attachmentです。
    RHIColorFormat floatFormat = RHIColorFormat::None;
    if (offscreen == true && ReadAttachment(color, GL_FRAMEBUFFER_ATTACHMENT_COMPONENT_TYPE) == GL_FLOAT &&
        ReadAttachment(color, GL_FRAMEBUFFER_ATTACHMENT_GREEN_SIZE) == 0)
    {
        const GLint bits = ReadAttachment(color, GL_FRAMEBUFFER_ATTACHMENT_RED_SIZE);
        floatFormat = bits == 32 ? RHIColorFormat::R32Float :
            bits == 16 ? RHIColorFormat::R16Float : RHIColorFormat::None;
    }
    if (picking == false && floatFormat == RHIColorFormat::None &&
        (ReadAttachment(color, GL_FRAMEBUFFER_ATTACHMENT_COMPONENT_TYPE) != GL_UNSIGNED_NORMALIZED ||
        ReadAttachment(color, GL_FRAMEBUFFER_ATTACHMENT_RED_SIZE) != 8 ||
        ReadAttachment(color, GL_FRAMEBUFFER_ATTACHMENT_GREEN_SIZE) != 8 ||
        ReadAttachment(color, GL_FRAMEBUFFER_ATTACHMENT_BLUE_SIZE) != 8 ||
        ReadAttachment(color, GL_FRAMEBUFFER_ATTACHMENT_ALPHA_SIZE) != 8))
    {
        return false;
    }

    RHIGraphicsPipelineTarget current;
    const auto encoding = ReadAttachment(color, GL_FRAMEBUFFER_ATTACHMENT_COLOR_ENCODING);
    current.ColorFormat = encoding == GL_SRGB && glIsEnabled(GL_FRAMEBUFFER_SRGB) == GL_TRUE ?
        RHIColorFormat::RGBA8Srgb : RHIColorFormat::RGBA8Unorm;
    if (picking == true)
    {
        current.ColorFormat = RHIColorFormat::R32Sint;
    }
    if (floatFormat != RHIColorFormat::None)
    {
        current.ColorFormat = floatFormat;
    }

    // Default FramebufferとFramebuffer ObjectではDepth/Stencilの問い合わせ名が異なります。
    const GLenum depth = offscreen == true ? GL_DEPTH_ATTACHMENT : GL_DEPTH;
    const GLenum stencil = offscreen == true ? GL_STENCIL_ATTACHMENT : GL_STENCIL;
    if (ReadAttachment(depth, GL_FRAMEBUFFER_ATTACHMENT_OBJECT_TYPE) != GL_NONE)
    {
        const GLint bits = ReadAttachment(depth, GL_FRAMEBUFFER_ATTACHMENT_DEPTH_SIZE);
        if (bits == 24 && ReadAttachment(stencil, GL_FRAMEBUFFER_ATTACHMENT_OBJECT_TYPE) != GL_NONE &&
            ReadAttachment(stencil, GL_FRAMEBUFFER_ATTACHMENT_STENCIL_SIZE) == 8)
        {
            current.DepthFormat = RHIDepthFormat::D24UnormS8Uint;
        }
        else if (bits == 32 && ReadAttachment(depth, GL_FRAMEBUFFER_ATTACHMENT_COMPONENT_TYPE) == GL_FLOAT)
        {
            current.DepthFormat = RHIDepthFormat::D32Float;
        }
        else
        {
            return false;
        }
    }

    GLint samples = 0;
    glGetIntegerv(GL_SAMPLES, &samples);
    current.SampleCount = static_cast<uint32_t>(std::max(samples, 1));
    if (glGetError() != GL_NO_ERROR)
    {
        return false;
    }
    target = current;
    return true;
}

Ref<RHIGraphicsPipeline> OpenGLRHIDevice::CreateGraphicsPipeline(
    const RHIGraphicsPipelineSpecification& specification)
{
    RHIGraphicsPipelineTarget target;
    if (specification.IsValidForBackend(GetBackend()) == false ||
        GetGraphicsPipelineTarget(target) == false ||
        (target != specification.GetTarget() &&
            IsOffscreenPipelineTarget(specification.GetTarget()) == false) ||
        specification.SampleCount != 1 || SupportsVertexLayout(specification) == false)
    {
        std::cerr << "[OpenGL RHI] Unsupported graphics pipeline specification or target.\n";
        return nullptr;
    }

    const auto identity = GetIdentity();
    if (auto cached = m_GraphicsPipelineCache.Find(identity, specification); cached != nullptr)
    {
        return cached;
    }

    auto shader = CreateRef<OpenGLShader>(OpenGLShader::SourceStages{
        {specification.VertexShader.Code.begin(), specification.VertexShader.Code.end()},
        {specification.FragmentShader.Code.begin(), specification.FragmentShader.Code.end()}
    });
    if (shader->IsUsable() == false ||
        MatchesLinkedVertexInputs(shader->GetProgramID(), specification.VertexAttributes) == false)
    {
        std::cerr << "[OpenGL RHI] Shader compile/link or vertex layout validation failed.\n";
        return nullptr;
    }

    auto pipeline = CreateRef<OpenGLGraphicsPipeline>(specification, shader);
    pipeline->SetLifetime(identity, true, true);
    m_GraphicsPipelineCache.Remember(identity, pipeline);
    return pipeline;
}

bool OpenGLRHIDevice::BindGraphicsPipeline(const Ref<RHIGraphicsPipeline>& pipeline) const
{
    const auto native = std::dynamic_pointer_cast<OpenGLGraphicsPipeline>(pipeline);
    RHIGraphicsPipelineTarget target;
    if (native == nullptr || native->CanBind(GetIdentity()) == false ||
        GetGraphicsPipelineTarget(target) == false ||
        target != native->GetSpecification().GetTarget())
    {
        std::cerr << "[OpenGL RHI] Graphics pipeline does not match the current context or target.\n";
        return false;
    }
    native->Bind();
    return glGetError() == GL_NO_ERROR;
}

Ref<RHIBuffer> OpenGLRHIDevice::CreateBuffer(
    const RHIBufferSpecification& specification,
    const void* initialData)
{
    if (glfwGetCurrentContext() == nullptr || glad_glGenBuffers == nullptr || specification.Size == 0 ||
        specification.Usage == RHIBufferUsage::None)
    {
        return nullptr;
    }

    auto buffer = CreateRef<OpenGLRHIBuffer>(specification, initialData);
    if (buffer->GetRendererID() == 0)
    {
        return nullptr;
    }
    buffer->SetLifetime(GetIdentity());
    return buffer;
}

bool OpenGLRHIDevice::PrepareSceneTextures(
    const std::vector<Ref<RHITexture>>& textures,
    const Ref<RHIGraphicsPipeline>& pipeline)
{
    if (pipeline == nullptr)
    {
        return false;
    }
    return std::all_of(textures.begin(), textures.end(), [](const Ref<RHITexture>& texture)
        {
            const auto native = std::dynamic_pointer_cast<OpenGLRHITexture>(texture);
            // GetRendererIDは、現在のContextから使用できないTextureでは0を返します。
            return native != nullptr && native->GetRendererID() != 0;
        });
}

bool OpenGLRHIDevice::SupportsTexture(const RHITextureSpecification& specification) const
{
    if (GetRHITextureDataSize(specification.Format, specification.Width, specification.Height) == 0 ||
        specification.ColorSpace != RHITextureColorSpace::Linear)
    {
        return false;
    }
    const bool depth = specification.Format == RHITextureFormat::Depth24Stencil8;
    switch (specification.Usage)
    {
    case RHITextureUsage::Sampled:
        return depth == false && IsRHIFloatTextureFormat(specification.Format) == false &&
            (specification.Format != RHITextureFormat::R32I || specification.GenerateMips == false);
    case RHITextureUsage::RenderTarget:
        return depth == false && specification.GenerateMips == false;
    case RHITextureUsage::DepthStencil:
        return depth == true && specification.GenerateMips == false;
    default:
        return false;
    }
}

Ref<RHITexture> OpenGLRHIDevice::CreateTexture(
    const RHITextureSpecification& specification,
    const void* initialData,
    std::size_t initialDataSize)
{
    if (glfwGetCurrentContext() == nullptr || glad_glGenTextures == nullptr ||
        SupportsTexture(specification) == false)
    {
        return nullptr;
    }

    // Resource生成をDeviceへ集約することで、上位層はOpenGLTexture objectを直接生成せず、
    // 将来D3D12/Vulkan backendへ同じSpecificationを渡せる境界を維持します。
    auto texture = CreateRef<OpenGLRHITexture>(specification, initialData, initialDataSize);
    if (texture->GetRendererID() == 0)
    {
        return nullptr;
    }
    texture->SetLifetime(GetIdentity());
    return texture;
}

bool OpenGLRHIDevice::SupportsOffscreenRenderTarget(
    const RHIOffscreenRenderTargetSpecification& specification) const
{
    return glfwGetCurrentContext() != nullptr && glad_glGenFramebuffers != nullptr &&
        OpenGLOffscreenRenderTarget::SupportsSpecification(specification);
}

Ref<RHIOffscreenRenderTarget> OpenGLRHIDevice::CreateOffscreenRenderTarget(
    const RHIOffscreenRenderTargetSpecification& specification)
{
    if (glfwGetCurrentContext() == nullptr || glad_glGenFramebuffers == nullptr)
    {
        return nullptr;
    }
    auto target = CreateRef<OpenGLOffscreenRenderTarget>();
    if (target->Init(GetIdentity(), specification) == false)
    {
        std::cerr << "[OpenGL RHI] Failed to create an offscreen render target.\n";
        return nullptr;
    }
    return target;
}

} // namespace Raven
