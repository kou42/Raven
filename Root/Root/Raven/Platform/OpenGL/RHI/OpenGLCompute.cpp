#include "Raven/Platform/OpenGL/RHI/OpenGLCompute.h"
#include "Raven/Platform/OpenGL/RHI/OpenGLRHIDevice.h"
#include "Raven/Platform/OpenGL/OpenGLContext.h"

#include <glad/glad.h>
#include <GLFW/glfw3.h>

#include <algorithm>
#include <chrono>
#include <iostream>
#include <limits>
#include <optional>

namespace Raven
{
namespace
{
class ScopedCpuTiming
{
public:
    ScopedCpuTiming(bool isEnabled, RHIComputeCpuTimings::Sample& sample)
        : m_pSample(isEnabled ? &sample : nullptr)
    {
        if (m_pSample != nullptr)
        {
            m_Start = std::chrono::steady_clock::now();
        }
    }

    ~ScopedCpuTiming()
    {
        if (m_pSample != nullptr)
        {
            ++m_pSample->Calls;
            m_pSample->Nanoseconds += std::chrono::duration<double, std::nano>(
                std::chrono::steady_clock::now() - m_Start).count();
        }
    }

private:
    RHIComputeCpuTimings::Sample* m_pSample;
    std::chrono::steady_clock::time_point m_Start{};
};

GLint GetInteger(GLenum name)
{
    GLint value = 0;
    glGetIntegerv(name, &value);
    return value;
}

RHIComputeCapabilities QueryCapabilities()
{
    RHIComputeCapabilities caps{};
    if (glfwGetCurrentContext() == nullptr || GLAD_GL_VERSION_4_3 == 0 ||
        glDispatchCompute == nullptr || glMemoryBarrier == nullptr ||
        glBindImageTexture == nullptr || glCopyBufferSubData == nullptr ||
        glFenceSync == nullptr || glTexStorage3D == nullptr ||
        GetInteger(GL_MAJOR_VERSION) * 10 + GetInteger(GL_MINOR_VERSION) < 43)
    {
        return caps;
    }
    caps.Supported = true;
    caps.SupportsIndirectDispatch = glDispatchComputeIndirect != nullptr;
    caps.SupportsIndirectDraw = glDrawArraysIndirect != nullptr;
    for (GLuint axis = 0; axis < 3; ++axis)
    {
        GLint groups = 0;
        GLint localSize = 0;
        glGetIntegeri_v(GL_MAX_COMPUTE_WORK_GROUP_COUNT, axis, &groups);
        glGetIntegeri_v(GL_MAX_COMPUTE_WORK_GROUP_SIZE, axis, &localSize);
        caps.MaxGroups[axis] = groups;
        caps.MaxLocalSize[axis] = localSize;
    }
    caps.MaxInvocations = GetInteger(GL_MAX_COMPUTE_WORK_GROUP_INVOCATIONS);
    caps.MaxStorageBufferSlots = GetInteger(GL_MAX_SHADER_STORAGE_BUFFER_BINDINGS);
    caps.MaxStorageImageSlots = GetInteger(GL_MAX_IMAGE_UNITS);
    caps.MaxStorageTexture3DSize = GetInteger(GL_MAX_3D_TEXTURE_SIZE);
    GLint64 bufferBytes = 0;
    glGetInteger64v(GL_MAX_SHADER_STORAGE_BLOCK_SIZE, &bufferBytes);
    caps.MaxStorageBufferBytes = bufferBytes;
    return caps;
}

bool Fits(const RHIComputeExtent& requested, const RHIComputeExtent& limits)
{
    for (std::size_t axis = 0; axis < requested.size(); ++axis)
    {
        if (requested[axis] == 0 || requested[axis] > limits[axis])
        {
            return false;
        }
    }
    return true;
}

// 共有トークンでEncoderの所有範囲を識別します。GLオブジェクトは、生成時の
// Contextがカレントの間に解放する必要があります。
struct ComputeOwner {};

struct OpenGLPipeline final : RHIComputePipeline, RHIResource
{
    ~OpenGLPipeline() override
    {
        const OpenGLResourceReleaseContext release(*this);
        if (Program != 0 && release.IsUsable() == true)
        {
            glDeleteProgram(Program);
        }
    }
    Ref<ComputeOwner> Owner;
    GLuint Program = 0;
    std::vector<RHIComputeBindingLayout> Layout;
};

struct OpenGLResource final : RHIComputeResource, RHIResource
{
    ~OpenGLResource() override
    {
        const OpenGLResourceReleaseContext release(*this);
        if (Name == 0 || release.IsUsable() == false)
        {
            return;
        }
        if (Type == RHIComputeBindingType::StorageBuffer)
        {
            glDeleteBuffers(1, &Name);
        }
        else
        {
            glDeleteTextures(1, &Name);
        }
    }
    Ref<ComputeOwner> Owner;
    RHIComputeBindingType Type = RHIComputeBindingType::StorageBuffer;
    GLuint Name = 0;
    std::size_t Size = 0;
    std::optional<RHIIndirectCommand> m_IndirectType;
    bool m_IsIndirectReady = false;
};

class OpenGLCompletion final : public RHIComputeCompletion, public RHIResource
{
public:
    OpenGLCompletion(GLFWwindow* pContext, GLsync fence, const RHIContextIdentity& identity)
        : m_pContext(pContext), m_Fence(fence)
    {
        SetLifetime(identity);
        m_Identity = identity;
    }

