#include <math.h>
#include <stddef.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "world/terrain.h"
#include "world/objects.h"
#include "world/foliage.h"
#ifdef _WIN32
#include <direct.h>
#define make_folder(p) _mkdir(p)
#else
#include <sys/stat.h>
#define make_folder(p) mkdir(p, 0755)
#endif
#include "world/mc_mesher.h"
#include "render/gl_loader.h"
#include "input/input.h"
#include "ui/ui.h"

/* Streams terrain from data/regions/r.<x>.<z>.gbhm around the camera */

#define REGION       512
#define RADIUS       14                 /* chunks loaded each way */
#define SPAN         (2 * RADIUS + 1)
#define MAX_STACK    12                 /* chunks per column */
#define BUILD_BUDGET 6                  /* chunks meshed per frame */
#define CACHED       16                 /* regions kept in memory */
#define MAX_EDITS    1024               /* sculpted chunks (32 MB) */
#define PAD          (CHUNK_DIM + 3)    /* samples -1 .. CHUNK_DIM + 1 */

/* Where you start, in world units: the Lake District */
#define SPAWN_X      32242
#define SPAWN_Z      71578

#define BRUSH_MIN    1.0f
#define BRUSH_MAX    8.0f
#define BRUSH_SPAN   (2 * 10 + 1)       /* widest area one stroke can touch */
#define BRUSH_REACH  200.0f
#define BRUSH_TICK   0.05f

/* Editor panel, in framebuffer pixels */
#define PANEL_X      8
#define PANEL_Y      8
#define PANEL_W      184
#define PANEL_H      480

/* Must match import_world.c */
#define METRES_PER_HEIGHT 18.3f

/* Sea level is height 0 */
#define SEA_DEPTH    28.0f

#define SKY          0.45f, 0.60f, 0.75f

/* Materials. The shader's COLOURS list follows this order. */
enum { MAT_WATER, MAT_SAND, MAT_DIRT, MAT_GRASS, MAT_ROCK, MAT_SNOW };

#define MATERIALS    6                  /* how many the terrain can use so far */
#define MAPS         4                  /* albedo, normal, rough/metal, emission */

#ifndef GL_BGRA
#define GL_BGRA 0x80E1
#endif
#ifndef GL_TEXTURE_MAX_LEVEL
#define GL_TEXTURE_MAX_LEVEL 0x813D
#endif
#ifndef GL_R8                           /* missing from the Windows gl.h */
#define GL_R8 0x8229
#endif

typedef struct { GLuint vao, vbo, ebo, materials; GLsizei count; } TerrainMesh;
typedef struct { int rx, rz; bool used; unsigned age; int16_t* heights; } HeightRegion;
typedef struct { int cx, cy, cz; uint8_t* density; } Edit;
typedef struct {
    int cx, cz;
    bool ready;
    int cy0, count;                     /* vertical chunks held */
    TerrainMesh mesh[MAX_STACK];
    int month;                          /* which month the climate is for */
    float warm[4], cold[4], now[4], rain[4];     /* at the corners */
} Column;

static HeightRegion   s_regions[CACHED];
static unsigned s_clock;
static Edit     s_edits[MAX_EDITS];
static int      s_edit_count;
static Column   s_columns[SPAN][SPAN];
static int      s_order[SPAN * SPAN][2];   /* offsets, nearest first */
static MCMesh   s_scratch;
static GLuint   s_program;
static GLint    s_loc_mvp, s_loc_offset, s_loc_far, s_loc_origin;
static GLuint   s_maps[MAPS];        /* each map: all materials stacked */
static int      s_texels = 1, s_levels = 1;
static GLint    s_loc_size, s_loc_levels, s_loc_ring;
static const char* s_dir;
static bool     s_fast;

typedef enum { TOOL_ADD, TOOL_DIG, TOOL_SMOOTH, TOOL_COUNT } Tool;
static bool  s_editing;
static Tool  s_tool = TOOL_DIG;
static float s_size = 0.25f, s_strength = 0.45f;   /* slider positions */
static bool  s_aimed;                              /* is the ring on ground? */
static int   s_aim[3];

/* -- Editor state for objects, and saving --------------------------------- */

typedef enum { OBJ_PLACE, OBJ_MOVE, OBJ_DELETE, OBJ_TOOLS } ObjectTool;
static bool        s_object_mode;
static ObjectTool  s_object_tool = OBJ_PLACE;
static int         s_type, s_hover = -1, s_held = -1;
static float       s_turn, s_scale_pos = 0.2f;    /* radians, slider */
static WorldObject s_ghost;
static bool        s_ghost_shown;
static bool        s_dirty, s_keep_files;           /* keep: a save wouldn't load */
static const char* s_status = "Save";

static float object_scale(void) { return 0.5f + s_scale_pos * 2.5f; }   /* 0.5 .. 3 */

static float brush_radius(void) { return BRUSH_MIN + s_size * (BRUSH_MAX - BRUSH_MIN); }

static int clampi(int v, int lo, int hi) { return v < lo ? lo : v > hi ? hi : v; }
static int floordiv(int a, int b) { return a / b - (a % b < 0); }
static int wrap(int a, int b) { return a - floordiv(a, b) * b; }

static uint8_t to_density(float signed_distance)
{
    return (uint8_t)clampi((int)(128.0f + signed_distance * 64.0f), 0, 255);
}

/* -- Climate (data/climate.gbcl) ----------------------------------------- */

static int16_t* s_climate;                 /* 24 values per cell */
static int      s_cell, s_cx, s_cz, s_cw, s_ch;
static float    s_month = 0.45f;           /* slider: 0 = January */
static GLint    s_loc_warm, s_loc_cold, s_loc_month, s_loc_rain;

static int month_index(void) { return clampi((int)(s_month * 11.0f + 0.5f), 0, 11); }

static void load_climate(void)
{
    static const char* paths[] = { "data/climate.gbcl", "climate.gbcl", "../data/climate.gbcl" };
    FILE* f = NULL;
    for (int i = 0; !f && i < 3; i++) f = fopen(paths[i], "rb");
    if (!f) { fprintf(stderr, "terrain: climate.gbcl not found\n"); return; }

    uint8_t h[20];
    if (fread(h, 1, 20, f) == 20 && memcmp(h, "GBCL", 4) == 0 && h[4] == 1) {
        s_cell = h[6] | (h[7] << 8);
        memcpy(&s_cx, h + 8, 4);
        memcpy(&s_cz, h + 12, 4);
        s_cw = h[16] | (h[17] << 8);
        s_ch = h[18] | (h[19] << 8);
        size_t count = (size_t)s_cw * s_ch * 24;
        s_climate = s_cell > 0 && count ? malloc(count * 2) : NULL;
        if (s_climate && fread(s_climate, 2, count, f) != count) {
            free(s_climate);
            s_climate = NULL;
        }
    }
    fclose(f);
}

/* At sea level: warmest and coldest month, this month, and yearly rain */
static void climate_at(float x, float z, float* warm, float* cold, float* month, float* rain)
{
    *warm = 17.0f; *cold = 4.0f; *month = 12.0f; *rain = 900.0f;   /* without data */
    if (!s_climate) return;

    float gx = (x - (float)s_cx) / (float)s_cell - 0.5f;
    float gz = (z - (float)s_cz) / (float)s_cell - 0.5f;
    int ix = (int)floorf(gx), iz = (int)floorf(gz);
    float fx = gx - (float)ix, fz = gz - (float)iz;

    float t[12] = {0}, p = 0.0f;
    for (int k = 0; k < 4; k++) {
        int cx = clampi(ix + (k & 1), 0, s_cw - 1), cz = clampi(iz + (k >> 1), 0, s_ch - 1);
        const int16_t* c = s_climate + ((size_t)cz * s_cw + cx) * 24;
        float w = ((k & 1) ? fx : 1.0f - fx) * ((k >> 1) ? fz : 1.0f - fz);
        for (int m = 0; m < 12; m++) {
            t[m] += w * c[m];
            p += w * (uint16_t)c[12 + m];
        }
    }
    *warm = -1000.0f;
    *cold = 1000.0f;
    for (int m = 0; m < 12; m++) {
        *warm = fmaxf(*warm, t[m] / 10.0f);
        *cold = fminf(*cold, t[m] / 10.0f);
    }
    *month = t[month_index()] / 10.0f;
    *rain  = p / 10.0f;
}

/* Trees stop where the warmest month is under 10 C. Keep tint_at in the
 * shader in step with these limits. */
static const char* biome_name(float warm, float cold, float rain)
{
    if (warm < 0.0f)   return "Ice";
    if (warm < 10.0f)  return cold < -3.0f ? "Tundra" : "Moorland";
    if (cold < -3.0f)  return "Taiga";
    if (warm < 14.0f)  return rain < 1400.0f ? "Heathland" : "Bog";
    if (cold < 0.0f)   return "Mixed forest";
    if (rain < 600.0f) return "Grassland";
    return rain < 1250.0f ? "Broadleaf woodland" : "Wet woodland";
}

/* -- Heights ------------------------------------------------------------ */

