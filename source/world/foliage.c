#include <math.h>
#include <stddef.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "world/foliage.h"
#include "world/objects.h"
#include "world/impostor.h"
#include "models/pbrlite_glsl.h"
#include "render/gl_loader.h"

#define REGION     512
#define COLUMN     32
#define CACHED     16
#define VARIANTS   32                /* tree models used */
#define PER_COLUMN 128
/* Distances where one tier hands over to the next, and the fade width */
#define FULL_DETAIL 70.0f             /* then the _lod1 model */
#define MID_DETAIL  170.0f            /* then billboards */
#define FADE        12.0f

/* gl_loader doesn't provide instancing, so fetch it here */
#if defined(__YGGDRASIL__)
#define draw_instanced glDrawElementsInstanced
#define set_divisor    glVertexAttribDivisor
static void load_functions(void) {}
#else
#ifdef _WIN32
#include <windows.h>
#define get_proc(n) ((void*)wglGetProcAddress(n))
#define CALLING WINAPI
#else
extern void (*glXGetProcAddressARB(const unsigned char*))(void);
#define get_proc(n) ((void*)glXGetProcAddressARB((const unsigned char*)(n)))
#define CALLING
#endif
typedef void (CALLING* DrawInstanced)(GLenum, GLsizei, GLenum, const void*, GLsizei);
typedef void (CALLING* Divisor)(GLuint, GLuint);
static DrawInstanced draw_instanced;
static Divisor       set_divisor;
static void load_functions(void)
{
    draw_instanced = (DrawInstanced)get_proc("glDrawElementsInstanced");
    set_divisor    = (Divisor)get_proc("glVertexAttribDivisor");
}
#endif

typedef struct { uint16_t x, z; uint8_t variant, yaw, scale, kind; } Tree;
typedef struct { int rx, rz; bool used; unsigned age; uint32_t first[257]; Tree* trees; } Cache;
typedef struct { float x, y, z, yaw, scale; } Instance;      /* relative to the column */
typedef struct { GLuint vbo; int cx, cz; float low, high; int start[VARIANTS + 1]; } Slot;

static Cache    s_cache[CACHED];
static unsigned s_clock;
static Slot     s_slots[FOLIAGE_SLOTS];
static struct {
    GLuint   vao, mid_vao;
    unsigned maps[4], far_maps[4];
    GLsizei  count, mid_count;            /* mid_count 0: no _lod1 */
    float    height, radius;
    bool     conifer, far_ok;
} s_models[VARIANTS];
static int      s_model_count;
static GLuint   s_program, s_card_vao, s_card_vbo, s_card_ebo;
static GLint    s_loc_vp, s_loc_origin, s_loc_far, s_loc_size, s_loc_in, s_loc_out, s_loc_card;

static const Cache* region_trees(int rx, int rz)
{
    Cache* oldest = &s_cache[0];
    for (int i = 0; i < CACHED; i++) {
        Cache* c = &s_cache[i];
        if (c->used && c->rx == rx && c->rz == rz) { c->age = ++s_clock; return c; }
        if (c->age < oldest->age) oldest = c;
    }
    free(oldest->trees);
    *oldest = (Cache){ .rx = rx, .rz = rz, .used = true, .age = ++s_clock };

    char path[128];
    snprintf(path, sizeof(path), "data/foliage/r.%d.%d.gbfo", rx, rz);
    FILE* f = fopen(path, "rb");
    if (!f) return oldest;                              /* no trees here */

    uint32_t head[5];
    if (fread(head, 4, 5, f) == 5 && memcmp(head, "GBFO", 4) == 0 && head[1] == 1 &&
        head[4] <= 100000 && fread(oldest->first, 4, 257, f) == 257 && oldest->first[256] == head[4]) {
        oldest->trees = malloc((size_t)head[4] * sizeof(Tree));
        if (oldest->trees && fread(oldest->trees, sizeof(Tree), head[4], f) != head[4]) {
            free(oldest->trees);
            oldest->trees = NULL;
        }
    }
    fclose(f);
    return oldest;
}

