#include <math.h>
#include <stddef.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "world/objects.h"
#include "models/pbrlite_glsl.h"
#include "models/mesh.h"
#include "models/material.h"
#include "render/gl_loader.h"

#define MAX_TYPES 256
#define NAME_LEN  32

typedef struct {
    char    name[NAME_LEN];
    GLuint  vao, vbo, ebo, textures[GBMAT_MAP_COUNT];
    GLsizei count;                  /* 0: named in a save, but no mesh here */
    GLuint  lod_vbo, lod_ebo;
    GLsizei lod_count;
    float   lo[3], hi[3];           /* bounds, for picking */
    uint32_t bark, leaf;            /* average atlas colours */
} Type;

static Type         s_types[MAX_TYPES];
static int          s_type_count;
static GLuint       s_defaults[GBMAT_MAP_COUNT];
static WorldObject* s_objects;
static int          s_count, s_capacity;
static GLuint       s_program;
static GLint        s_loc_mvp, s_loc_model, s_loc_offset, s_loc_far, s_loc_tint;

/* -- Assets -------------------------------------------------------------- */

static uint8_t* read_file(const char* path, size_t minimum)
{
    FILE* f = fopen(path, "rb");
    if (!f) return NULL;
    fseek(f, 0, SEEK_END);
    long size = ftell(f);
    rewind(f);
    uint8_t* data = size >= (long)minimum ? malloc((size_t)size) : NULL;
    if (data && fread(data, 1, (size_t)size, f) != (size_t)size) {
        free(data);
        data = NULL;
    }
    fclose(f);
    return data;
}

/* All surfaces go into one buffer, wound so the front faces the normals */
static void upload_mesh(Type* t, const GbMesh* mesh)
{
    int vertices = 0, faces = 0;
    for (int s = 0; s < mesh->surface_count; s++) {
        vertices += mesh->surfaces[s].vert_count;
        faces    += mesh->surfaces[s].face_count;
    }
    if (vertices <= 0 || faces <= 0) return;

    float*    v = malloc((size_t)vertices * 8 * sizeof(float));
    uint32_t* e = malloc((size_t)faces * 3 * sizeof(uint32_t));
    if (!v || !e) { free(v); free(e); return; }

    for (int k = 0; k < 3; k++) { t->lo[k] = 1e9f; t->hi[k] = -1e9f; }

    int base = 0, index = 0;
    for (int s = 0; s < mesh->surface_count; s++) {
        const GbSurface* surface = &mesh->surfaces[s];
        for (int i = 0; i < surface->vert_count; i++) {
            const GbVertex* in = &surface->verts[i];
            float out[8] = { in->pos.x, in->pos.y, in->pos.z,
                             in->normal.x, in->normal.y, in->normal.z, in->uv.x, in->uv.y };
            memcpy(v + (size_t)(base + i) * 8, out, sizeof(out));
            for (int k = 0; k < 3; k++) {
                t->lo[k] = fminf(t->lo[k], out[k]);
                t->hi[k] = fmaxf(t->hi[k], out[k]);
            }
        }
        for (int i = 0; i < surface->face_count; i++) {
            int32_t a = surface->faces[i].a, b = surface->faces[i].b, c = surface->faces[i].c;
            if (a < 0 || b < 0 || c < 0 || a >= surface->vert_count ||
                b >= surface->vert_count || c >= surface->vert_count) continue;
            const Vec3 p = surface->verts[a].pos, q = surface->verts[b].pos,
                       r = surface->verts[c].pos, n = surface->verts[a].normal;
            float ux = q.x - p.x, uy = q.y - p.y, uz = q.z - p.z;
            float wx = r.x - p.x, wy = r.y - p.y, wz = r.z - p.z;
            float facing = (uy*wz - uz*wy) * n.x + (uz*wx - ux*wz) * n.y + (ux*wy - uy*wx) * n.z;
            if (facing < 0.0f) { int32_t swap = b; b = c; c = swap; }
            e[index++] = (uint32_t)(base + a);
            e[index++] = (uint32_t)(base + b);
            e[index++] = (uint32_t)(base + c);
        }
        base += surface->vert_count;
    }

    glGenVertexArrays(1, &t->vao);
    glBindVertexArray(t->vao);
    glGenBuffers(1, &t->vbo);
    glBindBuffer(GL_ARRAY_BUFFER, t->vbo);
    glBufferData(GL_ARRAY_BUFFER, (GLsizeiptr)((size_t)vertices * 8 * sizeof(float)), v, GL_STATIC_DRAW);
    glGenBuffers(1, &t->ebo);
    glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, t->ebo);
    glBufferData(GL_ELEMENT_ARRAY_BUFFER, (GLsizeiptr)((size_t)index * sizeof(uint32_t)), e, GL_STATIC_DRAW);
    for (int a = 0; a < 3; a++) {
        glEnableVertexAttribArray((GLuint)a);
        glVertexAttribPointer((GLuint)a, a == 2 ? 2 : 3, GL_FLOAT, GL_FALSE,
                              8 * sizeof(float), (void*)(size_t)(a * 3 * sizeof(float)));
    }
    glBindVertexArray(0);
    t->count = index;
    free(v);
    free(e);
}