static const HeightRegion* region_at(int rx, int rz)
{
    HeightRegion* oldest = &s_regions[0];
    for (int i = 0; i < CACHED; i++) {
        HeightRegion* r = &s_regions[i];
        if (r->used && r->rx == rx && r->rz == rz) { r->age = ++s_clock; return r; }
        if (r->age < oldest->age) oldest = r;
    }

    free(oldest->heights);
    *oldest = (HeightRegion){ rx, rz, true, ++s_clock, NULL };   /* NULL: no file */

    char path[256];
    snprintf(path, sizeof(path), "%s/r.%d.%d.gbhm", s_dir, rx, rz);
    FILE* f = fopen(path, "rb");
    if (!f) return oldest;

    uint8_t header[24];
    size_t count = (size_t)REGION * REGION;
    int16_t* h = malloc(count * sizeof(int16_t));
    if (h && fread(header, 1, sizeof(header), f) == sizeof(header) &&
        memcmp(header, "GBHM", 4) == 0 && fread(h, sizeof(int16_t), count, f) == count)
        oldest->heights = h;
    else
        free(h);
    fclose(f);
    return oldest;
}

/* Ground height in units. Missing data is open sea. */
static float height_at(int x, int z)
{
    const HeightRegion* r = region_at(floordiv(x, REGION), floordiv(z, REGION));
    float h = -SEA_DEPTH;
    if (r->heights) {
        int16_t v = r->heights[wrap(z, REGION) * REGION + wrap(x, REGION)];
        if (v != -32768) h = (float)v / 16.0f;
    }
    return h;
}

/* Density from the heightmap alone; dividing by slope avoids steps */
static void surface_at(int x, int z, float* h, float* steep)
{
    float sx = (height_at(x + 1, z) - height_at(x - 1, z)) * 0.5f;
    float sz = (height_at(x, z + 1) - height_at(x, z - 1)) * 0.5f;
    *h = height_at(x, z);
    *steep = sqrtf(1.0f + sx*sx + sz*sz);
}

/* -- Sculpted layer: kept when columns unload -------------------------- */

static uint8_t* find_edit(int cx, int cy, int cz)
{
    for (int i = 0; i < s_edit_count; i++)
        if (s_edits[i].cx == cx && s_edits[i].cy == cy && s_edits[i].cz == cz)
            return s_edits[i].density;
    return NULL;
}

/* Writable sample. Copies the chunk from the heightmap on first touch. */
static uint8_t* voxel(int x, int y, int z)
{
    int cx = floordiv(x, CHUNK_DIM), cy = floordiv(y, CHUNK_DIM), cz = floordiv(z, CHUNK_DIM);
    uint8_t* d = find_edit(cx, cy, cz);
    if (!d) {
        if (s_edit_count == MAX_EDITS || !(d = malloc(CHUNK_SAMPLES))) return NULL;
        for (int lz = 0; lz < CHUNK_DIM; lz++)
        for (int lx = 0; lx < CHUNK_DIM; lx++) {
            float h, steep;
            surface_at(cx * CHUNK_DIM + lx, cz * CHUNK_DIM + lz, &h, &steep);
            for (int ly = 0; ly < CHUNK_DIM; ly++)
                d[chunk_index(lx, ly, lz)] =
                    to_density((h - (float)(cy * CHUNK_DIM + ly)) / steep);
        }
        s_edits[s_edit_count++] = (Edit){ cx, cy, cz, d };
    }
    return &d[chunk_index(wrap(x, CHUNK_DIM), wrap(y, CHUNK_DIM), wrap(z, CHUNK_DIM))];
}

static uint8_t density_at(int x, int y, int z)
{
    const uint8_t* d = find_edit(floordiv(x, CHUNK_DIM), floordiv(y, CHUNK_DIM),
                                 floordiv(z, CHUNK_DIM));
    if (d) return d[chunk_index(wrap(x, CHUNK_DIM), wrap(y, CHUNK_DIM), wrap(z, CHUNK_DIM))];
    float h, steep;
    surface_at(x, z, &h, &steep);
    return to_density((h - (float)y) / steep);
}

static void release(TerrainMesh* m)
{
    if (m->vao) {
        glDeleteBuffers(1, &m->vbo);
        glDeleteBuffers(1, &m->ebo);
        glDeleteVertexArrays(1, &m->vao);
        glDeleteTextures(1, &m->materials);
    }
    memset(m, 0, sizeof(*m));
}

static void upload(TerrainMesh* out, const MCMesh* m)
{
    glGenVertexArrays(1, &out->vao);
    glBindVertexArray(out->vao);

    glGenBuffers(1, &out->vbo);
    glBindBuffer(GL_ARRAY_BUFFER, out->vbo);
    glBufferData(GL_ARRAY_BUFFER, (GLsizeiptr)(m->vertex_count * sizeof(MCVertex)),
                 m->vertices, GL_STATIC_DRAW);

    glGenBuffers(1, &out->ebo);
    glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, out->ebo);
    glBufferData(GL_ELEMENT_ARRAY_BUFFER, (GLsizeiptr)(m->index_count * sizeof(uint32_t)),
                 m->indices, GL_STATIC_DRAW);

    glEnableVertexAttribArray(0);
    glVertexAttribPointer(0, 3, GL_FLOAT, GL_FALSE, sizeof(MCVertex),
                          (void*)offsetof(MCVertex, x));
    glEnableVertexAttribArray(1);
    glVertexAttribPointer(1, 3, GL_FLOAT, GL_FALSE, sizeof(MCVertex),
                          (void*)offsetof(MCVertex, nx));
    glBindVertexArray(0);

    out->count = (GLsizei)m->index_count;
}

/* -- Streaming ----------------------------------------------------------- */

static uint8_t sample(void* user, int x, int y, int z)
{
    const uint8_t* buf = user;
    return buf[((y + 1) * PAD + z + 1) * PAD + x + 1];
}

static void unload(Column* col)
{
    for (int i = 0; i < MAX_STACK; i++) release(&col->mesh[i]);
    col->ready = false;
    col->count = 0;
}

/* Ground material for one sample. depth is how far under the surface. */
static uint8_t material_for(float h, float steep, float depth, bool coast)
{
    if (depth > 4.0f)  return MAT_ROCK;     /* shows when you dig */
    if (depth > 1.7f)  return MAT_DIRT;
    if (h < 0.0f)      return h > -7.0f ? MAT_SAND : MAT_DIRT;
    if (coast && h < 1.2f) return MAT_SAND;
    if (steep > 1.55f) return MAT_ROCK;
    if (steep > 1.38f) return MAT_DIRT;
    return MAT_GRASS;
}

/* One byte per sample, -1 .. CHUNK_DIM + 1, stored as PAD x (PAD * PAD) */
static void upload_materials(TerrainMesh* m, int cy,
                             float h[PAD][PAD], float steep[PAD][PAD],
                             bool coast[PAD][PAD])
{
    static uint8_t texels[PAD * PAD * PAD];
    uint8_t* out = texels;
    for (int y = -1; y <= CHUNK_DIM + 1; y++)
    for (int z = 0; z < PAD; z++)
    for (int x = 0; x < PAD; x++) {
        float depth = (h[z][x] - (float)(cy * CHUNK_DIM + y)) / steep[z][x];
        *out++ = material_for(h[z][x], steep[z][x], depth, coast[z][x]);
    }

    glGenTextures(1, &m->materials);
    glBindTexture(GL_TEXTURE_2D, m->materials);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
    GLint alignment = 4;
    glGetIntegerv(GL_UNPACK_ALIGNMENT, &alignment);
    glPixelStorei(GL_UNPACK_ALIGNMENT, 1);      /* rows are 35 bytes */
    glTexImage2D(GL_TEXTURE_2D, 0, GL_R8, PAD, PAD * PAD, 0,
                 GL_RED, GL_UNSIGNED_BYTE, texels);
    glPixelStorei(GL_UNPACK_ALIGNMENT, alignment);
    glBindTexture(GL_TEXTURE_2D, 0);
}

/* Meshes every chunk of one column that could hold surface. Returns how many. */
static void column_climate(Column* col)
{
    for (int c = 0; c < 4; c++)
        climate_at((float)((col->cx + (c & 1)) * CHUNK_DIM),
                   (float)((col->cz + (c >> 1)) * CHUNK_DIM),
                   &col->warm[c], &col->cold[c], &col->now[c], &col->rain[c]);
    col->month = month_index();
}

static int solid_at(int x, int y, int z) { return density_at(x, y, z) >= MC_SOLID; }

