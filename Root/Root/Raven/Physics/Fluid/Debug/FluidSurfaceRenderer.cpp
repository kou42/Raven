#include "Raven/Physics/Fluid/Debug/FluidSurfaceRenderer.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <deque>
#include <functional>
#include <iostream>
#include <utility>
#include <vector>

#include "Raven/Assets/RHIShaderAsset.h"
#include "Raven/Math/MathVector.h"
#include "Raven/Physics/Fluid/FluidParticle.h"
#include "Raven/Renderer/Renderer.h"
#include "Raven/Renderer/RHI/RHICompute.h"
#include "Raven/Renderer/RHI/RHIDevice.h"
#include "Raven/Renderer/RHI/RHIOffscreenRenderTarget.h"
#include "Raven/Renderer/RHI/RHISceneEffect.h"
#include "Raven/Renderer/RHI/RHISceneFrameLifecycle.h"

namespace Raven::ph
{
namespace
{
// 平滑化の幅は画素単位で決まります。作業用の画像の高さに上限を設け、画面を大きくしても
// 粒のつなぎ目が同じようにならされ、計算量も増え続けないようにします。
constexpr std::uint32_t MaximumTargetHeight = 540u;
constexpr int SmoothingIterations = 50;
// GPUの完了を待たずに読めるよう、結果待ちの計測をこの数まで重ねます。
constexpr std::size_t MaximumPendingTimings = 4u;
// Main、Scene View、Game Viewの大きさが異なる場合も、毎Frame作り直さずに済む数です。
constexpr std::size_t MaximumTargetSets = 3u;
constexpr std::uint32_t VerticesPerParticle = 4u;
constexpr std::uint32_t IndicesPerParticle = 6u;
constexpr std::array<float, 4> EmptyColor{};

// 粒子1個を、視点へ向けた正方形の4頂点に展開します。
struct ParticleVertex
{
    math::Vec3 Center;
    math::Vec2 Corner;
};

// 1つのViewに必要な途中の画像です。
struct TargetSet
{
    std::uint32_t Width = 0u;
    std::uint32_t Height = 0u;
    // 粒子の前後関係を決めるため、ParticleDepthだけが深度を持ちます。
    Ref<RHIOffscreenRenderTarget> ParticleDepth;
    Ref<RHIOffscreenRenderTarget> Thickness;
    // 平滑化で読み書きを交互に入れ替えます。
    std::array<Ref<RHIOffscreenRenderTarget>, 2u> SmoothDepth;

    bool IsUsable(const RHIContextIdentity& identity) const
    {
        const auto isUsable = [&identity](const Ref<RHIOffscreenRenderTarget>& target)
        {
            return target != nullptr && target->IsValid() == true && target->IsCompatibleWith(identity) == true;
        };
        return isUsable(ParticleDepth) == true && isUsable(Thickness) == true &&
            std::all_of(SmoothDepth.begin(), SmoothDepth.end(), isUsable) == true;
    }
};

struct SurfacePipelines
{
    Ref<RHIGraphicsPipeline> Depth;
    Ref<RHIGraphicsPipeline> Thickness;
    Ref<RHIGraphicsPipeline> Smooth;
    Ref<RHIGraphicsPipeline> Composite;
};

struct SurfaceShaders
{
    Ref<RHIShaderAsset> ParticleVertex;
    Ref<RHIShaderAsset> ScreenVertex;
    Ref<RHIShaderAsset> Depth;
    Ref<RHIShaderAsset> Thickness;
    Ref<RHIShaderAsset> Smooth;
    Ref<RHIShaderAsset> Composite;
};

struct SurfaceTiming
{
    Ref<RHIComputeTimestamp> Passes;
    Ref<RHIComputeTimestamp> Composite;
};
}

// GPU Resourceと状態です。FluidSurfaceRendererと、登録・準備済みの描画が共有します。
class FluidSurfaceResources
{
public:
    explicit FluidSurfaceResources(float particleRadius)
        : m_ParticleRadius(particleRadius)
    {
    }

    float GetParticleRadius() const { return m_ParticleRadius; }
    FluidSurfaceState GetState() const { return m_State; }
    const std::string& GetFailureReason() const { return m_FailureReason; }

    void Retry()
    {
        if (m_State == FluidSurfaceState::Unavailable)
        {
            m_State = FluidSurfaceState::Pending;
            m_FailureReason.clear();
        }
    }

