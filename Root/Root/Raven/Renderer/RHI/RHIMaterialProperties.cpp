#include "Raven/Renderer/RHI/RHIMaterialProperties.h"

namespace Raven
{

RHISceneMaterialConstants BuildRHISceneMaterialConstants(const RHIMaterialProperties& material)
{
    const DirectionalLightSettings& light = material.Light;
    const bool masked = material.SurfaceType == MaterialSurfaceType::Masked;
    const bool lit = material.ShadingModel == MaterialShadingModel::DirectionalLit;

    RHISceneMaterialConstants constants;
    constants.LightDirectionIntensity = {
        light.Direction.x, light.Direction.y, light.Direction.z, light.Intensity };
    constants.LightColorAmbient = {
        light.Color.x, light.Color.y, light.Color.z, light.AmbientIntensity };
    // Alphaは0以上に正規化済みなので、cutoff 0ではどのFragmentも破棄されません。
    constants.Parameters = {
        masked == true ? material.AlphaCutoff : 0.0f,
        lit == true ? 1.0f : 0.0f,
        material.Tint[3],
        0.0f };
    return constants;
}

} // namespace Raven
