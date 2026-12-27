#include "Raven/Diagnostics/Generated/MessageMetadata.generated.h"
#include "Renderer.h"

#include "Raven/Assets/RHIShaderAsset.h"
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
#include "Raven/Renderer/RHI/RHISceneEffect.h"
#include "Raven/Renderer/RHI/RHIScenePipelineCache.h"
#include "Raven/Renderer/Shader/Shader.h"

#include <algorithm>
#include <array>
#include <cassert>
#include <cmath>
#include <cstddef>
#include <iostream>
#include <iterator>
#include <memory>
#include <string>
#include <unordered_set>
#include <utility>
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
    // Depth/Cull等の描画Stateです。Submit後にMaterialのPipelineを差し替えても影響を受けません。
    Ref<Pipeline> SourcePipeline;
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
    DebugLineDepth Depth = DebugLineDepth::Overlay;
};
std::vector<DebugLineBatch> s_DebugLineQueue;
std::vector<Ref<RHISceneEffect>> s_SceneEffectQueue;
// OpenGLのEndSceneがDebug描画を集めている間だけtrueです。
bool s_CollectingDebugLines = false;
RHIViewport s_FrameViewport{};

// OpenGLの通常Sceneが使う標準ShaderとPipelineです。DX12/VulkanではRuntimeが同じ種類のCacheを所有します。
RHIScenePipelineCache s_ImmediateScenePipelines;
bool s_ImmediateSceneShadersReady = false;
// 描画先の形式ごとのDebug Line Pipelineです。通常Sceneと同じ標準Unlit Shaderを使います。
std::vector<std::pair<RHIGraphicsPipelineTarget, RHIDebugLinePipelines>> s_ImmediateLinePipelines;
RHISceneShaderStages s_ImmediateLineShaders;
bool s_ReportedInvalidTransform = false;
std::unordered_set<std::string> s_ReportedLegacyReasons;
// 複数のSceneが同じ標準Unlit Shaderを共有します。使用するPipelineがなくなれば解放します。
std::weak_ptr<Shader> s_UnlitSceneShader;

bool IsFinite(const math::Mat4& matrix)
{
    for (const auto& row : matrix.m)
    {
        for (const float value : row)
        {
            if (std::isfinite(value) == false)
            {
                return false;
            }
        }
    }
    return true;
}