    void Fail(const std::string& reason)
    {
        if (m_State == FluidSurfaceState::Unavailable)
        {
            return;
        }
        m_State = FluidSurfaceState::Unavailable;
        m_FailureReason = reason;
        // 途中まで生成したResourceを残さず、やり直すときは最初から生成します。
        m_Shaders = {};
        m_Pipelines = {};
        m_TargetSets.clear();
        m_IndexBuffer.reset();
        m_IndexedParticles = 0u;
        std::cerr << "[FluidSurface] Water surface is unavailable: " << reason << ". Showing particles instead.\n";
    }

    // 必要な形式への対応と生成の結果だけで可否を決め、Backendの種類では判定しません。
    bool Prepare(RHIDevice& device, std::uint32_t width, std::uint32_t height, TargetSet& outTargets)
    {
        const char* pFailure = LoadShaders(device.GetBackend()) == false ? "shaders could not be loaded" :
            AcquireTargets(device, width, height, outTargets) == false ?
                "R32F/R16F render targets are not supported or could not be created" :
            CreatePipelines(device) == false ? "graphics pipelines could not be created" :
            device.PrepareSceneTextures({ outTargets.ParticleDepth->GetColorAttachment(),
                outTargets.Thickness->GetColorAttachment(), outTargets.SmoothDepth[0]->GetColorAttachment(),
                outTargets.SmoothDepth[1]->GetColorAttachment() }, m_Pipelines.Composite) == false ?
                "textures could not be bound" : nullptr;
        if (pFailure != nullptr)
        {
            Fail(pFailure);
            return false;
        }
        m_State = FluidSurfaceState::Ready;
        return true;
    }

    const SurfacePipelines& GetPipelines() const { return m_Pipelines; }

    // 粒子の数が増えたときだけ作り直します。内容は粒子の位置によりません。
    Ref<RHIBuffer> GetIndexBuffer(RHIDevice& device, std::size_t particleCount)
    {
        if (m_IndexBuffer != nullptr && m_IndexedParticles >= particleCount &&
            m_IndexBuffer->IsCompatibleWith(device.GetIdentity()) == true)
        {
            return m_IndexBuffer;
        }
        std::vector<std::uint32_t> indices;
        indices.reserve(particleCount * IndicesPerParticle);
        for (std::uint32_t particle = 0u; particle < particleCount; ++particle)
        {
            const std::uint32_t first = particle * VerticesPerParticle;
            for (const std::uint32_t corner : { 0u, 1u, 2u, 0u, 2u, 3u })
            {
                indices.push_back(first + corner);
            }
        }
        RHIBufferSpecification specification{};
        specification.Size = indices.size() * sizeof(std::uint32_t);
        specification.Usage = RHIBufferUsage::Index;
        specification.MemoryUsage = RHIMemoryUsage::Static;
        specification.DebugName = "Fluid Surface Index Buffer";
        m_IndexBuffer = device.CreateBuffer(specification, indices.data());
        m_IndexedParticles = m_IndexBuffer != nullptr ? particleCount : 0u;
        return m_IndexBuffer;
    }

    bool CanStartTiming()
    {
        CollectTimings();
        return m_PendingTimings.size() < MaximumPendingTimings;
    }

    void AddTiming(SurfaceTiming timing)
    {
        // 片方でも計測できなかった場合、短い値を合計として表示しません。
        if (timing.Passes != nullptr && timing.Composite != nullptr)
        {
            m_PendingTimings.push_back(std::move(timing));
        }
    }

    double GetGpuMilliseconds()
    {
        CollectTimings();
        return m_GpuMilliseconds;
    }

private:
    void CollectTimings()
    {
        while (m_PendingTimings.empty() == false)
        {
            double passes = 0.0;
            double composite = 0.0;
            const RHIComputeReadbackStatus passesStatus = m_PendingTimings.front().Passes->Poll(passes);
            const RHIComputeReadbackStatus compositeStatus = m_PendingTimings.front().Composite->Poll(composite);
            if (passesStatus == RHIComputeReadbackStatus::Pending || compositeStatus == RHIComputeReadbackStatus::Pending)
            {
                return;
            }
            if (passesStatus == RHIComputeReadbackStatus::Ready && compositeStatus == RHIComputeReadbackStatus::Ready)
            {
                m_GpuMilliseconds = (passes + composite) * 1.0e-6;
            }
            m_PendingTimings.pop_front();
        }
    }

