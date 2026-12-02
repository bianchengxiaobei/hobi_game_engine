$input v_texcoord0

#include <bgfx_shader.sh>

SAMPLER2D(s_texY, 0);
SAMPLER2D(s_texU, 1);
SAMPLER2D(s_texV, 2);

uniform vec4 u_uvTransform;
uniform vec4 u_yuvParams;
uniform vec4 u_yuvFormat;
uniform vec4 u_yuvRow0;
uniform vec4 u_yuvRow1;
uniform vec4 u_yuvRow2;

void main()
{
    vec2 uv = v_texcoord0 * u_uvTransform.xy + u_uvTransform.zw;
    if (uv.x < 0.0 || uv.x > 1.0 || uv.y < 0.0 || uv.y > 1.0)
    {
        gl_FragColor = vec4(0.0, 0.0, 0.0, 1.0);
        return;
    }

    float y = texture2D(s_texY, uv).r * u_yuvParams.x + u_yuvParams.y;
    float u = texture2D(s_texU, uv).r * u_yuvParams.z + u_yuvParams.w;
    float vSample = u_yuvFormat.x > 0.5 ? texture2D(s_texV, uv).g : texture2D(s_texV, uv).r;
    float v = vSample * u_yuvParams.z + u_yuvParams.w;
    vec3 yuv = vec3(y, u, v);
    vec3 rgb = vec3(
        dot(u_yuvRow0.xyz, yuv) + u_yuvRow0.w,
        dot(u_yuvRow1.xyz, yuv) + u_yuvRow1.w,
        dot(u_yuvRow2.xyz, yuv) + u_yuvRow2.w);
    gl_FragColor = vec4(clamp(rgb, 0.0, 1.0), 1.0);
}
