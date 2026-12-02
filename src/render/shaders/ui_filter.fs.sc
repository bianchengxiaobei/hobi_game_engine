$input v_texcoord0, v_color0

#include <bgfx_shader.sh>

SAMPLER2D(s_tex, 0);
SAMPLER2D(s_mask, 1);

uniform vec4 u_filterA;
uniform vec4 u_filterB;
uniform vec4 u_filterC;
uniform vec4 u_filterRow0;
uniform vec4 u_filterRow1;
uniform vec4 u_filterRow2;
uniform vec4 u_filterRow3;

void main()
{
    vec4 color = texture2D(s_tex, v_texcoord0);
    float mode = u_filterA.x;

    if (mode < 0.5)
    {
        gl_FragColor = color * v_color0;
    }
    else if (mode < 1.5)
    {
        vec3 rgb = vec3(
            dot(u_filterRow0.xyz, color.rgb) + u_filterRow0.w * color.a,
            dot(u_filterRow1.xyz, color.rgb) + u_filterRow1.w * color.a,
            dot(u_filterRow2.xyz, color.rgb) + u_filterRow2.w * color.a);
        gl_FragColor = vec4(rgb, color.a) * v_color0;
    }
    else if (mode < 3.5)
    {
        vec2 offset = u_filterB.xy;
        float sigma = max(u_filterA.z, 0.001);
        float scale = max(1.0, sigma * 0.5);
        vec4 sum = vec4(0.0, 0.0, 0.0, 0.0);
        float weightSum = 0.0;
        for (int i = -4; i <= 4; ++i)
        {
            float fi = float(i);
            float weight = exp(-(fi * fi) / (2.0 * sigma * sigma));
            sum += texture2D(s_tex, v_texcoord0 + offset * (fi * scale)) * weight;
            weightSum += weight;
        }
        gl_FragColor = sum / weightSum;
    }
    else if (mode < 4.5)
    {
        vec4 shadow = texture2D(s_tex, v_texcoord0 - u_filterB.xy);
        gl_FragColor = shadow.a * u_filterC;
    }
    else if (mode < 5.5)
    {
        gl_FragColor = color * u_filterC;
    }
    else
    {
        float maskAlpha = texture2D(s_mask, v_texcoord0).a;
        gl_FragColor = color * maskAlpha;
    }
}
