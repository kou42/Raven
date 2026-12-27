#version 330 core

in vec4 v_Color;
in vec2 v_TexCoord;

out vec4 FragColor;

uniform vec3 u_Tint;
uniform float u_Alpha;
uniform sampler2D u_BaseColorTexture;
uniform int u_HasBaseColorTexture;

void main()
{
    // 単色の矩形と画像でShaderを共有します。Textureを使わないDrawではSamplingしません。
    vec4 color = v_Color * vec4(u_Tint, u_Alpha);
    if (u_HasBaseColorTexture != 0)
    {
        color *= texture(u_BaseColorTexture, v_TexCoord);
    }
    FragColor = color;
}
