// Raven/Renderer/Material/LitMaterialFactory.cpp
#include "Raven/Renderer/Material/LitMaterialFactory.h"

#include "Raven/Renderer/Material/Material.h"
#include "Raven/Renderer/Pipeline/Pipeline.h"
#include "Raven/Renderer/RHI/RHITypes.h"
#include "Raven/Renderer/Shader/Shader.h"
#include "Raven/Renderer/Texture/Texture.h"

namespace Raven
{
namespace
{
Ref<Material> CreateLitMaterial(
    const math::Vec4& baseColorFactor,
    const Ref<Texture>& baseColorTexture,
    MaterialSurfaceType surfaceType,
    float alphaCutoff,
    const DirectionalLightSettings& light)
{
    Ref<Shader> shader = Shader::Create(
        "Raven/Assets/Shaders/Vertex/lit.vert",
        "Raven/Assets/Shaders/Fragment/lit.frag");
    if (shader == nullptr &&
        GetRHIBackend() != RHIBackend::DirectX12 &&
        GetRHIBackend() != RHIBackend::Vulkan)
    {
        return nullptr;
    }

    // Explicit BackendではShader binaryとnative PipelineをScene Runtimeが所有します。
    // Material側は描画分類とPipeline stateだけを保持するため、Legacy Shaderがなくても
    // SpecificationPipelineを生成し、OpenGL Shaderの生成失敗とは区別します。

    PipelineSpecification pipelineSpecification{};
    pipelineSpecification.DebugName = "Directional Lit Geometry Pipeline";
    pipelineSpecification.Shader = shader;
    pipelineSpecification.Topology = PrimitiveTopology::Triangles;
    pipelineSpecification.Cull = CullMode::Back;
    pipelineSpecification.FrontFaceMode = FrontFace::CounterClockwise;
    pipelineSpecification.DepthTest = true;
    pipelineSpecification.DepthWrite = true;
    pipelineSpecification.DepthCompare = DepthCompareOperator::Less;
    pipelineSpecification.Blend = false;

    Ref<Pipeline> pipeline = Pipeline::Create(pipelineSpecification);
    if (pipeline == nullptr)
    {
        return nullptr;
    }

    Ref<Material> material = CreateRef<Material>(pipeline);
    if (material == nullptr)
    {
        return nullptr;
    }

    // Explicit BackendではShaderがnullのため、種別を明示して光源とCutoffの対応表を選びます。
    material->SetShadingModel(MaterialShadingModel::DirectionalLit);

    // SurfaceTypeはRender Queue分類の正規データです。
    // MaskedをBlend扱いにせずOpaque Passへ残すことで、cutout部分以外は通常Geometryと同様に
    // Depthを書き込みます。Transparentだけが後段のTransparent Passへ送られます。
    material->SetSurfaceType(surfaceType);

    material->SetBaseColor({baseColorFactor.x, baseColorFactor.y, baseColorFactor.z, baseColorFactor.w});
    if (baseColorTexture != nullptr)
    {
        material->SetTexture("u_BaseColorTexture", baseColorTexture, 0);
    }
    material->SetAlphaCutoff(alphaCutoff);
    material->SetDirectionalLight(light);

    return material;
}
} // namespace

Ref<Material> LitMaterialFactory::CreateDirectionalLit(
    const DirectionalLightSettings& light)
{
    return CreateLitMaterial(
        math::Vec4{ 1.0f, 1.0f, 1.0f, 1.0f },
        nullptr,
        MaterialSurfaceType::Opaque,
        0.5f,
        light);
}

Ref<Material> LitMaterialFactory::CreateDirectionalLit(
    const math::Vec4& baseColorFactor,
    const Ref<Texture>& baseColorTexture,
    const DirectionalLightSettings& light)
{
    return CreateLitMaterial(
        baseColorFactor,
        baseColorTexture,
        MaterialSurfaceType::Opaque,
        0.5f,
        light);
}

Ref<Material> LitMaterialFactory::CreateDirectionalLit(
    const math::Vec4& baseColorFactor,
    const Ref<Texture>& baseColorTexture,
    MaterialSurfaceType surfaceType,
    float alphaCutoff,
    const DirectionalLightSettings& light)
{
    return CreateLitMaterial(
        baseColorFactor,
        baseColorTexture,
        surfaceType,
        alphaCutoff,
        light);
}

} // namespace Raven