static void vertex_layout(GLuint mesh_vbo, GLuint ebo)
{
    glBindBuffer(GL_ARRAY_BUFFER, mesh_vbo);
    glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, ebo);
    for (int a = 0; a < 3; a++) {
        glEnableVertexAttribArray((GLuint)a);
        glVertexAttribPointer((GLuint)a, a == 2 ? 2 : 3, GL_FLOAT, GL_FALSE,
                              8 * sizeof(float), (void*)(size_t)(a * 3 * sizeof(float)));
    }
}

#if defined(__YGGDRASIL__)
#define GLSL_HEADER "#version 300 es\nprecision highp float;\n"
#else
#define GLSL_HEADER "#version 330 core\n"
#endif

static const char* s_vert = GLSL_HEADER
    "layout(location = 0) in vec3 a_pos;\n"
    "layout(location = 1) in vec3 a_normal;\n"
    "layout(location = 2) in vec2 a_uv;\n"
    "layout(location = 3) in vec4 a_place;\n"    /* x, y, z, yaw */
    "layout(location = 4) in float a_scale;\n"
    "uniform mat4 u_vp;\n"
    "uniform vec3 u_origin;\n"                   /* column, from the camera */
    "uniform vec3 u_size;\n"                     /* stretches the billboard */
    "uniform vec3 u_in, u_out;\n"                /* distances to fade over */
    "out vec3 v_normal;\n"
    "out vec3 v_from_eye;\n"
    "out vec2 v_uv;\n"
    "flat out vec2 v_fade;\n"
    "flat out mat3 v_turn;\n"
    "void main() {\n"
    "    float c = cos(a_place.w), s = sin(a_place.w);\n"
    "    v_turn = mat3(c, 0.0, -s,  0.0, 1.0, 0.0,  s, 0.0, c);\n"
    "    vec3 local = v_turn * (a_pos * u_size * a_scale);\n"
    "    v_from_eye = u_origin + a_place.xyz + local;\n"
    "    v_normal = v_turn * a_normal;\n"
    "    v_uv = a_uv;\n"
    "    float d = length(u_origin.xz + a_place.xz);\n"
    "    v_fade = vec2(clamp((d - u_in.x) / (u_in.y - u_in.x), 0.0, 1.0),\n"
    "                  clamp((d - u_out.x) / (u_out.y - u_out.x), 0.0, 1.0));\n"
    "    gl_Position = u_vp * vec4(v_from_eye, 1.0);\n"
    /* a tree wholly outside this tier is pushed off screen */
    "    if (v_fade.x <= 0.0 || v_fade.y >= 1.0) gl_Position = vec4(2.0, 2.0, 2.0, 1.0);\n"
    "}\n";

static const char* s_frag = GLSL_HEADER
    "in vec3 v_normal;\n"
    "in vec3 v_from_eye;\n"
    "in vec2 v_uv;\n"
    "flat in vec2 v_fade;\n"
    "flat in mat3 v_turn;\n"
    PBRLITE_GLSL
    "uniform float u_far;\n"
    "uniform int u_card;\n"
    "out vec4 frag_color;\n"
    "const float BAYER[16] = float[16](0.,8.,2.,10., 12.,4.,14.,6., 3.,11.,1.,9., 15.,7.,13.,5.);\n"
    "void main() {\n"
    /* Two tiers share a boundary's pixels between them, so nothing pops */
    "    ivec2 p = ivec2(gl_FragCoord.xy) & 3;\n"
    "    float dither = (BAYER[p.y * 4 + p.x] + 0.5) / 16.0;\n"
    "    if (dither >= v_fade.x || dither < v_fade.y) discard;\n"
    "    vec4 texel = texture(u_albedo, v_uv);\n"
    "    if (texel.a < (u_card == 1 ? 0.4 : 0.5)) discard;\n"
    "    vec3 colour;\n"
    "    if (u_card == 1) {\n"             /* normals were captured from the model */
    "        vec3 n = normalize(v_turn * (texture(u_normal, v_uv).rgb * 2.0 - 1.0));\n"
    "        colour = texel.rgb * (0.35 + 0.65 * max(dot(n, normalize(vec3(0.4, 0.8, 0.5))), 0.0));\n"
    "    } else {\n"
    "        colour = pbrlite(v_from_eye, v_normal, v_uv, texel);\n"
    "    }\n"
    "    float fog = smoothstep(u_far * 0.6, u_far, length(v_from_eye.xz));\n"
    "    frag_color = vec4(mix(colour, vec3(0.45, 0.60, 0.75), fog), 1.0);\n"
    "}\n";