void GetLocalBounds(const Ref<Mesh>& mesh,
    std::array<float, 3>& outMinimum, std::array<float, 3>& outMaximum)
{
    // MeshGeometryや頂点を持たないMeshでは、Entity原点をTransparent sortの代表点にします。
    outMinimum = {};
    outMaximum = {};
    math::Vec3 minimum{};
    math::Vec3 maximum{};
    if (mesh != nullptr && mesh->GetGeometry() != nullptr &&
        mesh->GetGeometry()->GetLocalBounds(minimum, maximum) == true)
    {
        outMinimum = { minimum.x, minimum.y, minimum.z };
        outMaximum = { maximum.x, maximum.y, maximum.z };
    }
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

    // Transparent sortでは、Entity原点ではなくLocal Boundsの最も奥の点を使用します。
    GetLocalBounds(item.Mesh, snapshot.LocalMinimum, snapshot.LocalMaximum);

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

    specification = RHIScenePipelineCache::BuildSpecification(device.GetBackend(), target, source,
        vertexShader, fragmentShader, usesMaterialConstants);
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

// 共通Draw Itemで描けない理由を返します。描ける場合はnullptrです。
const char* FindLegacyReason(const SceneRenderItem& item)
{
    const RHIMaterialProperties& material = item.MaterialProperties;
    if (material.ShadingModel == MaterialShadingModel::Custom)
    {
        return "Material uses a custom shader or parameters";
    }
    const Ref<Shader> shader = item.SourcePipeline != nullptr ? item.SourcePipeline->GetShader() : nullptr;
    if (shader != nullptr && shader->IsStandardMaterialShader() == false)
    {
        // Fragmentが標準でも、独自の頂点Shaderを標準Shaderへ置き換えません。
        return "Material uses a custom vertex shader";
    }
    if (item.Mesh->GetGeometry() == nullptr)
    {
        return "Mesh has no MeshGeometry";
    }
    if (material.HasBaseColorTexture == true && material.Texture == nullptr && material.BaseColorAsset == nullptr)
    {
        return "Base Color texture has no RHI resource";
    }
    if (item.SourcePipeline != nullptr)
    {
        const PrimitiveTopology topology = item.SourcePipeline->GetSpecification().Topology;
        if (topology != PrimitiveTopology::Triangles && topology != PrimitiveTopology::Lines)
        {
            return "Pipeline topology is not Triangles or Lines";
        }
    }
    return nullptr;
}

void ReportLegacyReason(const std::string& reason)
{
    // 毎Frame・毎Drawの重複を避け、理由ごとに1回だけ報告します。
    if (s_ReportedLegacyReasons.insert(reason).second == true)
    {
        std::cerr << "[Renderer] Scene drawing uses the legacy OpenGL path: " << reason << ".\n";
    }
}

bool LoadImmediateSceneShaders()
{
    if (s_ImmediateSceneShadersReady == true)
    {
        return true;
    }
    const auto load = [](const char* path, RHIShaderBinary& outBinary)
    {
        RHIShaderAssetManager assets;
        const Ref<RHIShaderAsset> asset = assets.Load(path, RHIBackend::OpenGL);
        if (asset == nullptr || asset->IsValid() == false)
        {
            return false;
        }
        outBinary = asset->GetBinary();
        return true;
    };
    // 標準Materialが使うLegacy Shaderと同じSourceです。MaskedはUnlitと同じShaderのUniformで切り替えます。
    RHISceneShaderSet shaders;
    if (load("Raven/Assets/Shaders/Vertex/test.vert", shaders.Unlit.Vertex) == false ||
        load("Raven/Assets/Shaders/Fragment/test.frag", shaders.Unlit.Fragment) == false ||
        load("Raven/Assets/Shaders/Vertex/lit.vert", shaders.DirectionalLit.Vertex) == false ||
        load("Raven/Assets/Shaders/Fragment/lit.frag", shaders.DirectionalLit.Fragment) == false)
    {
        return false;
    }
    shaders.UnlitMasked = shaders.Unlit;
    s_ImmediateLineShaders = shaders.Unlit;
    s_ImmediateScenePipelines.SetShaders(std::move(shaders));
    s_ImmediateSceneShadersReady = true;
    return true;
}

// 共通Scene命令を使えない場合に理由を返します。使える場合は、描画先の情報も更新します。
const char* PrepareImmediateScenePass()
{
    if (RenderCommand::CanRecordScene() == false)
    {
        return "no active frame or an unsupported render target";
    }
    if (RenderCommand::GetDevice()->GetIdentity().IsLive() == false)
    {
        // 寿命を追跡しない外部Contextでは、MeshのRHI Bufferを準備できません。
        return "rendering context is not managed by the engine";
    }
    if (LoadImmediateSceneShaders() == false)
    {
        return "standard scene shaders are unavailable";
    }
    if (s_ImmediateScenePipelines.SelectTarget(*RenderCommand::GetDevice()) == false)
    {
        return "render target format is unsupported";
    }
    return nullptr;
}

bool PrepareImmediateSceneFrame(Renderer::PreparedRHISceneFrame& outFrame)
{
    RHIDevice& device = *RenderCommand::GetDevice();
    // EndSceneが閉じた受付を、Snapshot構築の間だけ戻します。PrepareRHISceneFrameが再び閉じます。
    s_SceneQueueActive = true;
    // Pipelineを持たないMaterial用の既定Stateです。
    PipelineSpecification source{};
    source.Cull = CullMode::None;
    source.DebugName = "Default Scene Pipeline";
    RHIMaterialProperties opaque;
    RHIMaterialProperties transparent;
    transparent.SurfaceType = MaterialSurfaceType::Transparent;
    RHIMaterialProperties masked;
    masked.SurfaceType = MaterialSurfaceType::Masked;

    PipelineSpecification litSource = source;
    litSource.Cull = CullMode::Back;
    RHIMaterialProperties litOpaque;
    litOpaque.ShadingModel = MaterialShadingModel::DirectionalLit;
    RHIMaterialProperties litTransparent = litOpaque;
    litTransparent.SurfaceType = MaterialSurfaceType::Transparent;

    RHIMaterialPipelines materialPipelines;
    materialPipelines.UnlitMasked = s_ImmediateScenePipelines.Resolve(device, source, masked);
    materialPipelines.LitOpaque = s_ImmediateScenePipelines.Resolve(device, litSource, litOpaque);
    materialPipelines.LitTransparent = s_ImmediateScenePipelines.Resolve(device, litSource, litTransparent);
    return Renderer::PrepareRHISceneFrame(device,
        s_ImmediateScenePipelines.Resolve(device, source, opaque),
        s_ImmediateScenePipelines.Resolve(device, source, transparent),
        nullptr, math::Mat4::Identity(), outFrame, materialPipelines, &s_ImmediateScenePipelines);
}

bool DrawImmediateSceneItems(const Renderer::PreparedRHISceneFrame& frame,
    const std::vector<RHISceneDrawItem>& items)
{
    if (items.empty() == true)
    {
        return true;
    }
    const RHIDrawScope scope = RenderCommand::IsOffscreenRenderTargetActive() == true ?
        RHIDrawScope::Offscreen : RHIDrawScope::Main;
    RHIDrawStatistics draws;
    const bool recorded = RenderCommand::RecordScene([&frame, &items, &draws, scope](RHISceneCommandList& target)
        {
            RHIStatisticsCommandList commands(target, scope);
            if (RHISceneMeshRenderer::Draw(commands, frame.OpaquePipeline,
                frame.TransparentPipeline, items) == false)
            {
                return false;
            }
            draws = commands.GetStatistics(scope);
            return true;
        });
    if (recorded == true)
    {
        Renderer::RecordDraws(scope, draws);
    }
    return recorded;
}

// OpenGLはEndSceneで描画を完了します。共通Draw Itemで描けないMaterialがある場合も、
// 描画順は全Draw Itemを並べてから決め、連続する共通描画の間へLegacy描画を挟みます。
void FlushSceneRenderQueues(const RendererCameraContext& cameraContext)
{
    if (s_OpaqueQueue.empty() == true && s_TransparentQueue.empty() == true)
    {
        return;
    }

    const char* pUnavailable = PrepareImmediateScenePass();
    if (pUnavailable != nullptr)
    {
        ReportLegacyReason(pUnavailable);
    }

    // Queueには共通Draw Itemで描くものだけを戻し、PrepareRHISceneFrameへ渡します。
    std::vector<SceneRenderItem> submitted = std::move(s_OpaqueQueue);
    submitted.insert(submitted.end(), std::make_move_iterator(s_TransparentQueue.begin()),
        std::make_move_iterator(s_TransparentQueue.end()));
    s_OpaqueQueue.clear();
    s_TransparentQueue.clear();
    std::vector<bool> usesLegacy(submitted.size(), true);
    for (std::size_t index = 0; index < submitted.size(); ++index)
    {
        const SceneRenderItem& item = submitted[index];
        const char* pReason = pUnavailable != nullptr ? pUnavailable : FindLegacyReason(item);
        if (pReason != nullptr)
        {
            ReportLegacyReason(pReason);
            continue;
        }
        usesLegacy[index] = false;
        (item.MaterialProperties.SurfaceType == MaterialSurfaceType::Transparent ?
            s_TransparentQueue : s_OpaqueQueue).push_back(item);
    }

    Renderer::PreparedRHISceneFrame frame;
    if (pUnavailable == nullptr && PrepareImmediateSceneFrame(frame) == false)
    {
        // DX12/Vulkanと同じく、準備に失敗したSceneを一部だけ描いたFrameは表示しません。
        std::cerr << "[Renderer] Scene frame preparation failed; discarding this frame.\n";
        RenderCommand::AbortSceneFrame();
        return;
    }

    std::vector<RHISceneDrawItem> items(submitted.size());
    std::size_t preparedIndex = 0;
    for (std::size_t index = 0; index < submitted.size(); ++index)
    {
        if (usesLegacy[index] == false)
        {
            items[index] = std::move(frame.Items[preparedIndex]);
            ++preparedIndex;
            continue;
        }
        // Legacy描画は順序を決めるための分類と深さだけを設定します。
        std::array<float, 3> minimum{};
        std::array<float, 3> maximum{};
        GetLocalBounds(submitted[index].Mesh, minimum, maximum);
        items[index].Material.SurfaceType = submitted[index].MaterialProperties.SurfaceType;
        items[index].SortDepth = RHISceneDrawItemBuilder::ComputeSortDepth(
            cameraContext.View * submitted[index].Transform, minimum, maximum);
    }

    std::vector<RHISceneDrawItem> run;
    run.reserve(preparedIndex);
    for (const std::size_t index : RHISceneMeshRenderer::BuildDrawOrder(items))
    {
        if (usesLegacy[index] == false)
        {
            run.push_back(std::move(items[index]));
            continue;
        }
        if (DrawImmediateSceneItems(frame, run) == false)
        {
            return;
        }
        run.clear();
        DrawSceneItem(submitted[index], cameraContext);
    }
    // 失敗時はRecordSceneがFrameを破棄済みです。未描画のDraw Itemもここで解放されます。
    static_cast<void>(DrawImmediateSceneItems(frame, run));
}
// 現在の描画先に合うDebug Line Pipelineを返します。Deviceが寿命切れを検出した場合は作り直します。
const RHIDebugLinePipelines* ResolveImmediateLinePipelines(RHIDevice& device)
{
    RHIGraphicsPipelineTarget target{};
    if (device.GetGraphicsPipelineTarget(target) == false)
    {
        return nullptr;
    }
    auto entry = std::find_if(s_ImmediateLinePipelines.begin(), s_ImmediateLinePipelines.end(),
        [&target](const auto& candidate) { return candidate.first == target; });
    if (entry == s_ImmediateLinePipelines.end())
    {
        entry = s_ImmediateLinePipelines.insert(entry, { target, {} });
    }
    RHIDebugLinePipelines& pipelines = entry->second;
    const RHIContextIdentity identity = device.GetIdentity();
    if (pipelines.IsValid() == false || pipelines.Overlay->IsCompatibleWith(identity) == false ||
        pipelines.DepthTested->IsCompatibleWith(identity) == false)
    {
        pipelines = {};
        if (Renderer::CreateRHIDebugLinePipelines(device, s_ImmediateLineShaders.Vertex,
            s_ImmediateLineShaders.Fragment, pipelines) == false)
        {
            return nullptr;
        }
    }
    return &pipelines;
}

void FlushImmediateDebugLines()
{
    if (s_DebugLineQueue.empty() == true)
    {
        return;
    }
    const char* pUnavailable = PrepareImmediateScenePass();
    if (pUnavailable != nullptr)
    {
        // 登録済みの線を次のFrameやSceneへ持ち越しません。
        s_DebugLineQueue.clear();
        if (s_ReportedLegacyReasons.insert(std::string("debug lines: ") + pUnavailable).second == true)
        {
            std::cerr << "[Renderer] Debug lines are not drawn: " << pUnavailable << ".\n";
        }
        return;
    }

    RHIDevice& device = *RenderCommand::GetDevice();
    const RHIDebugLinePipelines* pPipelines = ResolveImmediateLinePipelines(device);
    Renderer::PreparedRHISceneFrame frame;
    if (Renderer::PrepareRHIDebugLines(device, nullptr,
        pPipelines != nullptr ? *pPipelines : RHIDebugLinePipelines{},
        math::Mat4::Identity(), frame.DebugLineItems) == false)
    {
        std::cerr << "[Renderer] Debug line preparation failed; discarding this frame.\n";
        RenderCommand::AbortSceneFrame();
        return;
    }
    frame.OpaquePipeline = pPipelines->Overlay;
    frame.TransparentPipeline = pPipelines->Overlay;
    // 失敗時はRecordSceneがFrameを破棄済みです。
    static_cast<void>(DrawImmediateSceneItems(frame, frame.DebugLineItems));
}

// 物体を描き終えた現在の描画先へ、登録済みの画面単位の処理を重ねます。
void FlushImmediateSceneEffects()
{
    if (s_SceneEffectQueue.empty() == true)
    {
        return;
    }
    const char* pUnavailable = PrepareImmediateScenePass();
    if (pUnavailable != nullptr)
    {
        for (const auto& effect : s_SceneEffectQueue)
        {
            effect->Reject(pUnavailable);
        }
        s_SceneEffectQueue.clear();
        return;
    }

    const auto effects = Renderer::PrepareRHISceneEffects(*RenderCommand::GetDevice());
    if (effects.empty() == true)
    {
        return;
    }
    const RHIDrawScope scope = RenderCommand::IsOffscreenRenderTargetActive() == true ?
        RHIDrawScope::Offscreen : RHIDrawScope::Main;
    RHIDrawStatistics mainDraws;
    RHIDrawStatistics offscreenDraws;
    const bool recorded = RenderCommand::RecordScene([&](RHISceneCommandList& target)
        {
            RHIStatisticsCommandList commands(target, scope);
            if (Renderer::RecordRHISceneEffectPasses(commands, effects) == false ||
                Renderer::RecordRHISceneEffectComposites(commands, effects) == false)
            {
                return false;
            }
            mainDraws = commands.GetStatistics(RHIDrawScope::Main);
            offscreenDraws = commands.GetStatistics(RHIDrawScope::Offscreen);
            return true;
        });
    if (recorded == true)
    {
        Renderer::RecordDraws(RHIDrawScope::Main, mainDraws);
        Renderer::RecordDraws(RHIDrawScope::Offscreen, offscreenDraws);
    }
}

void ClearImmediatePipelines()
{
    s_ImmediateScenePipelines.Clear();
    s_ImmediateLinePipelines.clear();
    s_ImmediateSceneShadersReady = false;
}
} // namespace

