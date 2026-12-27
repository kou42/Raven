#pragma once

#include <array>
#include <functional>
#include <optional>

#include "Raven/Core/Base.h"
#include "Raven/Math/MathMatrix.h"
#include "Raven/Renderer/Pipeline/Pipeline.h"
#include "Raven/Renderer/RHI/RHITypes.h"
#include "Raven/Renderer/RHI/RHIDrawStatistics.h"
#include "Raven/Renderer/RHI/RHISceneMeshRenderer.h"

#include <cstdint>
#include <vector>

namespace Raven
{

class Camera;
class Material;
class Mesh;
class RHIDevice;
class RHIGraphicsPipeline;
class RHISceneCommandList;
class RHISceneFrameLifecycle;
class RHISceneEffect;
class RHISceneEffectFrame;
class RHIScenePipelineCache;
class RHITexture;
enum class RHIFrameResult;
struct RHISceneDrawItem;
struct RHIShaderBinary;
struct RHISceneMesh;
class VertexArray;

// ============================================================================
// RendererStatistics
// ============================================================================
// 1 frame中にRendererが実際に発行した描画量を保持します。
// EditorのStatisticsPanelだけでなく、将来Profilerや自動テストからも参照できるよう
// 表示処理と分離し、Rendererが集計するEngine統計データとして定義します。
//
// 基底の値は全描画先の合計です。描画先別の内訳を加算すると合計に一致します。
// 描画命令を発行できたDrawだけを数えます。DX12/Vulkanでは、さらにFrameのPresentまで
// 成功した場合だけ反映します。GPU上での実行完了を表す値ではありません。
struct RendererStatistics : RHIDrawStatistics
{
    RHIDrawStatistics Main;
    RHIDrawStatistics Offscreen;
    RHIDrawStatistics AuxiliaryWindow;

    void Reset() { *this = {}; }
    void Add(RHIDrawScope scope, const RHIDrawStatistics& draws);
};

// ============================================================================
// RendererCameraContext
// ============================================================================
// 現在のScene描画で利用しているCamera行列をRenderer側へ保持する小さなContextです。
// Cameraオブジェクトへの参照を保持せず行列をコピーするため、EditorCamera/SceneCameraの
// 具体型や寿命にRendererが依存しません。
struct RendererCameraContext
{
    math::Mat4 View = math::Mat4::Identity();
    math::Mat4 Projection = math::Mat4::Identity();
    bool Valid = false;
};

// Debug線の深度の扱いです。どちらも深度は書き込みません。
enum class DebugLineDepth
{
    // 常に手前へ重ねます。画面上の文字と、既定のWorld Debugが使います。
    Overlay = 0,
    // Sceneの深度と比較し、物体に隠れる部分を描きません。
    Tested
};

struct RHIDebugLinePipelines
{
    Ref<RHIGraphicsPipeline> Overlay;
    Ref<RHIGraphicsPipeline> DepthTested;

    bool IsValid() const { return Overlay != nullptr && DepthTested != nullptr; }
};

class Renderer
{
public:
    static void Init();
    static bool TryInit(RHIBackend backend);
    static void Shutdown();

    static void BeginFrame();
    // 全描画後の既存統計を発行します。状態をResetせず、GPU操作も行いません。
    static void PublishFrameDiagnostics();

    // Cameraを伴う通常の3D Scene描画入口です。
    // BeginSceneからEndSceneまで、このCameraが通常描画とDebug Passの共通Contextになります。
    static void BeginScene(const Camera& camera);

    // Cameraを必要としない旧Sandbox等の簡易描画用入口です。
    // Camera Contextは無効化されるため、Camera依存のDebug描画は実行されません。
    static void BeginScene();
    // Debug描画は呼び出し元が同期的に渡し、Rendererはコールバックを保持しません。
    static void EndScene(const std::function<void()>& drawDebugOverlay = {});

