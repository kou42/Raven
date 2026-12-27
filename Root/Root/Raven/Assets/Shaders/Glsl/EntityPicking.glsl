#type vertex
#version 330 core

// Picking PassではMeshの位置とUVだけを利用します。
// UVはMasked Materialの切り抜き判定だけに使い、Color / Normalには依存しないため、
// MeshRendererComponentを持つEntityを共通のPicking Materialで描画できます。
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

// Color Attachment 0は通常のScene表示用RGBA8が保持しています。
// Picking Passではlocation = 1のR32I AttachmentだけへEntity Indexを書き込み、
// Scene表示用Color Attachmentを変更しません。
layout(location = 1) out int o_EntityID;

uniform int u_EntityID;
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

    o_EntityID = u_EntityID;
}
