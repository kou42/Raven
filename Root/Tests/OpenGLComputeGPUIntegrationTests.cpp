#include "ComputeSmokeReference.h"
#include "Raven/Renderer/Compute/GPUComputeResources.h"
#include "Raven/Platform/OpenGL/RHI/OpenGLCompute.h"
#include "Raven/Platform/OpenGL/RHI/OpenGLRHIDevice.h"
#include "Raven/Renderer/RHI/RHIExplicitComputeFrame.h"

#include <glad/glad.h>
#include <GLFW/glfw3.h>

#include <array>
#include <chrono>
#include <cstring>
#include <iostream>
#include <limits>
#include <thread>

namespace
{
using namespace Raven;

constexpr auto ComputeSource = R"(#version 430 core
layout(local_size_x = 8, local_size_y = 1, local_size_z = 1) in;
layout(std430, binding = 0) buffer Values { uint values[]; };
layout(r32f, binding = 1) uniform writeonly image3D volume;
layout(std430, binding = 2) writeonly buffer Scratch { uint scratch[]; };
void main()
{
    uint i = gl_GlobalInvocationID.x;
    if (i < uint(values.length())) {
        values[i] = values[i] * 3u + 7u;
        scratch[i] = values[i];
    }
    if (i < 8u) {
        ivec3 p = ivec3(int(i & 1u), int((i >> 1u) & 1u), int(i >> 2u));
        imageStore(volume, p, vec4(float(i) / 8.0, 0, 0, 1));
    }
}
)";

bool Check(bool success, const char* description)
{
    if (success == false)
    {
        std::cerr << "[FAIL] " << description << '\n';
    }
    return success;
}

GLuint CompileDrawShader(GLenum type, const char* source)
{
    const GLuint shader = glCreateShader(type);
    glShaderSource(shader, 1, &source, nullptr);
    glCompileShader(shader);
    GLint compiled = GL_FALSE;
    glGetShaderiv(shader, GL_COMPILE_STATUS, &compiled);
    if (compiled == GL_FALSE)
    {
        glDeleteShader(shader);
        return 0;
    }
    return shader;
}

bool VerifyDraw(const Ref<RHIComputeResource>& image)
{
    const GLuint vertex = CompileDrawShader(GL_VERTEX_SHADER, R"(#version 330 core
void main()
{
    const vec2 vertices[3] = vec2[3](vec2(-1,-1), vec2(3,-1), vec2(-1,3));
    gl_Position = vec4(vertices[gl_VertexID], 0, 1);
}
)");
    const GLuint fragment = CompileDrawShader(GL_FRAGMENT_SHADER, R"(#version 330 core
uniform sampler3D volume;
out vec4 color;
void main()
{
    int i = int(gl_FragCoord.x);
    vec3 uvw = (vec3(i & 1, (i >> 1) & 1, i >> 2) + 0.5) / 2.0;
    color = vec4(texture(volume, uvw).r, 0, 0, 1);
}
)");
    if (vertex == 0 || fragment == 0)
    {
        glDeleteShader(vertex);
        glDeleteShader(fragment);
        return false;
    }
    const GLuint program = glCreateProgram();
    glAttachShader(program, vertex);
    glAttachShader(program, fragment);
    glLinkProgram(program);
    glDeleteShader(vertex);
    glDeleteShader(fragment);
    GLint linked = GL_FALSE;
    glGetProgramiv(program, GL_LINK_STATUS, &linked);
    if (linked == GL_FALSE)
    {
        glDeleteProgram(program);
        return false;
    }
    GLuint vao = 0;
    glGenVertexArrays(1, &vao);
    glBindVertexArray(vao);
    glViewport(0, 0, 8, 1);
    glDisable(GL_DITHER);
    glUseProgram(program);
    glActiveTexture(GL_TEXTURE0);
    glBindTexture(GL_TEXTURE_3D, GetOpenGLComputeTextureID(image));
    glUniform1i(glGetUniformLocation(program, "volume"), 0);
    glDrawArrays(GL_TRIANGLES, 0, 3);
    std::array<std::uint8_t, 32> pixels{};
    glReadPixels(0, 0, 8, 1, GL_RGBA, GL_UNSIGNED_BYTE, pixels.data());
    glBindTexture(GL_TEXTURE_3D, 0);
    glUseProgram(0);
    glDeleteVertexArrays(1, &vao);
    glDeleteProgram(program);
    for (int i = 0; i < 8; ++i)
    {
        const int expected = i * 255 / 8;
        if (std::abs(static_cast<int>(pixels[4 * i]) - expected) > 1 || pixels[4 * i + 3] != 255)
        {
            return false;
        }
    }
    return glGetError() == GL_NO_ERROR;
}