    ~OpenGLCompletion() override
    {
        const OpenGLResourceReleaseContext release(*this);
        if (release.IsUsable() == true)
        {
            glDeleteSync(m_Fence);
        }
    }

    RHIComputeReadbackStatus Poll() const override
    {
        if (glfwGetCurrentContext() != m_pContext ||
            (HasLifetime() == true && m_Identity.IsLive() == false))
        {
            return RHIComputeReadbackStatus::Failed;
        }
        // Flush を許容するが待機時間は 0。未完了の Scratch を他の処理へ渡さない。
        const GLenum status = glClientWaitSync(m_Fence, GL_SYNC_FLUSH_COMMANDS_BIT, 0);
        switch (status)
        {
        case GL_ALREADY_SIGNALED:
        case GL_CONDITION_SATISFIED:
            return RHIComputeReadbackStatus::Ready;
        case GL_TIMEOUT_EXPIRED:
            return RHIComputeReadbackStatus::Pending;
        default:
            return RHIComputeReadbackStatus::Failed;
        }
    }

private:
    GLFWwindow* m_pContext;
    GLsync m_Fence;
    RHIContextIdentity m_Identity;
};

struct OpenGLReadback final : RHIComputeReadback, RHIResource
{
    ~OpenGLReadback() override
    {
        const OpenGLResourceReleaseContext release(*this);
        if (release.IsUsable() == false)
        {
            return;
        }
        if (Fence != nullptr)
        {
            glDeleteSync(Fence);
        }
        glDeleteBuffers(1, &Staging);
    }

    RHIComputeReadbackStatus Poll(std::vector<std::byte>& data) override
    {
        if (glfwGetCurrentContext() != Context || Failed || Fence == nullptr ||
            (HasLifetime() == true && Identity.IsLive() == false))
        {
            return RHIComputeReadbackStatus::Failed;
        }
        // コピーを発行したContextでFlushを許可します。待機時間0なので描画スレッドを止めません。
        const GLenum status = glClientWaitSync(Fence, GL_SYNC_FLUSH_COMMANDS_BIT, 0);
        if (status == GL_TIMEOUT_EXPIRED)
        {
            return RHIComputeReadbackStatus::Pending;
        }
        if (status == GL_WAIT_FAILED)
        {
            Failed = true;
            return RHIComputeReadbackStatus::Failed;
        }
        std::vector<std::byte> copy(Size);
        const GLint prior = GetInteger(GL_COPY_WRITE_BUFFER_BINDING);
        glBindBuffer(GL_COPY_WRITE_BUFFER, Staging);
        glGetBufferSubData(GL_COPY_WRITE_BUFFER, 0, static_cast<GLsizeiptr>(Size), copy.data());
        glBindBuffer(GL_COPY_WRITE_BUFFER, prior);
        if (glGetError() != GL_NO_ERROR)
        {
            Failed = true;
            return RHIComputeReadbackStatus::Failed;
        }
        data = std::move(copy);
        return RHIComputeReadbackStatus::Ready;
    }

