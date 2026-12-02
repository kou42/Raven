#include "Raven/Physics/Fluid/Debug/RunGPUGridFluidDemo.h"
#include "Raven/Physics/Fluid/GPUGridFluid.h"
#include "Raven/Physics/Fluid/GPUSPH.h"
#include "Raven/Physics/Fluid/GPUSPHFallback.h"
#include "Raven/Physics/Fluid/SPHExecution.h"
#include "Raven/Physics/Fluid/SceneFluidSimulation.h"
#include "Raven/Physics/Fluid/SPHSolver.h"
#include "Raven/Physics/Coupling/GridThermalCoupling.h"
#include "Raven/Scene/Scene.h"
#include "Raven/Physics/PhysicsSimulationWorld.h"
#include "Raven/Platform/OpenGL/RHI/OpenGLCompute.h"
#include "Raven/Platform/OpenGL/RHI/OpenGLRHIDevice.h"
#include "Raven/Renderer/Compute/GPUParallelReduction.h"

#include <glad/glad.h>
#include <GLFW/glfw3.h>

#include <algorithm>
#include <bit>
#include <chrono>
#include <cmath>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <iostream>
#include <iterator>
#include <limits>
#include <random>
#include <thread>
#include <type_traits>

namespace Raven::ph
{
namespace
{
using math::Vec3;
constexpr float FixedStep = 1.0f / 60.0f;
constexpr float SphereRadius = 0.50f;
constexpr float ParticleRadius = 0.02f;
const DenseSDFGrid DemoGrid{{-2.05f, -2.05f, -0.25f}, {0.10f, 0.10f, 0.10f}, {41, 41, 5}};

bool Check(bool success, const char* description)
{
    if (success == false)
    {
        std::cerr << "[FAIL] GPU Grid Fluid: " << description << '\n';
    }
    return success;
}

bool IsPassProfilingEnabled(const char* pVariable)
{
#if defined(_MSC_VER)
    char* pValue = nullptr;
    std::size_t length = 0u;
    const bool isEnabled = _dupenv_s(&pValue, &length, pVariable) == 0
        && pValue != nullptr && std::strcmp(pValue, "1") == 0;
    std::free(pValue);
    return isEnabled;
#else
    const char* pValue = std::getenv(pVariable);
    return pValue != nullptr && std::strcmp(pValue, "1") == 0;
#endif
}

bool IsFluidBenchmarkEnabled()
{
    return IsPassProfilingEnabled("RAVEN_GPU_FLUID_BENCHMARK");
}

std::uint64_t SPHInitialParticleHash(std::span<const FluidParticle> particles);

void ReportSPHBenchmarkCase(const char* pMode, const char* pScenario, std::span<const FluidParticle> particles,
    const SPHSettings& settings, float dt, std::size_t count)
{
    if (IsFluidBenchmarkEnabled() == false)
    {
        return;
    }
    std::cout << "fluid_benchmark_case mode=" << pMode << ", scenario=" << pScenario
        << ", particles=" << particles.size() << ", initial_hash=" << SPHInitialParticleHash(particles)
        << ", dt=" << dt << ", iterations=" << count << ", h=" << settings.SmoothingRadius
        << ", rest_density=" << settings.RestDensity << ", pressure_stiffness=" << settings.PressureStiffness
        << ", viscosity=" << settings.Viscosity << ", gravity=" << settings.Gravity.x << '/'
        << settings.Gravity.y << '/' << settings.Gravity.z << ", cfl=" << settings.CFLFactor
        << ", acceleration_cfl=" << settings.AccelerationTimeStepFactor << ", sound_scale=" << settings.SpeedOfSoundScale
        << ", min_dt=" << settings.MinimumTimeStep << ", max_substeps=" << settings.MaximumSubsteps
        << ", boundary=" << settings.BoundaryEnabled << ", radius=" << settings.BoundaryParticleRadius
        << ", restitution=" << settings.BoundaryRestitution << ", box_min=" << settings.BoundaryMinimum.x
        << '/' << settings.BoundaryMinimum.y << '/' << settings.BoundaryMinimum.z
        << ", box_max=" << settings.BoundaryMaximum.x << '/' << settings.BoundaryMaximum.y
        << '/' << settings.BoundaryMaximum.z << '\n';
}

class DemoCpuProfile
{
public:
    enum class Phase { ReadbackWait, Draw, DrawQueryWait, Finish, Swap, Count };

    DemoCpuProfile(RHIComputeCommandEncoder& encoder, const char* pScenario)
        : m_Encoder(encoder), m_pScenario(pScenario),
          m_IsEnabled(IsPassProfilingEnabled("RAVEN_GPU_FLUID_CPU_PROFILE"))
    {
        m_Encoder.SetCpuTimingEnabled(m_IsEnabled);
        if (IsFluidBenchmarkEnabled())
        {
            // GL_VERSIONは実際にこのContextを提供したドライバーの情報を含みます。
            std::cout << "fluid_benchmark_context backend=OpenGL, gpu=" << glGetString(GL_RENDERER)
                << ", driver=" << glGetString(GL_VERSION) << ", vendor=" << glGetString(GL_VENDOR) << '\n';
        }
    }

    ~DemoCpuProfile()
    {
        if (m_IsEnabled == false)
        {
            return;
        }
        const auto timings = m_Encoder.GetCpuTimings();
        Report("dispatch", timings.Dispatch);
        Report("barrier", timings.Barrier);
        Report("gl_flush", timings.Flush);
        Report("readback_request", timings.ReadbackRequest);
        constexpr std::array names{"readback_wait", "draw", "draw_query_wait", "gl_finish", "swap_buffers"};
        static_assert(names.size() == static_cast<std::size_t>(Phase::Count));
        for (std::size_t index = 0u; index < names.size(); ++index)
        {
            Report(names[index], m_Samples[index]);
        }
        m_Encoder.SetCpuTimingEnabled(false);
    }

    using CaseSnapshot = std::array<RHIComputeCpuTimings::Sample, 6>;

    CaseSnapshot CaptureCase() const
    {
        const auto timings = m_Encoder.GetCpuTimings();
        return {timings.Dispatch, timings.Barrier, timings.Flush, timings.ReadbackRequest,
            m_Samples[static_cast<std::size_t>(Phase::ReadbackWait)],
            m_Samples[static_cast<std::size_t>(Phase::Finish)]};
    }

    void ReportCase(const char* pMode, const char* pScenario, const CaseSnapshot& before) const
    {
        constexpr std::array names{"dispatch", "barrier", "gl_flush", "readback_request", "readback_wait", "gl_finish"};
        const auto after = CaptureCase();
        for (std::size_t index = 0u; index < after.size(); ++index)
        {
            std::cout << "fluid_benchmark_cpu_case mode=" << pMode << ", scenario=" << pScenario
                << ", phase=" << names[index] << ", calls=" << after[index].Calls - before[index].Calls
                << ", cpu_ms=" << (after[index].Nanoseconds - before[index].Nanoseconds) / 1.0e6 << '\n';
        }
    }

    template<typename TWork>
    auto Measure(Phase phase, TWork work)
    {
        if (m_IsEnabled == false)
        {
            return work();
        }
        auto& sample = m_Samples[static_cast<std::size_t>(phase)];
        const auto start = std::chrono::steady_clock::now();
        if constexpr (std::is_void_v<decltype(work())>)
        {
            work();
            Record(sample, start);
        }
        else
        {
            auto result = work();
            Record(sample, start);
            return result;
        }
    }

private:
    static void Record(RHIComputeCpuTimings::Sample& sample, std::chrono::steady_clock::time_point start)
    {
        ++sample.Calls;
        sample.Nanoseconds += std::chrono::duration<double, std::nano>(std::chrono::steady_clock::now() - start).count();
    }

    void Report(const char* pPhase, const RHIComputeCpuTimings::Sample& sample) const
    {
        std::cout << "fluid_cpu_profile scenario=" << m_pScenario << ", phase=" << pPhase
            << ", calls=" << sample.Calls << ", cpu_ms=" << sample.Nanoseconds / 1.0e6 << '\n';
    }

    RHIComputeCommandEncoder& m_Encoder;
    const char* m_pScenario;
    bool m_IsEnabled;
    std::array<RHIComputeCpuTimings::Sample, static_cast<std::size_t>(Phase::Count)> m_Samples{};
};

bool ReportGridFluidTimestamps(const GPUGridFluid::StepTimestamps& timestamps, const char* pScenario)
{
    constexpr std::array names{"grid_update", "particle_update"};
    const std::array queries{&timestamps.m_GridUpdate, &timestamps.m_ParticleUpdate};
    std::array<double, names.size()> nanoseconds{};
    std::array<RHIComputeReadbackStatus, names.size()> statuses{};
    for (std::size_t index = 0; index < names.size(); ++index)
    {
        const auto& query = *queries[index];
        statuses[index] = query != nullptr ? query->Poll(nanoseconds[index]) : RHIComputeReadbackStatus::Failed;
        if (statuses[index] == RHIComputeReadbackStatus::Pending)
        {
            return false;
        }
    }
    for (std::size_t index = 0; index < names.size(); ++index)
    {
        std::cout << "grid_fluid_pass_profile scenario=" << pScenario << ", generation=" << timestamps.m_Generation
            << ", pass=" << names[index] << ", gpu_ms=";
        if (statuses[index] == RHIComputeReadbackStatus::Ready)
        {
            std::cout << nanoseconds[index] / 1.0e6;
        }
        else
        {
            std::cout << "unavailable";
        }
        std::cout << '\n';
    }
    return true;
}

bool ReportSPHPassTimestamps(const GPUSPH::PassTimestamps& timestamps, const char* mode, const char* scenario)
{
    constexpr std::array names{"clear", "build", "density", "force", "integrate",
        "cfl_begin", "cfl_reduce", "cfl_choose", "scan_cells", "scan_blocks", "scatter"};
    static_assert(names.size() == static_cast<std::size_t>(GPUSPH::Pass::Count));
    std::array<double, names.size()> totals{};
    std::array<std::size_t, names.size()> readyCounts{};
    for (std::size_t index = 0u; index < names.size(); ++index)
    {
        for (const auto& query : timestamps.m_Queries[index])
        {
            if (query == nullptr)
            {
                continue;
            }
            double nanoseconds = 0.0;
            const auto status = query->Poll(nanoseconds);
            if (status == RHIComputeReadbackStatus::Pending)
            {
                return false;
            }
            if (status == RHIComputeReadbackStatus::Ready)
            {
                totals[index] += nanoseconds;
                ++readyCounts[index];
            }
        }
    }
    for (std::size_t index = 0u; index < names.size(); ++index)
    {
        const auto dispatches = timestamps.m_Queries[index].size();
        if (dispatches == 0u)
        {
            continue;
        }
        std::cout << "sph_pass_profile mode=" << mode << ", scenario=" << scenario << ", pass=" << names[index]
            << ", dispatches=" << dispatches << ", valid_timestamps=" << readyCounts[index];
        if (readyCounts[index] == dispatches)
        {
            std::cout << ", gpu_ms=" << totals[index] / 1.0e6;
        }
        else
        {
            std::cout << ", gpu_ms=unavailable";
        }
        std::cout << '\n';
    }
    return true;
}

class Simulation
{
public:
    bool Init(const Ref<RHIComputeCommandEncoder>& encoder, const DenseSDFSource& boundary,
        const GPUGridFluidSettings& settings, std::span<const Vec3> seeds)
    {
        RHIComputePipelineSpecification sdf, grid, particles;
        return PrepareGridFluidShaders(sdf, grid, particles) && Boundary.Prepare(*encoder, sdf, boundary, DemoGrid) &&
            Boundary.RecordTexture(*encoder) && Solver.Prepare(encoder, grid, particles, Boundary, settings, seeds) &&
            World.RegisterSimulationParticipant(Solver) && World.GetCouplingBindingCount() == 0;
    }

    DenseSDFGenerator Boundary;
    GPUGridFluid Solver;
    // Worldの登録は非所有です。公開側を先に破棄し、Solverの寿命を保証します。
    FluidWorld World;
};

GLuint Compile(GLenum stage, const char* source)
{
    const GLuint shader = glCreateShader(stage);
    glShaderSource(shader, 1, &source, nullptr);
    glCompileShader(shader);
    GLint success = GL_FALSE;
    glGetShaderiv(shader, GL_COMPILE_STATUS, &success);
    if (success == GL_FALSE)
    {
        char log[1024]{};
        glGetShaderInfoLog(shader, sizeof(log), nullptr, log);
        std::cerr << log << '\n';
        glDeleteShader(shader);
        return 0;
    }
    return shader;
}

GLuint MakeProgram(const char* vertex, const char* fragment)
{
    const GLuint vs = Compile(GL_VERTEX_SHADER, vertex);
    const GLuint fs = Compile(GL_FRAGMENT_SHADER, fragment);
    GLuint program = 0;
    if (vs != 0 && fs != 0)
    {
        program = glCreateProgram();
        glAttachShader(program, vs);
        glAttachShader(program, fs);
        glLinkProgram(program);
        GLint linked = GL_FALSE;
        glGetProgramiv(program, GL_LINK_STATUS, &linked);
        if (linked == GL_FALSE)
        {
            glDeleteProgram(program);
            program = 0;
        }
    }
    if (vs != 0) { glDeleteShader(vs); }
    if (fs != 0) { glDeleteShader(fs); }
    return program;
}

class DemoRenderer
{
public:
    ~DemoRenderer()
    {
        glDeleteProgram(m_Field);
        glDeleteProgram(m_Particles);
        glDeleteVertexArrays(1, &m_VAO);
    }

    bool Init()
    {
        m_Field = MakeProgram(R"(#version 430 core
out vec2 uv;
void main()
{
    const vec2 points[3] = vec2[3](vec2(-1,-1), vec2(3,-1), vec2(-1,3));
    vec2 p = points[gl_VertexID];
    uv = (p + 1.0) * 0.5;
    gl_Position = vec4(p, 0, 1);
}
)", R"(#version 430 core
layout(binding=0) uniform sampler3D field;
in vec2 uv;
out vec4 color;
void main()
{
    float d = texture(field, vec3(uv, 0.5)).r;
    vec3 outside = vec3(0.04, 0.07, 0.12);
    vec3 inside = vec3(0.08, 0.31, 0.39);
    color = vec4(abs(d) < 0.042 ? vec3(0.93, 0.72, 0.28) : (d < 0.0 ? inside : outside), 1);
}
)");
        m_Particles = MakeProgram(R"(#version 430 core
layout(std430, binding=0) readonly buffer Particles { vec4 values[]; };
out float contacts;
void main()
{
    vec4 particle = values[gl_VertexID * 2];
    gl_Position = vec4(particle.xy / 2.05, 0, 1);
    gl_PointSize = 6.0;
    contacts = particle.w;
}
)", R"(#version 430 core
in float contacts;
out vec4 color;
void main()
{
    if (length(gl_PointCoord - 0.5) > 0.5) discard;
    color = vec4(contacts > 0 ? vec3(1, 0.63, 0.27) : vec3(0.31, 0.86, 0.99), 1);
}
)");
        glGenVertexArrays(1, &m_VAO);
        return m_Field != 0 && m_Particles != 0 && m_VAO != 0;
    }