/* Mean of the opaque pixels in one half of an atlas */
static uint32_t average(const GbTexture* t, uint32_t from, uint32_t to)
{
    uint64_t r = 0, g = 0, b = 0, n = 0;
    for (uint32_t y = 0; y < t->height; y++)
        for (uint32_t x = from; x < to; x++) {
            uint32_t p = t->pixels[y * t->width + x];
            if (p >> 24 < 128) continue;
            r += p & 255; g += (p >> 8) & 255; b += (p >> 16) & 255; n++;
        }
    return n ? 0xFF000000u | (uint32_t)(b / n) << 16 | (uint32_t)(g / n) << 8 | (uint32_t)(r / n) : 0;
}

static GLuint make_texture(int width, int height, const uint32_t* pixels)
{
    GLuint id;
    glGenTextures(1, &id);
    glBindTexture(GL_TEXTURE_2D, id);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, width, height, 0, GL_RGBA, GL_UNSIGNED_BYTE, pixels);
    glBindTexture(GL_TEXTURE_2D, 0);
    return id;
}

static void load_type(const char* name)
{
    if (s_type_count == MAX_TYPES) return;
    Type* t = &s_types[s_type_count];
    snprintf(t->name, NAME_LEN, "%s", name);

    char path[256];
    snprintf(path, sizeof(path), "data/objects/%s.gbmsh", name);
    uint8_t* data = read_file(path, 8);
    GbMesh* mesh = data ? gb_mesh_load(data) : NULL;
    free(data);
    if (mesh) upload_mesh(t, mesh);
    else fprintf(stderr, "objects: cannot load %s\n", path);
    gb_mesh_free(mesh);

    /* A simpler version for the middle distance, sharing the material */
    int stem = (int)strlen(name);        /* "oak_7_lod0" pairs with "oak_7_lod1" */
    if (stem > 5 && strcmp(name + stem - 5, "_lod0") == 0) stem -= 5;
    snprintf(path, sizeof(path), "data/objects/%.*s_lod1.gbmsh", stem, name);
    data = read_file(path, 8);
    mesh = data ? gb_mesh_load(data) : NULL;
    free(data);
    if (mesh) {
        Type lower = {0};
        upload_mesh(&lower, mesh);
        if (lower.vao) glDeleteVertexArrays(1, &lower.vao);
        t->lod_vbo = lower.vbo;
        t->lod_ebo = lower.ebo;
        t->lod_count = lower.count;
        gb_mesh_free(mesh);
    }

    snprintf(path, sizeof(path), "data/objects/%s_0.gbmat", name);   /* Forge's name */
    data = read_file(path, 15);
    if (!data) {
        snprintf(path, sizeof(path), "data/objects/%s.gbmat", name);
        data = read_file(path, 15);
    }
    GbMaterial* material = data ? gb_material_load(data) : NULL;
    free(data);

    for (int i = 0; i < GBMAT_MAP_COUNT; i++) {
        const GbTexture* map = material && (material->mask & (1u << i)) ? &material->textures[i] : NULL;
        if (map)
            t->textures[i] = make_texture((int)map->width, (int)map->height, map->pixels);
        else if (i == GBMAT_ALBEDO) {   /* bark for trees, grey for the crate (ABGR) */
            uint32_t plain = strncmp(name, "crate", 5) != 0 ? 0xFF34465Cu : 0xFFB0B0B0u;
            t->textures[i] = make_texture(1, 1, &plain);
        } else
            t->textures[i] = s_defaults[i];
    }
    const GbTexture* albedo = material ? &material->textures[GBMAT_ALBEDO] : NULL;
    t->bark = albedo ? average(albedo, 0, albedo->width / 2) : 0xFF34465Cu;
    t->leaf = albedo ? average(albedo, albedo->width / 2, albedo->width) : 0;
    gb_material_free(material);
    s_type_count++;
}