    GLFWwindow* Context = nullptr;
    RHIContextIdentity Identity;
    Ref<OpenGLResource> Source;
    GLuint Staging = 0;
    GLsync Fence = nullptr;
    std::size_t Size = 0;
    bool Failed = false;
};

GLuint CompileProgram(const std::string& source)
{
    const GLuint shader = glCreateShader(GL_COMPUTE_SHADER);
    if (shader == 0)
    {
        return 0;
    }
    const char* code = source.c_str();
    glShaderSource(shader, 1, &code, nullptr);
    glCompileShader(shader);
    GLint compiled = GL_FALSE;
    glGetShaderiv(shader, GL_COMPILE_STATUS, &compiled);
    if (compiled == GL_FALSE)
    {
        GLint length = 0;
        glGetShaderiv(shader, GL_INFO_LOG_LENGTH, &length);
        std::string log(std::max(length, 1), '\0');
        glGetShaderInfoLog(shader, length, nullptr, log.data());
        std::cerr << "[OpenGL Compute] Compile failed: " << log << '\n';
        glDeleteShader(shader);
        return 0;
    }
    const GLuint program = glCreateProgram();
    if (program == 0)
    {
        glDeleteShader(shader);
        return 0;
    }
    glAttachShader(program, shader);
    glLinkProgram(program);
    glDetachShader(program, shader);
    glDeleteShader(shader);
    GLint linked = GL_FALSE;
    glGetProgramiv(program, GL_LINK_STATUS, &linked);
    if (linked == GL_FALSE)
    {
        GLint length = 0;
        glGetProgramiv(program, GL_INFO_LOG_LENGTH, &length);
        std::string log(std::max(length, 1), '\0');
        glGetProgramInfoLog(program, length, nullptr, log.data());
        std::cerr << "[OpenGL Compute] Link failed: " << log << '\n';
        glDeleteProgram(program);
        return 0;
    }
    return program;
}

GLenum ImageAccess(RHIComputeAccess access)
{
    switch (access)
    {
    case RHIComputeAccess::Read: return GL_READ_ONLY;
    case RHIComputeAccess::Write: return GL_WRITE_ONLY;
    case RHIComputeAccess::ReadWrite: return GL_READ_WRITE;
    }
    return 0;
}

bool ValidateProgramLayout(GLuint program, const std::vector<RHIComputeBindingLayout>& layout)
{
    std::vector<bool> matched(layout.size(), false);
    const auto match = [&](RHIComputeBindingType type, GLint slot)
    {
        for (std::size_t i = 0; i < layout.size(); ++i)
        {
            if (layout[i].Type == type && slot >= 0 &&
                layout[i].Slot == static_cast<std::uint32_t>(slot) && matched[i] == false)
            {
                matched[i] = true;
                return true;
            }
        }
        return false;
    };
    GLint blocks = 0;
    glGetProgramInterfaceiv(program, GL_SHADER_STORAGE_BLOCK, GL_ACTIVE_RESOURCES, &blocks);
    constexpr GLenum bufferBinding = GL_BUFFER_BINDING;
    for (GLint block = 0; block < blocks; ++block)
    {
        GLint slot = -1;
        glGetProgramResourceiv(program, GL_SHADER_STORAGE_BLOCK, block, 1, &bufferBinding, 1, nullptr, &slot);
        if (match(RHIComputeBindingType::StorageBuffer, slot) == false)
        {
            return false;
        }
    }
    GLint uniforms = 0;
    glGetProgramInterfaceiv(program, GL_UNIFORM, GL_ACTIVE_RESOURCES, &uniforms);
    constexpr GLenum properties[] = {GL_TYPE, GL_ARRAY_SIZE, GL_LOCATION};
    for (GLint uniform = 0; uniform < uniforms; ++uniform)
    {
        GLint values[3]{};
        glGetProgramResourceiv(program, GL_UNIFORM, uniform, 3, properties, 3, nullptr, values);
        if (values[0] != GL_IMAGE_3D || values[1] != 1 || values[2] < 0)
        {
            return false;
        }
        GLint slot = -1;
        glGetUniformiv(program, values[2], &slot);
        if (match(RHIComputeBindingType::StorageImage3D, slot) == false)
        {
            return false;
        }
    }
    return std::all_of(matched.begin(), matched.end(), [](bool found) { return found; });
}

struct OpenGLTimestamp final : RHIComputeTimestamp, RHIResource
{
    GLFWwindow* Context = nullptr;
    GLuint Queries[2]{};
    std::uint64_t Mask = ~std::uint64_t{0};