    bool Draw(GLFWwindow& window, const Simulation& simulation, int count) const
    {
        int width = 0;
        int height = 0;
        glfwGetFramebufferSize(&window, &width, &height);
        if (width == 0 || height == 0)
        {
            return true;
        }
        glViewport(0, 0, width, height);
        glBindVertexArray(m_VAO);
        glUseProgram(m_Field);
        glActiveTexture(GL_TEXTURE0);
        glBindTexture(GL_TEXTURE_3D, GetOpenGLComputeTextureID(simulation.Boundary.GetTexture()));
        glDrawArrays(GL_TRIANGLES, 0, 3);
        glUseProgram(m_Particles);
        glBindBufferBase(GL_SHADER_STORAGE_BUFFER, 0, GetOpenGLComputeBufferID(simulation.Solver.GetParticleBuffer()));
        glEnable(GL_PROGRAM_POINT_SIZE);
        glDrawArrays(GL_POINTS, 0, count);
        glBindBufferBase(GL_SHADER_STORAGE_BUFFER, 0, 0);
        glUseProgram(0);
        return glGetError() == GL_NO_ERROR;
    }

private:
    GLuint m_Field = 0;
    GLuint m_Particles = 0;
    GLuint m_VAO = 0;
};

class SPHPointRenderer
{
public:
    ~SPHPointRenderer()
    {
        glDeleteProgram(m_Program);
        glDeleteVertexArrays(1, &m_VertexArray);
    }

    bool Init()
    {
        m_Program = MakeProgram(R"(#version 430 core
layout(std430, binding=0) readonly buffer Particles { vec4 values[]; };
uniform vec2 projection;
out float speed;
void main()
{
    uint index = uint(gl_VertexID) * 2u;
    vec3 position = values[index].xyz;
    speed = length(values[index + 1u].xyz);
    gl_Position = vec4(position.xy * projection, position.z * 0.4, 1);
    gl_PointSize = 8.0;
}
)", R"(#version 430 core
in float speed;
out vec4 color;
void main()
{
    float radial = length(gl_PointCoord - vec2(0.5)) * 2.0;
    if (radial > 1.0) discard;
    vec3 water = mix(vec3(0.13, 0.54, 0.85), vec3(0.42, 0.93, 1.0), min(speed * 0.2, 1.0));
    color = vec4(water * (1.0 - 0.38 * radial), 1);
}
)");
        if (m_Program == 0u)
        {
            return false;
        }
        m_ProjectionLocation = glGetUniformLocation(m_Program, "projection");
        glGenVertexArrays(1, &m_VertexArray);
        return m_VertexArray != 0u && m_ProjectionLocation >= 0;
    }

    bool Draw(const GPUSPH& solver, int width, int height) const
    {
        return Draw(solver.GetParticleBuffer(), solver.GetParticleCount(), width, height);
    }