static int build_column(Column* col, int cx, int cz)
{
    static float h[PAD][PAD], steep[PAD][PAD];
    static uint8_t buf[PAD * PAD * PAD];

    float lo = 1e9f, hi = -1e9f;
    for (int z = 0; z < PAD; z++)
    for (int x = 0; x < PAD; x++) {
        surface_at(cx * CHUNK_DIM + x - 1, cz * CHUNK_DIM + z - 1, &h[z][x], &steep[z][x]);
        if (h[z][x] < lo) lo = h[z][x];
        if (h[z][x] > hi) hi = h[z][x];
    }

    int cy0 = floordiv((int)floorf(lo) - 3, CHUNK_DIM);
    int cy1 = floordiv((int)ceilf(hi) + 3, CHUNK_DIM);
    for (int i = 0; i < s_edit_count; i++) {
        const Edit* e = &s_edits[i];
        if (abs(e->cx - cx) > 1 || abs(e->cz - cz) > 1) continue;
        if (e->cy - 1 < cy0) cy0 = e->cy - 1;
        if (e->cy + 1 > cy1) cy1 = e->cy + 1;
    }

    /* Land within two samples of the sea can be beach */
    static bool coast[PAD][PAD];
    for (int z = 0; z < PAD; z++)
    for (int x = 0; x < PAD; x++) {
        coast[z][x] = false;
        for (int dz = -2; dz <= 2; dz++)
        for (int dx = -2; dx <= 2; dx++)
            if (height_at(cx * CHUNK_DIM + x - 1 + dx, cz * CHUNK_DIM + z - 1 + dz) < 0.0f)
                coast[z][x] = true;
    }

    unload(col);
    col->cx = cx;
    col->cz = cz;
    col->cy0 = cy0;
    col->count = clampi(cy1 - cy0 + 1, 1, MAX_STACK);
    col->ready = true;
    column_climate(col);

    for (int i = 0; i < col->count; i++) {
        int cy = cy0 + i;
        const uint8_t* around[3][3][3];
        for (int y = 0; y < 3; y++)
        for (int z = 0; z < 3; z++)
        for (int x = 0; x < 3; x++)
            around[y][z][x] = find_edit(cx + x - 1, cy + y - 1, cz + z - 1);

        uint8_t* out = buf;
        for (int y = -1; y <= CHUNK_DIM + 1; y++)
        for (int z = -1; z <= CHUNK_DIM + 1; z++)
        for (int x = -1; x <= CHUNK_DIM + 1; x++) {
            const uint8_t* e = around[floordiv(y, CHUNK_DIM) + 1]
                                   [floordiv(z, CHUNK_DIM) + 1]
                                   [floordiv(x, CHUNK_DIM) + 1];
            *out++ = e
                ? e[chunk_index(wrap(x, CHUNK_DIM), wrap(y, CHUNK_DIM), wrap(z, CHUNK_DIM))]
                : to_density((h[z+1][x+1] - (float)(cy * CHUNK_DIM + y)) / steep[z+1][x+1]);
        }

        if (mc_build(&s_scratch, sample, buf) && s_scratch.index_count) {
            upload(&col->mesh[i], &s_scratch);
            upload_materials(&col->mesh[i], cy, h, steep, coast);
        }
    }
    foliage_build((int)(col - &s_columns[0][0]), cx, cz, height_at, solid_at);
    return col->count;
}

static void stream(const Camera* cam)
{
    int ccx = floordiv((int)floor(cam->position.x), CHUNK_DIM);
    int ccz = floordiv((int)floor(cam->position.z), CHUNK_DIM);
    int built = 0;

    for (int i = 0; i < SPAN * SPAN && built < BUILD_BUDGET; i++) {
        int cx = ccx + s_order[i][0], cz = ccz + s_order[i][1];
        Column* col = &s_columns[wrap(cz, SPAN)][wrap(cx, SPAN)];
        if (col->ready && col->cx == cx && col->cz == cz) continue;
        built += build_column(col, cx, cz);
    }
}

/* -- World map (editor) --------------------------------------------------- */

#define MAP_CELLS   4                    /* map pixels per region side */
#define MAP_UNITS   (REGION / MAP_CELLS) /* world units per map pixel */

static uint32_t* s_map;
static int       s_map_w, s_map_h, s_map_x, s_map_z;   /* origin in units */
static int       s_view_x, s_view_y, s_view_w, s_view_h; /* on screen */
static bool      s_map_open;
static Camera*   s_camera;

typedef struct { int32_t rx, rz; int16_t heights[MAP_CELLS * MAP_CELLS]; } Overview;

/* Built from overview.gbov, which the importer writes beside the regions */
static void build_map(void)
{
    char path[256], magic[4];
    snprintf(path, sizeof(path), "%s/overview.gbov", s_dir);
    FILE* f = fopen(path, "rb");
    if (!f) { fprintf(stderr, "terrain: %s not found\n", path); return; }
    if (fread(magic, 1, 4, f) != 4 || memcmp(magic, "GBOV", 4) != 0) { fclose(f); return; }

    Overview o;
    int x0 = 1 << 30, z0 = 1 << 30, x1 = -(1 << 30), z1 = -(1 << 30);
    while (fread(&o, sizeof(o), 1, f) == 1) {
        if (o.rx < x0) x0 = o.rx;
        if (o.rx > x1) x1 = o.rx;
        if (o.rz < z0) z0 = o.rz;
        if (o.rz > z1) z1 = o.rz;
    }
    if (x1 < x0) { fclose(f); return; }

    s_map_w = (x1 - x0 + 1) * MAP_CELLS;
    s_map_h = (z1 - z0 + 1) * MAP_CELLS;
    s_map_x = x0 * REGION;
    s_map_z = z0 * REGION;
    size_t count = (size_t)s_map_w * s_map_h;
    int16_t* heights = calloc(count, sizeof(int16_t));
    s_map = malloc(count * sizeof(uint32_t));
    if (!heights || !s_map) { free(heights); free(s_map); s_map = NULL; fclose(f); return; }

    fseek(f, 4, SEEK_SET);
    while (fread(&o, sizeof(o), 1, f) == 1)
        for (int k = 0; k < MAP_CELLS * MAP_CELLS; k++)
            heights[(size_t)((o.rz - z0) * MAP_CELLS + k / MAP_CELLS) * s_map_w
                    + (o.rx - x0) * MAP_CELLS + k % MAP_CELLS] =
                o.heights[k] == -32768 ? 0 : o.heights[k];
    fclose(f);

    for (int y = 0; y < s_map_h; y++)
    for (int x = 0; x < s_map_w; x++) {
        size_t i = (size_t)y * s_map_w + x;
        float h = heights[i] / 16.0f;
        if (h <= 0.0f) { s_map[i] = 0xFF1E466E; continue; }
        /* Light from the north west */
        float before = x && y ? heights[i - s_map_w - 1] / 16.0f : h;
        float shade = 1.0f + (h - before) * 0.12f;
        shade = shade < 0.55f ? 0.55f : shade > 1.35f ? 1.35f : shade;
        float t = h < 25.0f ? h / 25.0f : 1.0f;
        int r = clampi((int)((60 + 110 * t) * shade), 0, 255);
        int g = clampi((int)((115 + 30 * t) * shade), 0, 255);
        int b = clampi((int)((55 + 80 * t) * shade), 0, 255);
        s_map[i] = 0xFF000000u | (uint32_t)(r << 16 | g << 8 | b);
    }
    free(heights);
}

static bool mouse_in_map(void)
{
    int mx = input_get_mouse_x(), my = input_get_mouse_y();
    return s_map_open && mx >= s_view_x && mx < s_view_x + s_view_w &&
           my >= s_view_y && my < s_view_y + s_view_h;
}

static void draw_map(void)
{
    if (!s_map_open || !s_map || !s_camera) return;

    /* Fit beside the panel, keeping the map's shape */
    int room_w = FB_WIDTH - PANEL_X - PANEL_W - 32, room_h = FB_HEIGHT - 64;
    s_view_h = room_h;
    s_view_w = s_map_w * room_h / s_map_h;
    if (s_view_w > room_w) { s_view_w = room_w; s_view_h = s_map_h * room_w / s_map_w; }
    s_view_x = PANEL_X + PANEL_W + 16 + (room_w - s_view_w) / 2;
    s_view_y = 40 + (room_h - s_view_h) / 2;

    ui_panel(s_view_x - 8, s_view_y - 8, s_view_w + 16, s_view_h + 16);
    ui_draw_texture_scaled(s_view_x, s_view_y, s_view_w, s_view_h, s_map_w, s_map_h, s_map);

    /* You are here */
    static const uint32_t red = 0xFFFF3030, black = 0xFF000000;
    float ux = (float)(s_camera->position.x - s_map_x);
    float uz = (float)(s_camera->position.z - s_map_z);
    int px = s_view_x + (int)(ux / MAP_UNITS * s_view_w / s_map_w);
    int py = s_view_y + (int)(uz / MAP_UNITS * s_view_h / s_map_h);
    ui_draw_texture_scaled(px - 4, py - 4, 9, 9, 1, 1, &black);
    ui_draw_texture_scaled(px - 3, py - 3, 7, 7, 1, 1, &red);

    if (input_mouse_button_down() && mouse_in_map()) {
        int x = s_map_x + (input_get_mouse_x() - s_view_x) * s_map_w / s_view_w * MAP_UNITS;
        int z = s_map_z + (input_get_mouse_y() - s_view_y) * s_map_h / s_view_h * MAP_UNITS;
        s_camera->position.x = x;
        s_camera->position.z = z;
        s_camera->position.y = fmaxf(height_at(x, z), 0.0f) + 40.0f;
        s_map_open = false;
    }
}

/* -- Brush --------------------------------------------------------------- */