    ~OpenGLTimestamp() override
    {
        const OpenGLResourceReleaseContext release(*this);
        if (release.IsUsable() == true && glfwGetCurrentContext() == Context)
        {
            glDeleteQueries(2, Queries);
        }
    }

    RHIComputeReadbackStatus Poll(double& nanoseconds) override
    {
        if (glfwGetCurrentContext() != Context || OpenGLContext::CanUseResource(*this) == false)
        {
            return RHIComputeReadbackStatus::Failed;
        }
        GLint ready = GL_FALSE;
        glGetQueryObjectiv(Queries[1], GL_QUERY_RESULT_AVAILABLE, &ready);
        if (ready != GL_TRUE)
        {
            return RHIComputeReadbackStatus::Pending;
        }
        GLuint64 start = 0;
        GLuint64 end = 0;
        glGetQueryObjectui64v(Queries[0], GL_QUERY_RESULT, &start);
        glGetQueryObjectui64v(Queries[1], GL_QUERY_RESULT, &end);
        nanoseconds = static_cast<double>((end - start) & Mask);
        return RHIComputeReadbackStatus::Ready;
    }
};

class OpenGLComputeCommandEncoder final : public RHIComputeCommandEncoder
{
public:
    explicit OpenGLComputeCommandEncoder(RHIComputeCapabilities caps)
        : m_Context(glfwGetCurrentContext()), m_Identity(OpenGLContext::GetCurrentIdentity()),
        m_IsTracked(m_Identity.IsLive()), m_Caps(caps)
    {
    }

    bool CanPrepareResources() const override { return IsCurrent(); }

    bool RecordsImmediately() const override { return true; }

    Ref<RHIComputeCompletion> TrackCompletion() override
    {
        if (IsCurrent() == false)
        {
            return nullptr;
        }
        const GLsync fence = glFenceSync(GL_SYNC_GPU_COMMANDS_COMPLETE, 0);
        if (fence == nullptr)
        {
            return nullptr;
        }
        return CreateRef<OpenGLCompletion>(m_Context, fence, m_Identity);
    }

    Ref<RHIComputePipeline> CreatePipeline(const RHIComputePipelineSpecification& spec) override
    {
        if (IsCurrent() == false || spec.OpenGLSource.empty() ||
            Fits(spec.LocalSize, m_Caps.MaxLocalSize) == false ||
            std::uint64_t{spec.LocalSize[0]} * spec.LocalSize[1] * spec.LocalSize[2] > m_Caps.MaxInvocations)
        {
            return nullptr;
        }
        for (std::size_t i = 0; i < spec.Layout.size(); ++i)
        {
            const auto& binding = spec.Layout[i];
            std::uint32_t limit = 0;
            switch (binding.Type)
            {
            case RHIComputeBindingType::StorageBuffer: limit = m_Caps.MaxStorageBufferSlots; break;
            case RHIComputeBindingType::StorageImage3D: limit = m_Caps.MaxStorageImageSlots; break;
            }
            const auto prior = spec.Layout.begin() + i;
            if (binding.Slot >= limit || ImageAccess(binding.Access) == 0 ||
                std::any_of(spec.Layout.begin(), prior,
                    [&binding](const auto& entry) { return entry.Slot == binding.Slot; }))
            {
                return nullptr;
            }
        }
        auto result = CreateRef<OpenGLPipeline>();
        result->Owner = m_Owner;
        result->SetLifetime(m_Identity);
        result->Layout = spec.Layout;
        result->Program = CompileProgram(spec.OpenGLSource);
        if (result->Program == 0)
        {
            return nullptr;
        }
        GLint size[3]{};
        glGetProgramiv(result->Program, GL_COMPUTE_WORK_GROUP_SIZE, size);
        if (RHIComputeExtent{static_cast<std::uint32_t>(size[0]),
            static_cast<std::uint32_t>(size[1]), static_cast<std::uint32_t>(size[2])} != spec.LocalSize ||
            ValidateProgramLayout(result->Program, spec.Layout) == false)
        {
            std::cerr << "[OpenGL Compute] Workgroup size or binding layout mismatch\n";
            return nullptr;
        }
        ++m_Statistics.Pipelines;
        return result;
    }