    bool LoadShaders(RHIBackend backend)
    {
        if (m_Shaders.Composite != nullptr && m_Shaders.Composite->GetBackend() == backend)
        {
            return true;
        }
        const auto load = [backend](const std::string& name, const char* pStage, const char* pDirectX12Name)
        {
            const std::string root = "Raven/Assets/Shaders/";
            const bool isVertex = pStage[0] == 'v';
            RHIShaderAssetSpecification specification;
            specification.OpenGLPath = root + (isVertex == true ? "Vertex/" : "Fragment/") + name + "." + pStage;
            specification.VulkanPath = root + "Vulkan/" + name + "." + pStage + ".spv";
            specification.DirectX12Path = root + "DirectX12/FluidSurface." + pDirectX12Name + ".dxil";
            return RHIShaderAssetManager{}.Load(specification, backend);
        };
        SurfaceShaders shaders;
        shaders.ParticleVertex = load("FluidSurfaceParticle", "vert", "particle.vs");
        shaders.ScreenVertex = load("FluidSurfaceScreen", "vert", "screen.vs");
        shaders.Depth = load("FluidSurfaceDepth", "frag", "depth.ps");
        shaders.Thickness = load("FluidSurfaceThickness", "frag", "thickness.ps");
        shaders.Smooth = load("FluidSurfaceSmooth", "frag", "smooth.ps");
        shaders.Composite = load("FluidSurfaceComposite", "frag", "composite.ps");
        for (const auto* pShader : { &shaders.ParticleVertex, &shaders.ScreenVertex, &shaders.Depth,
            &shaders.Thickness, &shaders.Smooth, &shaders.Composite })
        {
            if (*pShader == nullptr || (*pShader)->IsValid() == false)
            {
                return false;
            }
        }
        m_Shaders = std::move(shaders);
        return true;
    }

    bool AcquireTargets(RHIDevice& device, std::uint32_t width, std::uint32_t height, TargetSet& outTargets)
    {
        const RHIContextIdentity identity = device.GetIdentity();
        std::erase_if(m_TargetSets, [&identity](const TargetSet& set) { return set.IsUsable(identity) == false; });
        const auto found = std::find_if(m_TargetSets.begin(), m_TargetSets.end(),
            [width, height](const TargetSet& set) { return set.Width == width && set.Height == height; });
        if (found != m_TargetSets.end())
        {
            // 最近使った順に並べ、使われない大きさを先に解放します。
            std::rotate(m_TargetSets.begin(), found, found + 1);
            outTargets = m_TargetSets.front();
            return true;
        }

        const auto create = [&](RHITextureFormat format, bool hasDepth, const char* pName)
        {
            RHIOffscreenRenderTargetSpecification specification{};
            specification.Width = width;
            specification.Height = height;
            specification.ColorFormat = format;
            specification.EnableDepth = hasDepth;
            specification.ClearColor = EmptyColor;
            specification.DebugName = pName;
            return device.SupportsOffscreenRenderTarget(specification) == true ?
                device.CreateOffscreenRenderTarget(specification) : nullptr;
        };
        TargetSet targets;
        targets.Width = width;
        targets.Height = height;
        targets.ParticleDepth = create(RHITextureFormat::R32F, true, "Fluid Surface Particle Depth");
        targets.Thickness = create(RHITextureFormat::R16F, false, "Fluid Surface Thickness");
        for (auto& target : targets.SmoothDepth)
        {
            target = create(RHITextureFormat::R32F, false, "Fluid Surface Smooth Depth");
        }
        if (targets.IsUsable(identity) == false)
        {
            return false;
        }
        m_TargetSets.insert(m_TargetSets.begin(), targets);
        if (m_TargetSets.size() > MaximumTargetSets)
        {
            m_TargetSets.pop_back();
        }
        outTargets = std::move(targets);
        return true;
    }

