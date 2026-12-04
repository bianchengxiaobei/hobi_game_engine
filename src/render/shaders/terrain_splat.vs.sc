$input a_position, a_normal, a_texcoord0
$output v_uv, v_normal

#include <bgfx_shader.sh>

uniform mat4 u_terrainViewProj;

void main()
{
    gl_Position = mul(u_terrainViewProj, vec4(a_position, 1.0));
    v_uv = a_texcoord0;
    v_normal = a_normal;
}
