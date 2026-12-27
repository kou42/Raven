#include "Raven/Diagnostics/Generated/MessageMetadata.generated.h"
#include "Renderer.h"

#include "Raven/Assets/TextureAsset.h"

#include "RenderCommand.h"
#include "Raven/Core/CPUProfiler.h"
#include "Raven/Diagnostics/DiagnosticAPI.h"
#include "Raven/Diagnostics/DiagnosticMeasurement.h"
#include "Raven/Renderer/Camera/Camera.h"
#include "Raven/Renderer/Buffer/VertexArray.h"
#include "Raven/Renderer/Mesh/Mesh.h"
#include "Raven/Renderer/Material/Material.h"
#include "Raven/Renderer/RHI/RHIDevice.h"
#include "Raven/Renderer/RHI/RHISceneDrawItemBuilder.h"

#include <algorithm>
#include <cassert>
#include <cstddef>
#include <iostream>
#include <limits>
#include <unordered_set>
#include <vector>

namespace Raven
{
namespace
{
struct SceneRenderItem
{
    Ref<Mesh> Mesh;
    Ref<Material> Material;
    RHIMaterialProperties MaterialProperties;
    math::Mat4 Transform = math::Mat4::Identity();
    uint32_t EntityID = 0u;
    float SortDepth = 0.0f;
};

std::vector<SceneRenderItem> s_OpaqueQueue;
std::vector<SceneRenderItem> s_TransparentQueue;
bool s_SceneQueueActive = false;
bool s_ExplicitSceneMode = false;

struct DebugLineBatch
{
    std::vector<Renderer::DebugLineVertex> Vertices;
    std::vector<uint32_t> Indices;
    math::Mat4 View = math::Mat4::Identity();
    math::Mat4 Projection = math::Mat4::Identity();
};
std::vector<DebugLineBatch> s_DebugLineQueue;
RHIViewport s_FrameViewport{};

float ComputeFallbackSortDepth(const math::Mat4& transform, const math::Mat4& view)
{
    const math::Vec4 worldPosition = transform * math::Vec4{ 0.0f, 0.0f, 0.0f, 1.0f };
    const math::Vec4 viewPosition = view * worldPosition;

    // RavenのView spaceではCamera前方が-Zなので、正のSortDepthへ変換します。
    return -viewPosition.z;
}

float ComputeTransparentSortDepth(
    const Ref<Mesh>& mesh,
    const math::Mat4& transform,
    const math::Mat4& view)
{
    if (mesh == nullptr)
    {
        return ComputeFallbackSortDepth(transform, view);
    }

    const Ref<MeshGeometry>& geometry = mesh->GetGeometry();
    if (geometry == nullptr)
    {
        // Physics Debug等の低レベルMeshはMeshGeometryを持たない場合があります。
        // 通常Scene Queueへ入った場合でも安全にEntity原点へフォールバックします。
        return ComputeFallbackSortDepth(transform, view);
    }

    math::Vec3 localMinimum{};
    math::Vec3 localMaximum{};
    if (geometry->GetLocalBounds(localMinimum, localMaximum) == false)
    {
        return ComputeFallbackSortDepth(transform, view);
    }

    // ========================================================================
    // Local AABB -> World/View space transparent sort key
    // ========================================================================
    // MeshのLocal Bounds 8頂点をWorldへ変換し、さらにView spaceへ移して最奥Depthを求めます。
    // Entity原点だけでなくMeshの大きさ・回転・非一様ScaleをSortへ反映できるため、
    // 水槽の壁のような大きい透明Meshと小さい透明Meshが混在する場合の順序が安定します。
    // Projection/NDCを使わないためOpenGL / DirectX / Vulkan間のClip space差異にも依存しません。
    float farthestDepth = std::numeric_limits<float>::lowest();

    for (int xIndex = 0; xIndex < 2; ++xIndex)
    {
        for (int yIndex = 0; yIndex < 2; ++yIndex)
        {
            for (int zIndex = 0; zIndex < 2; ++zIndex)
            {
                const math::Vec3 localPoint{
                    xIndex == 0 ? localMinimum.x : localMaximum.x,
                    yIndex == 0 ? localMinimum.y : localMaximum.y,
                    zIndex == 0 ? localMinimum.z : localMaximum.z
                };

                const math::Vec4 worldPoint = transform * math::Vec4{ localPoint, 1.0f };
                const math::Vec4 viewPoint = view * worldPoint;
                const float depth = -viewPoint.z;
                farthestDepth = std::max(farthestDepth, depth);
            }
        }
    }

    return farthestDepth;
}

bool BuildRHISceneMeshSnapshot(
    const SceneRenderItem& item,
    const Ref<RHITexture>& defaultTexture,
    RHISceneMesh& outMesh, RHIDevice* pDevice)
{
    const auto* pBuffers = item.Mesh != nullptr ? item.Mesh->GetSynchronizedBuffers(pDevice) : nullptr;
    if (pBuffers == nullptr || item.Material == nullptr || pBuffers->IndexCount == 0)
    {
        std::cerr << "[Renderer] Explicit Scene snapshot rejected an invalid or unsynchronized Mesh.\n";
        return false;
    }

    RHIMaterialProperties material = item.MaterialProperties;
    if (material.ShadingModel == MaterialShadingModel::Custom)
    {
        // 任意ShaderのParameterは共通Binding契約へ写せません。標準Shaderへ置換して表示しません。
        std::cerr << "[Renderer] Explicit Scene does not support custom Material shaders or parameters.\n";
        return false;
    }
    if (material.Texture == nullptr && material.BaseColorAsset != nullptr)
    {
        if (pDevice != nullptr)
        {
            material.Texture = material.BaseColorAsset->CreateRHITexture(*pDevice);
        }
        if (material.Texture == nullptr)
        {
            std::cerr << "[Renderer] Failed to resolve the Base Color texture asset.\n";
            return false;
        }
    }
    if (material.Texture == nullptr && material.HasBaseColorTexture == true)
    {
        // Legacy TextureだけのMaterialです。未設定とは区別し、白Textureへ置換しません。
        std::cerr << "[Renderer] Base Color texture has no RHI resource.\n";
        return false;
    }
    if (material.Texture != nullptr && pDevice != nullptr && material.Texture->HasLifetime() == true &&
        material.Texture->IsCompatibleWith(pDevice->GetIdentity()) == false)
    {
        std::cerr << "[Renderer] Base Color texture belongs to another device or context.\n";
        return false;
    }
    if (material.Texture == nullptr)
    {
        material.Texture = defaultTexture;
    }
    if (material.Texture == nullptr && (pDevice == nullptr || pDevice->GetBackend() != RHIBackend::OpenGL))
    {
        std::cerr << "[Renderer] Explicit Scene has no fallback Texture.\n";
        return false;
    }

    RHISceneMesh snapshot{};
    snapshot.VertexBuffer = pBuffers->Vertex;
    snapshot.IndexBuffer = pBuffers->Index;
    snapshot.IndexCount = pBuffers->IndexCount;
    snapshot.EntityID = item.EntityID;
    snapshot.Material = std::move(material);
    snapshot.Model = RHISceneDrawItemBuilder::ToColumnMajor(item.Transform);

    const Ref<MeshGeometry>& geometry = item.Mesh->GetGeometry();
    math::Vec3 localMinimum{};
    math::Vec3 localMaximum{};
    if (geometry != nullptr &&
        geometry->GetLocalBounds(localMinimum, localMaximum))
    {
        // Transparent sortの代表点には、Entity原点ではなくLocal Bounds中心を使用します。
        const math::Vec3 localCenter = (localMinimum + localMaximum) * 0.5f;
        snapshot.LocalCenter = {
            localCenter.x,
            localCenter.y,
            localCenter.z
        };
    }

    outMesh = std::move(snapshot);
    return true;
}

bool BuildSceneMeshPipelineSpecification(
    RHIDevice& device,
    const PipelineSpecification& source,
    const RHIShaderBinary& vertexShader,
    const RHIShaderBinary& fragmentShader,
    bool usesMaterialConstants,
    RHIGraphicsPipelineSpecification& specification)
{
    RHIGraphicsPipelineTarget target{};
    if (device.GetGraphicsPipelineTarget(target) == false ||
        target.IsValid() == false)
    {
        return false;
    }

    specification = {};
    specification.BindingLayout = usesMaterialConstants == true ?
        GetRHIMaterialBindingLayout(device.GetBackend()) :
        GetRHIGraphicsBindingLayout(device.GetBackend());
    specification.VertexShader = vertexShader;
    specification.FragmentShader = fragmentShader;

    // Mesh::BuildVertexUploadData()の
    // Position(3) + Color(3) + TexCoord(2) + Normal(3) と一致させます。
    specification.VertexBindings = {{ 0, MeshVertex::UploadStride }};
    specification.VertexAttributes = {
        { 0, 0, ShaderDataType::Float3, MeshVertex::PositionOffset },
        { 1, 0, ShaderDataType::Float3, MeshVertex::ColorOffset },
        { 2, 0, ShaderDataType::Float2, MeshVertex::TexCoordOffset }
    };
    if (device.GetBackend() == RHIBackend::DirectX12 || usesMaterialConstants == true)
    {
        // 現行DXILは未使用でもNORMAL Semanticを入力Signatureへ保持します。
        // Vulkanの標準Unlit GLSLにはlocation 3が存在しないため、BackendごとのShader契約に合わせて分離します。
        specification.VertexAttributes.push_back(
            { 3, 0, ShaderDataType::Float3, MeshVertex::NormalOffset });
    }

    specification.Topology = source.Topology;
    specification.Cull = source.Cull;
    specification.FrontFaceMode = source.FrontFaceMode;
    specification.DepthCompare = source.DepthCompare;
    specification.DepthTest = source.DepthTest;
    specification.ColorFormat = target.ColorFormat;
    specification.DepthFormat = target.DepthFormat;
    specification.SampleCount = target.SampleCount;
    return true;
}

bool CreateSurfacePipelinePair(
    RHIDevice& device,
    const PipelineSpecification& source,
    RHIGraphicsPipelineSpecification specification,
    Ref<RHIGraphicsPipeline>& outOpaque,
    Ref<RHIGraphicsPipeline>& outTransparent)
{
    // 通常RendererのSurface契約と同じく、OpaqueはDepthを書き込み、
    // TransparentはDepth Testを維持したままBlendを有効化して書き込みを止めます。
    specification.DepthWrite = true;
    specification.Blend = false;
    const std::string sourceName = source.DebugName != nullptr ?
        source.DebugName : "Unnamed Pipeline";
    specification.DebugName = sourceName + " RHI Opaque";

    outOpaque =
        device.CreateGraphicsPipeline(specification);
    if (outOpaque == nullptr)
    {
        return false;
    }

    specification.DepthWrite = false;
    specification.Blend = true;
    specification.DebugName = sourceName + " RHI Transparent";
    outTransparent =
        device.CreateGraphicsPipeline(specification);
    return outTransparent != nullptr;
}

bool PrepareQueuedMeshResources(
    RHIDevice& device,
    const std::vector<SceneRenderItem>& opaqueQueue,
    const std::vector<SceneRenderItem>& transparentQueue)
{
    // Scene ECSだけでなくApplication Layerが直接SubmitしたMeshも同じFrame Queueへ入ります。
    // Queueを正規の描画対象として一意Meshを同期し、Snapshot作成後に未同期Resourceを検出して
    // Frame全体を失敗させる状態を防ぎます。
    std::unordered_set<const Mesh*> preparedMeshes;
    const auto prepareQueue = [&device, &preparedMeshes](const std::vector<SceneRenderItem>& queue)
    {
        for (const SceneRenderItem& item : queue)
        {
            if (item.Mesh == nullptr || item.Material == nullptr)
            {
                return false;
            }
            if (preparedMeshes.insert(item.Mesh.get()).second == true &&
                item.Mesh->PrepareResources(device) == false)
            {
                return false;
            }
        }
        return true;
    };

    return prepareQueue(opaqueQueue) == true &&
        prepareQueue(transparentQueue) == true;
}

void DrawSceneItem(const SceneRenderItem& item, const RendererCameraContext& cameraContext)
{
    if (item.Mesh == nullptr || item.Material == nullptr ||
        item.Material->HasLegacyPipeline() == false)
    {
        // RHI専用MaterialをLegacy Passへ誤って流しても、直前にBindされたPipelineで描画しません。
        return;
    }

    // Scene PassではSubmit時点のSurface分類から解決したPipelineを使います。
    // Debug Overlay等の即時描画はMaterial::Bind()のままなので、特殊なDepth/Blend stateを壊しません。
    item.Mesh->SyncGeometry();
    item.Material->BindForSurface(item.MaterialProperties);
    RenderCommand::UploadUniform("u_View", cameraContext.View);
    RenderCommand::UploadUniform("u_Projection", cameraContext.Projection);
    RenderCommand::UploadUniform("u_Model", item.Transform);
    item.Mesh->Draw();
}

void FlushSceneRenderQueues(const RendererCameraContext& cameraContext)
{
    // ========================================================================
    // Opaque Pass
    // ========================================================================
    // OpaqueはDepthWrite=true / Blend=falseのSurface Pipelineで先に描画し、
    // Transparent Passが参照するDepth Bufferをここで完成させます。
    for (const SceneRenderItem& item : s_OpaqueQueue)
    {
        DrawSceneItem(item, cameraContext);
    }

    // ========================================================================
    // Transparent Pass
    // ========================================================================
    // Alpha Blendは描画順に依存するため、Mesh Boundsの最奥Depthが大きいものから描画します。
    // View spaceまでの計算で完結しProjection/NDCを使わないため、Graphics API差異へ依存しません。
    std::stable_sort(
        s_TransparentQueue.begin(),
        s_TransparentQueue.end(),
        [](const SceneRenderItem& lhs, const SceneRenderItem& rhs)
        {
            return lhs.SortDepth > rhs.SortDepth;
        });

    for (const SceneRenderItem& item : s_TransparentQueue)
    {
        DrawSceneItem(item, cameraContext);
    }

    s_OpaqueQueue.clear();
    s_TransparentQueue.clear();
}
} // namespace

RendererStatistics Renderer::s_Statistics{};
RendererCameraContext Renderer::s_CameraContext{};

// 呼び出し元はApplication::Application()
void Renderer::Init()
{
    const bool initialized = TryInit(GetRHIBackend());
    assert(initialized == true);
}

bool Renderer::TryInit(RHIBackend backend)
{
    // Graphics Backendの生成と初期state設定はRenderCommand/RHI側へ集約します。
    // Windowと同じBackendを明示的に渡し、Legacy未対応Backendでは失敗を上位へ返します。
    const bool initialized = RenderCommand::TryInit(backend);
    if (initialized == false)
    {
        RAVEN_MESSAGE(Diagnostics::Messages::LegacyRHIInitializationFailed,
            Diagnostics::Messages::MakeLegacyRHIInitializationFailed("Legacy Renderer backend initialization failed"));
    }
    return initialized;
}

void Renderer::BeginFrame()
{
    // CPU ProfilerもApplication frame単位で集計します。
    // Renderer::BeginFrame()は既にApplication::Run()から毎frame先頭で1回だけ呼ばれるため、
    // Renderer統計とCPU統計のframe境界を同じ場所へ揃えられます。
    CPUProfiler::Get().BeginFrame(Diagnostics::BeginDiagnosticFrame());

    // Statisticsは「直近1 frame」の値として扱います。
    // SceneごとではなくApplication frameの先頭でResetすることで、Scene描画と
    // Debug Overlayを含む、そのframeに発行された全Draw Callを同じ集計へ含めます。
    s_Statistics.Reset();
}

void Renderer::PublishFrameDiagnostics()
{
    if (Diagnostics::IsMeasurementsEnabled() == false
        || Diagnostics::IsDiagnosticCategoryEnabled(Diagnostics::DiagnosticCategory::Renderer) == false)
    {
        return;
    }
    const auto frame = Diagnostics::GetDiagnosticFrameId();
    const auto session = Diagnostics::GetDiagnosticSessionId();
    // Renderer統計と同じMain Threadで扱います。複数の終了経路から呼ばれても二重計上しません。
    static std::uint64_t publishedFrame = 0;
    static std::uint64_t publishedSession = 0;
    if (session == 0 || (frame == publishedFrame && session == publishedSession))
    {
        return;
    }
    publishedFrame = frame;
    publishedSession = session;
    // 実際に発行した描画命令の既存値を共有します。GPU成功・完了数とは解釈しません。
    Diagnostics::RecordCounter("Renderer.DrawCalls", s_Statistics.DrawCalls, Diagnostics::DiagnosticCategory::Renderer);
    Diagnostics::RecordCounter("Renderer.Indices", s_Statistics.IndexCount, Diagnostics::DiagnosticCategory::Renderer);
    Diagnostics::RecordCounter("Renderer.Triangles", s_Statistics.TriangleCount, Diagnostics::DiagnosticCategory::Renderer);
    Diagnostics::RecordCounter("Renderer.RHI.LiveWrappers", static_cast<double>(RHIResource::GetLiveWrapperCount()),
        Diagnostics::DiagnosticCategory::Renderer);
}

void Renderer::BeginScene(const Camera& camera)
{
    // ========================================================================
    // Camera Context
    // ========================================================================
    // SceneCamera / EditorCameraのどちらで描画しているかはRendererでは区別しません。
    // Camera共通インターフェースから最終View/Projectionだけをコピーし、通常描画と
    // EndScene()内のDebug Passが必ず同じCameraを見るようにします。
    s_CameraContext.View = camera.GetViewMatrix();
    s_CameraContext.Projection = camera.GetProjectionMatrix();
    s_CameraContext.Valid = true;

    // Camera付き3D SceneだけをQueue描画へ切り替えます。
    // Cameraなしの旧Sandbox経路やEndScene後のLayer描画は従来どおり即時描画です。
    s_OpaqueQueue.clear();
    s_TransparentQueue.clear();
    s_SceneQueueActive = true;
}

void Renderer::BeginScene()
{
    // Cameraを持たないSandbox等の旧描画経路ではContextを明示的に無効化します。
    // 前回SceneのCameraが残ったままDebug Passへ誤利用されることを防ぎます。
    s_CameraContext.Valid = false;
    s_SceneQueueActive = false;
    s_OpaqueQueue.clear();
    s_TransparentQueue.clear();
}

void Renderer::EndScene(const std::function<void()>& drawDebugOverlay)
{
    if (s_ExplicitSceneMode == true)
    {
        // Surface QueueはRuntimeのPrepareFrame()まで保持します。
        // Debug RendererはLegacy Drawを行わず、同じPrepareFrameでRHI Buffer化するCPU Line Queueへ登録します。
        if (drawDebugOverlay != nullptr)
        {
            drawDebugOverlay();
        }
        return;
    }

    // Flush中のDrawが再びQueueへ入らないよう、先に受付を閉じます。
    s_SceneQueueActive = false;

    if (s_CameraContext.Valid)
    {
        RAVEN_PROFILE_SCOPE("Renderer::ScenePasses");
        FlushSceneRenderQueues(s_CameraContext);
    }

    {
        RAVEN_PROFILE_SCOPE("Renderer::DebugOverlay");

        // ====================================================================
        // Debug Overlay Pass
        // ====================================================================
        // 通常のOpaque/Transparent描画が完了した後にPhysics / Animation表示を重ねます。
        // Debug Rendererは独自Pipeline stateを持つためScene Surface Passへ分類しません。
        if (drawDebugOverlay != nullptr)
        {
            drawDebugOverlay();
        }
    }
}

void Renderer::SetExplicitSceneMode(bool enabled)
{
    s_ExplicitSceneMode = enabled;
}

bool Renderer::IsExplicitSceneMode()
{
    return s_ExplicitSceneMode;
}

void Renderer::SetFrameViewport(uint32_t width, uint32_t height)
{
    s_FrameViewport = { 0u, 0u, width, height };
}

RHIViewport Renderer::GetFrameViewport()
{
    return s_FrameViewport;
}

void Renderer::SubmitDebugLines(
    const std::vector<DebugLineVertex>& vertices,
    const std::vector<uint32_t>& indices,
    const math::Mat4& view,
    const math::Mat4& projection)
{
    if (s_ExplicitSceneMode == false || vertices.empty() == true || indices.empty() == true)
    {
        return;
    }

    DebugLineBatch batch{};
    batch.Vertices = vertices;
    batch.Indices = indices;
    batch.View = view;
    batch.Projection = projection;
    s_DebugLineQueue.push_back(std::move(batch));
}

bool Renderer::CreateRHIDebugLinePipeline(
    RHIDevice& device,
    const RHIShaderBinary& vertexShader,
    const RHIShaderBinary& fragmentShader,
    Ref<RHIGraphicsPipeline>& outPipeline)
{
    outPipeline.reset();

    RHIGraphicsPipelineTarget target{};
    if (device.GetGraphicsPipelineTarget(target) == false)
    {
        return false;
    }

    RHIGraphicsPipelineSpecification specification{};
    specification.BindingLayout = GetRHIGraphicsBindingLayout(device.GetBackend());
    specification.VertexShader = vertexShader;
    specification.FragmentShader = fragmentShader;
    specification.VertexBindings = { { 0u, static_cast<uint32_t>(sizeof(DebugLineVertex)) } };
    specification.VertexAttributes = {
        { 0u, 0u, ShaderDataType::Float3, static_cast<uint32_t>(offsetof(DebugLineVertex, Position)) },
        { 1u, 0u, ShaderDataType::Float3, static_cast<uint32_t>(offsetof(DebugLineVertex, Color)) },
        { 2u, 0u, ShaderDataType::Float2, static_cast<uint32_t>(offsetof(DebugLineVertex, Texcoord)) }
    };
    if (device.GetBackend() == RHIBackend::DirectX12)
    {
        // Scene用DXILは未使用のNORMALも入力Signatureへ残すため、Debug LineでもSemanticを満たします。
        // Shader内では参照されないので、Strideを増やさず既存Position領域をDummy入力として共有します。
        specification.VertexAttributes.push_back(
            { 3u, 0u, ShaderDataType::Float3,
                static_cast<uint32_t>(offsetof(DebugLineVertex, Position)) });
    }
    specification.Topology = PrimitiveTopology::Lines;
    specification.Cull = CullMode::None;
    specification.DepthTest = false;
    specification.DepthWrite = false;
    specification.DepthCompare = DepthCompareOperator::LessEqual;
    specification.Blend = true;
    specification.ColorFormat = target.ColorFormat;
    specification.DepthFormat = target.DepthFormat;
    specification.SampleCount = target.SampleCount;
    specification.DebugName = "Explicit Debug Line Pipeline";

    outPipeline = device.CreateGraphicsPipeline(specification);
    return outPipeline != nullptr;
}

bool Renderer::PrepareRHIDebugLines(
    RHIDevice& device,
    const Ref<RHITexture>& defaultTexture,
    const Ref<RHIGraphicsPipeline>& pipeline,
    const math::Mat4& clipCorrection,
    std::vector<RHISceneDrawItem>& outItems)
{
    outItems.clear();
    if (s_DebugLineQueue.empty() == true)
    {
        return true;
    }
    if (defaultTexture == nullptr || pipeline == nullptr)
    {
        s_DebugLineQueue.clear();
        return false;
    }

    std::vector<RHISceneDrawItem> items;
    items.reserve(s_DebugLineQueue.size());
    for (const DebugLineBatch& batch : s_DebugLineQueue)
    {
        RHIBufferSpecification vertexSpec{};
        vertexSpec.Size = batch.Vertices.size() * sizeof(DebugLineVertex);
        vertexSpec.Usage = RHIBufferUsage::Vertex;
        vertexSpec.MemoryUsage = RHIMemoryUsage::Static;
        vertexSpec.DebugName = "Explicit Debug Line Vertex Buffer";

        RHIBufferSpecification indexSpec{};
        indexSpec.Size = batch.Indices.size() * sizeof(uint32_t);
        indexSpec.Usage = RHIBufferUsage::Index;
        indexSpec.MemoryUsage = RHIMemoryUsage::Static;
        indexSpec.DebugName = "Explicit Debug Line Index Buffer";

        Ref<RHIBuffer> vertexBuffer = device.CreateBuffer(vertexSpec, batch.Vertices.data());
        Ref<RHIBuffer> indexBuffer = device.CreateBuffer(indexSpec, batch.Indices.data());
        if (vertexBuffer == nullptr || indexBuffer == nullptr)
        {
            s_DebugLineQueue.clear();
            return false;
        }

        RHISceneDrawItem item{};
        item.VertexBuffer = vertexBuffer;
        item.IndexBuffer = indexBuffer;
        item.IndexCount = static_cast<uint32_t>(batch.Indices.size());
        item.Material.Texture = defaultTexture;
        item.Material.Tint = { 1.0f, 1.0f, 1.0f, 1.0f };
        item.Material.SurfaceType = MaterialSurfaceType::Transparent;
        item.ClipTransform = RHISceneDrawItemBuilder::ToColumnMajor(
            clipCorrection * batch.Projection * batch.View);
        items.push_back(std::move(item));
    }

    const std::vector<Ref<RHITexture>> textures{ defaultTexture };
    if (device.PrepareSceneTextures(textures, pipeline) == false)
    {
        s_DebugLineQueue.clear();
        return false;
    }

    s_DebugLineQueue.clear();
    outItems = std::move(items);
    return true;
}

const RendererCameraContext& Renderer::GetCameraContext()
{
    return s_CameraContext;
}

void Renderer::Shutdown()
{
    s_OpaqueQueue.clear();
    s_TransparentQueue.clear();
    s_SceneQueueActive = false;
    s_DebugLineQueue.clear();
}

const RendererStatistics& Renderer::GetStatistics()
{
    return s_Statistics;
}

void Renderer::RecordIndexedDraw(uint32_t indexCount, PrimitiveTopology topology)
{
    ++s_Statistics.DrawCalls;
    s_Statistics.IndexCount += indexCount;

    // TriangleCountはTriangle Listだけを対象にします。
    // Physics DebugのLinesや将来のPointsもDrawCalls/IndexCountには含めますが、
    // 三角形数へは加算しないことでStatisticsの意味をTopology間で維持します。
    if (topology == PrimitiveTopology::Triangles)
    {
        s_Statistics.TriangleCount += indexCount / 3u;
    }
}

void Renderer::DrawIndexed(const Ref<VertexArray>& vertexArray)
{
    RenderCommand::DrawIndexed(vertexArray);
}

bool Renderer::BuildRHISceneMeshes(
    const Ref<RHITexture>& defaultTexture,
    std::vector<RHISceneMesh>& outMeshes, RHIDevice* pDevice)
{
    if (s_SceneQueueActive == false || s_CameraContext.Valid == false)
    {
        return false;
    }

    std::vector<RHISceneMesh> snapshots;
    snapshots.reserve(s_OpaqueQueue.size() + s_TransparentQueue.size());

    const auto appendQueue =
        [&snapshots, &defaultTexture, pDevice](const std::vector<SceneRenderItem>& queue)
        {
            for (const SceneRenderItem& item : queue)
            {
                RHISceneMesh snapshot{};
                if (BuildRHISceneMeshSnapshot(
                    item, defaultTexture, snapshot, pDevice) == false)
                {
                    return false;
                }
                snapshots.push_back(std::move(snapshot));
            }
            return true;
        };

    // Opaque / Transparentの分類は通常Rendererと共有し、Transparentの最終sortは
    // Camera行列を適用するRHISceneDrawItemBuilderへ委譲します。
    if (appendQueue(s_OpaqueQueue) == false ||
        appendQueue(s_TransparentQueue) == false)
    {
        return false;
    }

    outMeshes = std::move(snapshots);
    return true;
}

bool Renderer::BuildRHISceneDrawItems(
    const Ref<RHITexture>& defaultTexture,
    const math::Mat4& clipCorrection,
    std::vector<RHISceneDrawItem>& outItems, RHIDevice* pDevice)
{
    std::vector<RHISceneMesh> meshes;
    if (BuildRHISceneMeshes(defaultTexture, meshes, pDevice) == false)
    {
        return false;
    }

    // Cameraは参照保持せず、BeginScene()で確定した行列値だけを利用します。
    // Mesh検証が全件成功してから出力を更新するため、false時の出力維持を保ちます。
    // 呼び出し元がvectorを継続所有する場合だけcapacityを再利用します。
    RHISceneDrawItemBuilder::BuildInto(
        s_CameraContext.View,
        s_CameraContext.Projection,
        meshes,
        clipCorrection,
        outItems);
    return true;
}

bool Renderer::CreateRHIScenePipelines(
    RHIDevice& device,
    const Material& material,
    const RHIShaderBinary& vertexShader,
    const RHIShaderBinary& fragmentShader,
    Ref<RHIGraphicsPipeline>& outOpaquePipeline,
    Ref<RHIGraphicsPipeline>& outTransparentPipeline)
{
    const Ref<Pipeline>& sourcePipeline = material.GetPipeline();
    if (sourcePipeline == nullptr)
    {
        return false;
    }

    return CreateRHIScenePipelines(
        device,
        sourcePipeline->GetSpecification(),
        vertexShader,
        fragmentShader,
        outOpaquePipeline,
        outTransparentPipeline);
}

bool Renderer::CreateRHIScenePipelines(
    RHIDevice& device,
    const PipelineSpecification& source,
    const RHIShaderBinary& vertexShader,
    const RHIShaderBinary& fragmentShader,
    Ref<RHIGraphicsPipeline>& outOpaquePipeline,
    Ref<RHIGraphicsPipeline>& outTransparentPipeline)
{
    RHIGraphicsPipelineSpecification specification{};
    if (BuildSceneMeshPipelineSpecification(device, source, vertexShader, fragmentShader,
        false, specification) == false)
    {
        return false;
    }

    Ref<RHIGraphicsPipeline> opaque;
    Ref<RHIGraphicsPipeline> transparent;
    if (CreateSurfacePipelinePair(device, source, specification, opaque, transparent) == false)
    {
        return false;
    }

    // 両方揃ってから出力を更新し、呼び出し側に片方だけのPipelineを残しません。
    outOpaquePipeline = std::move(opaque);
    outTransparentPipeline = std::move(transparent);
    return true;
}

bool Renderer::CreateRHIMaterialPipelines(
    RHIDevice& device,
    const PipelineSpecification& source,
    const RHIShaderBinary& unlitVertexShader,
    const RHIShaderBinary& unlitFragmentShader,
    const RHIShaderBinary& litVertexShader,
    const RHIShaderBinary& litFragmentShader,
    RHIMaterialPipelines& outPipelines)
{
    // Litの表裏はLitMaterialFactoryのLegacy Pipelineと同じ契約です。
    PipelineSpecification litSource = source;
    litSource.Cull = CullMode::Back;
    litSource.FrontFaceMode = FrontFace::CounterClockwise;
    litSource.DebugName = "Directional Lit Geometry Pipeline";

    RHIGraphicsPipelineSpecification unlit{};
    RHIGraphicsPipelineSpecification lit{};
    if (BuildSceneMeshPipelineSpecification(device, source, unlitVertexShader,
            unlitFragmentShader, true, unlit) == false ||
        BuildSceneMeshPipelineSpecification(device, litSource, litVertexShader,
            litFragmentShader, true, lit) == false)
    {
        return false;
    }

    RHIMaterialPipelines pipelines;
    // MaskedはOpaqueと同じDepth書き込み・Blend無効のStateです。
    unlit.DepthWrite = true;
    unlit.Blend = false;
    unlit.DebugName = "Unlit Masked RHI Opaque";
    pipelines.UnlitMasked = device.CreateGraphicsPipeline(unlit);
    if (pipelines.UnlitMasked == nullptr ||
        CreateSurfacePipelinePair(device, litSource, lit,
            pipelines.LitOpaque, pipelines.LitTransparent) == false)
    {
        return false;
    }
    outPipelines = std::move(pipelines);
    return true;
}

bool Renderer::CreateRHISelectionOutlinePipeline(
    RHIDevice& device, const RHIGraphicsPipeline& opaquePipeline,
    const RHIShaderBinary& fragmentShader, Ref<RHIGraphicsPipeline>& outPipeline)
{
    // Scene ViewのColor/Depth AttachmentとVertex Layoutを通常描画と共有します。
    RHIGraphicsPipelineSpecification specification = opaquePipeline.GetSpecification();
    specification.FragmentShader = fragmentShader;
    specification.Topology = PrimitiveTopology::Triangles;
    specification.Cull = CullMode::Front;
    specification.FrontFaceMode = FrontFace::CounterClockwise;
    specification.DepthCompare = DepthCompareOperator::LessEqual;
    specification.DepthTest = true;
    specification.DepthWrite = false;
    specification.Blend = false;
    specification.DebugName = "Editor Selection Outline RHI Pipeline";
    outPipeline = device.CreateGraphicsPipeline(specification);
    return outPipeline != nullptr;
}

bool Renderer::DrawRHISelectionOutline(
    RHISceneCommandList& commands, const Ref<RHIGraphicsPipeline>& pipeline,
    const std::vector<RHISceneDrawItem>& items, uint32_t selectedEntityID,
    const Ref<RHIGraphicsPipeline>& materialPipeline)
{
    if (selectedEntityID == 0u)
    {
        return true;
    }

    constexpr float outlineScale = 1.035f;
    Ref<RHIGraphicsPipeline> boundPipeline;
    for (const RHISceneDrawItem& item : items)
    {
        if (item.EntityID != selectedEntityID)
        {
            continue;
        }

        const bool usesMaterial = item.Material.RequiresMaterialConstants();
        const Ref<RHIGraphicsPipeline>& itemPipeline =
            usesMaterial == true ? materialPipeline : pipeline;
        if (itemPipeline == nullptr)
        {
            return false;
        }
        if (itemPipeline != boundPipeline)
        {
            if (commands.BindPipeline(itemPipeline) == false)
            {
                return false;
            }
            boundPipeline = itemPipeline;
        }

        // column-majorのClip行列へLocal Scaleを右から掛けるため、
        // 最初の3列だけを拡大します。Translation列と元のPicking形状は維持します。
        auto clipTransform = item.ClipTransform;
        for (std::size_t index = 0; index < 12u; ++index)
        {
            clipTransform[index] *= outlineScale;
        }

        // 通常描画で準備済みのTexture bindingを再利用し、Outline ShaderはTintだけを出力します。
        auto material = item.Material;
        // Material用Shaderは切り抜き判定に元のAlphaを使い、出力Alphaを1に固定します。
        material.Tint = { 1.0f, 0.55f, 0.05f, usesMaterial == true ? material.Tint[3] : 1.0f };
        if (commands.BindMaterial(material) == false ||
            (usesMaterial == true && commands.SetNormalTransform(item.NormalTransform) == false) ||
            commands.SetClipTransform(clipTransform) == false ||
            commands.DrawIndexed(item.VertexBuffer, item.IndexBuffer, item.IndexCount) == false)
        {
            return false;
        }
    }
    return true;
}

bool Renderer::CreateRHIEntityPickingPipeline(
    RHIDevice& device,
    const PipelineSpecification& source,
    const RHIShaderBinary& vertexShader,
    const RHIShaderBinary& fragmentShader,
    Ref<RHIGraphicsPipeline>& outPipeline,
    bool usesMaterialConstants)
{
    outPipeline.reset();
    RHIGraphicsPipelineTarget target{};
    if (device.GetGraphicsPipelineTarget(target) == false ||
        target.IsValid() == false || source.Topology != PrimitiveTopology::Triangles)
    {
        return false;
    }

    RHIGraphicsPipelineSpecification specification{};
    specification.BindingLayout = usesMaterialConstants == true ?
        GetRHIMaterialBindingLayout(device.GetBackend()) :
        GetRHIGraphicsBindingLayout(device.GetBackend());
    specification.VertexShader = vertexShader;
    specification.FragmentShader = fragmentShader;
    specification.VertexBindings = {{ 0, MeshVertex::UploadStride }};
    specification.VertexAttributes = {
        { 0, 0, ShaderDataType::Float3, MeshVertex::PositionOffset },
        { 1, 0, ShaderDataType::Float3, MeshVertex::ColorOffset },
        { 2, 0, ShaderDataType::Float2, MeshVertex::TexCoordOffset }
    };
    if (device.GetBackend() == RHIBackend::DirectX12 || usesMaterialConstants == true)
    {
        specification.VertexAttributes.push_back(
            { 3, 0, ShaderDataType::Float3, MeshVertex::NormalOffset });
    }

    specification.Topology = PrimitiveTopology::Triangles;
    // 通常MaterialのCull設定に関係なく、画面に見えている両面Geometryを選択可能にします。
    specification.Cull = CullMode::None;
    specification.FrontFaceMode = source.FrontFaceMode;
    // Color Passで確定したDepthと同じGeometryを再描画するためLessEqualを使います。
    // Picking Pass内ではDepthを書き、透明Geometryが複数重なる場合も最前面IDを残します。
    specification.DepthCompare = DepthCompareOperator::LessEqual;
    specification.DepthTest = true;
    specification.DepthWrite = true;
    specification.Blend = false;
    specification.ColorFormat = RHIColorFormat::R32Sint;
    specification.DepthFormat = target.DepthFormat;
    specification.SampleCount = target.SampleCount;
    specification.DebugName = "Editor Entity Picking RHI Pipeline";

    Ref<RHIGraphicsPipeline> pipeline =
        device.CreateGraphicsPipeline(specification);
    if (pipeline == nullptr)
    {
        return false;
    }
    outPipeline = std::move(pipeline);
    return true;
}

bool Renderer::PrepareRHISceneFrame(
    RHIDevice& device,
    const Ref<RHIGraphicsPipeline>& opaquePipeline,
    const Ref<RHIGraphicsPipeline>& transparentPipeline,
    const Ref<RHITexture>& defaultTexture,
    const math::Mat4& clipCorrection,
    PreparedRHISceneFrame& outFrame,
    const RHIMaterialPipelines& materialPipelines)
{
    // 前Frameの参照を先に解放し、失敗時に部分構築されたSnapshotを公開しません。
    outFrame = {};
    std::vector<RHISceneDrawItem> items;
    // TitleなどのUI専用SceneはCameraやSurface Queueを開始しません。
    // 描画要求が空ならClearとUIを続行し、Meshがある場合は従来どおり
    // CameraとGPU Resourceの準備に失敗した時点でFrameを中断します。
    bool built = true;
    if (s_OpaqueQueue.empty() == false || s_TransparentQueue.empty() == false)
    {
        built = PrepareQueuedMeshResources(device, s_OpaqueQueue, s_TransparentQueue) == true &&
            BuildRHISceneDrawItems(defaultTexture, clipCorrection, items, &device) == true;
    }

    // 失敗時もQueueを閉じ、次Frameに旧Sceneの描画を持ち越しません。
    s_SceneQueueActive = false;
    s_OpaqueQueue.clear();
    s_TransparentQueue.clear();
    if (built == false || opaquePipeline == nullptr || transparentPipeline == nullptr)
    {
        return false;
    }

    std::uint32_t materialDrawCount = 0u;
    for (RHISceneDrawItem& item : items)
    {
        if (item.Material.RequiresMaterialConstants() == false)
        {
            continue;
        }
        item.Pipeline = materialPipelines.Resolve(item.Material);
        if (item.Pipeline == nullptr)
        {
            std::cerr << "[Renderer] No RHI pipeline for the Masked or Directional Lit Material.\n";
            return false;
        }
        // 同じItemをColor、Entity Picking、Selection Outlineの最大3回記録します。
        materialDrawCount += 3u;
    }
    if (materialDrawCount > 0u &&
        device.PrepareSceneMaterialConstants(materialDrawCount) == false)
    {
        return false;
    }

    std::vector<Ref<RHITexture>> textures;
    textures.reserve(items.size());
    for (const RHISceneDrawItem& item : items)
    {
        const Ref<RHITexture>& texture = item.Material.Texture;
        if (texture == nullptr)
        {
            continue; // Named Uniformの最小UnlitではTextureを使用しません。
        }
        bool registered = false;
        for (const Ref<RHITexture>& existing : textures)
        {
            if (existing == texture)
            {
                registered = true;
                break;
            }
        }
        if (registered == false)
        {
            textures.push_back(texture);
        }
    }

    // VulkanのDescriptor再構築など、Frame中に実行できないGPU準備をここで完了します。
    if (textures.empty() == false &&
        device.PrepareSceneTextures(textures, opaquePipeline) == false)
    {
        return false;
    }
    outFrame.Items = std::move(items);
    outFrame.OpaquePipeline = opaquePipeline;
    outFrame.TransparentPipeline = transparentPipeline;
    return true;
}

RHIFrameResult Renderer::DrawPreparedRHISceneFrame(
    RHISceneFrameLifecycle& frame,
    RHISceneCommandList& commands,
    const PreparedRHISceneFrame& preparedFrame,
    const std::function<bool(RHISceneCommandList&)>& beforeFinish)
{
    // SurfaceとDebug Lineを同じActive Frameへ記録してから一度だけEnd/Presentします。
    if (RHISceneMeshRenderer::Draw(
        commands, preparedFrame.OpaquePipeline,
        preparedFrame.TransparentPipeline, preparedFrame.Items) == false)
    {
        frame.AbortFrame();
        return RHIFrameResult::FatalError;
    }

    if (preparedFrame.DebugLineItems.empty() == false)
    {
        if (preparedFrame.DebugLinePipeline == nullptr ||
            RHISceneMeshRenderer::Draw(
                commands, preparedFrame.DebugLinePipeline,
                preparedFrame.DebugLinePipeline,
                preparedFrame.DebugLineItems) == false)
        {
            frame.AbortFrame();
            return RHIFrameResult::FatalError;
        }
    }

    // Raven UI等の追加Passも同じCommandBufferへ記録し、End/Presentは最後に一度だけ行います。
    if (beforeFinish != nullptr && beforeFinish(commands) == false)
    {
        frame.AbortFrame();
        return RHIFrameResult::FatalError;
    }

    const RHIFrameResult result = RHISceneMeshRenderer::FinishActiveFrame(frame);
    if (result == RHIFrameResult::Success)
    {
        const PrimitiveTopology topology =
            preparedFrame.OpaquePipeline->GetSpecification().Topology;
        for (const RHISceneDrawItem& item : preparedFrame.Items)
        {
            RecordIndexedDraw(item.IndexCount, topology);
        }
        for (const RHISceneDrawItem& item : preparedFrame.DebugLineItems)
        {
            RecordIndexedDraw(item.IndexCount, PrimitiveTopology::Lines);
        }
    }
    return result;
}

RHIFrameResult Renderer::DrawRHISceneFrame(
    RHIDevice& device,
    RHISceneFrameLifecycle& frame,
    RHISceneCommandList& commands,
    const Ref<RHIGraphicsPipeline>& opaquePipeline,
    const Ref<RHIGraphicsPipeline>& transparentPipeline,
    const Ref<RHITexture>& defaultTexture,
    const math::Mat4& clipCorrection)
{
    PreparedRHISceneFrame preparedFrame;
    if (PrepareRHISceneFrame(device, opaquePipeline, transparentPipeline,
        defaultTexture, clipCorrection, preparedFrame) == false)
    {
        return RHIFrameResult::FatalError;
    }
    const RHIFrameResult begin = frame.BeginFrame();
    if (begin != RHIFrameResult::Success)
    {
        return begin;
    }
    return DrawPreparedRHISceneFrame(frame, commands, preparedFrame);
}

void Renderer::Draw(const Ref<Mesh>& mesh, const Ref<Material>& material,
    const math::Mat4& transform, uint32_t entityID)
{
    Draw(mesh, material, transform, entityID, {});
}

void Renderer::Draw(const Ref<Mesh>& mesh, const Ref<Material>& material,
    const math::Mat4& transform, uint32_t entityID, const DrawParameters& parameters)
{
    if (mesh == nullptr || material == nullptr)
    {
        return;
    }

    auto properties = material->GetRHIProperties(parameters.BaseColor);
    if (s_SceneQueueActive && s_CameraContext.Valid)
    {
        SceneRenderItem item{};
        item.Mesh = mesh;
        item.Material = material;
        item.MaterialProperties = std::move(properties);
        item.Transform = transform;
        item.EntityID = entityID;

        if (item.MaterialProperties.SurfaceType == MaterialSurfaceType::Transparent)
        {
            item.SortDepth = ComputeTransparentSortDepth(
                mesh,
                transform,
                s_CameraContext.View);
            s_TransparentQueue.push_back(std::move(item));
        }
        else
        {
            s_OpaqueQueue.push_back(std::move(item));
        }
        return;
    }

    if (material->HasLegacyPipeline() == false)
    {
        // Queue外の即時描画はLegacy Pipelineが必須です。RHI専用MaterialはExplicit Sceneだけで扱います。
        return;
    }

    // ========================================================================
    // Immediate Draw compatibility path
    // ========================================================================
    // CameraなしSandbox、Debug/Layer等は既存どおりMaterial自身のPipelineを尊重して即時描画します。
    mesh->SyncGeometry();
    material->Bind(properties);
    if (s_CameraContext.Valid)
    {
        RenderCommand::UploadUniform("u_View", s_CameraContext.View);
        RenderCommand::UploadUniform("u_Projection", s_CameraContext.Projection);
    }

    RenderCommand::UploadUniform("u_Model", transform);
    mesh->Draw();
}

}
