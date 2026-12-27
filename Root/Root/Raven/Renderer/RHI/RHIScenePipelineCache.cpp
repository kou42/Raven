#include "Raven/Renderer/RHI/RHIScenePipelineCache.h"

#include "Raven/Renderer/Mesh/MeshGeometry.h"
#include "Raven/Renderer/RHI/RHIDevice.h"

#include <algorithm>
#include <string>
#include <utility>

namespace Raven
{

void RHIScenePipelineCache::SetShaders(RHISceneShaderSet shaders)
{
    m_Entries.clear();
    m_Shaders = std::move(shaders);
}

void RHIScenePipelineCache::Clear()
{
    m_Entries.clear();
    m_Shaders = {};
    m_Target = {};
}

bool RHIScenePipelineCache::SelectTarget(RHIDevice& device)
{
    m_Target = {};
    return device.GetGraphicsPipelineTarget(m_Target) == true && m_Target.IsValid() == true;
}

Ref<RHIGraphicsPipeline> RHIScenePipelineCache::Resolve(RHIDevice& device,
    const PipelineSpecification& source, const RHIMaterialProperties& material)
{
    const bool lit = material.ShadingModel == MaterialShadingModel::DirectionalLit;
    if (lit == false && material.ShadingModel != MaterialShadingModel::Unlit)
    {
        return nullptr;
    }

    Key key;
    key.Target = m_Target;
    key.Topology = source.Topology;
    key.Cull = source.Cull;
    key.FrontFaceMode = source.FrontFaceMode;
    key.DepthCompare = source.DepthCompare;
    key.DepthTest = source.DepthTest;
    key.Transparent = material.SurfaceType == MaterialSurfaceType::Transparent;
    // Directional LitはCutoffを定数で切り替えるため、MaskedとOpaqueで同じPipelineを使います。
    key.Masked = lit == false && material.SurfaceType == MaterialSurfaceType::Masked;
    key.ShadingModel = material.ShadingModel;
    const auto found = std::find_if(m_Entries.begin(), m_Entries.end(),
        [&key](const Entry& entry) { return entry.State == key; });
    if (found != m_Entries.end())
    {
        return found->Pipeline;
    }

    const RHISceneShaderStages& shaders = lit == true ? m_Shaders.DirectionalLit :
        key.Masked == true ? m_Shaders.UnlitMasked : m_Shaders.Unlit;
    if (m_Target.IsValid() == false || shaders.Vertex.Code.empty() == true || shaders.Fragment.Code.empty() == true)
    {
        return nullptr;
    }
    RHIGraphicsPipelineSpecification specification = BuildSpecification(device.GetBackend(), m_Target, source,
        shaders.Vertex, shaders.Fragment, material.RequiresMaterialConstants());
    specification.DepthWrite = key.Transparent == false;
    specification.Blend = key.Transparent;
    specification.DebugName = std::string(source.DebugName != nullptr ? source.DebugName : "Unnamed Pipeline") +
        (key.Transparent == true ? " RHI Transparent" : " RHI Opaque");

    Ref<RHIGraphicsPipeline> pipeline = device.CreateGraphicsPipeline(specification);
    if (pipeline != nullptr)
    {
        m_Entries.push_back({ key, pipeline });
    }
    return pipeline;
}

RHIGraphicsPipelineSpecification RHIScenePipelineCache::BuildSpecification(
    RHIBackend backend, const RHIGraphicsPipelineTarget& target, const PipelineSpecification& source,
    const RHIShaderBinary& vertexShader, const RHIShaderBinary& fragmentShader, bool usesMaterialConstants)
{
    RHIGraphicsPipelineSpecification specification{};
    specification.BindingLayout = usesMaterialConstants == true ?
        GetRHIMaterialBindingLayout(backend) : GetRHIGraphicsBindingLayout(backend);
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
    if (backend == RHIBackend::DirectX12 || usesMaterialConstants == true)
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
    return specification;
}

} // namespace Raven
