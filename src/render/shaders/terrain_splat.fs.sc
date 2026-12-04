$input v_uv, v_normal

#include <bgfx_shader.sh>

SAMPLER2D(s_terrainLayer0, 0);
SAMPLER2D(s_terrainLayer1, 1);
SAMPLER2D(s_terrainLayer2, 2);
SAMPLER2D(s_terrainLayer3, 3);
SAMPLER2D(s_terrainWeights, 4);
SAMPLER2D(s_terrainNormal0, 5);
SAMPLER2D(s_terrainNormal1, 6);
SAMPLER2D(s_terrainNormal2, 7);
SAMPLER2D(s_terrainNormal3, 8);

uniform vec4 u_terrainTiling;
uniform vec4 u_terrainLight;

void main()
{
    vec4 weights = texture2D(s_terrainWeights, v_uv);
    const float total = dot(weights, vec4(1.0, 1.0, 1.0, 1.0));
    weights = total > 0.0001 ? weights / total : vec4(1.0, 0.0, 0.0, 0.0);

    const vec3 layer0 = texture2D(s_terrainLayer0, v_uv * u_terrainTiling.x).rgb;
    const vec3 layer1 = texture2D(s_terrainLayer1, v_uv * u_terrainTiling.y).rgb;
    const vec3 layer2 = texture2D(s_terrainLayer2, v_uv * u_terrainTiling.z).rgb;
    const vec3 layer3 = texture2D(s_terrainLayer3, v_uv * u_terrainTiling.w).rgb;
    const vec3 albedo = layer0 * weights.x + layer1 * weights.y + layer2 * weights.z +
                        layer3 * weights.w;

    const vec3 normal0 = texture2D(s_terrainNormal0, v_uv * u_terrainTiling.x).xyz * 2.0 - 1.0;
    const vec3 normal1 = texture2D(s_terrainNormal1, v_uv * u_terrainTiling.y).xyz * 2.0 - 1.0;
    const vec3 normal2 = texture2D(s_terrainNormal2, v_uv * u_terrainTiling.z).xyz * 2.0 - 1.0;
    const vec3 normal3 = texture2D(s_terrainNormal3, v_uv * u_terrainTiling.w).xyz * 2.0 - 1.0;
    const vec2 detailNormal = normal0.xy * weights.x + normal1.xy * weights.y +
                              normal2.xy * weights.z + normal3.xy * weights.w;
    const vec3 baseNormal = normalize(v_normal);
    const vec3 tangent = normalize(cross(baseNormal, abs(baseNormal.y) > 0.99
                                                    ? vec3(1.0, 0.0, 0.0)
                                                    : vec3(0.0, 1.0, 0.0)));
    const vec3 bitangent = cross(baseNormal, tangent);
    const vec3 normal = normalize(baseNormal + tangent * detailNormal.x * 0.75 +
                                  bitangent * detailNormal.y * 0.75);
    const vec3 lightDirection = normalize(u_terrainLight.xyz);
    const float diffuse = max(dot(normal, lightDirection), 0.0);
    const float ambient = clamp(u_terrainLight.w, 0.0, 1.0);
    gl_FragColor = vec4(albedo * (ambient + (1.0 - ambient) * diffuse), 1.0);
}