static GLuint compile(GLenum type, const char* src)
{
    GLuint shader = glCreateShader(type);
    glShaderSource(shader, 1, &src, NULL);
    glCompileShader(shader);
    GLint ok = 0;
    glGetShaderiv(shader, GL_COMPILE_STATUS, &ok);
    if (!ok) {
        char log[1024];
        glGetShaderInfoLog(shader, sizeof(log), NULL, log);
        fprintf(stderr, "foliage: shader error:\n%s\n", log);
    }
    return shader;
}

/* Which names are trees, and whether each grows in conifer country */
static const struct { const char* prefix; bool conifer; } SPECIES[] = {
    { "oak", false }, { "beech", false }, { "birch", false },
    { "pine", true }, { "spruce", true }, { "tree", false },
};

/* Billboard: two crossed cards, one unit tall and one wide each way.
 * The left half of the picture faces Z, the right half faces X. */
static void build_card(void)
{
    static const float card[] = {
        -1,0,0,  0,0,1,  0.0f,0,    1,0,0,  0,0,1,  0.5f,0,
         1,1,0,  0,0,1,  0.5f,1,   -1,1,0,  0,0,1,  0.0f,1,
         0,0,1,  1,0,0,  0.5f,0,    0,0,-1, 1,0,0,  1.0f,0,
         0,1,-1, 1,0,0,  1.0f,1,    0,1,1,  1,0,0,  0.5f,1,
    };
    static const uint32_t order[] = { 0,1,2, 0,2,3, 4,5,6, 4,6,7 };
    glGenVertexArrays(1, &s_card_vao);
    glBindVertexArray(s_card_vao);
    glGenBuffers(1, &s_card_vbo);
    glGenBuffers(1, &s_card_ebo);
    glBindBuffer(GL_ARRAY_BUFFER, s_card_vbo);
    glBufferData(GL_ARRAY_BUFFER, sizeof(card), card, GL_STATIC_DRAW);
    glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, s_card_ebo);
    glBufferData(GL_ELEMENT_ARRAY_BUFFER, sizeof(order), order, GL_STATIC_DRAW);
    vertex_layout(s_card_vbo, s_card_ebo);
    glBindVertexArray(0);
}

