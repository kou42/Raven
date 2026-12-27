#include "Raven/Editor/EditorLayer.h"

#include "Raven/Core/Application.h"
#include "Raven/Renderer/Material/Material.h"
#include "Raven/Renderer/Mesh/Mesh.h"
#include "Raven/Renderer/Pipeline/Pipeline.h"
#include "Raven/Renderer/RenderCommand.h"
#include "Raven/Renderer/Renderer.h"
#include "Raven/Renderer/RHI/RHIOffscreenRenderTarget.h"
#include "Raven/Renderer/Shader/Shader.h"
#include "Raven/Scene/Components.h"
#include "Raven/Scene/Scene.h"

#include <cassert>
#include <limits>

namespace Raven
{

void EditorLayer::RenderEntityPickingPass(
    const Ref<RHIOffscreenRenderTarget>& renderTarget,
    const Camera& camera)
{
    // 要求がないFrameでは、描画もGPU完了待ちも行いません。
    if (m_Application == nullptr || renderTarget->HasPendingEntityPickingRequest() == false)
    {
        return;
    }

    Scene* activeScene = m_Application->GetScene();
    if (activeScene == nullptr)
    {
        return;
    }

    // ========================================================================
    // Lazy creation of Editor-only picking material
    // ========================================================================
    // Picking Shaderはゲーム内Materialとは完全に分離します。
    // そのため通常ShaderへEditor専用のEntity ID出力を追加する必要がなく、ゲーム描画APIを汚しません。
    if (m_EntityPickingMaterial == nullptr)
    {
        Ref<Shader> pickingShader = Shader::Create(
            "Raven/Assets/Shaders/Glsl/EntityPicking.glsl");

        if (pickingShader == nullptr)
        {
            assert(false && "Failed to create Entity Picking shader.");
            return;
        }

        PipelineSpecification pipelineSpecification{};
        pipelineSpecification.DebugName = "Editor Entity Picking Pipeline";
        pipelineSpecification.Shader = pickingShader;
        pipelineSpecification.Topology = PrimitiveTopology::Triangles;

        // 通常SceneにはCull=NoneのMaterialも存在するため、PickingだけBack Faceを落として
        // 見えているGeometryを選択不能にしないよう両面を描画します。
        pipelineSpecification.Cull = CullMode::None;
        pipelineSpecification.FrontFaceMode = FrontFace::CounterClockwise;

        // 通常Scene描画済みのDepth Bufferを再利用します。
        // 同じGeometryを再描画するとDepth値はほぼ等しいためLessではなくLessEqualを使います。
        // DX12/Vulkanと同じくDepthを書き、透明Geometryが重なる場合も最前面のIDを残します。
        pipelineSpecification.DepthTest = true;
        pipelineSpecification.DepthWrite = true;
        pipelineSpecification.DepthCompare = DepthCompareOperator::LessEqual;
        pipelineSpecification.Blend = false;

        Ref<Pipeline> pickingPipeline = Pipeline::Create(pipelineSpecification);
        if (pickingPipeline == nullptr)
        {
            assert(false && "Failed to create Entity Picking pipeline.");
            return;
        }

        m_EntityPickingMaterial = CreateRef<Material>(pickingPipeline);
    }

    // 要求はPassを開始できる状態になってから取り出します。
    RHIEntityPickingRequest request{};
    if (renderTarget->TakePendingEntityPickingRequest(request) == false ||
        RenderCommand::BeginEntityPickingPass(renderTarget, request) == false)
    {
        return;
    }
    DrawPickableEntities(*activeScene, camera);
    // 同期Readbackに失敗した場合は結果を公開せず、現在の選択を維持します。
    static_cast<void>(RenderCommand::EndEntityPickingPass(renderTarget, request));
}

void EditorLayer::DrawPickableEntities(Scene& scene, const Camera& camera)
{
    // 通常描画と同じく、Clip行列をCPUで合成してu_Modelへ渡します。Shader内で行列を掛けると
    // 丸めが異なり、同じGeometryでも通常描画のDepthとLessEqualで一致しない場合があります。
    // Camera UniformはPass全体で共通です。
    // Renderer::BeginScene()/EndScene()を使うとDebug Overlayまで再描画されるため、
    // Picking PassではMaterialへ直接設定し、Mesh::Draw()だけを発行します。
    m_EntityPickingMaterial->SetUniform("u_View", math::Mat4::Identity());
    m_EntityPickingMaterial->SetUniform("u_Projection", math::Mat4::Identity());
    const math::Mat4 viewProjection = camera.GetProjectionMatrix() * camera.GetViewMatrix();

    // ========================================================================
    // ECS Entity ID rendering
    // ========================================================================
    // SceneGame固有の所有ListではなくECS Viewを走査することで、Cloth / Jelly / Human等、
    // Layer側が生成したMeshRenderer Entityも同じPicking経路へ自動的に参加します。
    scene.EvaluateWorldTransforms();
    for (auto [entity, transform, meshRenderer]
        : scene.View<TransformComponent, MeshRendererComponent>())
    {
        if (meshRenderer.IsValid() == false)
        {
            continue;
        }

        math::Mat4 world;
        if (scene.TryGetEvaluatedWorldMatrix(entity.GetHandle(), world) == false)
        {
            continue;
        }

        if (entity.GetIndex()
            > static_cast<EntityIndex>(std::numeric_limits<int>::max()))
        {
            assert(false && "EntityIndex exceeds R32I picking range.");
            continue;
        }

        m_EntityPickingMaterial->SetUniform(
            "u_EntityID",
            static_cast<int>(entity.GetIndex()));
        m_EntityPickingMaterial->SetUniform(
            "u_Model",
            viewProjection * world);

        // Maskedの透明部分を選択対象から外すため、描画Materialと同じ切り抜き条件を渡します。
        if (meshRenderer.Material != nullptr)
        {
            m_EntityPickingMaterial->SetAlphaMaskUniformsFrom(*meshRenderer.Material);
        }

        // Editor専用Passも通常Materialと同じRHICommandList経路を利用します。
        // RendererAPI objectを受け渡さないことでPicking描画をBackend非依存のMaterial APIへ揃えます。
        m_EntityPickingMaterial->Bind();
        // 共通Draw Itemは頂点配列を使わないため、更新されたMeshの頂点配列をここで同期します。
        meshRenderer.Mesh->SyncGeometry();
        meshRenderer.Mesh->Draw();
    }
}

} // namespace Raven