/* -- Drawing ------------------------------------------------------------- */

#if defined(__YGGDRASIL__)
#define GLSL_HEADER "#version 300 es\nprecision highp float;\n"
#else
#define GLSL_HEADER "#version 330 core\n"
#endif

static const char* s_vert = GLSL_HEADER
    "layout(location = 0) in vec3 a_pos;\n"
    "layout(location = 1) in vec3 a_normal;\n"
    "layout(location = 2) in vec2 a_uv;\n"
    "uniform mat4 u_mvp, u_model;\n"      /* model: turn and scale only */
    "uniform vec3 u_offset;\n"            /* from the camera */
    "out vec3 v_normal;\n"
    "out vec3 v_from_eye;\n"
    "out vec2 v_uv;\n"
    "void main() {\n"
    "    v_normal = mat3(u_model) * a_normal;\n"
    "    v_from_eye = mat3(u_model) * a_pos + u_offset;\n"
    "    v_uv = a_uv;\n"
    "    gl_Position = u_mvp * vec4(a_pos, 1.0);\n"
    "}\n";

/* Same sun and fog as the terrain */
static const char* s_frag = GLSL_HEADER
    "in vec3 v_normal;\n"
    "in vec3 v_from_eye;\n"
    "in vec2 v_uv;\n"
    PBRLITE_GLSL
    "uniform float u_far;\n"
    "uniform int u_tint;\n"
    "out vec4 frag_color;\n"
    "void main() {\n"
    "    vec4 texel = texture(u_albedo, v_uv);\n"
    "    if (texel.a < 0.5) discard;\n"   /* cut-out leaves */
    "    vec3 colour = pbrlite(v_from_eye, v_normal, v_uv, texel);\n"
    "    if (u_tint == 1) colour = mix(colour, vec3(1.0, 0.85, 0.25), 0.5);\n"
    "    if (u_tint == 2) colour = mix(colour, vec3(0.45, 0.75, 1.0), 0.45);\n"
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
        fprintf(stderr, "objects: shader error:\n%s\n", log);
    }
    return shader;
}