void foliage_init(void)
{
    load_functions();
    GLuint vert = compile(GL_VERTEX_SHADER, s_vert);
    GLuint frag = compile(GL_FRAGMENT_SHADER, s_frag);
    s_program = glCreateProgram();
    glAttachShader(s_program, vert);
    glAttachShader(s_program, frag);
    glLinkProgram(s_program);
    glDeleteShader(vert);
    glDeleteShader(frag);
    s_loc_vp     = glGetUniformLocation(s_program, "u_vp");
    s_loc_origin = glGetUniformLocation(s_program, "u_origin");
    s_loc_far    = glGetUniformLocation(s_program, "u_far");
    s_loc_size   = glGetUniformLocation(s_program, "u_size");
    s_loc_in     = glGetUniformLocation(s_program, "u_in");
    s_loc_out    = glGetUniformLocation(s_program, "u_out");
    s_loc_card   = glGetUniformLocation(s_program, "u_card");
    impostor_init();
    static const char* samplers[4] = { "u_albedo", "u_normal", "u_rough_metal", "u_emission" };
    glUseProgram(s_program);
    for (int i = 0; i < 4; i++) glUniform1i(glGetUniformLocation(s_program, samplers[i]), i);
    glUseProgram(0);

    for (int t = 0; t < objects_type_count() && s_model_count < VARIANTS; t++) {
        int species = -1;
        for (size_t i = 0; i < sizeof(SPECIES) / sizeof(SPECIES[0]); i++)
            if (strncmp(objects_type_name(t), SPECIES[i].prefix, strlen(SPECIES[i].prefix)) == 0)
                species = (int)i;
        if (species < 0) continue;

        unsigned vbo, ebo, maps[4], colours[2];
        int count;
        float height, radius;
        if (!objects_type_mesh(t, &vbo, &ebo, &count, maps, &height, &radius)) continue;
        objects_type_colours(t, &colours[0], &colours[1]);

        int m = s_model_count++;
        glGenVertexArrays(1, &s_models[m].vao);
        glBindVertexArray(s_models[m].vao);
        vertex_layout(vbo, ebo);
        memcpy(s_models[m].maps, maps, sizeof(maps));
        s_models[m].count = count;
        s_models[m].height = height;
        s_models[m].radius = radius;
        s_models[m].conifer = SPECIES[species].conifer;

        s_models[m].mid_count = 0;
        unsigned lod_vbo, lod_ebo;
        int lod_count;
        if (objects_type_lod1(t, &lod_vbo, &lod_ebo, &lod_count)) {
            glGenVertexArrays(1, &s_models[m].mid_vao);
            glBindVertexArray(s_models[m].mid_vao);
            vertex_layout(lod_vbo, lod_ebo);
            glBindVertexArray(0);
            s_models[m].mid_count = lod_count;
        }

        unsigned albedo, normal;
        s_models[m].far_ok = impostor_capture(s_models[m].vao, count, maps, height, radius,
                                              colours[1] ? colours[1] : colours[0], &albedo, &normal);
        if (s_models[m].far_ok) {
            s_models[m].far_maps[0] = albedo;
            s_models[m].far_maps[1] = normal;
            s_models[m].far_maps[2] = objects_default_map(2);
            s_models[m].far_maps[3] = objects_default_map(3);
        }
    }
    glBindTexture(GL_TEXTURE_2D, 0);
    build_card();
}

void foliage_clear(int slot)
{
    if (slot < 0 || slot >= FOLIAGE_SLOTS) return;
    if (s_slots[slot].vbo) glDeleteBuffers(1, &s_slots[slot].vbo);
    memset(&s_slots[slot], 0, sizeof(s_slots[slot]));
}

