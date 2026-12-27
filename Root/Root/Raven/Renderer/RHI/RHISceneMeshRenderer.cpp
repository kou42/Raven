#include "Raven/Renderer/RHI/RHISceneMeshRenderer.h"
#include "Raven/Diagnostics/DiagnosticMeasurement.h"

#include <algorithm>
#include <cmath>
#include <limits>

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

std::vector<std::size_t> RHISceneMeshRenderer::BuildDrawOrder(const std::vector<RHISceneDrawItem>& items)
{
    std::vector<std::size_t> order;
    order.reserve(items.size());
    for (const bool transparentPass : { false, true })
    {
        for (std::size_t index = 0; index < items.size(); ++index)
        {
            if ((items[index].Material.SurfaceType == MaterialSurfaceType::Transparent) == transparentPass)
            {
                order.push_back(index);
            }
        }
    }

    // NaNは比較関数の順序条件を満たさないため、非有限値は最も遠い値として扱います。
    const auto depthOf = [&items](std::size_t index)
    {
        const float depth = items[index].SortDepth;
        return std::isfinite(depth) == true ? depth : (std::numeric_limits<float>::max)();
    };
    const auto transparentBegin = std::find_if(order.begin(), order.end(),
        [&items](std::size_t index)
        {
            return items[index].Material.SurfaceType == MaterialSurfaceType::Transparent;
        });
    std::stable_sort(transparentBegin, order.end(),
        [&depthOf](std::size_t left, std::size_t right) { return depthOf(left) > depthOf(right); });
    return order;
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
    // Swap完了までのCPU時間です。VSyncやDriver側の待機を含み得ます。
    Diagnostics::TraceScope trace("RHI.Present", Diagnostics::DiagnosticCategory::RHI);
    return frame.Present();
}
}
