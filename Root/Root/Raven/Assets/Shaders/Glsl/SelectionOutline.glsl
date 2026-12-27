#type vertex
#version 330 core

layout(location = 0) in vec3 a_Position;
layout(location = 2) in vec2 a_Texcoord;

out vec2 v_TexCoord;

uniform mat4 u_Model;
uniform mat4 u_View;
uniform mat4 u_Projection;

void main()
{
    v_TexCoord = a_Texcoord;
    gl_Position = u_Projection * u_View * u_Model * vec4(a_Position, 1.0);
}

#type fragment
#version 330 core

layout(location = 0) out vec4 o_Color;

uniform vec3 u_OutlineColor;
in vec2 v_TexCoord;

// 描画対象がMaskedの場合だけ、通常描画と同じ条件で透明部分を除外します。
uniform sampler2D u_BaseColorTexture;
uniform int u_HasBaseColorTexture;
uniform int u_AlphaMaskEnabled;
uniform float u_AlphaCutoff;
uniform float u_BaseAlpha;

void main()
{
    if (u_AlphaMaskEnabled != 0)
    {
        float alpha = u_BaseAlpha;
        if (u_HasBaseColorTexture != 0)
        {
            alpha *= texture(u_BaseColorTexture, v_TexCoord).a;
        }
        if (alpha < u_AlphaCutoff)
        {
            discard;
        }
    }

    // Selection OutlineはScene View表示用Color Attachment 0だけへ出力します。
    // Picking用R32I Attachment(location = 1)へは何も書き込まないため、
    // 直前のEntity Picking結果を壊しません。
    o_Color = vec4(u_OutlineColor, 1.0);
}
