$input a_position, a_color0
$output v_color0

#include <bgfx_shader.sh>

uniform mat4 u_debugViewProj;

void main()
{
    gl_Position = mul(u_debugViewProj, vec4(a_position, 1.0));
    v_color0 = a_color0;
}