void objects_init(void)
{
    GLuint vert = compile(GL_VERTEX_SHADER, s_vert);
    GLuint frag = compile(GL_FRAGMENT_SHADER, s_frag);
    s_program = glCreateProgram();
    glAttachShader(s_program, vert);
    glAttachShader(s_program, frag);
    glLinkProgram(s_program);
    glDeleteShader(vert);
    glDeleteShader(frag);
    s_loc_mvp    = glGetUniformLocation(s_program, "u_mvp");
    s_loc_model  = glGetUniformLocation(s_program, "u_model");
    s_loc_offset = glGetUniformLocation(s_program, "u_offset");
    s_loc_far    = glGetUniformLocation(s_program, "u_far");
    s_loc_tint   = glGetUniformLocation(s_program, "u_tint");
    static const char* samplers[4] = { "u_albedo", "u_normal", "u_rough_metal", "u_emission" };
    glUseProgram(s_program);
    for (int i = 0; i < 4; i++) glUniform1i(glGetUniformLocation(s_program, samplers[i]), i);
    glUseProgram(0);

    /* flat normal, fully rough and not metal, no glow (ABGR) */
    static const uint32_t stand_in[GBMAT_MAP_COUNT] = { 0xFFFFFFFFu, 0xFFFF8080u, 0xFF0000FFu, 0xFF000000u };
    for (int i = 1; i < GBMAT_MAP_COUNT; i++) s_defaults[i] = make_texture(1, 1, &stand_in[i]);

    FILE* f = fopen("data/objects/objects.txt", "r");
    if (!f) { fprintf(stderr, "objects: data/objects/objects.txt not found\n"); return; }
    char name[NAME_LEN];
    while (fscanf(f, "%31s", name) == 1) {
        size_t length = strlen(name);
        if (length > 5 && strcmp(name + length - 5, "_lod1") == 0) continue;   /* not its own type */
        load_type(name);
    }
    fclose(f);
}

void objects_free(void)
{
    for (int i = 0; i < s_type_count; i++) {
        Type* t = &s_types[i];
        if (t->vao) {
            glDeleteBuffers(1, &t->vbo);
            glDeleteBuffers(1, &t->ebo);
            glDeleteVertexArrays(1, &t->vao);
        }
        if (t->lod_count) {
            glDeleteBuffers(1, &t->lod_vbo);
            glDeleteBuffers(1, &t->lod_ebo);
        }
        for (int m = 0; m < GBMAT_MAP_COUNT; m++)
            if (t->textures[m] && t->textures[m] != s_defaults[m]) glDeleteTextures(1, &t->textures[m]);
    }
    memset(s_types, 0, sizeof(s_types));
    for (int i = 1; i < GBMAT_MAP_COUNT; i++) glDeleteTextures(1, &s_defaults[i]);
    memset(s_defaults, 0, sizeof(s_defaults));
    free(s_objects);
    s_objects = NULL;
    s_type_count = s_count = s_capacity = 0;
    if (s_program) glDeleteProgram(s_program);
    s_program = 0;
}

void objects_bind_maps(const unsigned textures[4])
{
    for (int i = 3; i >= 0; i--) {
        glActiveTexture(GL_TEXTURE0 + i);
        glBindTexture(GL_TEXTURE_2D, textures[i]);
    }
}

unsigned objects_default_map(int map) { return s_defaults[map]; }

void objects_draw_one(const Camera* cam, Mat4 view_projection, float draw_far,
                      const WorldObject* o, int tint)
{
    if (o->type < 0 || o->type >= s_type_count || !s_types[o->type].count) return;
    const Type* t = &s_types[o->type];

    /* Relative to the camera, subtracted in doubles */
    float x = (float)(o->position.x - cam->position.x);
    float y = (float)(o->position.y - cam->position.y);
    float z = (float)(o->position.z - cam->position.z);
    if (x*x + z*z > draw_far * draw_far) return;

    float c = cosf(o->yaw) * o->scale, s = sinf(o->yaw) * o->scale;
    Mat4 model = {0};
    model.m[0][0] = c;  model.m[0][2] = -s;
    model.m[1][1] = o->scale;
    model.m[2][0] = s;  model.m[2][2] = c;
    model.m[3][3] = 1.0f;
    Mat4 turned = model;
    model.m[3][0] = x;  model.m[3][1] = y;  model.m[3][2] = z;
    Mat4 mvp = mat4_multiply(view_projection, model);

    glUseProgram(s_program);
    glUniformMatrix4fv(s_loc_mvp, 1, GL_FALSE, &mvp.m[0][0]);
    glUniformMatrix4fv(s_loc_model, 1, GL_FALSE, &turned.m[0][0]);
    glUniform3f(s_loc_offset, x, y, z);
    glUniform1f(s_loc_far, draw_far);
    glUniform1i(s_loc_tint, tint);
    objects_bind_maps(t->textures);
    glBindVertexArray(t->vao);
    glDrawElements(GL_TRIANGLES, t->count, GL_UNSIGNED_INT, NULL);
    glBindVertexArray(0);
    glBindTexture(GL_TEXTURE_2D, 0);
}