    // Resizeや描画先の変更で使えなくなったPipelineは、Device側のCacheが作り直します。
    bool CreatePipelines(RHIDevice& device)
    {
        RHIGraphicsPipelineTarget view{};
        if (device.GetGraphicsPipelineTarget(view) == false || view.DepthFormat == RHIDepthFormat::None)
        {
            return false;
        }

        RHIGraphicsPipelineSpecification particles{};
        particles.VertexShader = m_Shaders.ParticleVertex->GetBinary();
        particles.BindingLayout = RHIGraphicsBindingLayout::ScreenPass;
        particles.Topology = PrimitiveTopology::Triangles;
        particles.Cull = CullMode::None;
        particles.VertexBindings = { { 0u, static_cast<std::uint32_t>(sizeof(ParticleVertex)) } };
        particles.VertexAttributes = {
            { 0u, 0u, ShaderDataType::Float3, static_cast<std::uint32_t>(offsetof(ParticleVertex, Center)) },
            { 2u, 0u, ShaderDataType::Float2, static_cast<std::uint32_t>(offsetof(ParticleVertex, Corner)) }
        };

        RHIGraphicsPipelineSpecification depth = particles;
        depth.FragmentShader = m_Shaders.Depth->GetBinary();
        depth.ColorFormat = RHIColorFormat::R32Float;
        depth.DepthFormat = view.DepthFormat;
        depth.DepthTest = true;
        depth.DepthWrite = true;
        depth.DepthCompare = DepthCompareOperator::Less;
        depth.DebugName = "Fluid Surface Depth";

        RHIGraphicsPipelineSpecification thickness = particles;
        thickness.FragmentShader = m_Shaders.Thickness->GetBinary();
        thickness.ColorFormat = RHIColorFormat::R16Float;
        thickness.DepthTest = false;
        thickness.DepthWrite = false;
        thickness.Blend = true;
        thickness.BlendMode = RHIBlendMode::Additive;
        thickness.DebugName = "Fluid Surface Thickness";

        RHIGraphicsPipelineSpecification smooth{};
        smooth.VertexShader = m_Shaders.ScreenVertex->GetBinary();
        smooth.FragmentShader = m_Shaders.Smooth->GetBinary();
        smooth.BindingLayout = RHIGraphicsBindingLayout::ScreenPass;
        smooth.Topology = PrimitiveTopology::Triangles;
        smooth.Cull = CullMode::None;
        smooth.ColorFormat = RHIColorFormat::R32Float;
        smooth.DepthTest = false;
        smooth.DepthWrite = false;
        smooth.DebugName = "Fluid Surface Smooth";

        RHIGraphicsPipelineSpecification composite = smooth;
        composite.FragmentShader = m_Shaders.Composite->GetBinary();
        composite.ColorFormat = view.ColorFormat;
        composite.DepthFormat = view.DepthFormat;
        composite.SampleCount = view.SampleCount;
        composite.DepthTest = true;
        composite.DepthWrite = true;
        composite.DepthCompare = DepthCompareOperator::Less;
        composite.Blend = true;
        composite.AlphaBlend = RHIAlphaBlendMode::SourceAlphaWeighted;
        composite.DebugName = "Fluid Surface Composite";

        SurfacePipelines pipelines;
        pipelines.Depth = device.CreateGraphicsPipeline(depth);
        pipelines.Thickness = device.CreateGraphicsPipeline(thickness);
        pipelines.Smooth = device.CreateGraphicsPipeline(smooth);
        pipelines.Composite = device.CreateGraphicsPipeline(composite);
        if (pipelines.Depth == nullptr || pipelines.Thickness == nullptr || pipelines.Smooth == nullptr ||
            pipelines.Composite == nullptr)
        {
            return false;
        }
        m_Pipelines = std::move(pipelines);
        return true;
    }

    float m_ParticleRadius = 0.0f;
    FluidSurfaceState m_State = FluidSurfaceState::Pending;
    std::string m_FailureReason;
    SurfaceShaders m_Shaders;
    SurfacePipelines m_Pipelines;
    std::vector<TargetSet> m_TargetSets;
    Ref<RHIBuffer> m_IndexBuffer;
    std::size_t m_IndexedParticles = 0u;
    std::deque<SurfaceTiming> m_PendingTimings;
    double m_GpuMilliseconds = -1.0;
};

namespace
{
// GPU Resourceを準備し終えた、1つのView分の描画です。
class FluidSurfaceFrame final : public RHISceneEffectFrame
{
public:
    Ref<FluidSurfaceResources> Resources;
    TargetSet Targets;
    SurfacePipelines Pipelines;
    Ref<RHIBuffer> VertexBuffer;
    Ref<RHIBuffer> IndexBuffer;
    std::uint32_t IndexCount = 0u;
    RHIScreenPassConstants Constants{};

