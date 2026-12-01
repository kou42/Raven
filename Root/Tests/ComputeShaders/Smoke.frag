#version 450
layout(set = 0, binding = 0) uniform sampler3D volume;
layout(location = 0) out vec4 color;
layout(location = 0) flat in int instance;
void main()
{
    // 各インスタンスが別の行を描くため、件数0と複数件をピクセルで区別できる。
    if (int(gl_FragCoord.y) != instance) { discard; }
    int i = int(gl_FragCoord.x);
    vec3 uvw = (vec3(i & 1, (i >> 1) & 1, i >> 2) + 0.5) / 2.0;
    color = vec4(texture(volume, uvw).r, 1, 0, 1);
}