    // OpenGLの通常Sceneが描画するFrameを借用します。所有者はFrameを破棄する前にnullptrを設定します。
    static void SetSceneFrame(RHISceneFrameLifecycle* pFrame);
    // 通常Sceneの描画先をClearします。DX12/VulkanではRuntimeがFrame開始時にClearするため、
    // 色の指定は使用しません。Sceneは描画Backendを判定せずに呼び出せます。
    static void ClearSceneTarget(float red, float green, float blue, float alpha);
    // Window Resizeを即時描画のViewportへ反映します。DX12/VulkanではRuntimeのResizeが担当します。
    static void ResizeSceneViewport(uint32_t width, uint32_t height);
    // 標準Unlit Shaderを使う通常Scene用Pipelineを生成します。source.Shaderは無視します。
    // OpenGLでShaderを読み込めない場合と、Pipelineを生成できない場合はnullptrを返します。
    // DX12/VulkanではShaderをRuntimeが所有するため、描画Stateだけを保持します。
    static Ref<Pipeline> CreateUnlitScenePipeline(const PipelineSpecification& source);

    // Explicit RuntimeではEndScene時にLegacy描画せず、QueueをPrepareFrameまで保持します。
    static void SetExplicitSceneMode(bool enabled);
    static bool IsExplicitSceneMode();
    static void SetFrameViewport(uint32_t width, uint32_t height);
    static RHIViewport GetFrameViewport();
    // 画面上の文字を画素単位で配置するための、現在のScene描画領域です。
    static RHIViewport GetSceneViewport();

    static const RendererCameraContext& GetCameraContext();

    struct DebugLineVertex
    {
        math::Vec3 Position{};
        math::Vec3 Color{ 1.0f, 1.0f, 1.0f };
        math::Vec2 Texcoord{};
    };

    // Debug LineをCPU Queueへ登録します。登録順に描きます。
    // DX12/VulkanはPrepareRHIDebugLines()でGPU Bufferを生成します。OpenGLはEndSceneの最後に、
    // EndSceneの外で登録した線はその場で、現在の描画先へ描きます。
    static void SubmitDebugLines(
        const std::vector<DebugLineVertex>& vertices,
        const std::vector<uint32_t>& indices,
        const math::Mat4& view,
        const math::Mat4& projection,
        DebugLineDepth depth = DebugLineDepth::Overlay);

    // 画面単位の処理を、現在のSceneへ登録します。BeginScene(camera)からEndSceneまでの間に呼びます。
    // 登録順に描きます。OpenGLはEndSceneで、DX12/VulkanはPrepareRHISceneEffects()で準備します。
    static bool SubmitSceneEffect(const Ref<RHISceneEffect>& effect);
    // 登録済みの処理のGPU Resourceを、Frameの記録開始前に生成します。Queueは必ず空になります。
    static std::vector<Ref<RHISceneEffectFrame>> PrepareRHISceneEffects(RHIDevice& device);
    // Viewの描画先を選択している間に、off-screen Passをまとめて記録します。
    static bool RecordRHISceneEffectPasses(
        RHISceneCommandList& commands, const std::vector<Ref<RHISceneEffectFrame>>& effects);
    static bool RecordRHISceneEffectComposites(
        RHISceneCommandList& commands, const std::vector<Ref<RHISceneEffectFrame>>& effects);
    // どちらかを生成できない場合は、出力を空にしてfalseを返します。
    static bool CreateRHIDebugLinePipelines(
        RHIDevice& device,
        const RHIShaderBinary& vertexShader,
        const RHIShaderBinary& fragmentShader,
        RHIDebugLinePipelines& outPipelines);

    // 通常Color PassのDepthを読み、選択Meshの拡大Hullを描画します。
    static bool CreateRHISelectionOutlinePipeline(
        RHIDevice& device, const RHIGraphicsPipeline& opaquePipeline,
        const RHIShaderBinary& fragmentShader, Ref<RHIGraphicsPipeline>& outPipeline);