    bool Draw(const Ref<RHIComputeResource>& buffer, uint32_t particleCount, int width, int height) const
    {
        if (width <= 0 || height <= 0 || particleCount == 0u)
        {
            return true;
        }
        const GLuint id = GetOpenGLComputeBufferID(buffer);
        if (id == 0u)
        {
            return false;
        }

        const float side = static_cast<float>(std::min(width, height)) * 0.9f;
        glViewport(0, 0, width, height);
        glClearColor(0.025f, 0.038f, 0.065f, 1.0f);
        glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
        glEnable(GL_DEPTH_TEST);
        glBindVertexArray(m_VertexArray);
        glUseProgram(m_Program);
        glUniform2f(m_ProjectionLocation, side / width, side / height);
        glBindBufferBase(GL_SHADER_STORAGE_BUFFER, 0, id);
        glEnable(GL_PROGRAM_POINT_SIZE);
        glDrawArrays(GL_POINTS, 0, static_cast<GLsizei>(particleCount));
        glBindBufferBase(GL_SHADER_STORAGE_BUFFER, 0, 0);
        glUseProgram(0);
        glBindVertexArray(0);
        glDisable(GL_PROGRAM_POINT_SIZE);
        glDisable(GL_DEPTH_TEST);
        return glGetError() == GL_NO_ERROR;
    }

private:
    GLuint m_Program = 0u;
    GLuint m_VertexArray = 0u;
    GLint m_ProjectionLocation = -1;
};

bool VerifySPHResidentRender(GLFWwindow& window, RHIComputeCommandEncoder& encoder,
    GPUSPH& solver, const SPHPointRenderer& renderer, DemoCpuProfile& profile)
{
    int width = 0;
    int height = 0;
    glfwGetFramebufferSize(&window, &width, &height);
    if (width < 64 || height < 64)
    {
        return false;
    }
    const auto before = encoder.GetStatistics();
    const auto particleBuffer = solver.GetParticleBuffer();
    GLuint query = 0u;
    glGenQueries(1, &query);
    if (query == 0u)
    {
        return false;
    }

    const auto verifyRegion = [&](int x, int regionWidth, bool expectsSamples)
    {
        glEnable(GL_SCISSOR_TEST);
        glScissor(x, 0, regionWidth, height);
        glBeginQuery(GL_ANY_SAMPLES_PASSED, query);
        const bool drawn = profile.Measure(DemoCpuProfile::Phase::Draw, [&] { return renderer.Draw(solver, width, height); });
        glEndQuery(GL_ANY_SAMPLES_PASSED);
        glDisable(GL_SCISSOR_TEST);
        GLuint samples = 0u;
        // 検証では描画クエリの真偽だけを取得し、画像・粒子バッファをCPUへコピーしません。
        profile.Measure(DemoCpuProfile::Phase::DrawQueryWait, [&] { glGetQueryObjectuiv(query, GL_QUERY_RESULT, &samples); });
        return drawn && glGetError() == GL_NO_ERROR && (samples != 0u) == expectsSamples;
    };

    const int regionWidth = width / 3;
    const int right = width - regionWidth;
    // 中央の静止粒子で、別インデックスでもSSBOのストライドが正しいことを確認します。
    bool valid = verifyRegion(0, regionWidth, true) && verifyRegion(regionWidth, regionWidth, true)
        && verifyRegion(right, regionWidth, false);
    constexpr uint32_t frameCount = 12u;
    for (uint32_t frame = 0u; valid && frame < frameCount; ++frame)
    {
        // 前回の頂点シェーダーによるSSBO参照と、今回のCompute書き込みも同じContextで順序付けます。
        valid = encoder.Barrier(RHIComputeConsumer::Storage) && solver.DispatchFixedStep()
            && profile.Measure(DemoCpuProfile::Phase::Draw, [&] { return renderer.Draw(solver, width, height); });
    }
    valid = valid && verifyRegion(0, regionWidth, false) && verifyRegion(regionWidth, regionWidth, true)
        && verifyRegion(right, regionWidth, true);
    glDeleteQueries(1, &query);
    const auto after = encoder.GetStatistics();
    valid = valid && solver.GetParticleBuffer() == particleBuffer
        && after.Dispatches == before.Dispatches + 5u * frameCount
        && after.Buffers == before.Buffers && after.Readbacks == before.Readbacks
        && after.ReadbackBytes == before.ReadbackBytes;
    if (valid == true)
    {
        std::cout << "OpenGL: " << glGetString(GL_RENDERER) << '\n'
            << "SPH render frames=" << frameCount << ", particles=" << solver.GetParticleCount() << ", dispatches=" << after.Dispatches - before.Dispatches
            << ", particle_readbacks=0, reallocations=0, region_transition=left_to_right\n";
    }
    return valid;
}

bool RunSPHResidentRender(GLFWwindow& window, bool verify)
{
    OpenGLRHIDevice device;
    const auto encoder = device.CreateComputeCommandEncoder();
    const auto capabilities = device.QueryComputeCapabilities();
    if (encoder == nullptr)
    {
        return false;
    }
    DemoCpuProfile profile(*encoder, verify ? "sph_render_test" : "sph_render_demo");
    GPUSPH solver;
    SPHPointRenderer renderer;
    SPHSettings settings;
    settings.StableTimeStepEnabled = false;
    settings.BoundaryEnabled = true;
    settings.BoundaryRestitution = 0.4f;

    const float dt = verify ? 0.025f : 1.0f / 240.0f;
    std::vector<FluidParticle> particles;
    if (verify == true)
    {
        settings.Gravity = {};
        particles.resize(2u);
        particles[0].Position.x = -0.65f;
        particles[0].Velocity.x = 4.5f;
        particles[1].Position.y = 0.6f;
    }
    else
    {
        constexpr float spacing = 0.055f;
        for (int z = 0; z < 4; ++z)
        for (int y = 0; y < 15; ++y)
        for (int x = 0; x < 15; ++x)
        {
            FluidParticle particle;
            particle.Position = {-0.55f + x * spacing, -0.10f + y * spacing, -0.09f + z * spacing};
            particle.Mass = settings.RestDensity * spacing * spacing * spacing;
            particles.push_back(particle);
        }
    }
    if (Check(solver.PrepareFixedStep(encoder, capabilities, particles, settings, dt, ReadFluidShader("GPUSPH.comp"))
        == GPUSPH::PrepareResult::Ready && renderer.Init(), "SPH resident render setup") == false)
    {
        return false;
    }

    if (verify == true)
    {
        return Check(VerifySPHResidentRender(window, *encoder, solver, renderer, profile), "SPH resident render verification");
    }

    glfwSwapInterval(1);
    double previous = glfwGetTime();
    double accumulator = 0.0;
    const bool isProfilingEnabled = IsPassProfilingEnabled("RAVEN_GPU_SPH_PROFILE");
    bool hasCapturedProfile = false;
    bool hasPendingProfile = false;
    GPUSPH::PassTimestamps passTimestamps;
    while (glfwWindowShouldClose(&window) == GLFW_FALSE)
    {
        glfwPollEvents();
        if (glfwGetKey(&window, GLFW_KEY_ESCAPE) == GLFW_PRESS)
        {
            break;
        }
        const double now = glfwGetTime();
        // 計測したステップの次のフレーム以降に確認し、描画ループではGPU完了を待ちません。
        if (hasPendingProfile && ReportSPHPassTimestamps(passTimestamps, "fixed", "resident_render"))
        {
            passTimestamps = {};
            hasPendingProfile = false;
        }
        accumulator += std::min(now - previous, 1.0 / 30.0);
        previous = now;
        if (accumulator >= dt && encoder->Barrier(RHIComputeConsumer::Storage) == false)
        {
            return false;
        }
        while (accumulator >= dt)
        {
            if (isProfilingEnabled && hasCapturedProfile == false)
            {
                if (solver.DispatchFixedStep(passTimestamps) == false)
                {
                    return false;
                }
                hasCapturedProfile = true;
                hasPendingProfile = true;
            }
            else if (solver.DispatchFixedStep() == false)
            {
                return false;
            }
            accumulator -= dt;
        }

        int width = 0;
        int height = 0;
        glfwGetFramebufferSize(&window, &width, &height);
        if (profile.Measure(DemoCpuProfile::Phase::Draw, [&] { return renderer.Draw(solver, width, height); }) == false)
        {
            return false;
        }
        profile.Measure(DemoCpuProfile::Phase::Swap, [&] { glfwSwapBuffers(&window); });
    }
    return true;
}

bool ReadBuffer(const Ref<RHIComputeReadback>& ticket, std::vector<std::byte>& bytes, DemoCpuProfile& profile)
{
    if (ticket == nullptr)
    {
        return false;
    }
    // 呼び出し元が結果を得るまでの経過時間で、Poll内のCPUコピーと既存のsleepを含みます。
    return profile.Measure(DemoCpuProfile::Phase::ReadbackWait, [&]
    {
        const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(5);
        auto status = ticket->Poll(bytes);
        while (status == RHIComputeReadbackStatus::Pending && std::chrono::steady_clock::now() < deadline)
        {
            std::this_thread::sleep_for(std::chrono::milliseconds(1));
            status = ticket->Poll(bytes);
        }
        return status == RHIComputeReadbackStatus::Ready;
    });
}

bool ReadParticles(Simulation& simulation, std::vector<GPUGridFluidParticle>& result, DemoCpuProfile& profile)
{
    if (simulation.Solver.GetReadbackCount() != 0)
    {
        return false;
    }
    const auto ticket = simulation.Solver.RequestParticleReadback();
    std::vector<std::byte> bytes;
    if (ReadBuffer(ticket, bytes, profile) == false || bytes.size() % sizeof(GPUGridFluidParticle) != 0)
    {
        return false;
    }
    result.resize(bytes.size() / sizeof(GPUGridFluidParticle));
    std::memcpy(result.data(), bytes.data(), bytes.size());
    return simulation.Solver.GetReadbackCount() == 1;
}

std::optional<DenseSDFSource> MakeThinWall()
{
    const Vec3 vertices[] = {{-.03f,-.7f,-.15f}, {.03f,-.7f,-.15f}, {.03f,.7f,-.15f}, {-.03f,.7f,-.15f},
        {-.03f,-.7f,.15f}, {.03f,-.7f,.15f}, {.03f,.7f,.15f}, {-.03f,.7f,.15f}};
    const DenseSDFSource::Triangle indices[] = {{0,2,1}, {0,3,2}, {4,5,6}, {4,6,7},
        {0,1,5}, {0,5,4}, {1,2,6}, {1,6,5}, {2,3,7}, {2,7,6}, {3,0,4}, {3,4,7}};
    return DenseSDFSource::CreateMesh(vertices, indices, DenseSDFSource::Mode::ClosedMesh);
}

bool VerifyThinWall(const Ref<RHIComputeCommandEncoder>& encoder, DemoCpuProfile& profile)
{
    const auto wall = MakeThinWall();
    Simulation simulation;
    const Vec3 seeds[] = {{-0.70f, 0, 0}};
    GPUGridFluidSettings settings;
    settings.InitialVelocity = {1000, 0, 0};
    settings.ParticleRadius = 0.015f;
    if (wall.has_value() == false || simulation.Init(encoder, *wall, settings, seeds) == false)
    {
        return false;
    }
    simulation.World.StepSimulation(FixedStep);
    std::vector<GPUGridFluidParticle> particles;
    if (ReadParticles(simulation, particles, profile) == false || particles.size() != 1)
    {
        return false;
    }
    const auto& particle = particles.front();
    std::cout << "thinWall=0.06m, limited=0.80m, x=" << particle.PositionAndContacts[0]
        << ", contacts=" << particle.PositionAndContacts[3] << ", flags=" << particle.VelocityAndFlags[3] << '\n';
    return particle.PositionAndContacts[0] < -0.03f && particle.PositionAndContacts[3] == 1 &&
        particle.VelocityAndFlags[3] == 2 && std::abs(particle.VelocityAndFlags[0]) < 1.0e-4f;
}

bool VerifyUndefinedNormal(const Ref<RHIComputeCommandEncoder>& encoder, const DenseSDFSource& sphere,
    DemoCpuProfile& profile)
{
    Simulation simulation;
    const Vec3 seeds[] = {{0, 0, 0}};
    GPUGridFluidSettings settings;
    if (simulation.Init(encoder, sphere, settings, seeds) == false)
    {
        return false;
    }
    simulation.World.StepSimulation(FixedStep);
    std::vector<GPUGridFluidParticle> particles;
    return ReadParticles(simulation, particles, profile) && particles.size() == 1 &&
        particles[0].PositionAndContacts == std::array{0.0f, 0.0f, 0.0f, 0.0f} &&
        particles[0].VelocityAndFlags[3] == 1.0f;
}

bool Verify(GLFWwindow& window, const Ref<RHIComputeCommandEncoder>& encoder, const DemoRenderer& renderer,
    const DenseSDFSource& sphere, const GPUGridFluidSettings& settings, std::span<const Vec3> seeds, DemoCpuProfile& profile)
{
    constexpr std::uint64_t steps = 90;
    constexpr std::uint64_t sampleGeneration = steps / 2;
    const bool isProfilingEnabled = IsPassProfilingEnabled("RAVEN_GPU_GRID_FLUID_PROFILE");
    const bool shouldReportCounters = IsPassProfilingEnabled("RAVEN_GPU_FLUID_COUNTERS");
    std::optional<GPUGridFluid::StepTimestamps> timestamps;
    std::vector<GPUGridFluidParticle> first;
    for (int replay = 0; replay < 2; ++replay)
    {
        Simulation simulation;
        if (Check(simulation.Init(encoder, sphere, settings, seeds), "initialize fixed-step simulation") == false)
        {
            return false;
        }
        const auto before = encoder->GetStatistics();
        simulation.World.StepSimulation(FixedStep * 2.0f);
        if (simulation.Solver.GetStepGeneration() != 0)
        {
            return false;
        }
        for (std::uint64_t index = 0; index < steps; ++index)
        {
            if (isProfilingEnabled && index + 1 == sampleGeneration)
            {
                const bool shouldProfile = replay == 1;
                if (shouldProfile)
                {
                    simulation.Solver.ProfileNextStep();
                }
                const auto start = std::chrono::steady_clock::now();
                simulation.World.StepSimulation(FixedStep);
                const double cpuMs = std::chrono::duration<double, std::milli>(
                    std::chrono::steady_clock::now() - start).count();
                std::cout << "grid_fluid_profile_comparison generation=" << sampleGeneration
                    << ", profiling=" << shouldProfile << ", cpu_step_ms=" << cpuMs << '\n';
            }
            else
            {
                simulation.World.StepSimulation(FixedStep);
            }
        }
        std::vector<GPUGridFluidParticle> result;
        if (Check(simulation.Solver.GetStepGeneration() == steps &&
            profile.Measure(DemoCpuProfile::Phase::Draw, [&]
            {
                return renderer.Draw(window, simulation, static_cast<int>(seeds.size()));
            }) &&
            ReadParticles(simulation, result, profile) && result.size() == seeds.size(), "draw and checkpoint GPU particles") == false)
        {
            return false;
        }
        float maxPenetration = 0.0f;
        std::uint32_t contacts = 0;
        for (const auto& particle : result)
        {
            const auto& p = particle.PositionAndContacts;
            const float distance = sphere.Evaluate({p[0], p[1], p[2]});
            if (std::isfinite(distance) == false || particle.VelocityAndFlags[3] != 0.0f)
            {
                return false;
            }
            maxPenetration = std::max(maxPenetration, ParticleRadius - distance);
            contacts += static_cast<std::uint32_t>(p[3]);
        }
        std::cout << "generation=" << simulation.Solver.GetStepGeneration() << ", readbacks="
            << simulation.Solver.GetReadbackCount() << ", contacts=" << contacts
            << ", maxAnalyticPenetration=" << maxPenetration << "m\n";
        if (shouldReportCounters)
        {
            const auto after = encoder->GetStatistics();
            std::cout << "fluid_counters solver=grid, replay=" << replay
                << ", particles=" << simulation.Solver.GetParticleCount()
                << ", substeps=" << simulation.Solver.GetStepGeneration()
                << ", dispatches=" << after.Dispatches - before.Dispatches
                << ", initial_upload_bytes=" << simulation.Solver.GetInitialUploadBytes()
                << ", readback_bytes=" << after.ReadbackBytes - before.ReadbackBytes << '\n';
        }
        if (Check(contacts > 0 && maxPenetration <= 0.012f, "sphere collision tolerance") == false)
        {
            return false;
        }
        if (replay == 0)
        {
            first = std::move(result);
        }
        else if (Check(std::memcmp(first.data(), result.data(), result.size() * sizeof(GPUGridFluidParticle)) == 0,
            "bitwise fixed-step replay on the same GPU") == false)
        {
            return false;
        }
        if (isProfilingEnabled && replay == 1)
        {
            timestamps = simulation.Solver.TakeStepTimestamps();
            if (Check(timestamps.has_value() && timestamps->m_Generation == sampleGeneration,
                "Grid Fluid timestamp generation") == false)
            {
                return false;
            }
        }
    }
    if (Check(VerifyThinWall(encoder, profile), "bounded high-speed sweep against thin SDF wall") == false ||
        Check(VerifyUndefinedNormal(encoder, sphere, profile), "undefined normal reporting and stable position") == false)
    {
        return false;
    }
    if (timestamps.has_value())
    {
        // 粒子Readback完了とTimestamp公開は別です。終了するCLI検証だけで期限付き再照会を行います。
        const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(1);
        while (ReportGridFluidTimestamps(*timestamps, "verification") == false)
        {
            if (std::chrono::steady_clock::now() >= deadline)
            {
                return Check(false, "Grid Fluid timestamp polling timed out");
            }
            std::this_thread::sleep_for(std::chrono::milliseconds(1));
        }
    }
    return true;
}

bool VerifyThermalVelocity(const Ref<RHIComputeCommandEncoder>& encoder, const DenseSDFSource& sphere,
    std::span<const Vec3> seeds, DemoCpuProfile& profile)
{
    RHIComputePipelineSpecification sdf, grid, particles;
    DenseSDFGenerator boundary;
    auto fluid = std::make_shared<GPUGridFluid>();
    GPUGridFluidSettings settings;
    settings.InitialVelocity = { 1.2f, 0.0f, 0.0f };
    if (PrepareGridFluidShaders(sdf, grid, particles) == false || boundary.Prepare(*encoder, sdf, sphere, DemoGrid) == false ||
        boundary.RecordTexture(*encoder) == false || fluid->Prepare(encoder, grid, particles, boundary, settings, seeds) == false)
    {
        return false;
    }

    const std::size_t hotCell = 5 + DemoGrid.Size[0] * (20 + DemoGrid.Size[1] * 2);
    std::vector<double> initial(DemoGrid.GetVoxelCount());
    initial[hotCell] = 100.0;
    auto temperature = GridTemperatureField::Create(DemoGrid, 1000.0, 0.0, initial);
    if (temperature.has_value() == false)
    {
        return false;
    }
    auto thermal = std::make_shared<GridThermalCoupling>(std::move(*temperature));
    thermal->SetGPUFluid(fluid);
    Scene scene;
    auto& world = scene.GetPhysicsSimulationWorld();
    if (world.GetFluidWorld().RegisterSimulationParticipant(*fluid) == false)
    {
        return false;
    }
    world.SetGridThermalCoupling(thermal);
    const double energy = thermal->GetField().GetTotalEnergy();
    const auto start = std::chrono::steady_clock::now();
    world.StepSimulation(scene, FixedStep);
    const auto queued = std::chrono::steady_clock::now();
    if (thermal->GetLastStatus() != GridThermalStepStatus::WaitingForVelocity ||
        thermal->GetField().GetTotalEnergy() != energy || fluid->GetVelocityReadbackCount() != 1 ||
        fluid->GetReadbackCount() != 0 || fluid->GetStepGeneration() != 1)
    {
        return false;
    }

    // テストだけが待機する。第1世代のコピーを第2世代のDispatch後に消費して所有と同期を確認する。
    const bool isVelocityPollingSuccessful = profile.Measure(DemoCpuProfile::Phase::ReadbackWait, [&]
    {
        while (fluid->GetCompletedVelocities().empty() && std::chrono::steady_clock::now() - start < std::chrono::seconds(5))
        {
            if (fluid->UpdateVelocityReadback() == false)
            {
                return false;
            }
            if (fluid->GetCompletedVelocities().empty())
            {
                std::this_thread::sleep_for(std::chrono::milliseconds(1));
            }
        }
        return true;
    });
    if (isVelocityPollingSuccessful == false)
    {
        return false;
    }
    const auto visible = std::chrono::steady_clock::now();
    world.StepSimulation(scene, FixedStep);
    const auto result = thermal->GetField().GetTemperatures();
    const double energyError = std::abs(thermal->GetField().GetTotalEnergy() - energy);
    std::cout << "Phase 09 GPU heat: step=" << fluid->GetStepGeneration()
        << ", consumed=" << thermal->GetUsedVelocityGeneration()
        << ", velocity readbacks=" << fluid->GetVelocityReadbackCount()
        << ", first fixed step CPU ms=" << std::chrono::duration<double, std::milli>(queued - start).count()
        << ", first snapshot ms=" << std::chrono::duration<double, std::milli>(visible - start).count()
        << ", downwind K=" << result[hotCell + 1] << ", energy error J=" << energyError << '\n';
    return thermal->GetLastStatus() == GridThermalStepStatus::Advanced &&
        thermal->GetUsedVelocityGeneration() == 1 && fluid->GetStepGeneration() == 2 &&
        fluid->GetVelocityReadbackCount() == 2 && fluid->GetReadbackCount() == 0 &&
        std::abs(result[hotCell + 1] - 20.0) < 1.0e-4 && energyError < 1.0e-9;
}

bool VerifySPHFixedSteps(const Ref<RHIComputeCommandEncoder>& encoder, const RHIComputeCapabilities& capabilities,
    const std::string& source, DemoCpuProfile& profile)
{
    SPHSettings settings;
    settings.StableTimeStepEnabled = false;
    settings.BoundaryEnabled = true;
    settings.BoundaryRestitution = 0.5f;
    constexpr float dt = 0.0005f;
    SPHSolver cpu(settings);
    GPUSPH gpu;

    std::vector<FluidParticle> initial(1024u);
    for (std::size_t index = 0u; index < initial.size(); ++index)
    {
        initial[index].Position = {static_cast<float>(index % 12u) * 0.065f - 0.4f,
            static_cast<float>((index / 12u) % 12u) * 0.065f - 0.4f,
            static_cast<float>(index / 144u) * 0.065f - 0.4f};
        initial[index].Velocity.y = static_cast<float>(index % 5u) * 0.04f;
        initial[index].Mass = 0.25f;
    }
    initial[0].Position = {0.979f, 0.0f, 0.0f};
    initial[0].Velocity.x = 5.0f;
    initial[1].Position = {1.1f, 0.0f, 0.0f};
    initial[1].Velocity.x = 1.0f;
    initial[1].Mass = -1.0f;

    using Result = GPUSPH::PrepareResult;
    for (const std::size_t stepCount : {1u, 12u})
    {
        const char* pScenario = stepCount == 1u ? "fixed_1" : "fixed_12";
        const bool isBenchmark = IsFluidBenchmarkEnabled();
        ReportSPHBenchmarkCase("fixed", pScenario, initial, settings, dt, stepCount);
        if (Check(gpu.PrepareFixedStep(encoder, capabilities, initial, settings, dt, source)
            == Result::Ready, "SPH fixed step prepare") == false)
        {
            return false;
        }
        const auto prior = encoder->GetStatistics();
        const auto cpuTimingBefore = isBenchmark ? profile.CaptureCase() : DemoCpuProfile::CaseSnapshot{};
        const auto uploadCount = prior.Buffers;
        std::vector<Ref<RHIComputeTimestamp>> timestamps(stepCount);
        GPUSPH::PassTimestamps passTimestamps;
        const bool isProfilingEnabled = IsPassProfilingEnabled("RAVEN_GPU_SPH_PROFILE");
        const auto gpuStart = std::chrono::steady_clock::now();
        for (auto& timestamp : timestamps)
        {
            auto* pPassTimestamps = isProfilingEnabled && &timestamp == &timestamps.front() ? &passTimestamps : nullptr;
            if (Check(gpu.DispatchFixedStep(timestamp, pPassTimestamps), "SPH fixed step dispatch") == false)
            {
                return false;
            }
        }
        profile.Measure(DemoCpuProfile::Phase::Finish, [] { glFinish(); });
        const double wallMs = std::chrono::duration<double, std::milli>(
            std::chrono::steady_clock::now() - gpuStart).count() / stepCount;
        if (isProfilingEnabled && ReportSPHPassTimestamps(passTimestamps, "fixed", pScenario) == false)
        {
            std::cout << "sph_pass_profile mode=fixed, scenario=" << pScenario << ", status=pending\n";
        }
        const auto after = encoder->GetStatistics();
        if (Check(after.Dispatches == prior.Dispatches + stepCount * 5u
            && after.Buffers == uploadCount && after.Readbacks == prior.Readbacks,
            "SPH resident dispatches") == false)
        {
            return false;
        }
        const auto tickets = gpu.RequestStepReadback();
        std::vector<std::byte> stateBytes;
        std::vector<std::byte> dynamicsBytes;
        std::vector<FluidParticle> actual(initial.size());
        if (Check(ReadBuffer(tickets.m_Particles, stateBytes, profile) && ReadBuffer(tickets.m_Dynamics, dynamicsBytes, profile)
            && GPUSPH::DecodeStep(stateBytes, dynamicsBytes, actual)
            && encoder->GetStatistics().Readbacks == prior.Readbacks + 2u, "SPH final state readback") == false)
        {
            return false;
        }
        if (isBenchmark)
        {
            profile.ReportCase("fixed", pScenario, cpuTimingBefore);
        }

        auto expected = initial;
        const auto cpuStart = std::chrono::steady_clock::now();
        for (std::size_t index = 0u; index < stepCount; ++index)
        {
            cpu.Step(expected, dt);
        }
        const double cpuMs = std::chrono::duration<double, std::milli>(
            std::chrono::steady_clock::now() - cpuStart).count() / stepCount;
        double gpuNs = 0.0;
        bool hasTimestamps = true;
        for (const auto& timestamp : timestamps)
        {
            double value = 0.0;
            if (timestamp == nullptr || timestamp->Poll(value) != RHIComputeReadbackStatus::Ready)
            {
                hasTimestamps = false;
                break;
            }
            gpuNs += value;
        }
        const double gpuMs = hasTimestamps ? gpuNs / (1.0e6 * stepCount) : wallMs;

        std::array<float, 5> maxErrors{};
        const auto error = [](float value, float reference, float scale = 1.0f)
        {
            return std::isfinite(value) && std::isfinite(reference) ? std::abs(value - reference) / std::max(scale, std::abs(reference))
                : std::numeric_limits<float>::infinity();
        };
        const auto vectorError = [&](const Vec3& value, const Vec3& reference)
        {
            return std::max({error(value.x, reference.x), error(value.y, reference.y), error(value.z, reference.z)});
        };
        // EOSの静止密度に相当する圧力スケールで比較し、ゼロ付近の除算による増幅を避けます。
        const float pressureScale = settings.RestDensity * settings.PressureStiffness;
        bool hasMatchedStates = true;
        for (std::size_t index = 0u; index < actual.size(); ++index)
        {
            const auto& current = actual[index];
            const auto& reference = expected[index];
            const std::array errors{error(current.Density, reference.Density),
                error(current.Pressure, reference.Pressure, pressureScale),
                vectorError(current.Force, reference.Force), vectorError(current.Position, reference.Position),
                vectorError(current.Velocity, reference.Velocity)};
            constexpr std::array tolerances{2.0e-4f, 2.0e-6f, 2.0e-3f, 5.0e-4f, 5.0e-4f};
            for (std::size_t field = 0u; field < errors.size(); ++field)
            {
                if (errors[field] > tolerances[field] || current.Mass != reference.Mass)
                {
                    if (hasMatchedStates == true)
                    {
                        std::cerr << "SPH substeps=" << stepCount << " particle=" << index
                            << " field=" << field << " normalized_error=" << errors[field] << '\n';
                    }
                    hasMatchedStates = false;
                }
                maxErrors[field] = std::max(maxErrors[field], errors[field]);
            }
        }
        if (Check(actual[0].Velocity.x < 0.0f && actual[1].Position.x == expected[1].Position.x
            && actual[1].Velocity.x == -0.5f, "SPH reflected and invalid-mass particles") == false)
        {
            return false;
        }
        std::cout << "fixed_steps=" << stepCount << ", cpu_ms=" << cpuMs << ", gpu_ms=" << gpuMs
            << ", gpu_timer=" << (hasTimestamps ? "timestamp" : "wall")
            << ", density_error=" << maxErrors[0] << ", pressure_error=" << maxErrors[1]
            << ", force_error=" << maxErrors[2] << ", position_error=" << maxErrors[3]
            << ", velocity_error=" << maxErrors[4] << ", readbacks=2\n";
        if (Check(hasMatchedStates, "SPH reference comparison") == false)
        {
            return false;
        }
    }

    settings.BoundaryEnabled = false;
    std::vector<FluidParticle> escaping(1u);
    escaping[0].Velocity.x = 1000.0f;
    if (Check(gpu.PrepareFixedStep(encoder, capabilities, escaping, settings, dt, source) == Result::Ready,
        "SPH escape prepare") == false)
    {
        return false;
    }
    Ref<RHIComputeTimestamp> timestamp;
    if (Check(gpu.DispatchFixedStep(timestamp), "SPH escape dispatch") == false)
    {
        return false;
    }
    const auto tickets = gpu.RequestStepReadback();
    std::vector<std::byte> state;
    std::vector<std::byte> dynamics;
    return Check(ReadBuffer(tickets.m_Particles, state, profile) && ReadBuffer(tickets.m_Dynamics, dynamics, profile)
        && GPUSPH::DecodeStep(state, dynamics, escaping) == false, "SPH grid escape rejected");
}

bool VerifySPHAdaptiveFrame(const Ref<RHIComputeCommandEncoder>& encoder,
    const RHIComputeCapabilities& capabilities, const std::string& source, DemoCpuProfile& profile)
{
    using Result = GPUSPH::PrepareResult;
    struct AdaptiveProfile
    {
        const char* m_pScenario;
        GPUSPH::PassTimestamps m_Timestamps;
    };
    const bool isProfilingEnabled = IsPassProfilingEnabled("RAVEN_GPU_SPH_PROFILE");
    std::vector<AdaptiveProfile> profiles;
    const auto verify = [&](const char* name, const SPHSettings& settings,
        const std::vector<FluidParticle>& initial, float frameDt, uint32_t expectedSteps, bool expectsLimit,
        bool compareFixedCost = false)
    {
        const bool isBenchmark = IsFluidBenchmarkEnabled();
        ReportSPHBenchmarkCase("adaptive", name, initial, settings, frameDt, 1u);
        SPHSolver cpu(settings);
        auto expected = initial;
        cpu.Step(expected, frameDt);
        if (Check(cpu.GetLastSubstepCount() == expectedSteps && cpu.WasLastSubstepLimitReached() == expectsLimit,
            "SPH adaptive CPU fixture") == false)
        {
            std::cerr << name << " cpu substeps=" << cpu.GetLastSubstepCount() << '\n';
            return false;
        }
        GPUSPH gpu;
        if (Check(gpu.PrepareAdaptiveFrame(encoder, capabilities, initial, settings, frameDt, source) == Result::Ready,
            "SPH adaptive prepare") == false)
        {
            return false;
        }
        const auto before = encoder->GetStatistics();
        const auto cpuTimingBefore = isBenchmark ? profile.CaptureCase() : DemoCpuProfile::CaseSnapshot{};
        Ref<RHIComputeTimestamp> timestamp;
        auto* pPassTimestamps = isProfilingEnabled ? &profiles.emplace_back(AdaptiveProfile{name, {}}).m_Timestamps : nullptr;
        if (Check(gpu.DispatchAdaptiveFrame(timestamp, pPassTimestamps), "SPH adaptive dispatch") == false)
        {
            return false;
        }
        const auto after = encoder->GetStatistics();
        if (Check(after.Readbacks == before.Readbacks && after.Buffers == before.Buffers
            && after.Dispatches == before.Dispatches + 1u + 7u * settings.MaximumSubsteps,
            "SPH adaptive GPU residence") == false)
        {
            return false;
        }

        const auto tickets = gpu.RequestStepReadback();
        const auto statisticsTicket = gpu.RequestAdaptiveStatistics();
        std::vector<std::byte> stateBytes;
        std::vector<std::byte> dynamicsBytes;
        std::vector<std::byte> statisticsBytes;
        std::vector<FluidParticle> actual(initial.size());
        GPUSPH::AdaptiveStatistics statistics;
        if (Check(ReadBuffer(tickets.m_Particles, stateBytes, profile) && ReadBuffer(tickets.m_Dynamics, dynamicsBytes, profile)
            && ReadBuffer(statisticsTicket, statisticsBytes, profile)
            && GPUSPH::DecodeStep(stateBytes, dynamicsBytes, actual)
            && GPUSPH::DecodeAdaptiveStatistics(statisticsBytes, statistics)
            && encoder->GetStatistics().Readbacks == before.Readbacks + 3u,
            "SPH adaptive final snapshots") == false)
        {
            return false;
        }
        if (isBenchmark)
        {
            profile.ReportCase("adaptive", name, cpuTimingBefore);
        }
        const bool hasValidMinimum = std::isfinite(statistics.m_MinimumDt) &&
            (statistics.m_Substeps == 0u ? statistics.m_MinimumDt == 0.0f :
                statistics.m_MinimumDt > 0.0f && statistics.m_MinimumDt <= frameDt);
        if (Check(hasValidMinimum && statistics.m_Substeps <= std::max(1u, settings.MaximumSubsteps) &&
            statistics.m_Substeps == expectedSteps && statistics.m_HasReachedLimit == expectsLimit
            && std::abs(statistics.m_MinimumDt - cpu.GetLastMinimumSubstepDeltaTime()) <= 1.0e-6f,
            "SPH adaptive substep statistics") == false)
        {
            std::cerr << name << " gpu substeps=" << statistics.m_Substeps
                << " gpu_min_dt=" << statistics.m_MinimumDt << " cpu_min_dt="
                << cpu.GetLastMinimumSubstepDeltaTime() << " gpu_limit=" << statistics.m_HasReachedLimit
                << " cpu_limit=" << expectsLimit << '\n';
            return false;
        }
        const auto close = [](float value, float reference, float scale, float tolerance)
        {
            return std::isfinite(value) && std::isfinite(reference)
                && std::abs(value - reference) <= tolerance * std::max(scale, std::abs(reference));
        };
        const auto vectorClose = [&](const Vec3& value, const Vec3& reference, float tolerance)
        {
            return close(value.x, reference.x, 1.0f, tolerance) && close(value.y, reference.y, 1.0f, tolerance)
                && close(value.z, reference.z, 1.0f, tolerance);
        };
        for (std::size_t index = 0u; index < actual.size(); ++index)
        {
            const auto& value = actual[index];
            const auto& reference = expected[index];
            if (Check(value.Mass == reference.Mass
                && close(value.Density, reference.Density, 1.0f, 2.0e-4f)
                && close(value.Pressure, reference.Pressure, std::max(1.0f, settings.RestDensity * settings.PressureStiffness), 2.0e-6f)
                && vectorClose(value.Force, reference.Force, 2.0e-3f)
                && vectorClose(value.Position, reference.Position, 5.0e-4f)
                && vectorClose(value.Velocity, reference.Velocity, 5.0e-4f), name) == false)
            {
                std::cerr << "particle=" << index << '\n';
                return false;
            }
        }

        std::cout << "adaptive=" << name << ", particles=" << initial.size() << ", substeps=" << statistics.m_Substeps
            << ", min_dt=" << statistics.m_MinimumDt << ", limit=" << statistics.m_HasReachedLimit
            << ", intermediate_readbacks=0";
        if (compareFixedCost == true)
        {
            GPUSPH fixed;
            if (Check(fixed.PrepareFixedStep(encoder, capabilities, initial, settings,
                frameDt / expectedSteps, source) == Result::Ready, "SPH fixed cost prepare") == false)
            {
                return false;
            }
            std::vector<Ref<RHIComputeTimestamp>> fixedTimestamps(expectedSteps);
            for (auto& fixedTimestamp : fixedTimestamps)
            {
                if (fixed.DispatchFixedStep(fixedTimestamp) == false)
                {
                    return false;
                }
            }
            profile.Measure(DemoCpuProfile::Phase::Finish, [] { glFinish(); });
            double adaptiveNs = 0.0;
            double fixedNs = 0.0;
            bool hasTiming = timestamp != nullptr && timestamp->Poll(adaptiveNs) == RHIComputeReadbackStatus::Ready;
            for (const auto& fixedTimestamp : fixedTimestamps)
            {
                double value = 0.0;
                hasTiming = hasTiming && fixedTimestamp != nullptr
                    && fixedTimestamp->Poll(value) == RHIComputeReadbackStatus::Ready;
                fixedNs += value;
            }
            if (hasTiming == true)
            {
                std::cout << ", adaptive_gpu_ms=" << adaptiveNs / 1.0e6 << ", fixed_gpu_ms=" << fixedNs / 1.0e6;
            }
            else
            {
                std::cout << ", gpu_timing=unavailable";
            }
        }
        std::cout << '\n';
        if (IsPassProfilingEnabled("RAVEN_GPU_FLUID_COUNTERS"))
        {
            const auto snapshot = encoder->GetStatistics();
            std::cout << "fluid_counters solver=sph, mode=adaptive, scenario=" << name
                << ", particles=" << gpu.GetParticleCount() << ", substeps=" << statistics.m_Substeps
                << ", dispatches=" << after.Dispatches - before.Dispatches
                << ", initial_upload_bytes=" << gpu.GetInitialUploadBytes()
                << ", readback_bytes=" << snapshot.ReadbackBytes - before.ReadbackBytes << '\n';
        }
        return true;
    };

    SPHSettings settings;
    settings.PressureStiffness = 0.0f;
    settings.Gravity = {};
    settings.MinimumTimeStep = 0.0f;
    settings.AccelerationTimeStepFactor = 0.0f;
    settings.BoundaryEnabled = true;
    settings.BoundaryRestitution = 0.5f;
    std::vector<FluidParticle> single(1u);
    single[0].Velocity.x = 4.0f;
    if (verify("velocity", settings, single, 0.025f, 3u, false) == false)
    {
        return false;
    }
    single[0].Position.x = 0.97f;
    if (verify("reflection", settings, single, 0.025f, 2u, false) == false)
    {
        return false;
    }
    single[0] = {};
    single[0].Force.x = 16.0f;
    settings.CFLFactor = 0.0f;
    settings.AccelerationTimeStepFactor = 0.25f;
    if (verify("acceleration", settings, single, 0.04f, 2u, false) == false)
    {
        return false;
    }
    settings.MinimumTimeStep = 0.03f;
    if (verify("minimum_dt", settings, single, 0.04f, 2u, false) == false)
    {
        return false;
    }
    settings.MinimumTimeStep = 0.0f;
    settings.MaximumSubsteps = 1u;
    if (verify("substep_limit", settings, single, 0.04f, 1u, true) == false)
    {
        return false;
    }
    single[0].Density = 3.0f;
    single[0].Pressure = 4.0f;
    if (verify("below_epsilon", settings, single, 0.5e-6f, 0u, false) == false)
    {
        return false;
    }

    settings = {};
    settings.BoundaryEnabled = true;
    settings.PressureStiffness = 100.0f;
    std::vector<FluidParticle> uniform(512u);
    for (std::size_t index = 0u; index < uniform.size(); ++index)
    {
        uniform[index].Position = {static_cast<float>(index % 8u) * 0.065f,
            static_cast<float>((index / 8u) % 8u) * 0.065f, static_cast<float>(index / 64u) * 0.065f};
        uniform[index].Mass = 0.25f;
    }
    if (verify("uniform", settings, uniform, 0.01f, 3u, false, true) == false)
    {
        return false;
    }
    // Snapshotの完了後もTimestampが保留されることがあるため、最後の既存の比較計測まで保持します。
    for (const auto& profile : profiles)
    {
        if (ReportSPHPassTimestamps(profile.m_Timestamps, "adaptive", profile.m_pScenario) == false)
        {
            std::cout << "sph_pass_profile mode=adaptive, scenario=" << profile.m_pScenario << ", status=pending\n";
        }
    }
    return true;
}

bool VerifySPHFallback(const Ref<RHIComputeCommandEncoder>& encoder, const RHIComputeCapabilities& capabilities,
    const std::string& source)
{
    using Reason = GPUSPHFallback::Reason;
    SPHSettings settings;
    settings.Gravity = {};
    settings.BoundaryEnabled = false;
    constexpr float dt = 0.1f;
    std::vector<FluidParticle> initial(1u);
    initial[0].Velocity.x = 1.0f;

    const auto matchesCpu = [&](const GPUSPHFallback& runner, const std::vector<FluidParticle>& input,
        uint32_t steps, Reason reason)
    {
        auto fixed = settings;
        fixed.StableTimeStepEnabled = false;
        SPHSolver cpu(fixed);
        auto expected = input;
        for (uint32_t step = 0u; step < steps; ++step)
        {
            cpu.Step(expected, dt);
        }
        const auto actual = runner.GetConfirmedParticles();
        if (runner.GetFallbackReason() != reason || runner.GetCompletedSteps() != steps
            || runner.GetElapsedSeconds() != static_cast<double>(steps) * dt || actual.size() != expected.size())
        {
            return false;
        }
        const auto close = [](float value, float reference)
        {
            return std::isfinite(value) && std::abs(value - reference) <= 2.0e-5f * std::max(1.0f, std::abs(reference));
        };
        const auto vectorClose = [&](const Vec3& value, const Vec3& reference)
        {
            return close(value.x, reference.x) && close(value.y, reference.y) && close(value.z, reference.z);
        };
        for (std::size_t index = 0u; index < actual.size(); ++index)
        {
            const auto& current = actual[index];
            const auto& reference = expected[index];
            if (current.Mass != reference.Mass || !close(current.Density, reference.Density)
                || !close(current.Pressure, reference.Pressure) || !vectorClose(current.Force, reference.Force)
                || !vectorClose(current.Position, reference.Position) || !vectorClose(current.Velocity, reference.Velocity))
            {
                return false;
            }
        }
        return true;
    };

    GPUSPHFallback runner;
    if (Check(runner.Initialize({}, {}, initial, settings, dt, source) && runner.Advance(2u)
        && matchesCpu(runner, initial, 2u, Reason::Unsupported), "SPH unsupported GPU fallback") == false)
    {
        return false;
    }
    const auto before = encoder->GetStatistics();
    std::vector<FluidParticle> tooLarge(2u);
    tooLarge[1].Position = {100.0f, 100.0f, 100.0f};
    if (Check(runner.Initialize(encoder, capabilities, tooLarge, settings, dt, source) && runner.Advance(2u)
        && matchesCpu(runner, tooLarge, 2u, Reason::CapacityExceeded)
        && runner.Initialize(encoder, capabilities, initial, settings, dt, {})
        && runner.Advance(2u) && matchesCpu(runner, initial, 2u, Reason::PrepareFailed)
        && encoder->GetStatistics().Dispatches == before.Dispatches
        && encoder->GetStatistics().Readbacks == before.Readbacks, "SPH GPU preparation fallback") == false)
    {
        return false;
    }

    if (Check(runner.Initialize(encoder, capabilities, initial, settings, dt, source) && runner.Advance(0u)
        && matchesCpu(runner, initial, 0u, Reason::None)
        && runner.Advance(1u) && matchesCpu(runner, initial, 1u, Reason::None),
        "SPH GPU checkpoint") == false)
    {
        return false;
    }
    const auto afterCheckpoint = encoder->GetStatistics();
    // 次のGPU区間では先に何刻みか成功してから、粒子が固定グリッドを外れます。
    if (Check(afterCheckpoint.Dispatches == before.Dispatches + 5u
        && afterCheckpoint.Readbacks == before.Readbacks + 2u
        && runner.Advance(4u) && matchesCpu(runner, initial, 5u, Reason::InvalidSnapshot),
        "SPH replay from confirmed checkpoint") == false)
    {
        return false;
    }
    const auto afterReplay = encoder->GetStatistics();
    if (Check(afterReplay.Dispatches == afterCheckpoint.Dispatches + 20u
        && afterReplay.Readbacks == afterCheckpoint.Readbacks + 2u
        && runner.Advance(2u) && matchesCpu(runner, initial, 7u, Reason::InvalidSnapshot)
        && encoder->GetStatistics().Dispatches == afterReplay.Dispatches
        && encoder->GetStatistics().Readbacks == afterReplay.Readbacks, "SPH CPU continuation after fallback") == false)
    {
        return false;
    }
    std::cout << "fallback confirmed_gpu_steps=1, replayed_cpu_steps=4, continued_cpu_steps=2"
        << ", completed_steps=" << runner.GetCompletedSteps() << ", elapsed_s=" << runner.GetElapsedSeconds()
        << ", gpu_readbacks=" << afterReplay.Readbacks - before.Readbacks << '\n';
    return true;
}

bool VerifySPHNeighborhoodCounters(const Ref<RHIComputeCommandEncoder>& encoder,
    const RHIComputeCapabilities& capabilities, const std::string& source, DemoCpuProfile& profile)
{
    constexpr std::array positions{0.03125f, 0.0625f, 0.09375f, 0.28125f, 0.78125f};
    constexpr std::uint64_t repetitions = 12u;
    SPHSettings settings;
    settings.SmoothingRadius = 0.125f;
    settings.Gravity = {};
    settings.PressureStiffness = 0.0f;
    settings.BoundaryEnabled = false;

    // 幅2hのセル0に3粒子、セル1と3に各1粒子。隣接セル候補は17、
    // 半径h以内はセル0の9ペアと残り2粒子の自己ペアです。
    for (const std::uint32_t copies : {1u, 128u})
    {
        std::vector<FluidParticle> particles;
        for (const float position : positions)
        {
            FluidParticle particle;
            particle.Position.x = position;
            particles.insert(particles.end(), copies, particle);
        }
        for (const bool shouldCollectCounters : {false, true})
        {
            GPUSPH gpu;
            if (Check(gpu.PrepareFixedStep(encoder, capabilities, particles, settings, FixedStep, source,
                shouldCollectCounters) == GPUSPH::PrepareResult::Ready, "SPH counter fixture prepare") == false ||
                Check(gpu.DispatchFixedStep(), "SPH counter fixture warmup") == false)
            {
                return false;
            }
            profile.Measure(DemoCpuProfile::Phase::Finish, [] { glFinish(); });
            const auto before = encoder->GetStatistics();
            const auto start = std::chrono::steady_clock::now();
            for (std::uint64_t index = 0u; index < repetitions; ++index)
            {
                if (Check(gpu.DispatchFixedStep(), "SPH counter fixture dispatch") == false)
                {
                    return false;
                }
            }
            profile.Measure(DemoCpuProfile::Phase::Finish, [] { glFinish(); });
            const double stepWallMs = std::chrono::duration<double, std::milli>(
                std::chrono::steady_clock::now() - start).count() / repetitions;
            GPUSPH::NeighborhoodCounters counters;
            if (shouldCollectCounters)
            {
                const auto ticket = gpu.RequestNeighborhoodCounters();
                std::vector<std::byte> bytes;
                if (Check(ReadBuffer(ticket, bytes, profile) && gpu.DecodeNeighborhoodCounters(bytes, counters)
                    && counters.m_CandidateNeighbors == 17ull * copies * copies
                    && counters.m_ActualNeighbors == 11ull * copies * copies
                    && counters.m_CellCount == 54u && counters.m_OccupiedCells == 3u
                    && counters.m_MaxCellParticles == 3u * copies, "SPH neighborhood counters match fixture") == false)
                {
                    return false;
                }
            }
            const auto after = encoder->GetStatistics();
            const auto expectedReadbackBytes = shouldCollectCounters
                ? (54u + 2u * gpu.GetParticleCount()) * sizeof(std::uint32_t) : 0u;
            if (Check(after.Dispatches - before.Dispatches == 5u * repetitions &&
                after.ReadbackBytes - before.ReadbackBytes == expectedReadbackBytes,
                "SPH fixed-step counter traffic") == false)
            {
                return false;
            }
            std::cout << "fluid_counters solver=sph, mode=fixed, particles=" << gpu.GetParticleCount()
                << ", enabled=" << shouldCollectCounters << ", substeps=" << repetitions
                << ", dispatches=" << after.Dispatches - before.Dispatches
                << ", initial_upload_bytes=" << gpu.GetInitialUploadBytes()
                << ", counter_readback_bytes=" << after.ReadbackBytes - before.ReadbackBytes
                << ", synchronized_step_wall_ms=" << stepWallMs;
            if (shouldCollectCounters)
            {
                std::cout << ", candidate_neighbors=" << counters.m_CandidateNeighbors
                    << ", actual_neighbors=" << counters.m_ActualNeighbors << ", cells=" << counters.m_CellCount
                    << ", occupied_cells=" << counters.m_OccupiedCells
                    << ", cell_occupancy=" << static_cast<double>(counters.m_OccupiedCells) / counters.m_CellCount
                    << ", max_cell_particles=" << counters.m_MaxCellParticles;
            }
            std::cout << '\n';
        }
    }
    return true;
}

struct SPHValidationFixture
{
    const char* m_pName;
    SPHSettings m_Settings;
    std::vector<FluidParticle> m_Particles;
};

constexpr std::uint32_t SPHSparseSeed = 0x52415645u;

std::array<SPHValidationFixture, 4> MakeSPHValidationFixtures()
{
    std::array<SPHValidationFixture, 4> fixtures{{
        {"uniform", {}, std::vector<FluidParticle>(5120u)},
        {"dense", {}, std::vector<FluidParticle>(513u)},
        {"sparse", {}, std::vector<FluidParticle>(64u)},
        {"physical_boundary", {}, std::vector<FluidParticle>(8u)}
    }};
    auto& [uniform, dense, sparse, wall] = fixtures;
    for (std::size_t index = 0u; index < uniform.m_Particles.size(); ++index)
    {
        auto& particle = uniform.m_Particles[index];
        particle.Position = {static_cast<float>(index % 18u) * 0.065f,
            static_cast<float>((index / 18u) % 18u) * 0.065f, static_cast<float>(index / 324u) * 0.065f};
        particle.Mass = 0.25f;
    }
    for (std::size_t index = 0u; index < dense.m_Particles.size(); ++index)
    {
        auto& particle = dense.m_Particles[index];
        particle.Position = {static_cast<float>(index % 9u) * 0.003f,
            static_cast<float>((index / 9u) % 9u) * 0.003f, static_cast<float>(index / 81u) * 0.003f};
        particle.Mass = 0.001f * static_cast<float>(1u + index % 5u);
    }
    std::mt19937 random(SPHSparseSeed);
    const auto jitter = [&random]
    {
        // 整数列から直接変換し、標準ライブラリごとの実数分布の実装差を避けます。
        return static_cast<float>(static_cast<int>(random() & 31u) - 16) / 1024.0f;
    };
    for (std::size_t index = 0u; index < sparse.m_Particles.size(); ++index)
    {
        auto& particle = sparse.m_Particles[index];
        particle.Position = {0.25f * static_cast<float>(index % 4u) + jitter(),
            0.25f * static_cast<float>((index / 4u) % 4u) + jitter(),
            0.25f * static_cast<float>(index / 16u) + jitter()};
        particle.Mass = 0.25f;
    }

    wall.m_Settings.BoundaryEnabled = true;
    wall.m_Settings.BoundaryMaximum.x = 0.93f;
    wall.m_Settings.BoundaryRestitution = 0.5f;
    wall.m_Settings.StableTimeStepEnabled = false;
    wall.m_Settings.Gravity = {};
    wall.m_Settings.PressureStiffness = 0.0f;
    wall.m_Settings.Viscosity = 0.0f;
    for (std::size_t index = 0u; index < wall.m_Particles.size(); ++index)
    {
        auto& particle = wall.m_Particles[index];
        // 壁との接触面はx=0.91で、GPU格子のセル境界x=0.8、1.0から離れています。
        particle.Position = {0.905f, 0.025f + 0.25f * static_cast<float>(index % 4u),
            0.025f + 0.25f * static_cast<float>(index / 4u)};
        particle.Velocity.x = 0.75f;
        particle.Mass = 0.25f;
    }
    return fixtures;
}

std::uint64_t SPHInitialParticleHash(std::span<const FluidParticle> particles)
{
    std::uint64_t hash = 14695981039346656037ull;
    for (const auto& particle : particles)
    {
        // パディングを除き、各floatのビット列を固定順で比較・記録します。
        for (const float value : {particle.Position.x, particle.Position.y, particle.Position.z,
            particle.Velocity.x, particle.Velocity.y, particle.Velocity.z,
            particle.Force.x, particle.Force.y, particle.Force.z, particle.Density, particle.Pressure, particle.Mass})
        {
            const auto bits = std::bit_cast<std::uint32_t>(value);
            for (unsigned int shift = 0u; shift < 32u; shift += 8u)
            {
                hash ^= (bits >> shift) & 0xffu;
                hash *= 1099511628211ull;
            }
        }
    }
    return hash;
}

const char* GetSPHNeighborhoodName(GPUSPH::Neighborhood neighborhood)
{
    using Neighborhood = GPUSPH::Neighborhood;
    switch (neighborhood)
    {
    case Neighborhood::LinkedCell: return "linked";
    case Neighborhood::CompactCell: return "compact";
    case Neighborhood::CompactSortedAoS: return "sorted_aos";
    case Neighborhood::CompactSortedSoA: return "sorted_soa";
    case Neighborhood::CompactSortedAoSoA: return "sorted_aosoa";
    }
    return "unknown";
}

bool VerifySPHFixtureStep(GPUSPH& gpu, const Ref<RHIComputeCommandEncoder>& encoder,
    const RHIComputeCapabilities& capabilities, const std::string& source, const SPHValidationFixture& fixture,
    DemoCpuProfile& profile, GPUSPH::Neighborhood neighborhood = GPUSPH::Neighborhood::LinkedCell)
{
    auto settings = fixture.m_Settings;
    settings.StableTimeStepEnabled = false;
    // 密集ケースの初期圧力による移動を抑えつつ、壁のケースでは1回で接触する刻みを保ちます。
    const float dt = settings.BoundaryEnabled ? FixedStep : 1.0f / 240.0f;
    if (Check(gpu.PrepareFixedStep(encoder, capabilities, fixture.m_Particles, settings, dt, source, false, neighborhood) ==
        GPUSPH::PrepareResult::Ready && gpu.DispatchFixedStep(), fixture.m_pName) == false)
    {
        return false;
    }

    const auto readback = gpu.RequestStepReadback();
    std::vector<std::byte> particleBytes;
    std::vector<std::byte> dynamicsBytes;
    auto actual = fixture.m_Particles;
    if (Check(ReadBuffer(readback.m_Particles, particleBytes, profile) &&
        ReadBuffer(readback.m_Dynamics, dynamicsBytes, profile) &&
        GPUSPH::DecodeStep(particleBytes, dynamicsBytes, actual), fixture.m_pName) == false)
    {
        return false;
    }
    auto expected = fixture.m_Particles;
    SPHSolver cpu(settings);
    cpu.Step(expected, dt);

    constexpr std::array names{"position", "velocity", "density", "pressure", "force"};
    constexpr std::array tolerances{5.0e-4, 5.0e-4, 2.0e-4, 2.0e-6, 2.0e-3};
    std::array<double, names.size()> maximumErrors{};
    std::array<double, 3> gpuMomentum{};
    std::array<double, 3> cpuMomentum{};
    std::array<double, 3> momentumScale{};
    double maxPenetration = 0.0;
    const auto error = [](float value, float reference, double scale = 1.0)
    {
        if (std::isfinite(value) == false || std::isfinite(reference) == false)
        {
            return std::numeric_limits<double>::infinity();
        }
        return std::abs(static_cast<double>(value) - reference) / std::max(scale, std::abs(static_cast<double>(reference)));
    };
    const auto vectorError = [&error](const Vec3& value, const Vec3& reference)
    {
        return std::max({error(value.x, reference.x), error(value.y, reference.y), error(value.z, reference.z)});
    };
    for (std::size_t index = 0u; index < actual.size(); ++index)
    {
        const auto& value = actual[index];
        const auto& reference = expected[index];
        if (std::isfinite(value.Mass) == false || value.Mass != reference.Mass)
        {
            std::cerr << "sph_accuracy fixture=" << fixture.m_pName << ", particle=" << index
                << ", field=mass, gpu=" << value.Mass << ", cpu=" << reference.Mass << '\n';
            return false;
        }
        // 線形EOSでは密度の丸め差に剛性が掛かります。密集時も評価密度に対する誤差として比較します。
        const double pressureScale = std::max(1.0,
            static_cast<double>(std::max(settings.RestDensity, reference.Density)) * settings.PressureStiffness);
        const std::array errors{vectorError(value.Position, reference.Position),
            vectorError(value.Velocity, reference.Velocity), error(value.Density, reference.Density),
            error(value.Pressure, reference.Pressure, pressureScale), vectorError(value.Force, reference.Force)};
        for (std::size_t field = 0u; field < errors.size(); ++field)
        {
            if (errors[field] > tolerances[field])
            {
                std::cerr << "sph_accuracy fixture=" << fixture.m_pName << ", particle=" << index
                    << ", field=" << names[field] << ", normalized_error=" << errors[field]
                    << ", tolerance=" << tolerances[field] << '\n';
                return false;
            }
            maximumErrors[field] = std::max(maximumErrors[field], errors[field]);
        }

        for (std::size_t axis = 0u; axis < gpuMomentum.size(); ++axis)
        {
            const auto component = static_cast<int>(axis);
            const double expectedContribution = static_cast<double>(reference.Mass) * reference.Velocity[component];
            cpuMomentum[axis] += expectedContribution;
            gpuMomentum[axis] += static_cast<double>(value.Mass) * value.Velocity[component];
            momentumScale[axis] += std::abs(expectedContribution);
            if (settings.BoundaryEnabled)
            {
                const double lower = settings.BoundaryMinimum[component] + settings.BoundaryParticleRadius;
                const double upper = settings.BoundaryMaximum[component] - settings.BoundaryParticleRadius;
                const double worstPenetration = std::max({lower - value.Position[component], value.Position[component] - upper,
                    lower - reference.Position[component], reference.Position[component] - upper});
                maxPenetration = std::max(maxPenetration, worstPenetration);
            }
        }
    }

    // 相反する粒子の運動量が打ち消し合う場合にも、比較の基準を個々の寄与から取ります。
    double maxMomentumError = 0.0;
    for (std::size_t axis = 0u; axis < gpuMomentum.size(); ++axis)
    {
        const double difference = std::abs(gpuMomentum[axis] - cpuMomentum[axis]);
        const double tolerance = 1.0e-6 + 5.0e-4 * momentumScale[axis];
        if (difference > tolerance)
        {
            std::cerr << "sph_accuracy fixture=" << fixture.m_pName << ", field=momentum, axis=" << axis
                << ", gpu=" << gpuMomentum[axis] << ", cpu=" << cpuMomentum[axis]
                << ", error=" << difference << ", tolerance=" << tolerance << '\n';
            return false;
        }
        maxMomentumError = std::max(maxMomentumError, difference);
    }
    constexpr double boundaryTolerance = 1.0e-6;
    if (settings.BoundaryEnabled && (maxPenetration > boundaryTolerance ||
        std::any_of(actual.begin(), actual.end(), [](const auto& particle) { return particle.Velocity.x >= 0.0f; })))
    {
        std::cerr << "sph_accuracy fixture=" << fixture.m_pName << ", field=boundary, penetration=" << maxPenetration
            << ", tolerance=" << boundaryTolerance << ", expected=reflected_x_velocity\n";
        return false;
    }
    std::cout << "sph_accuracy fixture=" << fixture.m_pName << ", dt=" << dt << ", neighborhood="
        << GetSPHNeighborhoodName(neighborhood);
    for (std::size_t field = 0u; field < names.size(); ++field)
    {
        std::cout << ", " << names[field] << "_normalized_error=" << maximumErrors[field];
    }
    std::cout << ", momentum_absolute_error=" << maxMomentumError;
    if (settings.BoundaryEnabled)
    {
        std::cout << ", boundary_penetration=" << maxPenetration;
    }
    std::cout << '\n';
    return true;
}

class SPHFaultEncoder final : public RHIComputeCommandEncoder
{
public:
    explicit SPHFaultEncoder(RHIComputeCommandEncoder& encoder) : m_Encoder(encoder) {}