void objects_draw(const Camera* cam, Mat4 view_projection, float draw_far, int highlight)
{
    for (int i = 0; i < s_count; i++)
        objects_draw_one(cam, view_projection, draw_far, &s_objects[i], i == highlight);
}

bool objects_type_mesh(int type, unsigned* vbo, unsigned* ebo, int* count,
                       unsigned textures[4], float* height, float* radius)
{
    if (type < 0 || type >= s_type_count || !s_types[type].count) return false;
    const Type* t = &s_types[type];
    *vbo = t->vbo;
    *ebo = t->ebo;
    *count = t->count;
    for (int i = 0; i < 4; i++) textures[i] = t->textures[i];
    *height = t->hi[1];
    *radius = fmaxf(fmaxf(-t->lo[0], t->hi[0]), fmaxf(-t->lo[2], t->hi[2]));
    return true;
}

bool objects_type_lod1(int type, unsigned* vbo, unsigned* ebo, int* count)
{
    if (type < 0 || type >= s_type_count || !s_types[type].lod_count) return false;
    *vbo = s_types[type].lod_vbo;
    *ebo = s_types[type].lod_ebo;
    *count = s_types[type].lod_count;
    return true;
}

void objects_type_colours(int type, unsigned* bark, unsigned* leaf)
{
    *bark = s_types[type].bark;
    *leaf = s_types[type].leaf;
}

/* -- The list ------------------------------------------------------------ */

int objects_type_count(void)
{
    int n = 0;
    while (n < s_type_count && s_types[n].count) n++;
    return n;
}

const char*  objects_type_name(int type) { return type >= 0 && type < s_type_count ? s_types[type].name : "-"; }
int          objects_count(void)         { return s_count; }
WorldObject* objects_get(int i)          { return i >= 0 && i < s_count ? &s_objects[i] : NULL; }

int objects_add(WorldObject object)
{
    if (s_count == s_capacity) {
        int next = s_capacity ? s_capacity * 2 : 256;
        WorldObject* grown = realloc(s_objects, (size_t)next * sizeof(*grown));
        if (!grown) return -1;
        s_objects = grown;
        s_capacity = next;
    }
    s_objects[s_count] = object;
    return s_count++;
}

void objects_remove(int i)
{
    if (i >= 0 && i < s_count) s_objects[i] = s_objects[--s_count];
}

/* Ray against each object's box, in that object's own turned space */
int objects_pick(DVec3 from, const float dir[3], float reach, float* distance)
{
    int best = -1;
    float nearest = reach;

    for (int i = 0; i < s_count; i++) {
        const WorldObject* o = &s_objects[i];
        if (o->type < 0 || o->type >= s_type_count || !s_types[o->type].count) continue;
        const Type* t = &s_types[o->type];

        float x = (float)(from.x - o->position.x), y = (float)(from.y - o->position.y),
              z = (float)(from.z - o->position.z);
        float c = cosf(o->yaw), s = sinf(o->yaw);
        float start[3] = { (c*x - s*z) / o->scale, y / o->scale, (s*x + c*z) / o->scale };
        float step[3]  = { (c*dir[0] - s*dir[2]) / o->scale, dir[1] / o->scale,
                           (s*dir[0] + c*dir[2]) / o->scale };

        float enter = 0.0f, leave = nearest;
        for (int k = 0; k < 3; k++) {
            float inverse = 1.0f / (fabsf(step[k]) > 1e-6f ? step[k] : 1e-6f);
            float a = (t->lo[k] - start[k]) * inverse, b = (t->hi[k] - start[k]) * inverse;
            enter = fmaxf(enter, fminf(a, b));
            leave = fminf(leave, fmaxf(a, b));
        }
        if (enter <= leave) { nearest = enter; best = i; }
    }
    if (distance) *distance = nearest;
    return best;
}