    bool MeasureGpuWork(const FrameRecorder& work, Ref<RHIComputeTimestamp>& timestamp) override
    {
        timestamp.reset();
        auto result = IsCurrent() == true ? BeginOpenGLTimestamp(m_Identity) : nullptr;
        if (result == nullptr)
        {
            return work(*this);
        }
        const bool success = work(*this);
        EndOpenGLTimestamp(result);
        {
            const ScopedCpuTiming timing(m_IsCpuTimingEnabled, m_CpuTimings.Flush);
            glFlush();
        }
        if (success)
        {
            timestamp = std::move(result);
        }
        return success;
    }

    Ref<RHIComputeResource> CreateStorageBuffer(std::size_t size, const void* initialData) override
    {
        if (IsCurrent() == false || size == 0 || size > m_Caps.MaxStorageBufferBytes ||
            size > static_cast<std::size_t>(std::numeric_limits<GLsizeiptr>::max()))
        {
            return nullptr;
        }
        auto resource = CreateRef<OpenGLResource>();
        resource->Owner = m_Owner;
        resource->SetLifetime(m_Identity);
        resource->Size = size;
        const GLint prior = GetInteger(GL_COPY_WRITE_BUFFER_BINDING);
        glGenBuffers(1, &resource->Name);
        glBindBuffer(GL_COPY_WRITE_BUFFER, resource->Name);
        glBufferData(GL_COPY_WRITE_BUFFER, static_cast<GLsizeiptr>(size), initialData, GL_DYNAMIC_COPY);
        glBindBuffer(GL_COPY_WRITE_BUFFER, prior);
        if (resource->Name == 0 || glGetError() != GL_NO_ERROR)
        {
            return nullptr;
        }
        ++m_Statistics.Buffers;
        m_Statistics.BufferBytes += size;
        return resource;
    }

