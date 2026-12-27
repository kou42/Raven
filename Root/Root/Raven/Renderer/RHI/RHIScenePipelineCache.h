#pragma once

#include "Raven/Renderer/RHI/RHIGraphicsPipeline.h"
#include "Raven/Renderer/RHI/RHIMaterialProperties.h"

#include <vector>

namespace Raven
{

class RHIDevice;

struct RHISceneShaderStages
{
    RHIShaderBinary Vertex;
    RHIShaderBinary Fragment;
};

// 標準Materialの種別ごとに使うShaderです。読み込めなかった種別は空のままにします。
struct RHISceneShaderSet
{
    RHISceneShaderStages Unlit;
    RHISceneShaderStages UnlitMasked;
    RHISceneShaderStages DirectionalLit;
};

// Materialが指定するDepth・Cull・Topologyと標準Shaderの種別から、Drawごとの
// Graphics Pipelineを選びます。全Backendで同じ規則を使います。
// - DepthWriteとBlendはMaterialの値ではなくSurface分類から決めます。
//   Opaque/MaskedはDepthを書き込み、TransparentはDepthを書き込まずBlendします。
// - 描画先のFormatが変わるResizeでは、所有者がClearを呼びます。
class RHIScenePipelineCache final
{
public:
    void SetShaders(RHISceneShaderSet shaders);
    void Clear();

    // 現在の描画先を取得します。Frame中に描画先を切り替えるBackendでは、切り替えごとに呼びます。
    bool SelectTarget(RHIDevice& device);
    // 対応するShaderがない場合と生成に失敗した場合はnullptrを返します。別のShaderへ置き換えません。
    Ref<RHIGraphicsPipeline> Resolve(RHIDevice& device, const PipelineSpecification& source,
        const RHIMaterialProperties& material);

    // 標準Mesh Layoutと描画先を、作成情報へ設定します。DepthWrite/Blendは呼び出し側が決めます。
    static RHIGraphicsPipelineSpecification BuildSpecification(
        RHIBackend backend, const RHIGraphicsPipelineTarget& target, const PipelineSpecification& source,
        const RHIShaderBinary& vertexShader, const RHIShaderBinary& fragmentShader, bool usesMaterialConstants);

private:
    struct Key
    {
        RHIGraphicsPipelineTarget Target;
        PrimitiveTopology Topology = PrimitiveTopology::Triangles;
        CullMode Cull = CullMode::Back;
        FrontFace FrontFaceMode = FrontFace::CounterClockwise;
        DepthCompareOperator DepthCompare = DepthCompareOperator::Less;
        bool DepthTest = true;
        bool Transparent = false;
        bool Masked = false;
        MaterialShadingModel ShadingModel = MaterialShadingModel::Unlit;

        bool operator==(const Key&) const = default;
    };
    struct Entry
    {
        Key State;
        Ref<RHIGraphicsPipeline> Pipeline;
    };

    RHISceneShaderSet m_Shaders;
    RHIGraphicsPipelineTarget m_Target;
    std::vector<Entry> m_Entries;
};

} // namespace Raven