/* -- Saving --------------------------------------------------------------
 * "GBOB", u32 version, u32 type count, names[32], u32 object count, then
 * per object: u32 type, f64 x y z, f32 yaw, f32 scale.
 * Types are matched by name, so reordering objects.txt is harmless. */

bool objects_save(const char* path)
{
    char temp[280];
    snprintf(temp, sizeof(temp), "%s.tmp", path);
    FILE* f = fopen(temp, "wb");
    if (!f) return false;

    uint32_t version = 1, types = (uint32_t)s_type_count, count = (uint32_t)s_count;
    bool ok = fwrite("GBOB", 1, 4, f) == 4 && fwrite(&version, 4, 1, f) == 1 &&
              fwrite(&types, 4, 1, f) == 1;
    for (int i = 0; ok && i < s_type_count; i++) ok = fwrite(s_types[i].name, 1, NAME_LEN, f) == NAME_LEN;
    ok = ok && fwrite(&count, 4, 1, f) == 1;
    for (int i = 0; ok && i < s_count; i++) {
        const WorldObject* o = &s_objects[i];
        uint32_t type = (uint32_t)o->type;
        ok = fwrite(&type, 4, 1, f) == 1 && fwrite(&o->position, 8, 3, f) == 3 &&
             fwrite(&o->yaw, 4, 1, f) == 1 && fwrite(&o->scale, 4, 1, f) == 1;
    }
    ok = (fclose(f) == 0) && ok;
    if (!ok) return false;
    remove(path);                       /* Windows won't rename over a file */
    return rename(temp, path) == 0;
}

bool objects_load(const char* path)
{
    FILE* f = fopen(path, "rb");
    if (!f) return true;                /* nothing saved yet */

    static int map[MAX_TYPES];
    char magic[4], name[NAME_LEN];
    uint32_t version, types, count;
    bool ok = fread(magic, 1, 4, f) == 4 && memcmp(magic, "GBOB", 4) == 0 &&
              fread(&version, 4, 1, f) == 1 && version == 1 &&
              fread(&types, 4, 1, f) == 1 && types <= MAX_TYPES;

    for (uint32_t i = 0; ok && i < types; i++) {
        ok = fread(name, 1, NAME_LEN, f) == NAME_LEN;
        if (!ok) break;
        name[NAME_LEN - 1] = '\0';
        map[i] = -1;
        for (int k = 0; k < s_type_count; k++)
            if (strcmp(name, s_types[k].name) == 0) map[i] = k;
        if (map[i] < 0 && s_type_count < MAX_TYPES) {   /* keep it for next save */
            map[i] = s_type_count;
            snprintf(s_types[s_type_count++].name, NAME_LEN, "%s", name);
        }
    }

    ok = ok && fread(&count, 4, 1, f) == 1;
    for (uint32_t i = 0; ok && i < count; i++) {
        WorldObject o;
        uint32_t type;
        ok = fread(&type, 4, 1, f) == 1 && fread(&o.position, 8, 3, f) == 3 &&
             fread(&o.yaw, 4, 1, f) == 1 && fread(&o.scale, 4, 1, f) == 1 && type < types;
        if (ok) { o.type = map[type]; ok = objects_add(o) >= 0; }
    }
    fclose(f);
    return ok;
}