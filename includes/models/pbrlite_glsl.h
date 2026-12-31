#ifndef PBRLITE_GLSL_H
#define PBRLITE_GLSL_H

/* PBRLite lighting for meshes. A fragment shader that includes this calls
 *     pbrlite(position_from_eye, vertex_normal, uv, texel)
 * where texel is the albedo sample. Maps need no tangents in the mesh. */
#define PBRLITE_GLSL \
    "uniform sampler2D u_albedo, u_normal, u_rough_metal, u_emission;\n" \
    "vec3 pbrlite(vec3 from_eye, vec3 normal, vec2 uv, vec4 texel) {\n" \
    "    vec3 n = normalize(normal);\n" \
    "    if (!gl_FrontFacing) n = -n;\n"              /* back of a leaf card */ \
    /* tangent and bitangent from how position and uv change on screen */ \
    "    vec3 p1 = dFdx(from_eye), p2 = dFdy(from_eye);\n" \
    "    vec2 t1 = dFdx(uv), t2 = dFdy(uv);\n" \
    "    vec3 a = cross(p2, n), b = cross(n, p1);\n" \
    "    vec3 T = a * t1.x + b * t2.x, B = a * t1.y + b * t2.y;\n" \
    "    float longest = max(dot(T, T), dot(B, B));\n" \
    "    if (longest > 0.0) {\n" \
    "        vec3 bump = texture(u_normal, uv).rgb * 2.0 - 1.0;\n" \
    "        float s = inversesqrt(longest);\n" \
    "        n = normalize(T * s * bump.x - B * s * bump.y + n * bump.z);\n"   /* green is up */ \
    "    }\n" \
    "    vec2 rm = texture(u_rough_metal, uv).rg;\n" \
    "    vec3 sun = normalize(vec3(0.4, 0.8, 0.5));\n" \
    "    float diffuse = max(dot(n, sun), 0.0);\n" \
    "    float gloss = 1.0 - rm.r;\n" \
    "    float shine = pow(max(dot(n, normalize(sun - normalize(from_eye))), 0.0),\n" \
    "                      mix(4.0, 128.0, gloss)) * gloss * step(0.001, diffuse);\n" \
    "    return texel.rgb * (0.35 + 0.65 * diffuse) * (1.0 - 0.6 * rm.g)\n" \
    "         + mix(vec3(0.3), texel.rgb, rm.g) * shine + texture(u_emission, uv).rgb;\n" \
    "}\n"

#endif