    bool RecordPasses(RHISceneCommandList& commands) override
    {
        m_IsTiming = Resources->CanStartTiming();
        return Measure(commands, m_Timing.Passes, [this](RHISceneCommandList& target)
            {
                return DrawParticles(target, Targets.ParticleDepth, Pipelines.Depth) == true &&
                    DrawParticles(target, Targets.Thickness, Pipelines.Thickness) == true &&
                    SmoothDepth(target) == true;
            });
    }

    bool RecordComposite(RHISceneCommandList& commands) override
    {
        const bool recorded = Measure(commands, m_Timing.Composite, [this](RHISceneCommandList& target)
            {
                return target.BindPipeline(Pipelines.Composite) == true &&
                    target.BindScreenPass(m_SmoothedDepth, Targets.Thickness->GetColorAttachment(), Constants) == true &&
                    target.Draw(3u) == true;
            });
        if (recorded == true)
        {
            Resources->AddTiming(std::exchange(m_Timing, {}));
        }
        return recorded;
    }

private:
    bool Measure(RHISceneCommandList& commands, Ref<RHIComputeTimestamp>& timestamp,
        const std::function<bool(RHISceneCommandList&)>& work) const
    {
        return m_IsTiming == true ? commands.MeasureGpuTime(work, timestamp) : work(commands);
    }

    bool DrawParticles(RHISceneCommandList& commands, const Ref<RHIOffscreenRenderTarget>& target,
        const Ref<RHIGraphicsPipeline>& pipeline) const
    {
        return commands.BeginOffscreenRenderTarget(target, EmptyColor.data()) == true &&
            commands.BindPipeline(pipeline) == true &&
            commands.BindScreenPass(nullptr, nullptr, Constants) == true &&
            commands.DrawIndexed(VertexBuffer, IndexBuffer, IndexCount) == true &&
            commands.EndOffscreenRenderTarget(target) == true;
    }

    bool SmoothDepth(RHISceneCommandList& commands)
    {
        m_SmoothedDepth = Targets.ParticleDepth->GetColorAttachment();
        for (int iteration = 0; iteration < SmoothingIterations; ++iteration)
        {
            const auto& target = Targets.SmoothDepth[static_cast<std::size_t>(iteration) % Targets.SmoothDepth.size()];
            if (commands.BeginOffscreenRenderTarget(target, EmptyColor.data()) == false ||
                commands.BindPipeline(Pipelines.Smooth) == false ||
                commands.BindScreenPass(m_SmoothedDepth, nullptr, Constants) == false ||
                commands.Draw(3u) == false ||
                commands.EndOffscreenRenderTarget(target) == false)
            {
                return false;
            }
            m_SmoothedDepth = target->GetColorAttachment();
        }
        return true;
    }

    Ref<RHITexture> m_SmoothedDepth;
    SurfaceTiming m_Timing;
    bool m_IsTiming = false;
};

// Submit時点の粒子とカメラの複写です。
class FluidSurfaceEffect final : public RHISceneEffect
{
public:
    Ref<FluidSurfaceResources> Resources;
    std::vector<ParticleVertex> Vertices;
    std::uint32_t Width = 0u;
    std::uint32_t Height = 0u;
    RHIScreenPassConstants Constants{};

    Ref<RHISceneEffectFrame> Prepare(RHIDevice& device) override
    {
        auto frame = CreateRef<FluidSurfaceFrame>();
        if (Resources->GetState() == FluidSurfaceState::Unavailable ||
            Resources->Prepare(device, Width, Height, frame->Targets) == false)
        {
            return nullptr;
        }
        RHIBufferSpecification specification{};
        specification.Size = Vertices.size() * sizeof(ParticleVertex);
        specification.Usage = RHIBufferUsage::Vertex;
        specification.MemoryUsage = RHIMemoryUsage::Static;
        specification.DebugName = "Fluid Surface Vertex Buffer";
        // GPUが前のFrameの位置を読んでいる間も待たずに済むよう、Frameごとに生成します。
        frame->VertexBuffer = device.CreateBuffer(specification, Vertices.data());
        const std::size_t particleCount = Vertices.size() / VerticesPerParticle;
        frame->IndexBuffer = Resources->GetIndexBuffer(device, particleCount);
        if (frame->VertexBuffer == nullptr || frame->IndexBuffer == nullptr)
        {
            Resources->Fail("particle buffers could not be created");
            return nullptr;
        }
        frame->IndexCount = static_cast<std::uint32_t>(particleCount * IndicesPerParticle);
        frame->Resources = Resources;
        frame->Pipelines = Resources->GetPipelines();
        frame->Constants = Constants;
        return frame;
    }