    Ref<RHIComputePipeline> CreatePipeline(const RHIComputePipelineSpecification& spec) override
    {
        return m_Encoder.CreatePipeline(spec);
    }
    Ref<RHIComputeResource> CreateStorageBuffer(std::size_t size, const void* pData) override
    {
        return m_Encoder.CreateStorageBuffer(size, pData);
    }
    Ref<RHIComputeResource> CreateStorageImage3D(const RHIComputeExtent& size) override
    {
        return m_Encoder.CreateStorageImage3D(size);
    }
    bool Dispatch(const Ref<RHIComputePipeline>& pipeline, std::span<const RHIComputeBinding> bindings,
        const RHIComputeExtent& groups) override
    {
        if (m_DispatchesUntilFailure.has_value())
        {
            if (*m_DispatchesUntilFailure == 0u)
            {
                m_DispatchesUntilFailure.reset();
                return false;
            }
            --*m_DispatchesUntilFailure;
        }
        return m_Encoder.Dispatch(pipeline, bindings, groups);
    }
    bool Barrier(RHIComputeConsumer consumer) override { return m_Encoder.Barrier(consumer); }
    Ref<RHIComputeReadback> RequestBufferReadback(const Ref<RHIComputeResource>& resource,
        std::size_t offset, std::size_t size) override
    {
        return m_ShouldFailReadback ? nullptr : m_Encoder.RequestBufferReadback(resource, offset, size);
    }

