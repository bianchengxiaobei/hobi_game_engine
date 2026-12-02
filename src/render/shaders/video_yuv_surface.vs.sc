$input a_position, a_texcoord0
$output v_texcoord0

#include <bgfx_shader.sh>

uniform mat4 u_videoMvp;
uniform vec4 u_surfaceSize;

void main()
{
    vec3 position = vec3(a_position * u_surfaceSize.xy, 0.0);
    gl_Position = mul(u_videoMvp, vec4(position, 1.0));
    v_texcoord0 = a_texcoord0;
}