RendererStatistics Renderer::s_Statistics{};
RendererStatistics Renderer::s_CompletedStatistics{};
RHIDrawScope Renderer::s_StatisticsScope = RHIDrawScope::Main;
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
    // 旧Deviceが生成したPipelineは、Deviceを作り直す前に解放します。
    ClearImmediatePipelines();
    s_ReportedLegacyReasons.clear();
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
    s_CompletedStatistics = s_Statistics;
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
    Diagnostics::RecordCounter("Renderer.Main.DrawCalls", s_Statistics.Main.DrawCalls,
        Diagnostics::DiagnosticCategory::Renderer);
    Diagnostics::RecordCounter("Renderer.Offscreen.DrawCalls", s_Statistics.Offscreen.DrawCalls,
        Diagnostics::DiagnosticCategory::Renderer);
    Diagnostics::RecordCounter("Renderer.AuxiliaryWindow.DrawCalls", s_Statistics.AuxiliaryWindow.DrawCalls,
        Diagnostics::DiagnosticCategory::Renderer);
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
    s_SceneEffectQueue.clear();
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
    s_SceneEffectQueue.clear();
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
        FlushImmediateSceneEffects();
    }

    {
        RAVEN_PROFILE_SCOPE("Renderer::DebugOverlay");

        // ====================================================================
        // Debug Overlay Pass
        // ====================================================================
        // 通常のOpaque/Transparent描画が完了した後にPhysics / Animation表示を重ねます。
        // Debug Rendererは線をQueueへ登録し、ここで登録順にまとめて描きます。
        if (drawDebugOverlay != nullptr)
        {
            s_CollectingDebugLines = true;
            drawDebugOverlay();
            s_CollectingDebugLines = false;
        }
        FlushImmediateDebugLines();
    }
}

