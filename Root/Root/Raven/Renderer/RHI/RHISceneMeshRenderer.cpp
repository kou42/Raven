#include "Raven/Renderer/RHI/RHISceneMeshRenderer.h"
#include "Raven/Diagnostics/DiagnosticMeasurement.h"

namespace Raven
{
Ref<RHIGraphicsPipeline> RHIMaterialPipelines::Resolve(const RHIMaterialProperties& material) const
{
    if (material.ShadingModel == MaterialShadingModel::DirectionalLit)
    {
        return material.SurfaceType == MaterialSurfaceType::Transparent ? LitTransparent : LitOpaque;
    }
    if (material.ShadingModel == MaterialShadingModel::Unlit &&
        material.SurfaceType == MaterialSurfaceType::Masked)
    {
        return UnlitMasked;
    }
    return nullptr;
}

bool RHISceneMeshRenderer::BindItem(RHISceneCommandList& commands,
    const RHISceneDrawItem& item, const RHIMaterialProperties& material)
{
    return commands.BindMaterial(material) == true &&
        (material.RequiresMaterialConstants() == false ||
            commands.SetNormalTransform(item.NormalTransform) == true) &&
        commands.SetClipTransform(item.ClipTransform) == true;
}

RHIFrameResult RHISceneMeshRenderer::FinishActiveFrame(RHISceneFrameLifecycle& frame)
{
    RHIFrameResult end;
    {
        // GPU完了時間ではなく、CPU側のEndFrame/Submit処理時間だけを計測します。
        // Presentを区間に含めず、失敗時の既存の呼出順・戻り値も維持します。
        Diagnostics::ProfiledTraceScope trace("RHI.Submit", Diagnostics::DiagnosticCategory::RHI);
        end = frame.EndFrame();
    }
    Diagnostics::RecordCounter("RHI.Submit.Success", end == RHIFrameResult::Success ? 1.0 : 0.0,
        Diagnostics::DiagnosticCategory::RHI);
    if (end != RHIFrameResult::Success)
    {
        return end;
    }
    return frame.Present();
}
}