class ScratchTestEncoder final : public RHIComputeCommandEncoder
{
public:
    bool m_CanAllocate = true;
    bool m_CanTrackCompletion = true;
    std::size_t m_LastBufferBytes = 0;
    RHIExplicitComputeFrame m_Frame{[](RHIExplicitComputeFrame&) { return true; }};

    bool CanPrepareResources() const override { return true; }
    Ref<RHIComputePipeline> CreatePipeline(const RHIComputePipelineSpecification&) override
    {
        ++m_Statistics.Pipelines;
        return CreateRef<RHIComputePipeline>();
    }
    Ref<RHIComputeResource> CreateStorageBuffer(std::size_t bytes, const void*) override
    {
        if (m_CanAllocate == false)
        {
            return nullptr;
        }
        ++m_Statistics.Buffers;
        m_LastBufferBytes = bytes;
        return CreateRef<RHIComputeResource>();
    }
    Ref<RHIComputeResource> CreateStorageImage3D(const RHIComputeExtent&) override { return nullptr; }
    bool Dispatch(const Ref<RHIComputePipeline>&, std::span<const RHIComputeBinding>,
        const RHIComputeExtent&) override { return false; }
    bool Barrier(RHIComputeConsumer) override { return false; }
    Ref<RHIComputeReadback> RequestBufferReadback(const Ref<RHIComputeResource>&, std::size_t, std::size_t) override
    {
        return nullptr;
    }
    Ref<RHIComputeCompletion> TrackCompletion() override
    {
        return m_CanTrackCompletion ? m_Frame.TrackCompletion() : nullptr;
    }
};

bool VerifyResourceManagement()
{
    const auto encoder = CreateRef<ScratchTestEncoder>();
    const auto otherEncoder = CreateRef<ScratchTestEncoder>();
    RHIComputeCapabilities caps;
    caps.MaxStorageBufferBytes = 64;
    GPUComputeResources resources(encoder, caps);
    GPUComputeResources otherResources(otherEncoder, caps);
    RHIComputePipelineSpecification spec;
    const auto pipeline = resources.AcquirePipeline(spec);
    const auto otherPipeline = otherResources.AcquirePipeline(spec);
    auto changed = spec;
    changed.LocalSize = {2, 1, 1};
    if (Check(pipeline != nullptr && otherPipeline != nullptr && pipeline != otherPipeline &&
        resources.AcquirePipeline(spec) == pipeline && resources.AcquirePipeline(changed) != pipeline &&
        encoder->GetStatistics().Pipelines == 2, "Pipeline key and Encoder isolation") == false ||
        Check(resources.QueryScratchBytes(3, 4, 16) == 16 && resources.QueryScratchBytes(2, 4, 3) == 0 &&
        resources.QueryScratchBytes(1, 65) == 0 &&
        resources.QueryScratchBytes(std::numeric_limits<std::size_t>::max(), 2) == 0,
        "Scratch alignment, limits and overflow") == false)
    {
        return false;
    }

    auto first = resources.AcquireScratch(16);
    const auto* pFirst = first.get();
    auto foreign = otherResources.AcquireScratch(16);
    if (Check(first != nullptr && foreign != nullptr && resources.RetireScratch(foreign) == false &&
        resources.RetireScratch(first) && first == nullptr, "retire only the owning pool's lease") == false)
    {
        return false;
    }
    // Fake Encoder は Frame 完了を明示するまで Pending に保ち、GPU 速度に依存せず競合を再現する。
    auto concurrent = resources.AcquireScratch(16);
    if (Check(concurrent != nullptr && concurrent.get() != pFirst, "pending Scratch is not reused") == false)
    {
        return false;
    }
    resources.DiscardScratch(concurrent);
    encoder->m_Frame.Complete(true);
    encoder->m_CanAllocate = false;
    auto failedAllocation = resources.AcquireScratch(20);
    first = resources.AcquireScratch(16);
    if (Check(failedAllocation == nullptr && first.get() == pFirst &&
        resources.RetireScratch(first), "failed growth preserves prior storage") == false)
    {
        return false;
    }
    encoder->m_Frame.Complete(true);
    encoder->m_CanAllocate = true;
    auto grown = resources.AcquireScratch(20);
    if (Check(grown != nullptr && encoder->m_LastBufferBytes == 32 && resources.RetireScratch(grown),
        "Scratch grows within capability limit") == false)
    {
        return false;
    }
    encoder->m_Frame.Complete(false);
    auto afterFailure = resources.AcquireScratch(20);
    encoder->m_CanTrackCompletion = false;
    if (Check(afterFailure != nullptr && encoder->GetStatistics().Buffers == 4 &&
        resources.RetireScratch(afterFailure) == false && afterFailure == nullptr,
        "failed Frame and missing completion discard Scratch") == false)
    {
        return false;
    }
    auto replacement = resources.AcquireScratch(20);
    return Check(replacement != nullptr && encoder->GetStatistics().Buffers == 5, "discarded Scratch is reallocated");
}