void Renderer::SetSceneFrame(RHISceneFrameLifecycle* pFrame)
{
    if (pFrame == nullptr)
    {
        // WindowとContextが有効な間に、描画待ちのResourceとPipelineを解放します。
        s_SceneQueueActive = false;
        s_OpaqueQueue.clear();
        s_TransparentQueue.clear();
        s_DebugLineQueue.clear();
        s_SceneEffectQueue.clear();
        ClearImmediatePipelines();
    }
    RenderCommand::SetSceneFrame(pFrame);
}

void Renderer::ClearSceneTarget(float red, float green, float blue, float alpha)
{
    if (s_ExplicitSceneMode == true)
    {
        return;
    }
    RenderCommand::SetClearColor(red, green, blue, alpha);
    RenderCommand::Clear();
}

void Renderer::ResizeSceneViewport(uint32_t width, uint32_t height)
{
    if (s_ExplicitSceneMode == false)
    {
        RenderCommand::SetViewport(0, 0, width, height);
    }
}

Ref<Pipeline> Renderer::CreateUnlitScenePipeline(const PipelineSpecification& source)
{
    PipelineSpecification specification = source;
    specification.Shader.reset();
    if (GetRHIBackend() == RHIBackend::OpenGL)
    {
        specification.Shader = s_UnlitSceneShader.lock();
        if (specification.Shader == nullptr)
        {
            specification.Shader = Shader::Create(
                "Raven/Assets/Shaders/Vertex/test.vert", "Raven/Assets/Shaders/Fragment/test.frag");
            s_UnlitSceneShader = specification.Shader;
        }
        if (specification.Shader == nullptr)
        {
            return nullptr;
        }
    }
    return Pipeline::Create(specification);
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

RHIViewport Renderer::GetSceneViewport()
{
    return s_ExplicitSceneMode == true ? s_FrameViewport : RenderCommand::GetViewport();
}

void Renderer::SubmitDebugLines(
    const std::vector<DebugLineVertex>& vertices,
    const std::vector<uint32_t>& indices,
    const math::Mat4& view,
    const math::Mat4& projection,
    DebugLineDepth depth)
{
    if (vertices.empty() == true || indices.empty() == true)
    {
        return;
    }

    DebugLineBatch batch{};
    batch.Vertices = vertices;
    batch.Indices = indices;
    batch.View = view;
    batch.Projection = projection;
    batch.Depth = depth;
    s_DebugLineQueue.push_back(std::move(batch));
    if (s_ExplicitSceneMode == false && s_CollectingDebugLines == false)
    {
        FlushImmediateDebugLines();
    }
}

bool Renderer::SubmitSceneEffect(const Ref<RHISceneEffect>& effect)
{
    if (effect == nullptr || s_SceneQueueActive == false || s_CameraContext.Valid == false)
    {
        return false;
    }
    s_SceneEffectQueue.push_back(effect);
    return true;
}

std::vector<Ref<RHISceneEffectFrame>> Renderer::PrepareRHISceneEffects(RHIDevice& device)
{
    std::vector<Ref<RHISceneEffectFrame>> frames;
    for (const auto& effect : std::exchange(s_SceneEffectQueue, {}))
    {
        if (auto frame = effect->Prepare(device); frame != nullptr)
        {
            frames.push_back(std::move(frame));
        }
    }
    return frames;
}

bool Renderer::RecordRHISceneEffectPasses(
    RHISceneCommandList& commands, const std::vector<Ref<RHISceneEffectFrame>>& effects)
{
    if (effects.empty() == true)
    {
        return true;
    }
    if (commands.BeginOffscreenSequence() == false)
    {
        return false;
    }
    const bool recorded = std::all_of(effects.begin(), effects.end(),
        [&commands](const auto& effect) { return effect->RecordPasses(commands); });
    // 途中で失敗してもEndを試み、Viewの描画先へ戻します。
    return commands.EndOffscreenSequence() == true && recorded == true;
}

bool Renderer::RecordRHISceneEffectComposites(
    RHISceneCommandList& commands, const std::vector<Ref<RHISceneEffectFrame>>& effects)
{
    return std::all_of(effects.begin(), effects.end(),
        [&commands](const auto& effect) { return effect->RecordComposite(commands); });
}

bool Renderer::CreateRHIDebugLinePipelines(
    RHIDevice& device,
    const RHIShaderBinary& vertexShader,
    const RHIShaderBinary& fragmentShader,
    RHIDebugLinePipelines& outPipelines)
{
    outPipelines = {};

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
    specification.DebugName = "Debug Line Overlay Pipeline";

    RHIDebugLinePipelines pipelines;
    pipelines.Overlay = device.CreateGraphicsPipeline(specification);
    specification.DepthTest = true;
    specification.DebugName = "Debug Line Depth Pipeline";
    pipelines.DepthTested = device.CreateGraphicsPipeline(specification);
    if (pipelines.IsValid() == false)
    {
        return false;
    }
    outPipelines = std::move(pipelines);
    return true;
}

bool Renderer::PrepareRHIDebugLines(
    RHIDevice& device,
    const Ref<RHITexture>& defaultTexture,
    const RHIDebugLinePipelines& pipelines,
    const math::Mat4& clipCorrection,
    std::vector<RHISceneDrawItem>& outItems)
{
    outItems.clear();
    if (s_DebugLineQueue.empty() == true)
    {
        return true;
    }
    if (pipelines.IsValid() == false ||
        (defaultTexture == nullptr && device.GetBackend() != RHIBackend::OpenGL))
    {
        s_DebugLineQueue.clear();
        return false;
    }

    std::vector<RHISceneDrawItem> items;
    items.reserve(s_DebugLineQueue.size());
    std::size_t uploadedBytes = 0u;
    for (const DebugLineBatch& batch : s_DebugLineQueue)
    {
        RHIBufferSpecification vertexSpec{};
        vertexSpec.Size = batch.Vertices.size() * sizeof(DebugLineVertex);
        vertexSpec.Usage = RHIBufferUsage::Vertex;
        vertexSpec.MemoryUsage = RHIMemoryUsage::Static;
        vertexSpec.DebugName = "Debug Line Vertex Buffer";

        RHIBufferSpecification indexSpec{};
        indexSpec.Size = batch.Indices.size() * sizeof(uint32_t);
        indexSpec.Usage = RHIBufferUsage::Index;
        indexSpec.MemoryUsage = RHIMemoryUsage::Static;
        indexSpec.DebugName = "Debug Line Index Buffer";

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
        item.Pipeline = batch.Depth == DebugLineDepth::Tested ? pipelines.DepthTested : pipelines.Overlay;
        item.Material.Texture = defaultTexture;
        item.Material.Tint = { 1.0f, 1.0f, 1.0f, 1.0f };
        item.Material.SurfaceType = MaterialSurfaceType::Transparent;
        item.ClipTransform = RHISceneDrawItemBuilder::ToColumnMajor(
            clipCorrection * batch.Projection * batch.View);
        items.push_back(std::move(item));
        uploadedBytes += vertexSpec.Size + indexSpec.Size;
    }

    if (defaultTexture != nullptr &&
        device.PrepareSceneTextures({ defaultTexture }, pipelines.Overlay) == false)
    {
        s_DebugLineQueue.clear();
        return false;
    }
    Diagnostics::RecordCounter("Renderer.DebugLine.UploadedBytes", static_cast<double>(uploadedBytes),
        Diagnostics::DiagnosticCategory::Renderer);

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
    s_SceneEffectQueue.clear();
    ClearImmediatePipelines();
}

const RendererStatistics& Renderer::GetStatistics()
{
    return s_Statistics;
}

const RendererStatistics& Renderer::GetCompletedStatistics()
{
    return s_CompletedStatistics;
}

void RendererStatistics::Add(RHIDrawScope scope, const RHIDrawStatistics& draws)
{
    RHIDrawStatistics& target = scope == RHIDrawScope::Offscreen ? Offscreen :
        scope == RHIDrawScope::AuxiliaryWindow ? AuxiliaryWindow : Main;
    target.Add(draws);
    RHIDrawStatistics::Add(draws);
}

void Renderer::RecordIndexedDraw(uint32_t indexCount, PrimitiveTopology topology)
{
    RHIDrawStatistics draw;
    draw.Record(indexCount, topology);
    s_Statistics.Add(RenderCommand::IsOffscreenRenderTargetActive() == true ?
        RHIDrawScope::Offscreen : s_StatisticsScope, draw);
}

void Renderer::RecordDraws(const RHIStatisticsCommandList& commands)
{
    for (const RHIDrawScope scope : { RHIDrawScope::Main, RHIDrawScope::Offscreen, RHIDrawScope::AuxiliaryWindow })
    {
        RecordDraws(scope, commands.GetStatistics(scope));
    }
}

void Renderer::RecordDraws(RHIDrawScope scope, const RHIDrawStatistics& draws)
{
    s_Statistics.Add(scope, draws);
}

RHIDrawScope Renderer::SetStatisticsScope(RHIDrawScope scope)
{
    return std::exchange(s_StatisticsScope, scope);
}

RHIDrawScope Renderer::GetStatisticsScope()
{
    return s_StatisticsScope;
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

    // Opaque / Transparentの分類は通常Rendererと共有します。Transparentの深さは
    // RHISceneDrawItemBuilderが求め、描画順はRHISceneMeshRenderer::BuildDrawOrderだけで決めます。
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
    const RHIMaterialPipelines& materialPipelines,
    RHIScenePipelineCache* pScenePipelines)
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

    // Queueを解放する前に、Draw Itemと同じ順序で各Materialの描画Stateを取り出します。
    std::vector<Ref<Pipeline>> sourcePipelines;
    sourcePipelines.reserve(items.size());
    for (const auto* pQueue : { &s_OpaqueQueue, &s_TransparentQueue })
    {
        for (const SceneRenderItem& item : *pQueue)
        {
            sourcePipelines.push_back(item.SourcePipeline);
        }
    }

    // 失敗時もQueueを閉じ、次Frameに旧Sceneの描画を持ち越しません。
    s_SceneQueueActive = false;
    s_OpaqueQueue.clear();
    s_TransparentQueue.clear();
    if (built == false || opaquePipeline == nullptr || transparentPipeline == nullptr)
    {
        return false;
    }

    if (items.empty() == false && pScenePipelines != nullptr &&
        pScenePipelines->SelectTarget(device) == false)
    {
        std::cerr << "[Renderer] Scene render target format is unsupported.\n";
        return false;
    }

    std::uint32_t materialDrawCount = 0u;
    for (std::size_t index = 0; index < items.size(); ++index)
    {
        RHISceneDrawItem& item = items[index];
        const Ref<Pipeline>& source = sourcePipelines[index];
        const bool selectsState = pScenePipelines != nullptr && source != nullptr;
        if (selectsState == true)
        {
            item.Pipeline = pScenePipelines->Resolve(device, source->GetSpecification(), item.Material);
        }
        else if (item.Material.RequiresMaterialConstants() == true)
        {
            item.Pipeline = materialPipelines.Resolve(item.Material);
        }
        if (item.Pipeline == nullptr &&
            (selectsState == true || item.Material.RequiresMaterialConstants() == true))
        {
            std::cerr << "[Renderer] No RHI pipeline for the Material state or shading model.\n";
            return false;
        }
        if (item.Material.RequiresMaterialConstants() == false)
        {
            continue;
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
    RHISceneCommandList& target,
    const PreparedRHISceneFrame& preparedFrame,
    const std::function<bool(RHISceneCommandList&)>& beforeFinish)
{
    // off-screen View、Outline、Picking、UIを含む全Drawを、描画先別に数えます。
    RHIStatisticsCommandList commands(target, RHIDrawScope::Main);
    // off-screen Passは、Mainへの描画を中断しないよう先にまとめて記録します。
    // SurfaceとDebug Lineを同じActive Frameへ記録してから一度だけEnd/Presentします。
    if (RecordRHISceneEffectPasses(commands, preparedFrame.Effects) == false ||
        RHISceneMeshRenderer::Draw(
        commands, preparedFrame.OpaquePipeline,
        preparedFrame.TransparentPipeline, preparedFrame.Items) == false ||
        RecordRHISceneEffectComposites(commands, preparedFrame.Effects) == false)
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
        RecordDraws(commands);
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
    // 粒子数0のDynamic Mesh等、描く内容がない場合は登録しません。
    if (mesh->GetGeometry() != nullptr && mesh->GetGeometry()->GetIndices().empty() == true)
    {
        return;
    }

    auto properties = material->GetRHIProperties(parameters.BaseColor);
    if (s_SceneQueueActive && s_CameraContext.Valid)
    {
        // 非有限の変換は頂点位置が定まらず、CommandListもFrame全体を失敗として扱います。
        // 1つのEntityの異常で画面全体を失わないよう、そのDrawだけを全Backendで除外します。
        if (IsFinite(s_CameraContext.Projection * s_CameraContext.View * transform) == false)
        {
            if (s_ReportedInvalidTransform == false)
            {
                s_ReportedInvalidTransform = true;
                std::cerr << "[Renderer] Skipped scene draws with a non-finite transform. Entity: "
                    << entityID << '\n';
            }
            return;
        }

        SceneRenderItem item{};
        item.Mesh = mesh;
        item.Material = material;
        item.MaterialProperties = std::move(properties);
        item.Transform = transform;
        item.EntityID = entityID;
        item.SourcePipeline = material->GetPipeline();

        if (item.MaterialProperties.SurfaceType == MaterialSurfaceType::Transparent)
        {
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
