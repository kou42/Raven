#version 450

// Directional LitとMaskedの標準Materialで使用します。頂点LayoutはMeshVertexと一致させます。
layout(location = 0) in vec3 inPosition;
layout(location = 1) in vec3 inColor;
layout(location = 2) in vec2 inUV;
layout(location = 3) in vec3 inNormal;

layout(location = 0) out vec3 fragColor;
layout(location = 1) out vec2 fragUV;
layout(location = 2) out vec3 fragWorldNormal;

// SceneTriangle.vertと同じ80byteのPush Constant範囲を共有します。
layout(push_constant) uniform MeshTransform
{
    mat4 ClipTransform;
} meshTransform;

// C++側のRHISceneMaterialConstantsと同じ並びです。
layout(set = 1, binding = 0, std140) uniform MaterialConstants
{
    vec4 NormalTransform[3];
    vec4 LightDirectionIntensity;
    vec4 LightColorAmbient;
    vec4 Parameters;
} material;

void main()
{
    gl_Position = meshTransform.ClipTransform * vec4(inPosition, 1.0);
    fragColor = inColor;
    fragUV = inUV;

    vec3 worldNormal = vec3(
        dot(material.NormalTransform[0].xyz, inNormal),
        dot(material.NormalTransform[1].xyz, inNormal),
        dot(material.NormalTransform[2].xyz, inNormal));
    // Unlit MaskedはNormalを参照しません。Normalを持たないMeshで0除算を起こさないよう分岐します。
    fragWorldNormal = material.Parameters.y != 0.0 ? normalize(worldNormal) : vec3(0.0, 0.0, 1.0);
}