/* Ray from the camera through the mouse cursor */
static bool raycast(const Camera* cam, int hit[3])
{
    float tan_half = tanf(3.14159f / 8.0f);       /* game.c uses a 45 degree fov */
    /* A gamepad has no cursor, so it aims at the middle of the screen */
    float a = input_using_pad() ? 0.0f : (2.0f * input_get_mouse_x() / FB_WIDTH - 1.0f) * tan_half * FB_WIDTH / FB_HEIGHT;
    float b = input_using_pad() ? 0.0f : (1.0f - 2.0f * input_get_mouse_y() / FB_HEIGHT) * tan_half;

    float sy = sinf(cam->current_yaw), cy = cosf(cam->current_yaw);
    float sp = sinf(cam->pitch),       cp = cosf(cam->pitch);
    float right[3]   = { cy, 0.0f, sy };
    float forward[3] = { sy * cp, -sp, -cy * cp };
    float up[3]      = { sy * sp, cp, -cy * sp };

    float dir[3], length = 0.0f;
    for (int i = 0; i < 3; i++) {
        dir[i] = forward[i] + right[i] * a + up[i] * b;
        length += dir[i] * dir[i];
    }
    length = sqrtf(length);

    for (float t = 0.0f; t < BRUSH_REACH; t += 0.4f) {
        float d = t / length;
        hit[0] = (int)floor(cam->position.x + dir[0] * d + 0.5f);
        hit[1] = (int)floor(cam->position.y + dir[1] * d + 0.5f);
        hit[2] = (int)floor(cam->position.z + dir[2] * d + 0.5f);
        if (density_at(hit[0], hit[1], hit[2]) >= MC_SOLID) return true;
    }
    return false;
}

static void brush(const int c[3])
{
    static uint8_t result[BRUSH_SPAN * BRUSH_SPAN * BRUSH_SPAN];
    float radius = brush_radius();
    int r = (int)ceilf(radius) + 2;
    int step = 8 + (int)(s_strength * 88.0f);

    /* Work everything out first, so smoothing reads unchanged neighbours */
    uint8_t* out = result;
    for (int y = c[1] - r; y <= c[1] + r; y++)
    for (int z = c[2] - r; z <= c[2] + r; z++)
    for (int x = c[0] - r; x <= c[0] + r; x++) {
        float dx = (float)(x - c[0]), dy = (float)(y - c[1]), dz = (float)(z - c[2]);
        float inside = radius - sqrtf(dx*dx + dy*dy + dz*dz);
        int now = density_at(x, y, z), next = now;

        if (s_tool == TOOL_SMOOTH) {
            if (inside > 0.0f) {
                int average = (density_at(x-1, y, z) + density_at(x+1, y, z) +
                               density_at(x, y-1, z) + density_at(x, y+1, z) +
                               density_at(x, y, z-1) + density_at(x, y, z+1)) / 6;
                next = now + (int)((float)(average - now) * (0.2f + 0.8f * s_strength));
            }
        } else {
            bool add = s_tool == TOOL_ADD;
            int target = to_density(add ? inside : -inside);
            if (add && now < target)  next = clampi(now + step, 0, target);
            if (!add && now > target) next = clampi(now - step, target, 255);
        }
        *out++ = (uint8_t)next;
    }

    const uint8_t* in = result;
    for (int y = c[1] - r; y <= c[1] + r; y++)
    for (int z = c[2] - r; z <= c[2] + r; z++)
    for (int x = c[0] - r; x <= c[0] + r; x++, in++) {
        if (*in == density_at(x, y, z)) continue;
        uint8_t* v = voxel(x, y, z);
        if (v) *v = *in;
    }

    /* Rebuild the columns whose meshes read the changed samples */
    for (int cz = floordiv(c[2] - r - 2, CHUNK_DIM); cz <= floordiv(c[2] + r + 1, CHUNK_DIM); cz++)
    for (int cx = floordiv(c[0] - r - 2, CHUNK_DIM); cx <= floordiv(c[0] + r + 1, CHUNK_DIM); cx++) {
        Column* col = &s_columns[wrap(cz, SPAN)][wrap(cx, SPAN)];
        if (col->ready && col->cx == cx && col->cz == cz) build_column(col, cx, cz);
    }
}

static float smooth_density(double x, double y, double z)
{
    int ix = (int)floor(x), iy = (int)floor(y), iz = (int)floor(z);
    float fx = (float)(x - ix), fy = (float)(y - iy), fz = (float)(z - iz), total = 0.0f;
    for (int k = 0; k < 8; k++) {
        float w = ((k & 1) ? fx : 1 - fx) * ((k & 2) ? fy : 1 - fy) * ((k & 4) ? fz : 1 - fz);
        total += w * density_at(ix + (k & 1), iy + ((k >> 1) & 1), iz + (k >> 2));
    }
    return total;
}

/* Ray through the cursor (screen centre for a gamepad) */
static void cursor_ray(const Camera* cam, float dir[3])
{
    float tan_half = tanf(3.14159f / 8.0f);
    float a = input_using_pad() ? 0.0f : (2.0f * input_get_mouse_x() / FB_WIDTH - 1.0f) * tan_half * FB_WIDTH / FB_HEIGHT;
    float b = input_using_pad() ? 0.0f : (1.0f - 2.0f * input_get_mouse_y() / FB_HEIGHT) * tan_half;
    float sy = sinf(cam->current_yaw), cy = cosf(cam->current_yaw);
    float sp = sinf(cam->pitch),       cp = cosf(cam->pitch);
    float d[3] = { sy * cp + cy * a + sy * sp * b, -sp + cp * b, -cy * cp + sy * a - cy * sp * b };
    float length = sqrtf(d[0]*d[0] + d[1]*d[1] + d[2]*d[2]);
    for (int i = 0; i < 3; i++) dir[i] = d[i] / length;
}

/* Where the ray meets the actual surface, between samples */
static bool ground_hit(const Camera* cam, const float dir[3], DVec3* hit, float* distance)
{
    DVec3 from = cam->position;
    for (float t = 0.5f; t < BRUSH_REACH; t += 0.4f) {
        if (smooth_density(from.x + dir[0]*t, from.y + dir[1]*t, from.z + dir[2]*t) < 127.5f) continue;
        float near_t = t - 0.4f, far_t = t;
        for (int i = 0; i < 8; i++) {
            float mid = (near_t + far_t) * 0.5f;
            if (smooth_density(from.x + dir[0]*mid, from.y + dir[1]*mid, from.z + dir[2]*mid) < 127.5f)
                near_t = mid;
            else
                far_t = mid;
        }
        *hit = (DVec3){ from.x + dir[0]*far_t, from.y + dir[1]*far_t, from.z + dir[2]*far_t };
        *distance = far_t;
        return true;
    }
    return false;
}

static void objects_update(const Camera* cam, bool over_panel, float dt)
{
    s_ghost_shown = false;
    s_hover = -1;
    if (s_held >= objects_count()) s_held = -1;

    float spin = (float)input_get_button(ACTION_INTERACT) - (float)input_get_button(ACTION_ALT);
    s_turn += spin * 1.8f * dt;                              /* E and Q */
    if (s_held >= 0) objects_get(s_held)->yaw += spin * 1.8f * dt;
    if (over_panel) return;

    float dir[3], ground_far = BRUSH_REACH, object_far;
    DVec3 ground;
    cursor_ray(cam, dir);
    bool on_ground = ground_hit(cam, dir, &ground, &ground_far);
    bool click = input_button_down(ACTION_PRIMARY);

    if (s_object_tool == OBJ_PLACE) {
        if (!on_ground || s_type >= objects_type_count()) return;
        s_ghost = (WorldObject){ ground, s_turn, object_scale(), s_type };
        s_ghost_shown = true;
        if (click && objects_add(s_ghost) >= 0) s_dirty = true;
        return;
    }
    if (s_held >= 0) {                       /* carrying: follow the ground */
        if (on_ground) objects_get(s_held)->position = ground;
        s_hover = s_held;
        if (click && on_ground) { s_held = -1; s_dirty = true; }
        return;
    }
    s_hover = objects_pick(cam->position, dir, ground_far + 1.0f, &object_far);
    if (!click || s_hover < 0) return;
    if (s_object_tool == OBJ_MOVE) s_held = s_hover;
    else objects_remove(s_hover), s_hover = -1;
    s_dirty = true;
}

/* "GBED", u32 version, u32 count, then per chunk: i32 x y z, 32 KB density */
static bool save_edits(const char* path)
{
    char temp[280];
    snprintf(temp, sizeof(temp), "%s.tmp", path);
    FILE* f = fopen(temp, "wb");
    if (!f) return false;
    uint32_t version = 1, count = (uint32_t)s_edit_count;
    bool ok = fwrite("GBED", 1, 4, f) == 4 && fwrite(&version, 4, 1, f) == 1 &&
              fwrite(&count, 4, 1, f) == 1;
    for (int i = 0; ok && i < s_edit_count; i++) {
        int32_t at[3] = { s_edits[i].cx, s_edits[i].cy, s_edits[i].cz };
        ok = fwrite(at, 4, 3, f) == 3 && fwrite(s_edits[i].density, 1, CHUNK_SAMPLES, f) == CHUNK_SAMPLES;
    }
    ok = (fclose(f) == 0) && ok;
    if (!ok) return false;
    remove(path);
    return rename(temp, path) == 0;
}