    static bool DrawRHISelectionOutline(
        RHISceneCommandList& commands, const Ref<RHIGraphicsPipeline>& pipeline,
        const std::vector<RHISceneDrawItem>& items, uint32_t selectedEntityID,
        const Ref<RHIGraphicsPipeline>& materialPipeline = nullptr);

    // Explicit Scene ViewのEntity Picking専用Pipelineを生成します。
    // 通常Color PipelineとShader/Attachment形式を分離し、R32Sintだけへ書き込みます。
    // usesMaterialConstantsはDirectional Lit/Masked用Shaderを渡す場合に指定します。
    static bool CreateRHIEntityPickingPipeline(
        RHIDevice& device,
        const PipelineSpecification& source,
        const RHIShaderBinary& vertexShader,
        const RHIShaderBinary& fragmentShader,
        Ref<RHIGraphicsPipeline>& outPipeline,
        bool usesMaterialConstants = false);
    static bool PrepareRHIDebugLines(
        RHIDevice& device,
        const Ref<RHITexture>& defaultTexture,
        const RHIDebugLinePipelines& pipelines,
        const math::Mat4& clipCorrection,
        std::vector<RHISceneDrawItem>& outItems);

    static void DrawIndexed(const Ref<VertexArray>& vertexArray);
    struct DrawParameters
    {
        // 色Overrideは描画単位の値です。共有Materialの正規色は変更しません。
        std::optional<std::array<float, 4>> BaseColor;
    };

    // entityIDはExplicit BackendのPicking Snapshotへだけ伝播します。
    // 0はShadow等の補助描画またはScene外の描画を表します。
    static void Draw(const Ref<Mesh>& mesh, const Ref<Material>& material,
        const math::Mat4& transform, uint32_t entityID = 0u);
    static void Draw(const Ref<Mesh>& mesh, const Ref<Material>& material,
        const math::Mat4& transform, uint32_t entityID, const DrawParameters& parameters);

    // 現在の通常Scene QueueをExplicit RHI用の値Snapshotへ変換します。
    // Buffer生成・更新は呼び出し前に完了させます。Device指定時はFrame開始前に
    // 遅延Texture AssetをGPU Resourceへ解決します。
    // 失敗時はoutMeshesを変更せず、半端なSnapshotを呼び出し側へ残しません。
    static bool BuildRHISceneMeshes(
        const Ref<RHITexture>& defaultTexture,
        std::vector<RHISceneMesh>& outMeshes, RHIDevice* pDevice = nullptr);

    // 通常RendererのCamera Contextを使い、Explicit RHIへ渡す最終Draw Itemまで構築します。
    static bool BuildRHISceneDrawItems(
        const Ref<RHITexture>& defaultTexture,
        const math::Mat4& clipCorrection,
        std::vector<RHISceneDrawItem>& outItems, RHIDevice* pDevice = nullptr);

    // 通常MaterialのPipeline stateと標準Mesh Layoutから、Explicit Scene用の
    // Opaque / Transparent Pipelineを同じRender Target向けに生成します。
    static bool CreateRHIScenePipelines(
        RHIDevice& device,
        const Material& material,
        const RHIShaderBinary& vertexShader,
        const RHIShaderBinary& fragmentShader,
        Ref<RHIGraphicsPipeline>& outOpaquePipeline,
        Ref<RHIGraphicsPipeline>& outTransparentPipeline);

    // Legacy Pipeline実体を生成できないExplicit-only起動では、共通Specificationを
    // 直接受け取り、同じPipeline変換規約を利用します。
    static bool CreateRHIScenePipelines(
        RHIDevice& device,
        const PipelineSpecification& source,
        const RHIShaderBinary& vertexShader,
        const RHIShaderBinary& fragmentShader,
        Ref<RHIGraphicsPipeline>& outOpaquePipeline,
        Ref<RHIGraphicsPipeline>& outTransparentPipeline);

