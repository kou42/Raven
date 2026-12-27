#version 450

layout(location = 0) in vec3 fragColor;
layout(location = 1) in vec2 fragUV;
layout(location = 2) in vec3 fragWorldNormal;

layout(location = 0) out vec4 outColor;

layout(set = 0, binding = 0) uniform sampler2D baseColorTexture;

layout(push_constant) uniform MeshMaterial
{
    layout(offset = 64) vec4 Tint;
} meshMaterial;

layout(set = 1, binding = 0, std140) uniform MaterialConstants
{
    vec4 NormalTransform[3];
    vec4 LightDirectionIntensity;
    vec4 LightColorAmbient;
    // x = alpha cutoff、y = Directional Lit有効、z = Base Color Alpha
    vec4 Parameters;
} material;

void main()
{
    vec4 baseColor = vec4(fragColor, 1.0) * meshMaterial.Tint * texture(baseColorTexture, fragUV);
    // MaskedはBlendせずDepthを書き込むため、cutoff未満だけをDepth書き込み前に破棄します。
    if (baseColor.a < material.Parameters.x)
    {
        discard;
    }
    if (material.Parameters.y == 0.0)
    {
        outColor = baseColor;
        return;
    }

    // lit.fragと同じLambert計算です。LightDirectionは光が進むWorld方向です。
    vec3 toLight = normalize(-material.LightDirectionIntensity.xyz);
    float nDotL = max(dot(normalize(fragWorldNormal), toLight), 0.0);
    vec3 ambient = baseColor.rgb * material.LightColorAmbient.w;
    vec3 diffuse = baseColor.rgb * material.LightColorAmbient.rgb *
        (nDotL * material.LightDirectionIntensity.w);
    outColor = vec4(ambient + diffuse, baseColor.a);
}