static bool load_edits(const char* path)
{
    FILE* f = fopen(path, "rb");
    if (!f) return true;
    char magic[4];
    uint32_t version, count;
    bool ok = fread(magic, 1, 4, f) == 4 && memcmp(magic, "GBED", 4) == 0 &&
              fread(&version, 4, 1, f) == 1 && version == 1 &&
              fread(&count, 4, 1, f) == 1 && count <= MAX_EDITS;
    for (uint32_t i = 0; ok && i < count; i++) {
        int32_t at[3];
        uint8_t* density = malloc(CHUNK_SAMPLES);
        ok = density && fread(at, 4, 3, f) == 3 && fread(density, 1, CHUNK_SAMPLES, f) == CHUNK_SAMPLES;
        if (ok) s_edits[s_edit_count++] = (Edit){ at[0], at[1], at[2], density };
        else free(density);
    }
    fclose(f);
    return ok;
}

/* Saves live beside the game, apart from data/, which imports replace */
static void save_world(void)
{
    if (s_keep_files) { s_status = "Not saved: bad file"; return; }
    make_folder("save");
    bool ok = save_edits("save/world.terrain");
    ok = objects_save("save/world.objects") && ok;
    if (ok) s_dirty = false;
    s_status = ok ? "Saved" : "Save failed";
    fprintf(stderr, "terrain: %s\n", s_status);
}

static bool mouse_over_panel(void)
{
    int mx = input_get_mouse_x(), my = input_get_mouse_y();
    return mouse_in_map() ||
           (mx >= PANEL_X && mx < PANEL_X + PANEL_W && my >= PANEL_Y && my < PANEL_Y + PANEL_H);
}

static void brush_update(const Camera* cam, float dt)
{
    static float wait = 0.0f;
    static bool  held = false, began_on_panel = false;

    /* A drag that starts on the panel never sculpts */
    bool down = input_get_button(ACTION_PRIMARY);
    if (down && !held) began_on_panel = mouse_over_panel();
    held = down;

    bool over = !input_using_pad() && mouse_over_panel();
    s_aimed = s_editing && !s_object_mode && !over && raycast(cam, s_aim);
    s_ghost_shown = false;
    s_hover = -1;
    if (s_editing && s_object_mode) objects_update(cam, over, dt);

    wait -= dt;
    bool apply = down && (input_using_pad() || !began_on_panel);
    if (!s_aimed || !apply || wait > 0.0f) return;
    wait = BRUSH_TICK;
    brush(s_aim);
    s_dirty = true;
}

void terrain_ui(void)
{
    if (!s_editing) {
        ui_draw_text_colored(PANEL_X, FB_HEIGHT - 24, "Tab: editor", 0xFFFFFFFF);
        return;
    }

    /* Mouse only: flying keys must not move focus or click buttons */
    g_ui.nav_mode = false;

    int x = PANEL_X + 12, y = PANEL_Y + 12, w = PANEL_W - 24;
    ui_panel(PANEL_X, PANEL_Y, PANEL_W, PANEL_H);
    ui_draw_text_colored(x, y, "Terrain", 0xFFFFFFFF);
    y += 24;

    if (ui_button(x, y, w, 32, s_object_mode ? "Mode: Objects" : "Mode: Terrain", 0xFF80C0FF)) {
        s_object_mode = !s_object_mode;
        s_held = -1;
    }
    y += 40;
    char text[48];

    if (s_object_mode) {
        static const char* tools[OBJ_TOOLS] = { "Place", "Move", "Delete" };
        for (int i = 0; i < OBJ_TOOLS; i++, y += 36)
            if (ui_button(x, y, w, 32, tools[i], s_object_tool == (ObjectTool)i ? 0xFFFFD040 : 0xFFFFFFFF)) {
                s_object_tool = (ObjectTool)i;
                s_held = -1;
            }
        int types = objects_type_count();
        if (ui_button(x, y, w, 32, types ? objects_type_name(s_type) : "No objects", 0xFFFFFFFF) && types)
            s_type = (s_type + 1) % types;
        y += 40;
        snprintf(text, sizeof(text), "Size %.1f  (Q/E turn)", object_scale());
        ui_draw_text_colored(x, y, text, 0xFFFFFFFF);
        s_scale_pos = ui_slider_horizontal(x, y + 20, w, 16, s_scale_pos);
        y += 44;
        snprintf(text, sizeof(text), "%d placed", objects_count());
        ui_draw_text_colored(x, y, text, 0xFFAAAAAA);
        y += 24;
    } else {
    static const char* names[TOOL_COUNT] = { "Add", "Dig", "Smooth" };
    for (int i = 0; i < TOOL_COUNT; i++, y += 36)
        if (ui_button(x, y, w, 32, names[i], s_tool == (Tool)i ? 0xFFFFD040 : 0xFFFFFFFF))
            s_tool = (Tool)i;

    snprintf(text, sizeof(text), "Size %.1f", brush_radius());
    ui_draw_text_colored(x, y + 4, text, 0xFFFFFFFF);
    s_size = ui_slider_horizontal(x, y + 24, w, 16, s_size);
    y += 46;

    snprintf(text, sizeof(text), "Strength %d%%", (int)(s_strength * 100.0f + 0.5f));
    ui_draw_text_colored(x, y + 4, text, 0xFFFFFFFF);
    s_strength = ui_slider_horizontal(x, y + 24, w, 16, s_strength);
    y += 48;

    }

    if (ui_button(x, y, w, 32, s_dirty ? "Save *" : s_status, 0xFFFFFFFF)) save_world();
    y += 36;

    static const char* months[12] = { "January", "February", "March", "April", "May",
        "June", "July", "August", "September", "October", "November", "December" };
    ui_draw_text_colored(x, y, months[month_index()], 0xFFFFFFFF);
    s_month = ui_slider_horizontal(x, y + 20, w, 16, s_month);
    y += 42;

    /* Climate under the cursor */
    if (s_aimed || s_ghost_shown) {
        double px = s_aimed ? s_aim[0] : s_ghost.position.x;
        double py = s_aimed ? s_aim[1] : s_ghost.position.y;
        double pz = s_aimed ? s_aim[2] : s_ghost.position.z;
        float warm, cold, month, rain;
        climate_at((float)px, (float)pz, &warm, &cold, &month, &rain);
        float cooling = 0.0065f * METRES_PER_HEIGHT * fmaxf((float)py, 0.0f);
        ui_draw_text_colored(x, y, biome_name(warm - cooling, cold - cooling, rain), 0xFFFFD040);
        snprintf(text, sizeof(text), "%.1f C  %.0f mm/yr", month - cooling, rain);
        ui_draw_text_colored(x, y + 18, text, 0xFFFFFFFF);
    }

    if (ui_button(x, PANEL_Y + PANEL_H - 40, w, 32, "Map", s_map_open ? 0xFFFFD040 : 0xFFFFFFFF)) {
        if (!s_map) build_map();
        s_map_open = !s_map_open;
    }
    draw_map();
}

/* -- Shaders ------------------------------------------------------------- */

#if defined(__YGGDRASIL__)
#define GLSL_HEADER "#version 300 es\nprecision highp float;\n"
#else
#define GLSL_HEADER "#version 330 core\n"
#endif

static const char* s_vert = GLSL_HEADER
    "layout(location = 0) in vec3 a_pos;\n"
    "layout(location = 1) in vec3 a_normal;\n"
    "uniform mat4 u_mvp;\n"
    "uniform vec3 u_offset;\n"          /* chunk position relative to camera */
    "out vec3 v_normal;\n"
    "out vec3 v_local;\n"
    "out vec3 v_from_eye;\n"
    "void main() {\n"
    "    v_normal = a_normal;\n"
    "    v_local = a_pos;\n"
    "    v_from_eye = a_pos + u_offset;\n"
    "    gl_Position = u_mvp * vec4(a_pos, 1.0);\n"
    "}\n";

