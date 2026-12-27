#version 450

// SceneMaterial.vertと組み合わせ、通常描画と同じcutoffで透明部分を除外します。
layout(location = 1) in vec2 fragUV;

layout(location = 0) out vec4 outColor;

layout(set = 0, binding = 0) uniform sampler2D baseColorTexture;

layout(push_constant) uniform OutlineMaterial
{
    layout(offset = 64) vec4 Tint;
} outlineMaterial;

layout(set = 1, binding = 0, std140) uniform MaterialConstants
{
    vec4 NormalTransform[3];
    vec4 LightDirectionIntensity;
    vec4 LightColorAmbient;
    // x = alpha cutoff、z = Base Color Alpha。Tint領域は選択色が使用します。
    vec4 Parameters;
} material;

void main()
{
    if (texture(baseColorTexture, fragUV).a * material.Parameters.z < material.Parameters.x)
    {
        discard;
    }
    outColor = vec4(outlineMaterial.Tint.rgb, 1.0);
}
