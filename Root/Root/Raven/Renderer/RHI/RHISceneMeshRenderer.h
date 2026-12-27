#pragma once

#include "Raven/Renderer/RHI/RHISceneFrameLifecycle.h"

#include <algorithm>
#include <cstddef>
#include <limits>
#include <vector>

namespace Raven
{

// Sceneの描画データをAPI非依存の値として受け取ります。
// Buffer/Textureの所有権はRefで保持し、RendererはFrameを開始・終了しません。
struct RHISceneDrawItem
{
    Ref<RHIBuffer> VertexBuffer;
    Ref<RHIBuffer> IndexBuffer;
    uint32_t IndexCount = 0;
    // SceneのEntityIndexです。GenerationはGPUへ送らず、Readback後にSceneから再取得します。
    uint32_t EntityID = 0u;
    RHIMaterialProperties Material;
    std::array<float, 16> ClipTransform{};
    // World Normal行列。RequiresMaterialConstants()のMaterialだけが使用します。
    std::array<float, RHISceneMaterialConstants::NormalTransformFloatCount> NormalTransform{};
    // Material種別からFrame開始前に解決したPipelineです。
    // 未設定時は呼び出し側が渡すOpaque / TransparentのUnlit Pipelineを使います。
    Ref<RHIGraphicsPipeline> Pipeline;
    // View空間Z。右手系で-Zを見るCameraでは小さい値ほど遠方です。
    float ViewDepth = 0.0f;
};

// Directional LitとMaskedの標準Material用Pipelineです。Render Target依存のためRuntimeが所有します。
struct RHIMaterialPipelines
{
    Ref<RHIGraphicsPipeline> UnlitMasked;
    // MaskedはOpaqueと同じDepth/Blendを使い、Cutoffは定数で切り替えるため共用します。
    Ref<RHIGraphicsPipeline> LitOpaque;
    Ref<RHIGraphicsPipeline> LitTransparent;

    // 標準Unlit Pipelineで描画できるMaterialと、未対応の組み合わせではnullptrを返します。
    Ref<RHIGraphicsPipeline> Resolve(const RHIMaterialProperties& material) const;
};

class RHISceneMeshRenderer final
{
public:
    // Frameの開始・終了・Presentを共通Lifecycle経由で実行します。
    // BeginFrameのResizeRequiredは描画せず返し、呼び出し元がResizeを判断します。
    // 描画中の失敗時はFrameが未完了のため、呼び出し元がContextをShutdownします。
    static RHIFrameResult DrawFrame(RHISceneFrameLifecycle& frame,
        RHISceneCommandList& commands,
        const Ref<RHIGraphicsPipeline>& opaquePipeline,
        const Ref<RHIGraphicsPipeline>& transparentPipeline,
        const std::vector<RHISceneDrawItem>& items)
    {
        // 入力が不正な場合はGPU Frameを開始しません。
        if (opaquePipeline == nullptr || transparentPipeline == nullptr)
        {
            return RHIFrameResult::FatalError;
        }
        const RHIFrameResult begin = frame.BeginFrame();
        if (begin != RHIFrameResult::Success)
        {
            return begin;
        }
        return DrawActiveFrame(frame, commands, opaquePipeline, transparentPipeline, items);
    }

    // ApplicationがBeginFrameを所有する経路では、二重Acquireを避けてこちらを呼びます。
    // このメソッドはActive Frameへの描画とEnd/Presentを担当し、Frame開始は行いません。
    // Texture Descriptor等の準備はBeginFrameより前に完了させてください。
    static RHIFrameResult DrawActiveFrame(RHISceneFrameLifecycle& frame,
        RHISceneCommandList& commands,
        const Ref<RHIGraphicsPipeline>& opaquePipeline,
        const Ref<RHIGraphicsPipeline>& transparentPipeline,
        const std::vector<RHISceneDrawItem>& items)
    {
        if (opaquePipeline == nullptr || transparentPipeline == nullptr ||
            Draw(commands, opaquePipeline, transparentPipeline, items) == false)
        {
            frame.AbortFrame();
            return RHIFrameResult::FatalError;
        }
        return FinishActiveFrame(frame);
    }

    // 描画命令の記録後だけ呼びます。Submitに失敗したFrameはPresentしません。
    // Applicationが受け取るResizeRequired/FatalErrorを変更せず伝えます。
    static RHIFrameResult FinishActiveFrame(RHISceneFrameLifecycle& frame);