bool VerifyCompute()
{
    OpenGLRHIDevice device;
    const auto caps = device.QueryComputeCapabilities();
    auto encoder = device.CreateComputeCommandEncoder();
    if (Check(caps.Supported && encoder != nullptr, "OpenGL 4.3 Compute capabilities") == false)
    {
        return false;
    }
    RHIComputePipelineSpecification spec;
    spec.OpenGLSource = ComputeSource;
    spec.LocalSize = {8, 1, 1};
    spec.Layout = {{0, RHIComputeBindingType::StorageBuffer, RHIComputeAccess::ReadWrite},
        {1, RHIComputeBindingType::StorageImage3D, RHIComputeAccess::Write},
        {2, RHIComputeBindingType::StorageBuffer, RHIComputeAccess::Write}};
    GPUComputeResources resources(encoder, caps);
    const auto pipeline = resources.AcquirePipeline(spec);
    // 端数を含む配列でWorkgroupの切り上げとShader境界チェックも検証します。
    auto values = ComputeSmoke::MakeInput();
    const auto buffer = encoder->CreateStorageBuffer(sizeof(values), values.data());
    const auto image = encoder->CreateStorageImage3D({2, 2, 2});
    const auto scratchBytes = resources.QueryScratchBytes(values.size(), sizeof(values[0]), 16);
    auto scratch = resources.AcquireScratch(scratchBytes);
    auto overlapping = resources.AcquireScratch(scratchBytes);
    if (Check(scratchBytes == 80 && scratch != nullptr && overlapping != nullptr && overlapping != scratch,
        "aligned and separate Scratch leases") == false)
    {
        return false;
    }
    resources.DiscardScratch(overlapping);
    const auto* pFirstScratch = scratch.get();
    GPUComputeResources otherResources(device.CreateComputeCommandEncoder(), caps);
    const auto foreignScratch = otherResources.AcquireScratch(scratchBytes);
    const RHIComputeBinding foreignBindings[] = {{0, buffer}, {1, image}, {2, foreignScratch}};
    if (Check(foreignScratch != nullptr && encoder->Dispatch(pipeline, foreignBindings, {3, 1, 1}) == false,
        "OpenGL rejects Scratch from another Encoder") == false)
    {
        return false;
    }
    Ref<RHIComputeTimestamp> timestamp;
    double cpuRecordUs = 0.0;
    const auto record = [&](RHIComputeCommandEncoder& commands)
    {
        const RHIComputeBinding bindings[] = {{0, buffer}, {1, image}, {2, scratch}};
        const auto start = std::chrono::steady_clock::now();
        const bool isRecorded = commands.Dispatch(pipeline, bindings, {3, 1, 1}) &&
            commands.Barrier(RHIComputeConsumer::Storage) &&
            commands.Dispatch(pipeline, bindings, {3, 1, 1});
        cpuRecordUs = std::chrono::duration<double, std::micro>(std::chrono::steady_clock::now() - start).count();
        return isRecorded;
    };
    if (Check(pipeline != nullptr && buffer != nullptr && image != nullptr, "GL Compute resources") == false ||
        Check([&]()
        {
            const RHIComputeBinding bindings[] = {{0, buffer}, {1, image}, {2, scratch}};
            return encoder->Dispatch(pipeline, bindings, {0, 1, 1}) == false;
        }(), "zero Dispatch rejected") == false ||
        Check(encoder->RequestBufferReadback(buffer, sizeof(values), 1) == nullptr, "out-of-range copy rejected") == false ||
        Check(encoder->MeasureGpuWork(record, timestamp), "Compute dispatch and GPU timestamp") == false ||
        Check(encoder->Barrier(RHIComputeConsumer::TextureSampling), "Compute-to-Graphics barrier") == false ||
        Check(VerifyDraw(image), "3D Compute image sampled by fragment shader") == false ||
        Check(encoder->Barrier(RHIComputeConsumer::BufferReadback), "Compute-to-Readback barrier") == false)
    {
        return false;
    }
    const auto requested = std::chrono::steady_clock::now();
    auto ticket = encoder->RequestBufferReadback(scratch, 0, sizeof(values));
    if (Check(ticket != nullptr && resources.RetireScratch(scratch), "queued Scratch readback and retirement") == false)
    {
        return false;
    }
    std::vector<std::byte> bytes;
    auto state = ticket->Poll(bytes);
    const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(5);
    while (state == RHIComputeReadbackStatus::Pending && std::chrono::steady_clock::now() < deadline)
    {
        if (Check(bytes.empty(), "Pending Readback has no CPU payload") == false)
        {
            return false;
        }
        std::this_thread::sleep_for(std::chrono::milliseconds(1));
        state = ticket->Poll(bytes);
    }
    if (Check(state == RHIComputeReadbackStatus::Ready && bytes.size() == sizeof(values), "Readback completion") == false)
    {
        return false;
    }
    const double readbackTime = std::chrono::duration<double, std::micro>(
        std::chrono::steady_clock::now() - requested).count();
    double nanoseconds = 0.0;
    const auto stats = encoder->GetStatistics();
    auto timestampStatus = timestamp != nullptr ? timestamp->Poll(nanoseconds) : RHIComputeReadbackStatus::Failed;
    const auto timestampDeadline = std::chrono::steady_clock::now() + std::chrono::seconds(5);
    while (timestampStatus == RHIComputeReadbackStatus::Pending &&
        std::chrono::steady_clock::now() < timestampDeadline)
    {
        std::this_thread::sleep_for(std::chrono::milliseconds(1));
        timestampStatus = timestamp->Poll(nanoseconds);
    }
    std::cout << "opengl compute gpuUs=" << nanoseconds / 1000.0 << " cpuRecordUs=" << cpuRecordUs
        << " readbackUs=" << readbackTime
        << " dispatches=" << stats.Dispatches << " bufferBytes=" << stats.BufferBytes
        << " imageBytes=" << stats.ImageBytes << " readbackBytes=" << stats.ReadbackBytes << '\n';
    if (Check(timestampStatus == RHIComputeReadbackStatus::Ready, "OpenGL GPU timestamp available") == false ||
        Check(stats.Dispatches == 2 && stats.Pipelines == 1 && stats.Buffers == 3 && stats.Images == 1 &&
            stats.Readbacks == 1, "OpenGL resource counts") == false)
    {
        return false;
    }
    // Ticket の参照を解放し、テストだけで Fence 完了を確定してから再取得する。
    ticket.reset();
    glFinish();
    scratch = resources.AcquireScratch(scratchBytes);
    if (Check(scratch.get() == pFirstScratch && resources.AcquirePipeline(spec) == pipeline &&
        encoder->GetStatistics().Buffers == stats.Buffers && encoder->GetStatistics().Pipelines == stats.Pipelines,
        "OpenGL Scratch and Pipeline reused without allocations") == false)
    {
        return false;
    }
    ComputeSmoke::ApplyReference(values, 2);
    return Check(std::memcmp(bytes.data(), values.data(), sizeof(values)) == 0, "CPU reference array equality");
}
} // namespace