    // MaskedとDirectional Lit用のPipelineを生成します。Unlit Maskedはsource、
    // Directional LitはLitMaterialFactoryと同じBack CullのStateを使用します。
    // 全Pipelineが揃った場合だけ出力を更新します。
    static bool CreateRHIMaterialPipelines(
        RHIDevice& device,
        const PipelineSpecification& source,
        const RHIShaderBinary& unlitVertexShader,
        const RHIShaderBinary& unlitFragmentShader,
        const RHIShaderBinary& litVertexShader,
        const RHIShaderBinary& litFragmentShader,
        RHIMaterialPipelines& outPipelines);

    // Queueを閉じ、Texture Binding準備後にExplicit RHIのBegin/Draw/End/Presentを実行します。
    // BeginFrame前に構築・Descriptor準備を済ませる描画Snapshotです。
    struct PreparedRHISceneFrame
    {
        std::vector<RHISceneDrawItem> Items;
        Ref<RHIGraphicsPipeline> OpaquePipeline;
        Ref<RHIGraphicsPipeline> TransparentPipeline;
        Ref<RHIGraphicsPipeline> DebugLinePipeline;
        std::vector<RHISceneDrawItem> DebugLineItems;
        std::vector<Ref<RHISceneEffectFrame>> Effects;
    };

    // pScenePipelinesを渡すと、MaterialのPipelineが指定するDepth/Cull等からDrawごとに選択します。
    // Pipelineを持たないMaterialには、従来どおり引数のPipelineを使用します。
    static bool PrepareRHISceneFrame(
        RHIDevice& device,
        const Ref<RHIGraphicsPipeline>& opaquePipeline,
        const Ref<RHIGraphicsPipeline>& transparentPipeline,
        const Ref<RHITexture>& defaultTexture,
        const math::Mat4& clipCorrection,
        PreparedRHISceneFrame& outFrame,
        const RHIMaterialPipelines& materialPipelines = {},
        RHIScenePipelineCache* pScenePipelines = nullptr);

    // 呼び出し側がBeginFrameを実行済みのときに使用します。
    static RHIFrameResult DrawPreparedRHISceneFrame(
        RHISceneFrameLifecycle& frame,
        RHISceneCommandList& commands,
        const PreparedRHISceneFrame& preparedFrame,
        const std::function<bool(RHISceneCommandList&)>& beforeFinish = {});

    static RHIFrameResult DrawRHISceneFrame(
        RHIDevice& device,
        RHISceneFrameLifecycle& frame,
        RHISceneCommandList& commands,
        const Ref<RHIGraphicsPipeline>& opaquePipeline,
        const Ref<RHIGraphicsPipeline>& transparentPipeline,
        const Ref<RHITexture>& defaultTexture,
        const math::Mat4& clipCorrection);

    // 現在のFrameでここまでに反映済みの統計です。
    static const RendererStatistics& GetStatistics();
    // 直前に完了したFrameの統計です。DX12/VulkanはUI構築後に描画するため、表示にはこちらを使います。
    static const RendererStatistics& GetCompletedStatistics();
    // Legacy描画を1件記録します。描画先はoff-screen Passの有無と、現在の統計区分から決めます。
    static void RecordIndexedDraw(uint32_t indexCount, PrimitiveTopology topology);
    // 成立したFrameの描画をまとめて反映します。
    static void RecordDraws(const RHIStatisticsCommandList& commands);
    static void RecordDraws(RHIDrawScope scope, const RHIDrawStatistics& draws);
    // 補助Windowを描く間だけ区分を切り替え、直前の区分を返します。
    static RHIDrawScope SetStatisticsScope(RHIDrawScope scope);
    static RHIDrawScope GetStatisticsScope();

private:
    static RendererStatistics s_Statistics;
    static RendererStatistics s_CompletedStatistics;
    static RHIDrawScope s_StatisticsScope;
    static RendererCameraContext s_CameraContext;
};

}