    // Opaqueを登録順、Transparentを遠方から描画します。
    // MaskedとDirectional Litは、対応PipelineがDraw Itemへ解決済みの場合だけ描画します。
    // 失敗時は呼び出し側がFrameを破棄・終了する責務を持ちます。
    static bool Draw(RHISceneCommandList& commands,
        const Ref<RHIGraphicsPipeline>& opaquePipeline,
        const Ref<RHIGraphicsPipeline>& transparentPipeline,
        const std::vector<RHISceneDrawItem>& items)
    {
        if (opaquePipeline == nullptr || transparentPipeline == nullptr)
        {
            return false;
        }
        std::vector<std::size_t> transparentIndices;
        transparentIndices.reserve(items.size());
        // GPU命令を記録する前に不正な描画入力を検出します。
        for (std::size_t index = 0; index < items.size(); ++index)
        {
            const RHISceneDrawItem& item = items[index];
            if (item.VertexBuffer == nullptr || item.IndexBuffer == nullptr ||
                item.IndexCount == 0 || item.Material.ShadingModel == MaterialShadingModel::Custom ||
                (item.Material.RequiresMaterialConstants() == true && item.Pipeline == nullptr))
            {
                return false;
            }
            if (item.Material.SurfaceType == MaterialSurfaceType::Transparent)
            {
                transparentIndices.push_back(index);
            }
        }
        std::stable_sort(transparentIndices.begin(), transparentIndices.end(),
            [&items](std::size_t left, std::size_t right)
            {
                return items[left].ViewDepth < items[right].ViewDepth;
            });

        for (uint32_t pass = 0; pass < 2; ++pass)
        {
            const bool transparentPass = pass == 1;
            const Ref<RHIGraphicsPipeline>& pipeline = transparentPass == true ?
                transparentPipeline : opaquePipeline;
            if (commands.BindPipeline(pipeline) == false)
            {
                return false;
            }
            Ref<RHIGraphicsPipeline> boundPipeline = pipeline;
            const std::size_t count = transparentPass == true ?
                transparentIndices.size() : items.size();
            for (std::size_t draw = 0; draw < count; ++draw)
            {
                const RHISceneDrawItem& item = transparentPass == true ?
                    items[transparentIndices[draw]] : items[draw];
                if ((item.Material.SurfaceType == MaterialSurfaceType::Transparent) != transparentPass)
                {
                    continue;
                }
                const Ref<RHIGraphicsPipeline>& itemPipeline =
                    item.Pipeline != nullptr ? item.Pipeline : pipeline;
                if (itemPipeline != boundPipeline)
                {
                    if (commands.BindPipeline(itemPipeline) == false)
                    {
                        return false;
                    }
                    boundPipeline = itemPipeline;
                }
                if (BindItem(commands, item, item.Material) == false ||
                    commands.DrawIndexed(item.VertexBuffer, item.IndexBuffer,
                        item.IndexCount) == false)
                {
                    return false;
                }
            }
        }
        return true;
    }

    // Bind済みPipelineへMaterialとDraw固有の変換を設定します。
    static bool BindItem(RHISceneCommandList& commands,
        const RHISceneDrawItem& item, const RHIMaterialProperties& material);

    // 通常Scene描画済みDepthを再利用し、EntityIndexだけを整数Attachmentへ出力します。
    // Scene Entityに属さない補助描画(EntityID=0)を除外します。
    // materialPipelineはDirectional Lit/Masked用です。Maskedの透明部分を除外し、
    // Color Passと同じVertex ShaderでDepthを一致させます。
    static bool DrawEntityPicking(
        RHISceneCommandList& commands,
        const Ref<RHIGraphicsPipeline>& pipeline,
        const std::vector<RHISceneDrawItem>& items,
        const Ref<RHIGraphicsPipeline>& materialPipeline = nullptr)
    {
        if (pipeline == nullptr || commands.BindPipeline(pipeline) == false)
        {
            return false;
        }
        Ref<RHIGraphicsPipeline> boundPipeline = pipeline;

        for (const RHISceneDrawItem& item : items)
        {
            if (item.EntityID == 0u)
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
            // Entity IDがTint領域を上書きするBackendがあるため、Materialを先にBindします。
            if (item.VertexBuffer == nullptr || item.IndexBuffer == nullptr ||
                (usesMaterial == true && BindItem(commands, item, item.Material) == false) ||
                (usesMaterial == false && commands.SetClipTransform(item.ClipTransform) == false) ||
                item.EntityID > static_cast<uint32_t>(
                    std::numeric_limits<std::int32_t>::max()) ||
                commands.SetEntityID(static_cast<std::int32_t>(item.EntityID)) == false ||
                commands.DrawIndexed(item.VertexBuffer, item.IndexBuffer,
                    item.IndexCount) == false)
            {
                return false;
            }
        }
        return true;
    }
};

} // namespace Raven
