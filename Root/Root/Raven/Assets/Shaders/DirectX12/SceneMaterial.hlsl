// Directional LitとMaskedの標準Materialで使用します。SceneMesh.hlslのBinding契約に
// b3 = RHISceneMaterialConstants(24 DWORDのRoot Constants)を加えたものです。
cbuffer ClipConstants : register(b0)
{
    column_major float4x4 u_ClipTransform;
};

cbuffer MaterialConstants : register(b1)
{
    float4 u_Tint;
};

cbuffer EntityPickingConstants : register(b2)
{
    int u_EntityID;
};

cbuffer SceneMaterialConstants : register(b3)
{
    float4 u_NormalTransform[3];
    float4 u_LightDirectionIntensity;
    float4 u_LightColorAmbient;
    // x = alpha cutoff、y = Directional Lit有効、z = Base Color Alpha
    float4 u_Parameters;
};

Texture2D u_Texture : register(t0);
SamplerState u_Sampler : register(s0);

struct VSInput
{
    float3 Position : POSITION;
    float3 Color : COLOR;
    float2 TexCoord : TEXCOORD;
    float3 Normal : NORMAL;
};

struct VSOutput
{
    float4 Position : SV_POSITION;
    float3 Color : COLOR;
    float2 TexCoord : TEXCOORD0;
    float3 WorldNormal : TEXCOORD1;
};

VSOutput VSMain(VSInput input)
{
    VSOutput output;
    output.Position = mul(u_ClipTransform, float4(input.Position, 1.0f));
    output.Color = input.Color;
    output.TexCoord = input.TexCoord;
    output.WorldNormal = float3(0.0f, 0.0f, 1.0f);
    // Unlit MaskedはNormalを参照しません。Normalを持たないMeshで0除算を起こさないよう分岐します。
    if (u_Parameters.y != 0.0f)
    {
        output.WorldNormal = normalize(float3(
            dot(u_NormalTransform[0].xyz, input.Normal),
            dot(u_NormalTransform[1].xyz, input.Normal),
            dot(u_NormalTransform[2].xyz, input.Normal)));
    }
    return output;
}

// MaskedはBlendせずDepthを書き込むため、cutoff未満だけをDepth書き込み前に破棄します。
void ClipMaskedAlpha(float alpha)
{
    if (alpha < u_Parameters.x)
    {
        discard;
    }
}

float4 PSMain(VSOutput input) : SV_TARGET
{
    float4 baseColor = float4(input.Color, 1.0f) * u_Tint *
        u_Texture.Sample(u_Sampler, input.TexCoord);
    ClipMaskedAlpha(baseColor.a);
    if (u_Parameters.y == 0.0f)
    {
        return baseColor;
    }

    // lit.fragと同じLambert計算です。LightDirectionは光が進むWorld方向です。
    float3 toLight = normalize(-u_LightDirectionIntensity.xyz);
    float nDotL = max(dot(normalize(input.WorldNormal), toLight), 0.0f);
    float3 ambient = baseColor.rgb * u_LightColorAmbient.w;
    float3 diffuse = baseColor.rgb * u_LightColorAmbient.rgb *
        (nDotL * u_LightDirectionIntensity.w);
    return float4(ambient + diffuse, baseColor.a);
}

int PickingPSMain(VSOutput input) : SV_TARGET
{
    ClipMaskedAlpha(u_Texture.Sample(u_Sampler, input.TexCoord).a * u_Parameters.z);
    return u_EntityID;
}

float4 OutlinePSMain(VSOutput input) : SV_TARGET
{
    ClipMaskedAlpha(u_Texture.Sample(u_Sampler, input.TexCoord).a * u_Parameters.z);
    return float4(u_Tint.rgb, 1.0f);
}