static const char* s_frag = GLSL_HEADER
    "in vec3 v_normal;\n"
    "in vec3 v_local;\n"                /* 0 .. 32 inside the chunk */
    "in vec3 v_from_eye;\n"
    "uniform sampler2D u_materials;\n"
    "uniform vec3 u_origin;\n"          /* chunk position in the world */
    "uniform float u_far;\n"
    "uniform vec4 u_ring;\n"             /* brush centre and radius */
    /* Sea-level climate at the chunk's four corners: 00, 10, 01, 11 */
    "uniform vec4 u_warm, u_cold, u_month, u_rain;\n"
    "float corners(vec4 v, vec2 f) {\n"
    "    return mix(mix(v.x, v.y, f.x), mix(v.z, v.w, f.x), f.y);\n"
    "}\n"
    /* Grass tint by biome, blended across the limits used in biome_name */
    "vec3 tint_at(float warm, float cold, float rain) {\n"
    "    vec3 cool = mix(vec3(1.60, 0.90, 1.10), vec3(1.25, 0.85, 0.75),\n"   /* heath, bog */
    "                    smoothstep(1200.0, 1600.0, rain));\n"
    "    vec3 wooded = mix(vec3(1.20, 1.10, 0.80), vec3(0.75, 1.00, 0.95),\n" /* broadleaf, wet */
    "                      smoothstep(1100.0, 1400.0, rain));\n"
    "    vec3 mild = mix(vec3(1.50, 1.15, 0.80), wooded,\n"                   /* grassland */
    "                    smoothstep(520.0, 680.0, rain));\n"
    "    mild = mix(vec3(0.95, 1.00, 0.80), mild, smoothstep(-1.0, 1.0, cold));\n"  /* mixed */
    "    vec3 land = mix(cool, mild, smoothstep(13.0, 15.0, warm));\n"
    "    float inland = 1.0 - smoothstep(-4.0, -2.0, cold);\n"
    "    land = mix(land, vec3(0.70, 0.85, 0.95), inland);\n"                 /* taiga */
    "    vec3 high = mix(vec3(1.65, 1.00, 0.70), vec3(1.35, 1.00, 0.95), inland);\n" /* moor, tundra */
    "    return mix(high, land, smoothstep(9.0, 11.0, warm));\n"
    "}\n"
    "out vec4 frag_color;\n"

    "const int PAD = 35;\n"
    "uniform sampler2D u_albedo;\n"
    "uniform sampler2D u_normal;\n"
    "uniform sampler2D u_rough_metal;\n"
    "uniform sampler2D u_emission;\n"
    "uniform int u_size;\n"             /* texture width in pixels */
    "uniform int u_levels;\n"
    /* Higher values lap over lower ones */
    "const float TPU = 32.0;\n"
    "const float BLEND = 0.18;\n"      /* 0.01 = hard edges, 0.4 = very soft */
    "const float LAYER[6] = float[6](0.0, 0.01, 0.02, 0.07, 0.04, 0.05);\n"

    "float hash(ivec3 p) {\n"
    "    uvec3 q = uvec3(p) * uvec3(1597334673u, 3812015801u, 2798796415u);\n"
    "    uint n = (q.x ^ q.y ^ q.z) * 1597334673u;\n"
    "    return float(n >> 8u) / 16777216.0;\n"
    "}\n"
    "float noise(vec3 p) {\n"
    "    ivec3 i = ivec3(floor(p));\n"
    "    vec3 f = fract(p);\n"
    "    f = f * f * (3.0 - 2.0 * f);\n"
    "    float a = mix(hash(i), hash(i + ivec3(1,0,0)), f.x);\n"
    "    float b = mix(hash(i + ivec3(0,1,0)), hash(i + ivec3(1,1,0)), f.x);\n"
    "    float c = mix(hash(i + ivec3(0,0,1)), hash(i + ivec3(1,0,1)), f.x);\n"
    "    float d = mix(hash(i + ivec3(0,1,1)), hash(i + ivec3(1,1,1)), f.x);\n"
    "    return mix(mix(a, b, f.y), mix(c, d, f.y), f.z);\n"
    "}\n"

    /* Nearest-pixel lookup in one material's square, wrapping inside it */
    "vec3 texture_of(sampler2D map, int m, vec2 texel, int level) {\n"
    "    int size = u_size >> level;\n"
    "    ivec2 t = ivec2(floor(texel / float(1 << level)));\n"
    "    t = ((t % size) + size) % size;\n"
    "    return texelFetch(map, ivec2(t.x, m * size + t.y), level).rgb;\n"
    "}\n"

    "void main() {\n"
    "    vec3 world = u_origin + v_local;\n"
    /* Snap the edge noise to texture pixels */
    "    vec3 pixel = (floor(world * TPU) + 0.5) / TPU;\n"

    /* How much of each material surrounds this pixel */
    "    vec3 p = clamp(v_local, 0.0, 32.0);\n"
    "    ivec3 base = ivec3(floor(p));\n"
    "    vec3 f = smoothstep(0.0, 1.0, p - vec3(base));\n"
    "    float cover[6] = float[6](0.0, 0.0, 0.0, 0.0, 0.0, 0.0);\n"
    "    for (int k = 0; k < 8; k++) {\n"
    "        ivec3 o = ivec3(k & 1, (k >> 1) & 1, (k >> 2) & 1);\n"
    "        ivec3 s = base + o + 1;\n"
    "        vec3 w = mix(1.0 - f, f, vec3(o));\n"
    "        float id = texelFetch(u_materials, ivec2(s.x, s.y * PAD + s.z), 0).r;\n"
    "        cover[int(id * 255.0 + 0.5)] += w.x * w.y * w.z;\n"
    "    }\n"

    /* The strongest wins, after noise has pushed the edges around */
    "    int best = 3, next = 3; float top = -10.0, second = -10.0;\n"
    "    for (int m = 0; m < 6; m++) {\n"
    "        if (cover[m] <= 0.001) continue;\n"
    "        vec3 q = pixel + float(m) * 17.3;\n"
    "        float wander = noise(q * 0.9) * 0.65 + noise(q * 3.7) * 0.35 - 0.5;\n"
    "        float score = cover[m] + wander * 0.55 + LAYER[m];\n"
    "        if (score > top) { second = top; next = best; top = score; best = m; }\n"
    "        else if (score > second) { second = score; next = m; }\n"
    "    }\n"

    /* Project along whichever axis the surface faces most */
    "    vec3 n = normalize(v_normal);\n"
    "    vec3 facing = abs(n);\n"
    "    vec3 at = mod(u_origin, 1024.0) + v_local;\n"
    /* Texture axes: T runs along the image, B up it */
    "    vec2 uv = at.xz;\n"
    "    vec3 T = vec3(1.0, 0.0, 0.0), B = vec3(0.0, 0.0, -1.0);\n"
    "    if (facing.x > facing.y && facing.x > facing.z) {\n"
    "        uv = vec2(at.z, -at.y); T = vec3(0.0, 0.0, 1.0); B = vec3(0.0, 1.0, 0.0);\n"
    "    } else if (facing.z > facing.y) {\n"
    "        uv = vec2(at.x, -at.y); B = vec3(0.0, 1.0, 0.0);\n"
    "    }\n"
    "    float spread = max(length(dFdx(v_local)), length(dFdy(v_local))) * TPU;\n"
    "    int level = int(clamp(floor(log2(max(spread, 1.0))), 0.0, float(u_levels - 1)));\n"
    "    vec2 texel = uv * TPU;\n"

    /* Half and half on the boundary, all the winner BLEND away from it */
    "    vec2 across = v_local.xz / 32.0;\n"
    "    float cooling = 0.0065 * 18.3 * max(world.y, 0.0)\n"
    "                  + (noise(world * 0.07) - 0.5) * 1.6;\n"
    "    float warm = corners(u_warm, across) - cooling;\n"
    "    float cold = corners(u_cold, across) - cooling;\n"
    "    float now = corners(u_month, across) - cooling;\n"
    "    float keep = clamp(0.5 + 0.5 * (top - second) / BLEND, 0.5, 1.0);\n"
    "    vec3 albedo = mix(texture_of(u_albedo, next, texel, level),\n"
    "                      texture_of(u_albedo, best, texel, level), keep);\n"
    "    vec3 bump = mix(texture_of(u_normal, next, texel, level),\n"
    "                    texture_of(u_normal, best, texel, level), keep) * 2.0 - 1.0;\n"
    "    vec2 rm = mix(texture_of(u_rough_metal, next, texel, level),\n"
    "                  texture_of(u_rough_metal, best, texel, level), keep).rg;\n"
    "    vec3 glow = mix(texture_of(u_emission, next, texel, level),\n"
    "                    texture_of(u_emission, best, texel, level), keep);\n"

    /* Grass takes its colour from the biome, and dulls in the cold */
    "    float grassy = best == 3 ? (next == 3 ? 1.0 : keep) : (next == 3 ? 1.0 - keep : 0.0);\n"
    "    vec3 tint = tint_at(warm, cold, corners(u_rain, across));\n"
    "    tint *= mix(vec3(1.0), vec3(1.7, 1.0, 0.9), smoothstep(9.0, 3.0, now));\n"
    "    albedo *= mix(vec3(1.0), tint, grassy);\n"

    /* Snow settles where this month is freezing */
    "    float snow = smoothstep(1.5, -0.5, now) * smoothstep(0.55, 0.75, n.y)\n"
    "               * (best == 0 ? 0.0 : 1.0);\n"
    "    albedo = mix(albedo, texture_of(u_albedo, 5, texel, level), snow);\n"
    /* Broad patches of light and shade to hide the repeats */
    "    albedo *= 0.88 + 0.24 * noise(world * 0.13);\n"
    /* Green in the normal map points up the image */
    "    n = normalize(n + T * bump.x + B * bump.y);\n"
    "    vec3 sun = normalize(vec3(0.4, 0.8, 0.5));\n"
    "    vec3 view = normalize(-v_from_eye);\n"
    "    float diffuse = max(dot(n, sun), 0.0);\n"
    "    float gloss = 1.0 - rm.r;\n"
    "    float shine = pow(max(dot(n, normalize(sun + view)), 0.0), mix(4.0, 128.0, gloss))\n"
    "                  * gloss * step(0.001, diffuse);\n"
    "    vec3 colour = albedo * (0.35 + 0.65 * diffuse) * (1.0 - 0.6 * rm.g)\n"
    "                + mix(vec3(0.3), albedo, rm.g) * shine + glow;\n"

    "    if (u_ring.w > 0.0 && abs(length(vec3(mod(world.x - u_ring.x + 2048.0, 4096.0) - 2048.0, world.y - u_ring.y,\n"
    "                                  mod(world.z - u_ring.z + 2048.0, 4096.0) - 2048.0)) - u_ring.w) < 0.15)\n"
    "        colour = mix(colour, vec3(1.0, 0.85, 0.25), 0.85);\n"
    /* Light fades with depth under the sea */
    "    colour = mix(colour, vec3(0.02, 0.13, 0.24), clamp(-world.y / 11.0, 0.0, 0.94));\n"
    "    float fog = smoothstep(u_far * 0.6, u_far, length(v_from_eye.xz));\n"
    "    frag_color = vec4(mix(colour, vec3(0.45, 0.60, 0.75), fog), 1.0);\n"
    "}\n";