void foliage_build(int slot, int cx, int cz, FoliageHeight height, FoliageSolid solid)
{
    foliage_clear(slot);
    if (slot < 0 || slot >= FOLIAGE_SLOTS || !s_model_count || !draw_instanced || !set_divisor) return;

    int rx = cx >= 0 ? cx / 16 : (cx - 15) / 16, rz = cz >= 0 ? cz / 16 : (cz - 15) / 16;
    const Cache* c = region_trees(rx, rz);
    if (!c->trees) return;
    int column = (cz - rz * 16) * 16 + (cx - rx * 16);
    uint32_t from = c->first[column], to = c->first[column + 1];
    if (from >= to || to > c->first[256]) return;

    static Instance list[VARIANTS][PER_COLUMN];
    int count[VARIANTS] = {0}, total = 0;

    for (uint32_t i = from; i < to; i++) {
        const Tree* t = &c->trees[i];
        float x = (float)t->x / 128.0f, z = (float)t->z / 128.0f;      /* in region */
        int wx = rx * REGION + (int)x, wz = rz * REGION + (int)z;
        float fx = x - floorf(x), fz = z - floorf(z);
        float top = height(wx, wz)     * (1 - fx) + height(wx + 1, wz)     * fx;
        float low = height(wx, wz + 1) * (1 - fx) + height(wx + 1, wz + 1) * fx;
        float y = top * (1 - fz) + low * fz;

        /* Gone if the ground under it has been dug away or buried */
        int base = (int)floorf(y);
        if (!solid(wx, base - 1, wz) || solid(wx, base + 2, wz)) continue;

        /* a model of the right kind if there is one, else any */
        int matching = 0;
        for (int m = 0; m < s_model_count; m++) matching += s_models[m].conifer == (t->kind == 1);
        int v = t->variant % (matching ? matching : s_model_count);
        for (int m = 0, seen = 0; matching && m < s_model_count; m++)
            if (s_models[m].conifer == (t->kind == 1) && seen++ == t->variant % matching) v = m;
        if (count[v] == PER_COLUMN) continue;
        list[v][count[v]++] = (Instance){
            x - (float)((cx - rx * 16) * COLUMN), y - 0.15f, z - (float)((cz - rz * 16) * COLUMN),
            (float)t->yaw * 0.02464f, 0.7f + (float)t->scale / 425.0f };
        total++;
    }
    if (!total) return;

    /* One buffer for the column, grouped by model */
    static Instance packed[VARIANTS * PER_COLUMN];
    Slot* s = &s_slots[slot];
    s->cx = cx;
    s->cz = cz;
    int at = 0;
    for (int v = 0; v < VARIANTS; v++) {
        s->start[v] = at;
        memcpy(packed + at, list[v], (size_t)count[v] * sizeof(Instance));
        at += count[v];
    }
    s->start[VARIANTS] = at;
    s->low = 1e9f;
    s->high = -1e9f;
    for (int i = 0; i < total; i++) {
        s->low = fminf(s->low, packed[i].y);
        s->high = fmaxf(s->high, packed[i].y);
    }
    glGenBuffers(1, &s->vbo);
    glBindBuffer(GL_ARRAY_BUFFER, s->vbo);
    glBufferData(GL_ARRAY_BUFFER, (GLsizeiptr)((size_t)total * sizeof(Instance)), packed, GL_STATIC_DRAW);
}

static void draw_group(GLuint vao, GLsizei indices, const Slot* s, int first, int instances)
{
    glBindVertexArray(vao);
    glBindBuffer(GL_ARRAY_BUFFER, s->vbo);
    const size_t base = (size_t)first * sizeof(Instance);
    glEnableVertexAttribArray(3);
    glVertexAttribPointer(3, 4, GL_FLOAT, GL_FALSE, sizeof(Instance), (void*)base);
    glEnableVertexAttribArray(4);
    glVertexAttribPointer(4, 1, GL_FLOAT, GL_FALSE, sizeof(Instance), (void*)(base + 16));
    set_divisor(3, 1);
    set_divisor(4, 1);
    draw_instanced(GL_TRIANGLES, indices, GL_UNSIGNED_INT, NULL, instances);
}

/* False if the box lies wholly outside one side of the view */
static bool visible(const Mat4* vp, const float low[3], const float high[3])
{
    int outside = 63;
    for (int i = 0; i < 8; i++) {
        float p[3] = { (i & 1) ? high[0] : low[0], (i & 2) ? high[1] : low[1],
                       (i & 4) ? high[2] : low[2] }, c[4];
        for (int r = 0; r < 4; r++)
            c[r] = vp->m[0][r] * p[0] + vp->m[1][r] * p[1] + vp->m[2][r] * p[2] + vp->m[3][r];
        outside &= (c[0] < -c[3])      | (c[0] > c[3]) << 1 | (c[1] < -c[3]) << 2 |
                   (c[1] >  c[3]) << 3 | (c[2] < -c[3]) << 4 | (c[2] >  c[3]) << 5;
    }
    return outside == 0;
}

/* Draws a tier that appears from `from` and hands over at `to` */
static void set_range(float from, float to)
{
    float fade_in[2] = { from <= 0.0f ? -2.0f : from - FADE / 2, from <= 0.0f ? -1.0f : from + FADE / 2 };
    float fade_out[2] = { to - FADE / 2, to + FADE / 2 };
    glUniform3f(s_loc_in,  fade_in[0],  fade_in[1],  0.0f);
    glUniform3f(s_loc_out, fade_out[0], fade_out[1], 0.0f);
}