bool RunOpenGLComputeGPUIntegrationTests()
{
    if (VerifyResourceManagement() == false || Check(glfwInit() == GLFW_TRUE, "GLFW initialization") == false)
    {
        return false;
    }
    glfwWindowHint(GLFW_VISIBLE, GLFW_FALSE);
    glfwWindowHint(GLFW_CONTEXT_VERSION_MAJOR, 4);
    glfwWindowHint(GLFW_CONTEXT_VERSION_MINOR, 3);
    glfwWindowHint(GLFW_OPENGL_PROFILE, GLFW_OPENGL_CORE_PROFILE);
    GLFWwindow* window = glfwCreateWindow(64, 64, "Raven OpenGL Compute Smoke Test", nullptr, nullptr);
    bool passed = false;
    if (Check(window != nullptr, "OpenGL 4.3 Core Context") == true)
    {
        glfwMakeContextCurrent(window);
        const bool loaded = gladLoadGLLoader(reinterpret_cast<GLADloadproc>(glfwGetProcAddress)) != 0;
        if (Check(loaded, "GLAD initialization") == true)
        {
            std::cout << "OpenGL " << glGetString(GL_VERSION) << " / " << glGetString(GL_RENDERER) << '\n';
            // Compute Encoderと全ResourceをContext破棄前に解放します。
            passed = VerifyCompute();
        }
        glfwDestroyWindow(window);
    }
    glfwTerminate();
    if (passed == true)
    {
        std::cout << "[PASS] OpenGL Compute array / Readback / 3D Graphics sampling\n";
    }
    return passed;
}
