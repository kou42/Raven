#version 330 core

in vec3 v_Color;
in vec2 v_TexCoord;

out vec4 FragColor;

uniform vec3 u_Tint;
uniform float u_Alpha;
uniform sampler2D u_BaseColorTexture;
uniform int u_HasBaseColorTexture;
uniform int u_AlphaMaskEnabled;
uniform float u_AlphaCutoff;

void main()
{
    // Uniformの既定値は0です。Texture/Maskedを設定しない既存の利用側は従来と同じ出力になります。
    vec4 textureColor = vec4(1.0);
    if (u_HasBaseColorTexture != 0)
    {
        textureColor = texture(u_BaseColorTexture, v_TexCoord);
    }

    vec4 color = textureColor * vec4(v_Color * u_Tint, u_Alpha);
    if (u_AlphaMaskEnabled != 0 && color.a < u_AlphaCutoff)
    {
        discard;
    }
    FragColor = color;
}