void foliage_draw(int slot, const Camera* cam, Mat4 view_projection, float draw_far)
{
    if (slot < 0 || slot >= FOLIAGE_SLOTS || !s_slots[slot].vbo) return;
    const Slot* s = &s_slots[slot];

    float x = (float)(s->cx * COLUMN - cam->position.x);
    float z = (float)(s->cz * COLUMN - cam->position.z);
    float distance = hypotf(x + COLUMN / 2, z + COLUMN / 2);
    if (distance > draw_far + COLUMN) return;

    float eye = (float)cam->position.y;
    const float low[3] = { x - 8, s->low - eye - 1, z - 8 };
    const float high[3] = { x + COLUMN + 8, s->high - eye + 16, z + COLUMN + 8 };
    if (!visible(&view_projection, low, high)) return;

    /* which tiers can any tree in this column be in? */
    float nearest = distance - 23.0f, farthest = distance + 23.0f;

    glUseProgram(s_program);
    glUniformMatrix4fv(s_loc_vp, 1, GL_FALSE, &view_projection.m[0][0]);
    glUniform3f(s_loc_origin, x, -eye, z);
    glUniform1f(s_loc_far, draw_far);
    glDisable(GL_CULL_FACE);                       /* thin branches, leaf cards */

    for (int v = 0; v < s_model_count; v++) {
        int instances = s->start[v + 1] - s->start[v], first = s->start[v];
        if (!instances) continue;
        bool mid = s_models[v].mid_count > 0, far_ok = s_models[v].far_ok;
        float full_end = mid ? FULL_DETAIL : MID_DETAIL;
        float mid_end = far_ok ? MID_DETAIL : draw_far * 2;
        if (!mid && !far_ok) full_end = draw_far * 2;

        glUniform1i(s_loc_card, 0);
        glUniform3f(s_loc_size, 1.0f, 1.0f, 1.0f);
        if (nearest < full_end + FADE / 2) {
            objects_bind_maps(s_models[v].maps);
            set_range(0.0f, full_end);
            draw_group(s_models[v].vao, s_models[v].count, s, first, instances);
        }
        if (mid && farthest > FULL_DETAIL - FADE / 2 && nearest < mid_end + FADE / 2) {
            objects_bind_maps(s_models[v].maps);
            set_range(FULL_DETAIL, mid_end);
            draw_group(s_models[v].mid_vao, s_models[v].mid_count, s, first, instances);
        }
        if (far_ok && farthest > MID_DETAIL - FADE / 2) {
            objects_bind_maps(s_models[v].far_maps);
            glUniform1i(s_loc_card, 1);
            glUniform3f(s_loc_size, s_models[v].radius, s_models[v].height, s_models[v].radius);
            set_range(MID_DETAIL, draw_far * 2);
            draw_group(s_card_vao, 12, s, first, instances);
        }
    }
    glBindVertexArray(0);
    glBindTexture(GL_TEXTURE_2D, 0);
    glEnable(GL_CULL_FACE);
}

void foliage_free(void)
{
    for (int i = 0; i < FOLIAGE_SLOTS; i++) foliage_clear(i);
    for (int i = 0; i < CACHED; i++) free(s_cache[i].trees);
    memset(s_cache, 0, sizeof(s_cache));
    for (int i = 0; i < s_model_count; i++) {
        glDeleteVertexArrays(1, &s_models[i].vao);
        if (s_models[i].mid_count) glDeleteVertexArrays(1, &s_models[i].mid_vao);
        if (s_models[i].far_ok) glDeleteTextures(2, s_models[i].far_maps);
    }
    s_model_count = 0;
    if (s_card_vao) {
        glDeleteVertexArrays(1, &s_card_vao);
        glDeleteBuffers(1, &s_card_vbo);
        glDeleteBuffers(1, &s_card_ebo);
    }
    impostor_free();
    if (s_program) glDeleteProgram(s_program);
    s_card_vao = s_program = 0;
}