    Ref<RHIComputeResource> CreateStorageImage3D(const RHIComputeExtent& size) override
    {
        const auto limit = m_Caps.MaxStorageTexture3DSize;
        if (IsCurrent() == false || Fits(size, {limit, limit, limit}) == false)
        {
            return nullptr;
        }
        auto resource = CreateRef<OpenGLResource>();
        resource->Owner = m_Owner;
        resource->SetLifetime(m_Identity);
        resource->Type = RHIComputeBindingType::StorageImage3D;
        const GLint prior = GetInteger(GL_TEXTURE_BINDING_3D);
        glGenTextures(1, &resource->Name);
        glBindTexture(GL_TEXTURE_3D, resource->Name);
        glTexStorage3D(GL_TEXTURE_3D, 1, GL_R32F, size[0], size[1], size[2]);
        glTexParameteri(GL_TEXTURE_3D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
        glTexParameteri(GL_TEXTURE_3D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
        glTexParameteri(GL_TEXTURE_3D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
        glTexParameteri(GL_TEXTURE_3D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
        glTexParameteri(GL_TEXTURE_3D, GL_TEXTURE_WRAP_R, GL_CLAMP_TO_EDGE);
        glBindTexture(GL_TEXTURE_3D, prior);
        if (resource->Name == 0 || glGetError() != GL_NO_ERROR)
        {
            return nullptr;
        }
        ++m_Statistics.Images;
        m_Statistics.ImageBytes += static_cast<std::uint64_t>(size[0]) * size[1] * size[2] * sizeof(float);
        return resource;
    }

    Ref<RHIComputeResource> CreateIndirectBuffer(RHIIndirectCommand command) override
    {
        if ((command == RHIIndirectCommand::Dispatch && m_Caps.SupportsIndirectDispatch == false) ||
            (command == RHIIndirectCommand::Draw && m_Caps.SupportsIndirectDraw == false))
        {
            return nullptr;
        }
        auto resource = std::static_pointer_cast<OpenGLResource>(CreateStorageBuffer(RHIIndirectCommandBytes(command), nullptr));
        if (resource != nullptr)
        {
            resource->m_IndirectType = command;
        }
        return resource;
    }

    bool PrepareIndirect(const Ref<RHIComputeResource>& arguments) override
    {
        const auto resource = std::dynamic_pointer_cast<OpenGLResource>(arguments);
        if (IsCurrent() == false || resource == nullptr || resource->Owner != m_Owner ||
            resource->m_IndirectType.has_value() == false)
        {
            return false;
        }
        glMemoryBarrier(GL_COMMAND_BARRIER_BIT);
        resource->m_IsIndirectReady = glGetError() == GL_NO_ERROR;
        return resource->m_IsIndirectReady;
    }

    bool DrawIndirect(const Ref<RHIComputeResource>& arguments) override
    {
        const auto resource = std::dynamic_pointer_cast<OpenGLResource>(arguments);
        if (IsCurrent() == false || m_Caps.SupportsIndirectDraw == false || resource == nullptr ||
            resource->Owner != m_Owner || resource->m_IndirectType != RHIIndirectCommand::Draw ||
            resource->m_IsIndirectReady == false)
        {
            return false;
        }
        const auto previous = GetInteger(GL_DRAW_INDIRECT_BUFFER_BINDING);
        glBindBuffer(GL_DRAW_INDIRECT_BUFFER, resource->Name);
        glDrawArraysIndirect(GL_TRIANGLES, nullptr);
        glBindBuffer(GL_DRAW_INDIRECT_BUFFER, previous);
        return glGetError() == GL_NO_ERROR;
    }

    bool DrawInstanced(std::uint32_t vertices, std::uint32_t instances) override
    {
        constexpr auto MaxDrawCount = static_cast<std::uint32_t>(std::numeric_limits<GLsizei>::max());
        if (IsCurrent() == false || vertices > MaxDrawCount || instances > MaxDrawCount)
        {
            return false;
        }
        glDrawArraysInstanced(GL_TRIANGLES, 0, static_cast<GLsizei>(vertices), static_cast<GLsizei>(instances));
        return glGetError() == GL_NO_ERROR;
    }

    bool Dispatch(const Ref<RHIComputePipeline>& pipeline, std::span<const RHIComputeBinding> bindings,
        const RHIComputeExtent& groups) override
    {
        return DispatchInternal(pipeline, bindings, groups, nullptr);
    }

    bool DispatchIndirect(const Ref<RHIComputePipeline>& pipeline, std::span<const RHIComputeBinding> bindings,
        const Ref<RHIComputeResource>& arguments) override
    {
        const auto resource = std::dynamic_pointer_cast<OpenGLResource>(arguments);
        return m_Caps.SupportsIndirectDispatch && resource != nullptr && resource->Owner == m_Owner &&
            resource->m_IndirectType == RHIIndirectCommand::Dispatch && resource->m_IsIndirectReady &&
            DispatchInternal(pipeline, bindings, {}, resource.get());
    }

    bool DispatchInternal(const Ref<RHIComputePipeline>& pipeline, std::span<const RHIComputeBinding> bindings,
        const RHIComputeExtent& groups, const OpenGLResource* pArguments)
    {
        const ScopedCpuTiming timing(m_IsCpuTimingEnabled, m_CpuTimings.Dispatch);
        const auto native = std::dynamic_pointer_cast<OpenGLPipeline>(pipeline);
        if (IsCurrent() == false || native == nullptr || native->Owner != m_Owner ||
            bindings.size() != native->Layout.size() || (pArguments == nullptr && Fits(groups, m_Caps.MaxGroups) == false))
        {
            return false;
        }
        std::vector<Ref<OpenGLResource>> resources;
        resources.reserve(bindings.size());
        for (const auto& layout : native->Layout)
        {
            const auto binding = std::find_if(bindings.begin(), bindings.end(),
                [&layout](const auto& entry) { return entry.Slot == layout.Slot; });
            if (binding == bindings.end())
            {
                return false;
            }
            const auto resource = std::dynamic_pointer_cast<OpenGLResource>(binding->Resource);
            if (resource == nullptr || resource.get() == pArguments || resource->Owner != m_Owner ||
                resource->Type != layout.Type)
            {
                return false;
            }
            // 初期実装では同じResourceを単一Dispatchの複数Slotへ割り当てません。
            if (std::find(resources.begin(), resources.end(), resource) != resources.end())
            {
                return false;
            }
            resources.push_back(resource);
        }
        const GLint program = GetInteger(GL_CURRENT_PROGRAM);
        const GLint storageBuffer = GetInteger(GL_SHADER_STORAGE_BUFFER_BINDING);
        glUseProgram(native->Program);
        for (std::size_t i = 0; i < resources.size(); ++i)
        {
            Bind(native->Layout[i], resources[i]->Name);
            if (native->Layout[i].Access != RHIComputeAccess::Read)
            {
                if (resources[i]->m_IsIndirectReady)
                {
                    glMemoryBarrier(GL_COMMAND_BARRIER_BIT | GL_SHADER_STORAGE_BARRIER_BIT);
                }
                resources[i]->m_IsIndirectReady = false;
            }
        }
        const bool bound = glGetError() == GL_NO_ERROR;
        if (bound == true)
        {
            if (pArguments != nullptr)
            {
                const auto previous = GetInteger(GL_DISPATCH_INDIRECT_BUFFER_BINDING);
                glBindBuffer(GL_DISPATCH_INDIRECT_BUFFER, pArguments->Name);
                glDispatchComputeIndirect(0);
                glBindBuffer(GL_DISPATCH_INDIRECT_BUFFER, previous);
            }
            else
            {
                glDispatchCompute(groups[0], groups[1], groups[2]);
            }
        }
        // Storageのindexed bindingはCompute専用とし、Graphicsが共有するProgramと
        // 汎用Buffer bindingを復元します。
        for (const auto& layout : native->Layout)
        {
            Bind(layout, 0);
        }
        glBindBuffer(GL_SHADER_STORAGE_BUFFER, storageBuffer);
        glUseProgram(program);
        const bool restored = glGetError() == GL_NO_ERROR;
        if (bound && restored)
        {
            ++m_Statistics.Dispatches;
            return true;
        }
        return false;
    }

    bool Barrier(RHIComputeConsumer consumer) override
    {
        const ScopedCpuTiming timing(m_IsCpuTimingEnabled, m_CpuTimings.Barrier);
        if (IsCurrent() == false)
        {
            return false;
        }
        GLbitfield bits = 0;
        switch (consumer)
        {
        case RHIComputeConsumer::Storage:
        case RHIComputeConsumer::GraphicsStorage:
            bits = GL_SHADER_STORAGE_BARRIER_BIT | GL_SHADER_IMAGE_ACCESS_BARRIER_BIT;
            break;
        case RHIComputeConsumer::TextureSampling: bits = GL_TEXTURE_FETCH_BARRIER_BIT; break;
        case RHIComputeConsumer::BufferReadback: bits = GL_BUFFER_UPDATE_BARRIER_BIT; break;
        }
        if (bits == 0)
        {
            return false;
        }
        glMemoryBarrier(bits);
        if (glGetError() != GL_NO_ERROR)
        {
            return false;
        }
        ++m_Statistics.BarrierCalls;
        return true;
    }

    Ref<RHIComputeReadback> RequestBufferReadback(const Ref<RHIComputeResource>& resource,
        std::size_t offset, std::size_t size) override
    {
        const ScopedCpuTiming timing(m_IsCpuTimingEnabled, m_CpuTimings.ReadbackRequest);
        auto source = std::dynamic_pointer_cast<OpenGLResource>(resource);
        if (IsCurrent() == false || source == nullptr || source->Owner != m_Owner ||
            source->Type != RHIComputeBindingType::StorageBuffer ||
            size == 0 || offset > source->Size || size > source->Size - offset)
        {
            return nullptr;
        }
        const GLint priorRead = GetInteger(GL_COPY_READ_BUFFER_BINDING);
        const GLint priorWrite = GetInteger(GL_COPY_WRITE_BUFFER_BINDING);
        auto result = CreateRef<OpenGLReadback>();
        result->SetLifetime(m_Identity);
        result->Identity = m_Identity;
        result->Context = m_Context;
        result->Size = size;
        result->Source = source;
        glGenBuffers(1, &result->Staging);
        glBindBuffer(GL_COPY_READ_BUFFER, source->Name);
        glBindBuffer(GL_COPY_WRITE_BUFFER, result->Staging);
        glBufferData(GL_COPY_WRITE_BUFFER, static_cast<GLsizeiptr>(size), nullptr, GL_STREAM_READ);
        glCopyBufferSubData(GL_COPY_READ_BUFFER, GL_COPY_WRITE_BUFFER,
            static_cast<GLintptr>(offset), 0, static_cast<GLsizeiptr>(size));
        result->Fence = glFenceSync(GL_SYNC_GPU_COMMANDS_COMPLETE, 0);
        glBindBuffer(GL_COPY_READ_BUFFER, priorRead);
        glBindBuffer(GL_COPY_WRITE_BUFFER, priorWrite);
        if (result->Fence == nullptr || glGetError() != GL_NO_ERROR)
        {
            return nullptr;
        }
        ++m_Statistics.Readbacks;
        m_Statistics.ReadbackBytes += size;
        return result;
    }

    void SetCpuTimingEnabled(bool enabled) override { m_IsCpuTimingEnabled = enabled; }
    RHIComputeCpuTimings GetCpuTimings() const override { return m_CpuTimings; }

private:
    bool IsCurrent() const
    {
        return glfwGetCurrentContext() == m_Context &&
            (m_IsTracked == false || m_Identity.IsLive());
    }

    static void Bind(const RHIComputeBindingLayout& layout, GLuint name)
    {
        if (layout.Type == RHIComputeBindingType::StorageBuffer)
        {
            glBindBufferBase(GL_SHADER_STORAGE_BUFFER, layout.Slot, name);
        }
        else
        {
            glBindImageTexture(layout.Slot, name, 0, GL_TRUE, 0, ImageAccess(layout.Access), GL_R32F);
        }
    }

    GLFWwindow* m_Context;
    RHIContextIdentity m_Identity;
    bool m_IsTracked = false;
    RHIComputeCpuTimings m_CpuTimings;
    bool m_IsCpuTimingEnabled = false;
    RHIComputeCapabilities m_Caps;
    Ref<ComputeOwner> m_Owner = CreateRef<ComputeOwner>();
};

} // namespace

RHIComputeCapabilities OpenGLRHIDevice::QueryComputeCapabilities() const
{
    return QueryCapabilities();
}

Ref<RHIComputeCommandEncoder> OpenGLRHIDevice::CreateComputeCommandEncoder()
{
    const auto caps = QueryCapabilities();
    return caps.Supported ? CreateRef<OpenGLComputeCommandEncoder>(caps) : nullptr;
}

Ref<RHIComputeTimestamp> BeginOpenGLTimestamp(const RHIContextIdentity& identity)
{
    if (glfwGetCurrentContext() == nullptr || glGetQueryiv == nullptr || glGenQueries == nullptr ||
        glDeleteQueries == nullptr || glGetQueryObjectiv == nullptr || glQueryCounter == nullptr ||
        glGetQueryObjectui64v == nullptr)
    {
        return nullptr;
    }
    GLint bits = 0;
    glGetQueryiv(GL_TIMESTAMP, GL_QUERY_COUNTER_BITS, &bits);
    if (bits <= 0)
    {
        return nullptr;
    }
    auto result = CreateRef<OpenGLTimestamp>();
    result->SetLifetime(identity, true, true);
    result->Context = glfwGetCurrentContext();
    result->Mask = bits >= 64 ? ~std::uint64_t{0} : (std::uint64_t{1} << bits) - 1;
    glGenQueries(2, result->Queries);
    if (result->Queries[0] == 0 || result->Queries[1] == 0)
    {
        return nullptr;
    }
    glQueryCounter(result->Queries[0], GL_TIMESTAMP);
    return result;
}

void EndOpenGLTimestamp(const Ref<RHIComputeTimestamp>& timestamp)
{
    const auto native = std::dynamic_pointer_cast<OpenGLTimestamp>(timestamp);
    if (native != nullptr)
    {
        glQueryCounter(native->Queries[1], GL_TIMESTAMP);
    }
}

std::uint32_t GetOpenGLComputeTextureID(const Ref<RHIComputeResource>& resource)
{
    const auto native = std::dynamic_pointer_cast<OpenGLResource>(resource);
    return native != nullptr && native->Type == RHIComputeBindingType::StorageImage3D &&
        OpenGLContext::CanUseResource(*native) ? native->Name : 0;
}

std::uint32_t GetOpenGLComputeBufferID(const Ref<RHIComputeResource>& resource)
{
    const auto native = std::dynamic_pointer_cast<OpenGLResource>(resource);
    return native != nullptr && native->Type == RHIComputeBindingType::StorageBuffer &&
        OpenGLContext::CanUseResource(*native) ? native->Name : 0;
}

} // namespace Raven