/* Reads terrain.gbtm (written by the material editor). Pixels are BGRA. */
static uint8_t* read_materials(void)
{
    static const char* paths[] = {
        "data/materials/terrain.gbtm", "data/terrain.gbtm", "terrain.gbtm",
        "../data/materials/terrain.gbtm"
    };
    FILE* f = NULL;
    for (int i = 0; !f && i < 4; i++) f = fopen(paths[i], "rb");
    if (!f) { fprintf(stderr, "terrain: terrain.gbtm not found\n"); return NULL; }

    uint8_t head[12];
    if (fread(head, 1, 12, f) != 12 || memcmp(head, "GBTM", 4) != 0 || head[4] != 1) {
        fprintf(stderr, "terrain: not a version 1 .gbtm\n");
        fclose(f);
        return NULL;
    }
    int count  = head[6] | (head[7] << 8);
    int width  = head[8] | (head[9] << 8);
    int height = head[10] | (head[11] << 8);
    if (width != height || width < 1 || width > 512 || (width & (width - 1))) {
        fprintf(stderr, "terrain: textures must be square, power of two\n");
        fclose(f);
        return NULL;
    }

    size_t bytes = (size_t)width * width * 4;          /* one map, one material */
    uint8_t* all = malloc(bytes * MATERIALS * MAPS);    /* [map][material] */
    if (!all) { fclose(f); return NULL; }

    /* Defaults: magenta albedo, flat normal, fully rough, no glow (BGRA) */
    static const uint8_t blank[MAPS][4] = {
        {255, 0, 255, 255}, {255, 128, 128, 255}, {0, 0, 255, 255}, {0, 0, 0, 255}
    };
    for (int map = 0; map < MAPS; map++)
        for (size_t i = 0; i < bytes * MATERIALS; i += 4)
            memcpy(all + (size_t)map * bytes * MATERIALS + i, blank[map], 4);

    for (int m = 0; m < count && m < MATERIALS; m++) {
        int length = fgetc(f);
        if (length < 0 || fseek(f, length, SEEK_CUR)) break;   /* skip name */
        int bits = fgetc(f);
        if (bits < 0) break;
        for (int map = 0; map < MAPS; map++)
            if ((bits & (1 << map)) &&
                fread(all + ((size_t)map * MATERIALS + m) * bytes, 1, bytes, f) != bytes)
                fprintf(stderr, "terrain: material %d is cut short\n", m);
    }
    fclose(f);
    s_texels = width;
    return all;
}

/* One stacked texture per map, each material mipmapped on its own */
static void load_textures(void)
{
    uint8_t* all = read_materials();
    if (!all) return;
    for (s_levels = 1; (s_texels >> s_levels) > 0; s_levels++) {}

    glGenTextures(MAPS, s_maps);
    size_t stack = (size_t)s_texels * s_texels * 4 * MATERIALS;

    for (int map = 0; map < MAPS; map++) {
        uint8_t* pixels = all + (size_t)map * stack;
        glBindTexture(GL_TEXTURE_2D, s_maps[map]);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST_MIPMAP_NEAREST);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAX_LEVEL, s_levels - 1);

        int size = s_texels;
        for (int level = 0; level < s_levels; level++) {
            glTexImage2D(GL_TEXTURE_2D, level, GL_RGBA8, size, size * MATERIALS, 0,
                         GL_BGRA, GL_UNSIGNED_BYTE, pixels);
            int half = size / 2;
            for (int y = 0; y < half * MATERIALS; y++)
            for (int x = 0; x < half; x++)
            for (int k = 0; k < 4; k++)
                pixels[(y * half + x) * 4 + k] = (uint8_t)((
                    pixels[((y*2)     * size + x*2)     * 4 + k] +
                    pixels[((y*2)     * size + x*2 + 1) * 4 + k] +
                    pixels[((y*2 + 1) * size + x*2)     * 4 + k] +
                    pixels[((y*2 + 1) * size + x*2 + 1) * 4 + k] + 2) / 4);
            size = half;
        }
    }
    glBindTexture(GL_TEXTURE_2D, 0);
    free(all);
}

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
        fprintf(stderr, "terrain: shader error:\n%s\n", log);
    }
    return shader;
}

/* -- Water surface: a flat sheet at height 0 around the camera ----------- */

static GLuint s_water_program, s_water_vao, s_water_vbo;
static GLint  s_water_mvp, s_water_size;

static const char* s_water_vert = GLSL_HEADER
    "layout(location = 0) in vec2 a_pos;\n"
    "uniform mat4 u_mvp;\n"             /* centred under the camera */
    "uniform float u_size;\n"
    "out vec2 v_from_eye;\n"
    "void main() {\n"
    "    v_from_eye = a_pos * u_size;\n"
    "    gl_Position = u_mvp * vec4(v_from_eye.x, 0.0, v_from_eye.y, 1.0);\n"
    "}\n";

static const char* s_water_frag = GLSL_HEADER
    "in vec2 v_from_eye;\n"
    "uniform float u_size;\n"
    "out vec4 frag_color;\n"
    "void main() {\n"
    "    float fog = smoothstep(u_size * 0.6, u_size, length(v_from_eye));\n"
    "    vec3 colour = mix(vec3(0.03, 0.28, 0.50), vec3(0.45, 0.60, 0.75), fog);\n"
    "    frag_color = vec4(colour, mix(0.65, 1.0, fog));\n"
    "}\n";

static void water_init(void)
{
    static const float corners[] = { -1,-1,  -1,1,  1,-1,   1,-1,  -1,1,  1,1 };
    GLuint vert = compile(GL_VERTEX_SHADER, s_water_vert);
    GLuint frag = compile(GL_FRAGMENT_SHADER, s_water_frag);
    s_water_program = glCreateProgram();
    glAttachShader(s_water_program, vert);
    glAttachShader(s_water_program, frag);
    glLinkProgram(s_water_program);
    glDeleteShader(vert);
    glDeleteShader(frag);
    s_water_mvp  = glGetUniformLocation(s_water_program, "u_mvp");
    s_water_size = glGetUniformLocation(s_water_program, "u_size");

    glGenVertexArrays(1, &s_water_vao);
    glBindVertexArray(s_water_vao);
    glGenBuffers(1, &s_water_vbo);
    glBindBuffer(GL_ARRAY_BUFFER, s_water_vbo);
    glBufferData(GL_ARRAY_BUFFER, sizeof(corners), corners, GL_STATIC_DRAW);
    glEnableVertexAttribArray(0);
    glVertexAttribPointer(0, 2, GL_FLOAT, GL_FALSE, 2 * sizeof(float), NULL);
    glBindVertexArray(0);
}

/* Drawn after the land, so the sea floor shows through */
/* surface: height of sea level relative to the camera */
static void water_render(Mat4 view_projection, float surface)
{
    Mat4 mvp = mat4_multiply(view_projection, mat4_translate((Vec3){ 0.0f, surface, 0.0f }));
    glUseProgram(s_water_program);
    glUniformMatrix4fv(s_water_mvp, 1, GL_FALSE, &mvp.m[0][0]);
    glUniform1f(s_water_size, (float)(RADIUS * CHUNK_DIM));
    glDisable(GL_CULL_FACE);                 /* visible from underneath too */
    glEnable(GL_BLEND);
    glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
    glDepthMask(GL_FALSE);
    glBindVertexArray(s_water_vao);
    glDrawArrays(GL_TRIANGLES, 0, 6);
    glDepthMask(GL_TRUE);
    glDisable(GL_BLEND);
}

static int nearer(const void* a, const void* b)
{
    const int* p = a; const int* q = b;
    return (p[0]*p[0] + p[1]*p[1]) - (q[0]*q[0] + q[1]*q[1]);
}