    void Reject(const std::string& reason) override { Resources->Fail(reason); }
};

// Shaderは左右上下が対称な透視投影だけを、4つの値から復元します。
bool IsSymmetricPerspective(const math::Mat4& projection)
{
    const auto& m = projection.m;
    return m[0][0] != 0.0f && m[1][1] != 0.0f && m[3][2] == -1.0f &&
        m[0][1] == 0.0f && m[0][2] == 0.0f && m[0][3] == 0.0f &&
        m[1][0] == 0.0f && m[1][2] == 0.0f && m[1][3] == 0.0f &&
        m[2][0] == 0.0f && m[2][1] == 0.0f &&
        m[3][0] == 0.0f && m[3][1] == 0.0f && m[3][3] == 0.0f;
}
}

FluidSurfaceRenderer::FluidSurfaceRenderer(float particleRadius)
    : m_Resources(CreateRef<FluidSurfaceResources>(particleRadius))
{
}

FluidSurfaceRenderer::~FluidSurfaceRenderer() = default;

FluidSurfaceState FluidSurfaceRenderer::GetState() const
{
    return m_Resources->GetState();
}

const std::string& FluidSurfaceRenderer::GetFailureReason() const
{
    return m_Resources->GetFailureReason();
}

void FluidSurfaceRenderer::Retry()
{
    m_Resources->Retry();
}

double FluidSurfaceRenderer::GetGpuMilliseconds() const
{
    return m_Resources->GetGpuMilliseconds();
}

void FluidSurfaceRenderer::Submit(
    std::span<const FluidParticle> particles, const math::Mat4& view, const math::Mat4& projection)
{
    const RHIViewport viewport = Renderer::GetSceneViewport();
    // 最小化中はViewportの大きさが0になります。
    if (particles.empty() == true || viewport.Width == 0u || viewport.Height == 0u ||
        m_Resources->GetState() == FluidSurfaceState::Unavailable)
    {
        return;
    }
    if (IsSymmetricPerspective(projection) == false)
    {
        m_Resources->Fail("camera projection is not a symmetric perspective");
        return;
    }

    auto effect = CreateRef<FluidSurfaceEffect>();
    effect->Resources = m_Resources;
    effect->Height = std::min(viewport.Height, MaximumTargetHeight);
    effect->Width = std::max(1u, viewport.Width * effect->Height / viewport.Height);
    effect->Vertices.reserve(particles.size() * VerticesPerParticle);
    for (const FluidParticle& particle : particles)
    {
        const math::Vec4 center = view *
            math::Vec4{ particle.Position.x, particle.Position.y, particle.Position.z, 1.0f };
        for (const math::Vec2& corner : { math::Vec2{ -1.0f, -1.0f }, math::Vec2{ 1.0f, -1.0f },
            math::Vec2{ 1.0f, 1.0f }, math::Vec2{ -1.0f, 1.0f } })
        {
            effect->Vertices.push_back({ { center.x, center.y, center.z }, corner });
        }
    }

    // 平行移動を含まない回転だけで、World空間の向きを視点座標へ移します。
    const auto toView = [&view](const math::Vec3& direction)
    {
        const math::Vec4 result = view * math::Vec4{ direction.x, direction.y, direction.z, 0.0f };
        return math::Vec3{ result.x, result.y, result.z }.Normalized();
    };
    const math::Vec3 light = toView({ 0.3f, 0.8f, 0.5f });
    const math::Vec3 up = toView({ 0.0f, 1.0f, 0.0f });
    const float radius = m_Resources->GetParticleRadius();
    // 並びはFluidSurfaceParticle.vertの説明と同じです。
    effect->Constants = {
        projection.m[0][0], projection.m[1][1], projection.m[2][2], projection.m[2][3],
        radius, radius * 4.0f, 0.0f, 0.0f,
        light.x, light.y, light.z, 0.0f,
        up.x, up.y, up.z, 0.0f
    };
    static_cast<void>(Renderer::SubmitSceneEffect(effect));
}
}