    std::optional<uint32_t> m_DispatchesUntilFailure;
    bool m_ShouldFailReadback = false;

private:
    RHIComputeCommandEncoder& m_Encoder;
};

bool VerifySPHExecution(const Ref<RHIComputeCommandEncoder>& encoder, const RHIComputeCapabilities& capabilities,
    const std::string& source)
{
    using Mode = PhysicsExecutionMode;
    using Backend = SPHExecution::Backend;
    using Reason = SPHExecution::Reason;
    constexpr float dt = 1.0f / 240.0f;
    SPHSettings settings;
    settings.StableTimeStepEnabled = false;
    settings.PressureStiffness = 0.0f;
    settings.Gravity = {};
    std::array<FluidParticle, 2> initial{};
    initial[0].Position.x = -0.15f;
    initial[0].Velocity.x = 0.5f;
    initial[1].Position.x = 0.15f;
    initial[1].Velocity.x = -0.25f;
    SPHSolver cpu(settings);
    const auto matches = [&](const SPHExecution& execution, uint32_t steps)
    {
        auto expected = std::vector<FluidParticle>(initial.begin(), initial.end());
        for (uint32_t step = 0u; step < steps; ++step)
        {
            cpu.Step(expected, dt);
        }
        const auto actual = execution.GetConfirmedParticles();
        if (execution.GetCompletedSteps() != steps || execution.GetElapsedSeconds() != static_cast<double>(steps) * dt
            || actual.size() != expected.size())
        {
            return false;
        }
        const auto close = [](float value, float reference)
        {
            return std::abs(value - reference) <= 1.0e-5f * std::max(1.0f, std::abs(reference));
        };
        const auto vectorClose = [&close](const Vec3& value, const Vec3& reference)
        {
            return close(value.x, reference.x) && close(value.y, reference.y) && close(value.z, reference.z);
        };
        for (std::size_t index = 0u; index < actual.size(); ++index)
        {
            const auto& value = actual[index];
            const auto& reference = expected[index];
            if (value.Mass != reference.Mass || vectorClose(value.Position, reference.Position) == false ||
                vectorClose(value.Velocity, reference.Velocity) == false || vectorClose(value.Force, reference.Force) == false ||
                close(value.Density, reference.Density) == false || close(value.Pressure, reference.Pressure) == false)
            {
                return false;
            }
        }
        return true;
    };
    const auto faults = CreateRef<SPHFaultEncoder>(*encoder);
    const SPHExecution::GpuDevice device{faults, capabilities, source};
    auto constrained = device;
    constrained.m_Capabilities.MaxStorageBufferBytes = 1u;
    const SPHExecution::Requirements coupling{SPHExecution::Timing::Fixed, true};
    auto measured = device;
    SPHExecution costChoice;
    measured.m_AutoCost = SPHExecution::AutoCost{4.0, 3.0, 2.0};
    if (Check(costChoice.Initialize(initial, settings, dt, Mode::Auto, &measured) &&
        costChoice.GetBackend() == Backend::CPU && costChoice.GetSelectionReason() == Reason::CpuLowerMeasuredCost,
        "SPH Auto accounts for transfer cost before moving to GPU") == false)
    {
        return false;
    }
    measured.m_AutoCost = SPHExecution::AutoCost{4.0, 1.0, 2.0};
    if (Check(costChoice.SwitchMode(Mode::Auto, &measured) && costChoice.GetBackend() == Backend::GPU &&
        costChoice.AdvanceResident(1u), "SPH Auto uses a measured GPU advantage") == false)
    {
        return false;
    }
    measured.m_AutoCost = SPHExecution::AutoCost{3.0, 4.0, 2.0};
    if (Check(costChoice.SwitchMode(Mode::Auto, &measured) && costChoice.GetBackend() == Backend::GPU &&
        costChoice.GetPendingSteps() == 1u, "SPH Auto keeps GPU through a small change in measured cost") == false)
    {
        return false;
    }
    measured.m_AutoCost = SPHExecution::AutoCost{1.0, 4.0, 2.0};
    if (Check(costChoice.SwitchMode(Mode::Auto, &measured) && costChoice.GetBackend() == Backend::CPU &&
        costChoice.GetSelectionReason() == Reason::CpuLowerMeasuredCost && matches(costChoice, 1u),
        "SPH Auto returns to CPU after a sustained estimated advantage") == false)
    {
        return false;
    }
    SPHExecution execution;
    if (Check(execution.Initialize(initial, settings, dt) && execution.GetRequestedMode() == Mode::CPU &&
        execution.GetBackend() == Backend::CPU && execution.Advance(1u) && matches(execution, 1u) &&
        execution.SwitchMode(Mode::GPU, &constrained) == false &&
        execution.GetBackend() == Backend::CPU && execution.GetRequestedMode() == Mode::CPU &&
        execution.GetLastError() == Reason::CapacityExceeded && matches(execution, 1u),
        "SPH CPU default and transactional GPU upload failure") == false)
    {
        return false;
    }

    const auto prior = encoder->GetStatistics();
    if (Check(execution.SwitchMode(Mode::GPU, &device) && execution.GetParticleBuffer() != nullptr &&
        execution.AdvanceResident(2u) && execution.GetPendingSteps() == 2u &&
        encoder->GetStatistics().Readbacks == prior.Readbacks && matches(execution, 1u),
        "SPH CPU to GPU and resident advance without readback") == false)
    {
        return false;
    }
    faults->m_ShouldFailReadback = true;
    if (Check(execution.SwitchMode(Mode::CPU) == false && execution.GetLastError() == Reason::ReadbackFailed &&
        execution.GetBackend() == Backend::GPU && execution.GetPendingSteps() == 2u && matches(execution, 1u),
        "SPH transactional GPU download failure") == false)
    {
        return false;
    }
    faults->m_ShouldFailReadback = false;
    if (Check(execution.SwitchMode(Mode::CPU) && execution.GetPendingSteps() == 0u && matches(execution, 3u) &&
        execution.Advance(1u) && matches(execution, 4u), "SPH GPU to CPU commits the pending interval once") == false)
    {
        return false;
    }

    if (Check(execution.Initialize(initial, settings, dt, Mode::GPU) == false &&
        execution.GetLastError() == Reason::Unsupported && matches(execution, 4u) &&
        execution.Initialize(initial, settings, dt, Mode::Auto) && execution.GetBackend() == Backend::CPU &&
        execution.GetSelectionReason() == Reason::Unsupported &&
        execution.Initialize(initial, settings, dt, Mode::Auto, &device, coupling) &&
        execution.GetBackend() == Backend::CPU && execution.GetSelectionReason() == Reason::UnsupportedFeature &&
        execution.ReplaceCpuParticles(initial) &&
        execution.SwitchMode(Mode::GPU, &device) == false && execution.GetLastError() == Reason::UnsupportedFeature,
        "SPH capability selection and CPU coupling boundary") == false)
    {
        return false;
    }

    if (Check(execution.Initialize(initial, settings, dt, Mode::Auto, &device) &&
        execution.GetBackend() == Backend::GPU && execution.Advance(1u) && matches(execution, 1u) &&
        execution.AdvanceResident(1u), "SPH Auto selects GPU and establishes checkpoint") == false)
    {
        return false;
    }
    faults->m_DispatchesUntilFailure = 2u;
    if (Check(execution.Advance(2u) && execution.GetBackend() == Backend::CPU && matches(execution, 4u) &&
        execution.GetSelectionReason() == Reason::DispatchFailed && execution.GetPendingSteps() == 0u,
        "SPH Auto replays the entire unconfirmed dispatch interval") == false)
    {
        return false;
    }
    if (Check(execution.SwitchMode(Mode::Auto, &device) && execution.AdvanceResident(1u),
        "SPH Auto explicitly retries GPU at checkpoint") == false)
    {
        return false;
    }
    faults->m_ShouldFailReadback = true;
    if (Check(execution.Checkpoint() && execution.GetBackend() == Backend::CPU && matches(execution, 5u) &&
        execution.GetSelectionReason() == Reason::ReadbackFailed, "SPH Auto replays failed readback") == false)
    {
        return false;
    }
    faults->m_ShouldFailReadback = false;
    if (Check(execution.SwitchMode(Mode::GPU, &device), "SPH explicit GPU activation") == false)
    {
        return false;
    }
    faults->m_DispatchesUntilFailure = 1u;
    if (Check(execution.Advance(1u) == false && execution.GetLastError() == Reason::DispatchFailed &&
        execution.GetBackend() == Backend::None && matches(execution, 5u),
        "SPH explicit GPU error preserves checkpoint without fallback") == false)
    {
        return false;
    }
    const SPHExecution::Requirements adaptive{SPHExecution::Timing::Adaptive, false};
    if (Check(execution.Initialize(initial, settings, dt, Mode::Auto, &device, adaptive) &&
        execution.GetBackend() == Backend::GPU && execution.Advance(1u) &&
        execution.SwitchMode(Mode::CPU) == false && execution.GetLastError() == Reason::UnsupportedFeature,
        "SPH adaptive execution and explicit transition restriction") == false)
    {
        return false;
    }
    faults->m_ShouldFailReadback = true;
    return Check(execution.Advance(1u) == false && execution.GetLastError() == Reason::ReadbackFailed &&
        execution.GetBackend() == Backend::None && execution.GetCompletedSteps() == 1u &&
        execution.GetElapsedSeconds() == dt, "SPH adaptive runtime recovery is explicitly unsupported");
}

bool MeasureSPHExecution(const SPHExecution::GpuDevice& device)
{
    constexpr uint32_t intervals = 8u;
    constexpr float dt = 0.0005f;
    const auto fixtures = MakeSPHValidationFixtures();
    SPHPointRenderer renderer;
    if (renderer.Init() == false)
    {
        return false;
    }
    const auto now = [] { return std::chrono::steady_clock::now(); };
    const auto ms = [](auto duration) { return std::chrono::duration<double, std::milli>(duration).count(); };
    // 両経路で同じ描画を行い、CPUでは粒子描画用のUpload、GPUでは区間末のCheckpointを計上します。
    for (const uint32_t count : {64u, 1024u, 5120u})
    {
        const auto particles = std::span(fixtures.front().m_Particles).first(count);
        for (const bool useGpu : {false, true})
        {
            SPHExecution execution;
            auto& encoder = *device.m_Encoder;
            const auto start = now();
            if (execution.Initialize(particles, fixtures.front().m_Settings, dt,
                useGpu ? PhysicsExecutionMode::GPU : PhysicsExecutionMode::CPU, &device) == false)
            {
                return false;
            }
            glFinish();
            const auto initialized = now();
            double computeMs = 0.0;
            double drawMs = 0.0;
            double uploadMs = 0.0;
            double couplingExchangeMs = 0.0;
            std::vector<std::array<float, 8>> words(count);
            const auto before = encoder.GetStatistics();
            for (uint32_t interval = 0u; interval < intervals; ++interval)
            {
                const auto stepStart = now();
                if (Check(execution.AdvanceResident(1u), "SPH benchmark advance") == false)
                {
                    return false;
                }
                computeMs += ms(now() - stepStart);
                auto buffer = execution.GetParticleBuffer();
                if (useGpu == false)
                {
                    const auto exchangeStart = now();
                    if (execution.ReplaceCpuParticles(execution.GetConfirmedParticles()) == false)
                    {
                        return false;
                    }
                    couplingExchangeMs += ms(now() - exchangeStart);
                    const auto uploadStart = now();
                    const auto state = execution.GetConfirmedParticles();
                    for (std::size_t index = 0u; index < state.size(); ++index)
                    {
                        const auto& particle = state[index];
                        words[index] = {particle.Position.x, particle.Position.y, particle.Position.z, particle.Mass,
                            particle.Velocity.x, particle.Velocity.y, particle.Velocity.z, 0.0f};
                    }
                    buffer = encoder.CreateStorageBuffer(words.size() * sizeof(words.front()), words.data());
                    uploadMs += ms(now() - uploadStart);
                }
                const auto drawStart = now();
                if (Check(renderer.Draw(buffer, count, 32, 32) &&
                    (useGpu == false || encoder.Barrier(RHIComputeConsumer::Storage)), "SPH benchmark resident draw") == false)
                {
                    return false;
                }
                drawMs += ms(now() - drawStart);
            }
            const auto checkpointStart = now();
            if (Check(execution.Checkpoint(), "SPH benchmark checkpoint") == false)
            {
                std::cerr << "particles=" << count << ", gpu=" << useGpu
                    << ", reason=" << static_cast<int>(execution.GetLastError()) << '\n';
                return false;
            }
            const auto finishedCheckpoint = now();
            glFinish();
            const auto finished = now();
            const auto after = encoder.GetStatistics();
            if (Check(execution.GetCompletedSteps() == intervals && after.Readbacks - before.Readbacks == (useGpu ? 2u : 0u),
                "SPH benchmark interval and checkpoint traffic") == false)
            {
                return false;
            }
            std::cout << "sph_execution_benchmark backend=" << (useGpu ? "gpu" : "cpu") << ", particles=" << count
                << ", intervals=" << intervals << ", init_ms=" << ms(initialized - start) << ", compute_cpu_ms=" << computeMs
                << ", render_upload_cpu_ms=" << uploadMs << ", draw_cpu_ms=" << drawMs
                << ", cpu_state_exchange_ms=" << couplingExchangeMs << ", checkpoint_ms=" << ms(finishedCheckpoint - checkpointStart)
                << ", drain_ms=" << ms(finished - finishedCheckpoint) << ", interval_total_ms=" << ms(finished - initialized)
                << ", readback_bytes=" << after.ReadbackBytes - before.ReadbackBytes << '\n';
        }
    }
    return true;
}

bool VerifyCompactSPH(const Ref<RHIComputeCommandEncoder>& encoder, const RHIComputeCapabilities& capabilities,
    const std::string& source, DemoCpuProfile& profile)
{
    using Neighborhood = GPUSPH::Neighborhood;
    using Result = GPUSPH::PrepareResult;
    const bool shouldBenchmark = IsPassProfilingEnabled("RAVEN_SPH_COMPACT_BENCHMARK");
    constexpr float dt = 0.0005f;
    for (auto fixture : MakeSPHValidationFixtures())
    {
        if (fixture.m_Settings.BoundaryEnabled == false)
        {
            // 元IDごとの速度も異なるようにして、Scatter先を粘性力から検証します。
            for (std::size_t index = 0u; index < fixture.m_Particles.size(); ++index)
            {
                auto& velocity = fixture.m_Particles[index].Velocity;
                velocity.x = static_cast<float>(index % 7u) * 0.015625f;
                velocity.z = static_cast<float>(index % 5u) * -0.015625f;
            }
        }
        std::vector<std::vector<uint32_t>> linkedCells;
        GPUSPH::NeighborhoodCounters linkedCounters;
        auto settings = fixture.m_Settings;
        settings.StableTimeStepEnabled = false;
        const float step = settings.BoundaryEnabled ? FixedStep : dt;
        for (const auto neighborhood : {Neighborhood::LinkedCell, Neighborhood::CompactCell,
            Neighborhood::CompactSortedAoS, Neighborhood::CompactSortedSoA, Neighborhood::CompactSortedAoSoA})
        {
            const bool isCompact = neighborhood != Neighborhood::LinkedCell;
            const char* pMode = GetSPHNeighborhoodName(neighborhood);
            GPUSPH gpu;
            if (Check(gpu.PrepareFixedStep(encoder, capabilities, fixture.m_Particles, settings, step, source,
                true, neighborhood) == Result::Ready && gpu.DispatchFixedStep(), fixture.m_pName) == false)
            {
                return false;
            }
            const auto grid = gpu.RequestNeighborhoodReadback();
            const auto counters = gpu.RequestNeighborhoodCounters();
            std::vector<std::byte> gridBytes;
            std::vector<std::byte> counterBytes;
            std::vector<std::vector<uint32_t>> cells;
            GPUSPH::NeighborhoodCounters measured;
            if (Check(ReadBuffer(grid, gridBytes, profile) && gpu.DecodeNeighborhood(gridBytes, cells) &&
                ReadBuffer(counters, counterBytes, profile) && gpu.DecodeNeighborhoodCounters(counterBytes, measured),
                "SPH neighborhood readback") == false)
            {
                return false;
            }
            if (isCompact)
            {
                // 全セルで同一ID集合、かつDensityが同じ候補・有効ペアを訪問することを確認します。
                if (Check(cells == linkedCells && measured.m_CandidateNeighbors == linkedCounters.m_CandidateNeighbors &&
                    measured.m_ActualNeighbors == linkedCounters.m_ActualNeighbors &&
                    measured.m_MaxCellParticles == linkedCounters.m_MaxCellParticles,
                    "SPH compact and linked neighborhoods agree") == false)
                {
                    return false;
                }
                if (VerifySPHFixtureStep(gpu, encoder, capabilities, source, fixture, profile, neighborhood) == false)
                {
                    return false;
                }
                std::cout << "compact_verified mode=" << pMode << ", scenario=" << fixture.m_pName
                    << ", particles=" << fixture.m_Particles.size()
                    << ", cells=" << measured.m_CellCount << ", occupied=" << measured.m_OccupiedCells
                    << ", candidates=" << measured.m_CandidateNeighbors << ", neighbors=" << measured.m_ActualNeighbors << '\n';
            }
            else
            {
                linkedCells.swap(cells);
                linkedCounters = measured;
            }
            if (shouldBenchmark == false)
            {
                continue;
            }

            auto stationary = fixture.m_Particles;
            for (auto& particle : stationary)
            {
                particle.Velocity = {};
            }
            settings.Gravity = {};
            settings.PressureStiffness = 0.0f;
            if (Check(gpu.PrepareFixedStep(encoder, capabilities, stationary, settings, dt, source, false, neighborhood)
                == Result::Ready && gpu.DispatchFixedStep(), "SPH neighborhood benchmark warmup") == false)
            {
                return false;
            }
            constexpr std::size_t samples = 30u;
            std::array<Ref<RHIComputeTimestamp>, samples> timestamps;
            // Warmup 完了後から、構築・密度・Force・Integration が全て完了するまでを測る。
            glFinish();
            const auto initial = encoder->GetStatistics();
            const auto cpuStart = std::chrono::steady_clock::now();
            for (auto& timestamp : timestamps)
            {
                if (gpu.DispatchFixedStep(timestamp) == false)
                {
                    return false;
                }
            }
            const auto submitEnd = std::chrono::steady_clock::now();
            profile.Measure(DemoCpuProfile::Phase::Finish, [] { glFinish(); });
            const auto completed = std::chrono::steady_clock::now();
            const auto stats = encoder->GetStatistics();
            GPUSPH::PassTimestamps passTimestamps;
            if (gpu.DispatchFixedStep(passTimestamps) == false)
            {
                return false;
            }
            profile.Measure(DemoCpuProfile::Phase::Finish, [] { glFinish(); });
            std::array<double, samples> milliseconds{};
            for (std::size_t index = 0u; index < samples; ++index)
            {
                double nanoseconds = 0.0;
                if (Check(timestamps[index] != nullptr &&
                    timestamps[index]->Poll(nanoseconds) == RHIComputeReadbackStatus::Ready,
                    "SPH neighborhood benchmark timestamp") == false)
                {
                    return false;
                }
                milliseconds[index] = nanoseconds / 1.0e6;
            }
            std::sort(milliseconds.begin(), milliseconds.end());
            std::cout << "sph_neighborhood_benchmark mode=" << pMode << ", scenario=" << fixture.m_pName
                << ", samples=" << samples << ", bytes=" << gpu.GetNeighborhoodBytes()
                << ", median_ms=" << (milliseconds[samples / 2u - 1u] + milliseconds[samples / 2u]) / 2.0
                << ", p95_ms=" << milliseconds[28u] << '\n';
            std::cout << "sph_compute_benchmark mode=" << pMode << " scenario=" << fixture.m_pName
                << " count=" << fixture.m_Particles.size() << " samples=" << samples
                << " gpuMedianUs=" << ((milliseconds[samples / 2u - 1u] + milliseconds[samples / 2u]) / 2.0) * 1000.0
                << " gpuP95Us=" << milliseconds[28u] * 1000.0
                << " cpuSubmitUsPerStep=" << std::chrono::duration<double, std::micro>(submitEnd - cpuStart).count() / samples
                << " wallUsPerStep=" << std::chrono::duration<double, std::micro>(completed - cpuStart).count() / samples
                << " dispatches=" << stats.Dispatches - initial.Dispatches
                << " barriers=" << stats.BarrierCalls - initial.BarrierCalls
                << " readbackBytes=" << stats.ReadbackBytes - initial.ReadbackBytes
                << " neighborhoodBytes=" << gpu.GetNeighborhoodBytes() << '\n';
            if (Check(ReportSPHPassTimestamps(passTimestamps, pMode, fixture.m_pName), "SPH neighborhood pass timestamps") == false)
            {
                return false;
            }
            // 次の方式の正確性検証では元の物理設定を使います。
            settings = fixture.m_Settings;
            settings.StableTimeStepEnabled = false;
        }
    }
    GPUSPH overflow;
    auto constrained = capabilities;
    constrained.MaxStorageBufferBytes = 128u;
    std::array<FluidParticle, 2> particles{};
    return Check(overflow.PrepareFixedStep(encoder, constrained, particles, SPHSettings{}, dt, source, false,
        Neighborhood::CompactCell) == Result::CapacityExceeded && overflow.DispatchFixedStep() == false,
        "SPH compact capacity rejection");
}

bool CompareCFLReductions()
{
    OpenGLRHIDevice device;
    const auto encoder = device.CreateComputeCommandEncoder();
    const auto caps = device.QueryComputeCapabilities();
    auto resources = CreateRef<GPUComputeResources>(encoder, caps);
    const auto source = ReadFluidShader("GPUSPH.comp");
    const auto versionEnd = source.find('\n');
    RHIComputePipelineSpecification reductionShader;
    reductionShader.OpenGLSource = ReadFluidShader("Compute/Reduction.comp");
    if (encoder == nullptr || versionEnd == std::string::npos || reductionShader.OpenGLSource.empty())
    {
        return false;
    }
    using BindingType = RHIComputeBindingType;
    using Access = RHIComputeAccess;
    const auto makePipeline = [&](const char* pDefines, std::vector<RHIComputeBindingLayout> layout)
    {
        RHIComputePipelineSpecification shader;
        shader.OpenGLSource = source;
        shader.OpenGLSource.insert(versionEnd + 1, pDefines);
        shader.LocalSize = {64, 1, 1};
        shader.Layout = std::move(layout);
        return resources->AcquirePipeline(shader);
    };
    const auto begin = makePipeline("#define RAVEN_SPH_ADAPTIVE\n#define RAVEN_SPH_CFL_BEGIN\n",
        {{0, BindingType::StorageBuffer, Access::Read}, {4, BindingType::StorageBuffer, Access::ReadWrite}});
    const auto dedicated = makePipeline("#define RAVEN_SPH_ADAPTIVE\n#define RAVEN_SPH_CFL_REDUCE\n",
        {{0, BindingType::StorageBuffer, Access::Read}, {1, BindingType::StorageBuffer, Access::Read},
         {3, BindingType::StorageBuffer, Access::ReadWrite}, {4, BindingType::StorageBuffer, Access::ReadWrite}});
    const auto exportMotion = makePipeline("#define RAVEN_SPH_CFL_EXPORT\n",
        {{0, BindingType::StorageBuffer, Access::Read}, {1, BindingType::StorageBuffer, Access::Read},
         {2, BindingType::StorageBuffer, Access::Write}, {3, BindingType::StorageBuffer, Access::ReadWrite},
         {5, BindingType::StorageBuffer, Access::Write}});
    if (begin == nullptr || dedicated == nullptr || exportMotion == nullptr)
    {
        return false;
    }

    struct PackedParticle
    {
        std::array<float, 4> m_PositionMass;
        std::array<float, 4> m_Velocity;
    };
    static_assert(sizeof(PackedParticle) == 32);
    DemoCpuProfile profile(*encoder, "sph_cfl_reduction");
    for (const auto count : {513u, 5120u, 65537u})
    {
        // 通常の Shader と同じ std430 配列を固定入力で準備し、両経路に同じ粒子・力を渡す。
        std::array<std::array<std::uint32_t, 4>, 8> parameters{};
        parameters[1][3] = count; // dimensions.w
        parameters[3][2] = std::bit_cast<std::uint32_t>(1.0f); // dynamics.z
        std::vector<PackedParticle> particles(count);
        std::vector<std::uint32_t> force(1u + 5u * count);
        std::array<float, 2> expected{};
        for (std::uint32_t index = 0; index < count; ++index)
        {
            const float mass = index % 2u == 0u ? 1.0f : 2.0f;
            const float speed = static_cast<float>(index % 251u) / 16.0f;
            const float acceleration = static_cast<float>(index % 283u) / 8.0f;
            particles[index] = {{0.0f, 0.0f, 0.0f, mass}, {speed, 0.0f, 0.0f, 0.0f}};
            force[1u + count + 4u * index] = std::bit_cast<std::uint32_t>(mass * acceleration);
            expected[0] = std::max(expected[0], speed);
            expected[1] = std::max(expected[1], acceleration);
        }
        const auto settings = encoder->CreateStorageBuffer(sizeof(parameters), parameters.data());
        const auto states = encoder->CreateStorageBuffer(particles.size() * sizeof(PackedParticle), particles.data());
        const auto dynamics = encoder->CreateStorageBuffer(force.size() * sizeof(force[0]), force.data());
        const auto time = encoder->CreateStorageBuffer(8 * sizeof(std::uint32_t), nullptr);
        const auto speeds = encoder->CreateStorageBuffer(count * sizeof(float), nullptr);
        const auto accelerations = encoder->CreateStorageBuffer(count * sizeof(float), nullptr);
        GPUParallelReduction speedMax(resources, caps);
        GPUParallelReduction accelerationMax(resources, caps);
        if (Check(settings != nullptr && states != nullptr && dynamics != nullptr && time != nullptr &&
            speeds != nullptr && accelerations != nullptr &&
            speedMax.Prepare(reductionShader, count, GPUReductionType::Float32, GPUReductionOperation::Max) &&
            accelerationMax.Prepare(reductionShader, count, GPUReductionType::Float32, GPUReductionOperation::Max),
            "CFL reduction inputs and plans") == false)
        {
            return false;
        }
        const RHIComputeExtent groups{1u + (count - 1u) / 64u, 1, 1};
        const RHIComputeBinding beginBindings[] = {{0, settings}, {4, time}};
        const RHIComputeBinding dedicatedBindings[] = {{0, settings}, {1, states}, {3, dynamics}, {4, time}};
        const RHIComputeBinding exportBindings[] = {
            {0, settings}, {1, states}, {2, speeds}, {3, dynamics}, {5, accelerations}
        };
        for (const bool isCommon : {false, true})
        {
            constexpr std::size_t WarmupCount = 5;
            std::array<double, 30> samples{};
            for (std::size_t sample = 0; sample < samples.size() + WarmupCount; ++sample)
            {
                const bool isPrepared = isCommon ? speedMax.PrepareScratch() && accelerationMax.PrepareScratch() :
                    encoder->Dispatch(begin, beginBindings, {1, 1, 1}) && encoder->Barrier(RHIComputeConsumer::Storage);
                Ref<RHIComputeTimestamp> timestamp;
                const auto record = [&](RHIComputeCommandEncoder& commands)
                {
                    if (isCommon == false)
                    {
                        return commands.Dispatch(dedicated, dedicatedBindings, groups);
                    }
                    return commands.Dispatch(exportMotion, exportBindings, groups) &&
                        commands.Barrier(RHIComputeConsumer::Storage) &&
                        speedMax.Record(commands, speeds) && accelerationMax.Record(commands, accelerations);
                };
                if (Check(isPrepared && encoder->MeasureGpuWork(record, timestamp) && timestamp != nullptr,
                    "measure CFL reduction") == false)
                {
                    return false;
                }
                // 検証側だけでサンプルを区切り、Scratch の再取得と Timestamp の観測を計測区間外に置く。
                glFinish();
                double nanoseconds = 0.0;
                if (Check(timestamp->Poll(nanoseconds) == RHIComputeReadbackStatus::Ready, "CFL timestamp") == false)
                {
                    return false;
                }
                if (sample >= WarmupCount)
                {
                    samples[sample - WarmupCount] = nanoseconds / 1000.0;
                }
            }
            if (encoder->Barrier(RHIComputeConsumer::BufferReadback) == false)
            {
                return false;
            }
            for (std::size_t component = 0; component < expected.size(); ++component)
            {
                const auto& buffer = isCommon ? (component == 0 ? speedMax.GetResult() : accelerationMax.GetResult()) : time;
                const std::size_t offset = isCommon ? 0 : (5 + component) * sizeof(float);
                std::vector<std::byte> bytes;
                if (Check(ReadBuffer(encoder->RequestBufferReadback(buffer, offset, sizeof(float)), bytes, profile) &&
                    bytes.size() == sizeof(float), "read CFL maxima") == false)
                {
                    return false;
                }
                float actual = 0.0f;
                std::memcpy(&actual, bytes.data(), sizeof(float));
                if (Check(actual == expected[component], "CFL maximum matches reference") == false)
                {
                    return false;
                }
            }
            std::ranges::sort(samples);
            std::cout << "CFL reduction count=" << count << " path=" << (isCommon ? "export+common" : "dedicated")
                << " gpuMedianUs=" << (samples[14] + samples[15]) / 2.0 << " gpuP95Us=" << samples[28] << '\n';
        }
    }
    return true;
}

bool VerifySPHDensity()
{
    OpenGLRHIDevice device;
    const auto encoder = device.CreateComputeCommandEncoder();
    const auto capabilities = device.QueryComputeCapabilities();
    const auto source = ReadFluidShader("GPUSPH.comp");
    SPHSettings settings;
    SPHSolver cpu(settings);
    GPUSPH gpu;
    std::cout << "OpenGL: " << glGetString(GL_RENDERER) << '\n';

    using Result = GPUSPH::PrepareResult;
    const auto statistics = encoder == nullptr ? RHIComputeStatistics{} : encoder->GetStatistics();
    Ref<RHIComputeTimestamp> unusedTimestamp;
    if (Check(gpu.Prepare(encoder, capabilities, {}, settings.SmoothingRadius, source) == Result::Ready
        && gpu.DispatchDensity(unusedTimestamp) && !gpu.RequestDensityReadback()
        && encoder->GetStatistics().Dispatches == statistics.Dispatches, "SPH empty input") == false)
    {
        return false;
    }

    DemoCpuProfile profile(*encoder, "sph_test");
    const auto compare = [&](const char* name, std::vector<FluidParticle> particles, const SPHSettings& caseSettings)
    {
        if (Check(gpu.Prepare(encoder, capabilities, particles, caseSettings.SmoothingRadius, source) == Result::Ready,
            name) == false)
        {
            return false;
        }
        constexpr std::size_t iterations = 5u;
        Ref<RHIComputeTimestamp> warmup;
        if (gpu.DispatchDensity(warmup) == false)
        {
            return false;
        }
        std::array<Ref<RHIComputeTimestamp>, iterations> timestamps;
        const auto prior = encoder->GetStatistics();
        const auto gpuStart = std::chrono::steady_clock::now();
        for (auto& timestamp : timestamps)
        {
            if (gpu.DispatchDensity(timestamp) == false)
            {
                return false;
            }
        }
        // Timestamp取得が未対応でも検証できるよう、読み戻しを含まない同期経過時間を保持します。
        profile.Measure(DemoCpuProfile::Phase::Finish, [] { glFinish(); });
        const double gpuWallMs = std::chrono::duration<double, std::milli>(
            std::chrono::steady_clock::now() - gpuStart).count() / iterations;
        const auto ticket = gpu.RequestDensityReadback();
        std::vector<std::byte> bytes;
        std::vector<float> densities(particles.size());
        if (Check(ReadBuffer(ticket, bytes, profile) && GPUSPH::DecodeDensity(bytes, densities)
            && encoder->GetStatistics().Readbacks == prior.Readbacks + 1u, name) == false)
        {
            return false;
        }

        SPHSolver caseCpu(caseSettings);
        caseCpu.ComputeDensity(particles);
        const auto start = std::chrono::steady_clock::now();
        for (std::size_t iteration = 0u; iteration < iterations; ++iteration)
        {
            caseCpu.ComputeDensity(particles);
        }
        const double cpuMs = std::chrono::duration<double, std::milli>(
            std::chrono::steady_clock::now() - start).count() / iterations;

        double gpuNs = 0.0;
        bool hasTimestamps = true;
        const auto timestampDeadline = std::chrono::steady_clock::now() + std::chrono::seconds(1);
        for (const auto& timestamp : timestamps)
        {
            double value = 0.0;
            if (timestamp == nullptr)
            {
                hasTimestamps = false;
                break;
            }
            auto timestampStatus = timestamp->Poll(value);
            while (timestampStatus == RHIComputeReadbackStatus::Pending
                && std::chrono::steady_clock::now() < timestampDeadline)
            {
                std::this_thread::sleep_for(std::chrono::milliseconds(1));
                timestampStatus = timestamp->Poll(value);
            }
            if (timestampStatus != RHIComputeReadbackStatus::Ready)
            {
                hasTimestamps = false;
                break;
            }
            gpuNs += value;
        }
        const double gpuMs = hasTimestamps ? gpuNs / (1.0e6 * iterations) : gpuWallMs;
        float maxAbsoluteError = 0.0f;
        float maxRelativeError = 0.0f;
        for (std::size_t index = 0u; index < particles.size(); ++index)
        {
            const float expected = particles[index].Density;
            const float error = std::abs(densities[index] - expected);
            const float relativeError = error / std::max(1.0f, std::abs(expected));
            if (Check(std::isfinite(densities[index]) && relativeError <= 2.0e-4f, name) == false)
            {
                std::cerr << "particle=" << index << " expected=" << expected << " actual=" << densities[index] << '\n';
                return false;
            }
            maxAbsoluteError = std::max(maxAbsoluteError, error);
            maxRelativeError = std::max(maxRelativeError, relativeError);
        }
        std::cout << name << ", particles=" << particles.size() << ", cpu_ms=" << cpuMs
            << ", gpu_ms=" << gpuMs << ", gpu_timer=" << (hasTimestamps ? "timestamp" : "wall")
            << ", max_abs_error=" << maxAbsoluteError << ", max_rel_error=" << maxRelativeError << '\n';
        return true;
    };

    std::vector<FluidParticle> boundary(5u);
    boundary[0].Position.x = -0.2f;
    boundary[1].Position.x = std::nextafter(-0.2f, 0.0f);
    boundary[2].Position.x = -0.1f;
    boundary[3].Position.x = 0.0f;
    boundary[4].Position.x = 0.1f;
    boundary[4].Mass = -1.0f;
    if (compare("single", std::vector<FluidParticle>(1u), settings) == false ||
        compare("boundary", boundary, settings) == false)
    {
        return false;
    }
    const auto fixtures = MakeSPHValidationFixtures();
    const auto regenerated = MakeSPHValidationFixtures();
    for (std::size_t index = 0u; index < fixtures.size(); ++index)
    {
        const auto& fixture = fixtures[index];
        const auto hash = SPHInitialParticleHash(fixture.m_Particles);
        if (Check(fixture.m_Particles.size() == regenerated[index].m_Particles.size() &&
            hash == SPHInitialParticleHash(regenerated[index].m_Particles), "SPH initial state reproducibility") == false ||
            compare(fixture.m_pName, fixture.m_Particles, fixture.m_Settings) == false ||
            VerifySPHFixtureStep(gpu, encoder, capabilities, source, fixture, profile) == false)
        {
            return false;
        }
        std::cout << "sph_fixture=" << fixture.m_pName << ", particles=" << fixture.m_Particles.size()
            << ", initial_hash=" << hash << ", sparse_seed=" << SPHSparseSeed << '\n';
    }
    std::vector<FluidParticle> overCapacity(2u);
    overCapacity[1].Position = {100.0f, 100.0f, 100.0f};
    if (Check(gpu.Prepare(encoder, capabilities, overCapacity, settings.SmoothingRadius, source)
        == Result::CapacityExceeded && gpu.DispatchDensity(unusedTimestamp) == false
        && !gpu.RequestDensityReadback(), "SPH capacity detection") == false)
    {
        return false;
    }
    cpu.ComputeDensity(overCapacity);
    return Check(std::isfinite(overCapacity[0].Density) && overCapacity[0].Density > 0.0f
        && overCapacity[0].Density == overCapacity[1].Density, "SPH CPU fallback")
        && VerifySPHFixedSteps(encoder, capabilities, source, profile)
        && VerifySPHAdaptiveFrame(encoder, capabilities, source, profile)
        && VerifySPHFallback(encoder, capabilities, source)
        && VerifySPHExecution(encoder, capabilities, source)
        && VerifyCompactSPH(encoder, capabilities, source, profile)
        && (IsPassProfilingEnabled("RAVEN_SPH_EXECUTION_BENCHMARK") == false ||
            MeasureSPHExecution({encoder, capabilities, source}))
        && (IsPassProfilingEnabled("RAVEN_GPU_FLUID_COUNTERS") == false ||
            VerifySPHNeighborhoodCounters(encoder, capabilities, source, profile));
}

bool Run(GLFWwindow& window, bool verify)
{
    OpenGLRHIDevice device;
    const auto encoder = device.CreateComputeCommandEncoder();
    const auto sphere = DenseSDFSource::CreateSphere({}, SphereRadius);
    DemoRenderer renderer;
    if (Check(encoder != nullptr && sphere.has_value() && renderer.Init(), "OpenGL 4.3 pipelines") == false)
    {
        return false;
    }
    DemoCpuProfile profile(*encoder, verify ? "grid_fluid_test" : "grid_fluid_demo");
    std::vector<Vec3> seeds;
    for (int y = -4; y <= 4; ++y)
    {
        for (int x = 0; x < 5; ++x)
        {
            seeds.emplace_back(-1.15f - 0.08f * static_cast<float>(x), 0.045f * static_cast<float>(y), 0);
        }
    }
    GPUGridFluidSettings settings;
    settings.Viscosity = 0.05f;
    settings.InitialVelocity = {1.2f, 0, 0};
    settings.Acceleration = {0.06f, 0, 0};
    settings.ParticleRadius = ParticleRadius;
    if (verify)
    {
        if (IsFluidBenchmarkEnabled())
        {
            std::cout << "fluid_benchmark_case mode=grid, scenario=verification, particles=" << seeds.size()
                << ", dt=" << settings.FixedStep << ", viscosity=" << settings.Viscosity
                << ", initial_velocity=" << settings.InitialVelocity.x << '/' << settings.InitialVelocity.y
                << '/' << settings.InitialVelocity.z << ", acceleration=" << settings.Acceleration.x
                << '/' << settings.Acceleration.y << '/' << settings.Acceleration.z
                << ", particle_radius=" << settings.ParticleRadius
                << ", sdf_radius=" << SphereRadius << ", grid_size=" << DemoGrid.Size[0] << '/'
                << DemoGrid.Size[1] << '/' << DemoGrid.Size[2]
                << ", grid_spacing=" << DemoGrid.Spacing.x << '/' << DemoGrid.Spacing.y << '/' << DemoGrid.Spacing.z
                << ", grid_origin=" << DemoGrid.Origin.x << '/' << DemoGrid.Origin.y << '/' << DemoGrid.Origin.z << '\n';
        }
        return Verify(window, encoder, renderer, *sphere, settings, seeds, profile) &&
            Check(VerifyThermalVelocity(encoder, *sphere, seeds, profile), "completed velocity snapshot and conservative heat advection");
    }
    Simulation simulation;
    if (simulation.Init(encoder, *sphere, settings, seeds) == false)
    {
        return false;
    }
    glfwSwapInterval(1);
    double previous = glfwGetTime();
    double accumulator = 0.0;
    bool shouldCaptureProfile = IsPassProfilingEnabled("RAVEN_GPU_GRID_FLUID_PROFILE");
    std::optional<GPUGridFluid::StepTimestamps> timestamps;
    while (glfwWindowShouldClose(&window) == GLFW_FALSE)
    {
        glfwPollEvents();
        if (glfwGetKey(&window, GLFW_KEY_ESCAPE) == GLFW_PRESS)
        {
            break;
        }
        const double now = glfwGetTime();
        accumulator += std::min(now - previous, 0.10);
        previous = now;
        // 発行したフレームでは照会せず、GPUが処理を続けられるようにします。
        if (timestamps.has_value() && ReportGridFluidTimestamps(*timestamps, "resident_render"))
        {
            timestamps.reset();
        }
        while (accumulator >= FixedStep)
        {
            if (shouldCaptureProfile)
            {
                simulation.Solver.ProfileNextStep();
            }
            simulation.World.StepSimulation(FixedStep);
            if (shouldCaptureProfile)
            {
                timestamps = simulation.Solver.TakeStepTimestamps();
                shouldCaptureProfile = false;
            }
            accumulator -= FixedStep;
        }
        if (simulation.Solver.IsReady() == false || profile.Measure(DemoCpuProfile::Phase::Draw, [&]
            {
                return renderer.Draw(window, simulation, static_cast<int>(seeds.size()));
            }) == false)
        {
            return false;
        }
        profile.Measure(DemoCpuProfile::Phase::Swap, [&] { glfwSwapBuffers(&window); });
    }
    return true;
}
} // namespace

int RunGPUSPHRenderDemo(bool verify)
{
    if (Check(glfwInit() == GLFW_TRUE, "GLFW initialization") == false)
    {
        return 1;
    }
    glfwWindowHint(GLFW_CONTEXT_VERSION_MAJOR, 4);
    glfwWindowHint(GLFW_CONTEXT_VERSION_MINOR, 3);
    glfwWindowHint(GLFW_OPENGL_PROFILE, GLFW_OPENGL_CORE_PROFILE);
    glfwWindowHint(GLFW_VISIBLE, verify ? GLFW_FALSE : GLFW_TRUE);
    GLFWwindow* pWindow = glfwCreateWindow(640, 640, "Raven GPU SPH", nullptr, nullptr);
    bool successful = false;
    if (Check(pWindow != nullptr, "OpenGL 4.3 context"))
    {
        glfwMakeContextCurrent(pWindow);
        successful = Check(gladLoadGLLoader(reinterpret_cast<GLADloadproc>(glfwGetProcAddress)) != 0,
            "OpenGL loader") && RunSPHResidentRender(*pWindow, verify);
        // 描画・Computeリソースは同じContextがcurrentのまま破棄されています。
        glfwDestroyWindow(pWindow);
    }
    glfwTerminate();
    if (verify && successful)
    {
        std::cout << "[PASS] GPU SPH resident render\n";
    }
    return successful ? 0 : 1;
}

int RunGPUSPHVerification()
{
    if (Check(glfwInit() == GLFW_TRUE, "GLFW initialization") == false)
    {
        return 1;
    }
    glfwWindowHint(GLFW_CONTEXT_VERSION_MAJOR, 4);
    glfwWindowHint(GLFW_CONTEXT_VERSION_MINOR, 3);
    glfwWindowHint(GLFW_OPENGL_PROFILE, GLFW_OPENGL_CORE_PROFILE);
    glfwWindowHint(GLFW_VISIBLE, GLFW_FALSE);
    GLFWwindow* pWindow = glfwCreateWindow(32, 32, "Raven GPU SPH verification", nullptr, nullptr);
    bool successful = false;
    if (Check(pWindow != nullptr, "OpenGL 4.3 context"))
    {
        glfwMakeContextCurrent(pWindow);
        successful = Check(gladLoadGLLoader(reinterpret_cast<GLADloadproc>(glfwGetProcAddress)) != 0,
            "OpenGL loader") && VerifySPHDensity();
        if (successful && IsPassProfilingEnabled("RAVEN_SPH_CFL_REDUCTION_BENCHMARK"))
        {
            successful = CompareCFLReductions();
        }
        glfwDestroyWindow(pWindow);
    }
    glfwTerminate();
    if (successful == true)
    {
        std::cout << "[PASS] GPU SPH Density / fixed step / adaptive CFL / fallback verification\n";
    }
    return successful ? 0 : 1;
}

int RunGPUGridFluidDemo(bool verify)
{
    if (glfwInit() != GLFW_TRUE)
    {
        return 1;
    }
    glfwWindowHint(GLFW_CONTEXT_VERSION_MAJOR, 4);
    glfwWindowHint(GLFW_CONTEXT_VERSION_MINOR, 3);
    glfwWindowHint(GLFW_OPENGL_PROFILE, GLFW_OPENGL_CORE_PROFILE);
    glfwWindowHint(GLFW_VISIBLE, verify ? GLFW_FALSE : GLFW_TRUE);
    GLFWwindow* window = glfwCreateWindow(640, 640, "Raven GPU Grid Fluid and SDF", nullptr, nullptr);
    bool successful = false;
    if (window != nullptr)
    {
        glfwMakeContextCurrent(window);
        successful = gladLoadGLLoader(reinterpret_cast<GLADloadproc>(glfwGetProcAddress)) != 0 && Run(*window, verify);
        glfwDestroyWindow(window);
    }
    glfwTerminate();
    if (verify && successful)
    {
        std::cout << "[PASS] GPU Grid Fluid / SDF integration\n";
    }
    return successful ? 0 : 1;
}
} // namespace Raven::ph