void terrain_init(Camera* cam)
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
    s_loc_offset = glGetUniformLocation(s_program, "u_offset");
    s_loc_origin = glGetUniformLocation(s_program, "u_origin");
    glUseProgram(s_program);
    glUniform1i(glGetUniformLocation(s_program, "u_materials"), 0);
    static const char* samplers[MAPS] = { "u_albedo", "u_normal", "u_rough_metal", "u_emission" };
    for (int i = 0; i < MAPS; i++)
        glUniform1i(glGetUniformLocation(s_program, samplers[i]), 1 + i);
    s_loc_size   = glGetUniformLocation(s_program, "u_size");
    s_loc_levels = glGetUniformLocation(s_program, "u_levels");
    s_loc_ring   = glGetUniformLocation(s_program, "u_ring");
    s_loc_warm   = glGetUniformLocation(s_program, "u_warm");
    s_loc_cold   = glGetUniformLocation(s_program, "u_cold");
    s_loc_month  = glGetUniformLocation(s_program, "u_month");
    s_loc_rain   = glGetUniformLocation(s_program, "u_rain");
    load_climate();
    objects_init();
    foliage_init();
    s_keep_files = !load_edits("save/world.terrain");
    s_keep_files |= !objects_load("save/world.objects");
    if (s_keep_files) fprintf(stderr, "terrain: a save file is damaged; it will not be overwritten\n");
    water_init();
    load_textures();
    s_loc_far    = glGetUniformLocation(s_program, "u_far");

    for (int i = 0; i < SPAN * SPAN; i++) {
        s_order[i][0] = i % SPAN - RADIUS;
        s_order[i][1] = i / SPAN - RADIUS;
    }
    qsort(s_order, SPAN * SPAN, sizeof(s_order[0]), nearer);

    /* Next to the .exe, or run from the project root's parent folder */
    char probe[256];
    s_dir = "data/regions";
    snprintf(probe, sizeof(probe), "%s/r.%d.%d.gbhm", s_dir,
             floordiv(SPAWN_X, REGION), floordiv(SPAWN_Z, REGION));
    FILE* f = fopen(probe, "rb");
    if (f) fclose(f);
    else {
        s_dir = "../data/regions";
        fprintf(stderr, "terrain: %s not found, trying %s\n", probe, s_dir);
    }

    cam->position = (DVec3){ SPAWN_X, fmaxf(height_at(SPAWN_X, SPAWN_Z), 0.0f) + 45.0f, SPAWN_Z };
    cam->current_yaw = 0.0f;
    cam->pitch = 0.3f;
}

void terrain_update(Camera* cam, float dt)
{
    if (input_button_down(BUTTON_SELECT)) s_editing = !s_editing;
    /* Hold right mouse to look; the right stick always looks */
    input_set_mouse_look(input_get_button(ACTION_LOOK));
    float mouse_x, mouse_y, stick_x, stick_y, move_x, move_y;
    input_mouse_delta(&mouse_x, &mouse_y);
    input_stick_look(&stick_x, &stick_y);
    input_move(&move_x, &move_y);
    float lift = (float)input_get_button(ACTION_ASCEND) - (float)input_get_button(ACTION_DESCEND);

    cam->current_yaw += mouse_x * 0.004f + stick_x * 2.6f * dt;
    cam->pitch       += mouse_y * 0.004f - stick_y * 2.6f * dt;
    if (cam->pitch >  1.5f) cam->pitch =  1.5f;
    if (cam->pitch < -1.5f) cam->pitch = -1.5f;

    float move = (s_fast || input_get_button(ACTION_SPRINT) ? 300.0f : 40.0f) * dt;
    float sy = sinf(cam->current_yaw), cy = cosf(cam->current_yaw);
    float sp = sinf(cam->pitch),       cp = cosf(cam->pitch);

    cam->position.x += (sy * cp * move_y + cy * move_x) * move;
    cam->position.y += (-sp * move_y + lift) * move;
    cam->position.z += (-cy * cp * move_y + sy * move_x) * move;

    s_camera = cam;
    stream(cam);

    brush_update(cam, dt);
}

float terrain_ground_height(double x, double z)
{
    return height_at((int)floor(x), (int)floor(z));
}

/* False if a chunk's box lies wholly outside one side of the view */
static bool in_view(const Mat4* mvp)
{
    int outside = 63;
    for (int i = 0; i < 8; i++) {
        float x = (i & 1) ? CHUNK_DIM + 1 : -1, y = (i & 2) ? CHUNK_DIM + 1 : -1,
              z = (i & 4) ? CHUNK_DIM + 1 : -1, c[4];
        for (int r = 0; r < 4; r++)
            c[r] = mvp->m[0][r] * x + mvp->m[1][r] * y + mvp->m[2][r] * z + mvp->m[3][r];
        outside &= (c[0] < -c[3])      | (c[0] > c[3]) << 1 | (c[1] < -c[3]) << 2 |
                   (c[1] >  c[3]) << 3 | (c[2] < -c[3]) << 4 | (c[2] >  c[3]) << 5;
    }
    return outside == 0;
}

void terrain_render(const Camera* cam, Mat4 view, Mat4 projection)
{
    glClearColor(SKY, 1.0f);
    glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);

    glEnable(GL_DEPTH_TEST);
    glDepthFunc(GL_LESS);
    glDisable(GL_BLEND);
    glEnable(GL_CULL_FACE);
    glCullFace(GL_BACK);
    glFrontFace(GL_CCW);
    glUseProgram(s_program);
    for (int i = 0; i < MAPS; i++) {
        glActiveTexture(GL_TEXTURE1 + i);
        glBindTexture(GL_TEXTURE_2D, s_maps[i]);
    }
    glUniform1i(s_loc_size, s_texels);
    glUniform1i(s_loc_levels, s_levels);
    glUniform4f(s_loc_ring, (float)wrap(s_aim[0], 4096), (float)s_aim[1], (float)wrap(s_aim[2], 4096),
                s_aimed ? brush_radius() : 0.0f);
    glActiveTexture(GL_TEXTURE0);

    /* The game's projection stops at 100 units; keep its shape, see further */
    float aspect = projection.m[1][1] / projection.m[0][0];
    float fov = 2.0f * atanf(1.0f / projection.m[1][1]);
    Mat4 view_projection = mat4_multiply(mat4_perspective(fov, aspect, 0.5f, 2000.0f), view);

    glUniform1f(s_loc_far, (float)(RADIUS * CHUNK_DIM));

    for (int j = 0; j < SPAN; j++)
    for (int i = 0; i < SPAN; i++) {
        Column* col = &s_columns[j][i];
        if (col->ready && col->month != month_index()) column_climate(col);
        for (int k = 0; col->ready && k < col->count; k++) {
            const TerrainMesh* m = &col->mesh[k];
            if (!m->count) continue;

            int base = (col->cy0 + k) * CHUNK_DIM;
            /* Relative to the camera, subtracted in doubles */
            Vec3 at = { (float)(col->cx * CHUNK_DIM - cam->position.x),
                        (float)(base - cam->position.y),
                        (float)(col->cz * CHUNK_DIM - cam->position.z) };
            Mat4 mvp = mat4_multiply(view_projection, mat4_translate(at));
            if (!in_view(&mvp)) continue;

            glUniformMatrix4fv(s_loc_mvp, 1, GL_FALSE, &mvp.m[0][0]);
            glUniform3f(s_loc_offset, at.x, at.y, at.z);
            glUniform3f(s_loc_origin, (float)wrap(col->cx * CHUNK_DIM, 4096), (float)base,
                        (float)wrap(col->cz * CHUNK_DIM, 4096));
            glUniform4f(s_loc_warm,  col->warm[0], col->warm[1], col->warm[2], col->warm[3]);
            glUniform4f(s_loc_cold,  col->cold[0], col->cold[1], col->cold[2], col->cold[3]);
            glUniform4f(s_loc_month, col->now[0],  col->now[1],  col->now[2],  col->now[3]);
            glUniform4f(s_loc_rain,  col->rain[0], col->rain[1], col->rain[2], col->rain[3]);
            glBindTexture(GL_TEXTURE_2D, m->materials);   /* unit 0 */
            glBindVertexArray(m->vao);
            glDrawElements(GL_TRIANGLES, m->count, GL_UNSIGNED_INT, NULL);
        }
    }

    glBindTexture(GL_TEXTURE_2D, 0);
    float draw_far = (float)(RADIUS * CHUNK_DIM);
    for (int i = 0; i < SPAN * SPAN; i++)
        if ((&s_columns[0][0])[i].ready) foliage_draw(i, cam, view_projection, draw_far);
    glFrontFace(GL_CCW);
    glEnable(GL_CULL_FACE);
    objects_draw(cam, view_projection, draw_far, s_editing ? s_hover : -1);
    if (s_editing && s_ghost_shown) objects_draw_one(cam, view_projection, draw_far, &s_ghost, 2);
    water_render(view_projection, (float)-cam->position.y);
    glBindVertexArray(0);
    glDisable(GL_CULL_FACE);
}

void terrain_free(void)
{
    if (s_dirty) save_world();
    foliage_free();
    objects_free();
    for (int j = 0; j < SPAN; j++)
    for (int i = 0; i < SPAN; i++)
        unload(&s_columns[j][i]);
    for (int i = 0; i < s_edit_count; i++) free(s_edits[i].density);
    for (int i = 0; i < CACHED; i++) free(s_regions[i].heights);
    memset(s_regions, 0, sizeof(s_regions));
    s_edit_count = 0;
    free(s_map);
    if (s_water_program) glDeleteProgram(s_water_program);
    if (s_water_vao) { glDeleteBuffers(1, &s_water_vbo); glDeleteVertexArrays(1, &s_water_vao); }
    s_water_program = s_water_vao = 0;
    s_map = NULL;
    s_map_open = false;
    free(s_climate);
    s_climate = NULL;
    mc_free(&s_scratch);
    glDeleteTextures(MAPS, s_maps);
    if (s_program) glDeleteProgram(s_program);
    s_program = 0;
}