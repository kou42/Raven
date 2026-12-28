#version 330 core

// Scene View表示用Color Attachment 0だけへ出力し、Picking用の整数Attachmentは変更しません。
layout(location = 0) out vec4 o_Color;

// u_TintはOutlineの色、u_Alphaは切り抜き判定に使う描画対象のAlphaです。
uniform vec3 u_Tint;
uniform float u_Alpha;
in vec2 v_TexCoord;

// 描画対象がMaskedの場合だけ、通常描画と同じ条件で透明部分を除外します。
uniform sampler2D u_BaseColorTexture;
uniform int u_HasBaseColorTexture;
uniform int u_AlphaMaskEnabled;
uniform float u_AlphaCutoff;

void main()
{
    if (u_AlphaMaskEnabled != 0)
    {
        float alpha = u_Alpha;
        if (u_HasBaseColorTexture != 0)
        {
            alpha *= texture(u_BaseColorTexture, v_TexCoord).a;
        }
        if (alpha < u_AlphaCutoff)
        {
            discard;
        }
    }

    o_Color = vec4(u_Tint, 1.0);
}
