#include "world/mc_mesher.h"
#include <math.h>
#include <stdlib.h>
#include <string.h>

#define EDGE_DIM (CHUNK_DIM + 1)

static const int CORNER[8][3] = {
    {0,0,0},{1,0,0},{1,1,0},{0,1,0},{0,0,1},{1,0,1},{1,1,1},{0,1,1}
};
/* Each edge as {lower corner, upper corner, axis} */
static const int EDGE[12][3] = {
    {0,1,0},{1,2,1},{3,2,0},{0,3,1},{4,5,0},{5,6,1},
    {7,6,0},{4,7,1},{0,4,2},{1,5,2},{2,6,2},{3,7,2}
};

/* Triangle table, derived at first use. Edge lists end with -1. */
static int8_t tris[256][16];
static bool   tris_ready;

/* Corners of each cube face, counter-clockwise seen from outside. */
static const int FACE[6][4] = {
    {0,3,2,1},{4,5,6,7},{0,1,5,4},{3,7,6,2},{0,4,7,3},{1,2,6,5}
};

static int edge_between(int a, int b)
{
    for (int e = 0; e < 12; e++)
        if ((EDGE[e][0] == a && EDGE[e][1] == b) ||
            (EDGE[e][0] == b && EDGE[e][1] == a)) return e;
    return -1;
}

static bool share_face(int a, int b)
{
    for (int f = 0; f < 6; f++) {
        int hits = 0;
        for (int i = 0; i < 4; i++) {
            int e = edge_between(FACE[f][i], FACE[f][(i+1) % 4]);
            hits += (e == a) + (e == b);
        }
        if (hits == 2) return true;
    }
    return false;
}

/* On every face, cut off each run of solid corners with a line. The lines
 * join into closed loops, and each loop is split into a triangle fan.
 * Neighbouring cubes see the same face, so they always agree. */
static void build_tables(void)
{
    for (int mask = 0; mask < 256; mask++)
    {
        int next[12];
        for (int e = 0; e < 12; e++) next[e] = -1;

        for (int f = 0; f < 6; f++)
        for (int i = 0; i < 4; i++)
        {
            int a = FACE[f][i], b = FACE[f][(i+1) % 4];
            /* Mask bits mark air. Start where the walk enters solid. */
            if (!((mask >> a) & 1) || ((mask >> b) & 1)) continue;

            int j = (i + 1) % 4;
            while ((mask >> FACE[f][(j+1) % 4] & 1) == 0) j = (j + 1) % 4;
            next[edge_between(FACE[f][j], FACE[f][(j+1) % 4])] = edge_between(a, b);
        }

        int count = 0;
        bool used[12] = { false };
        for (int start = 0; start < 12; start++)
        {
            if (next[start] < 0 || used[start]) continue;

            int loop[12], n = 0;
            for (int e = start; !used[e]; e = next[e]) { used[e] = true; loop[n++] = e; }

            /* Pick a fan centre whose diagonals don't lie flat on a face. */
            int root = 0;
            for (int r = 0; r < n; r++) {
                bool good = true;
                for (int k = 2; k < n - 1; k++)
                    if (share_face(loop[r], loop[(r+k) % n])) good = false;
                if (good) { root = r; break; }
            }

            for (int k = 1; k < n - 1; k++) {
                tris[mask][count++] = (int8_t)loop[root];
                tris[mask][count++] = (int8_t)loop[(root+k+1) % n];
                tris[mask][count++] = (int8_t)loop[(root+k) % n];
            }
        }
        tris[mask][count] = -1;
    }
    tris_ready = true;
}

static bool grow(void** buf, uint32_t* cap, uint32_t need, size_t size)
{
    if (need <= *cap) return true;
    uint32_t next = *cap ? *cap * 2 : 4096;
    void* p = realloc(*buf, next * size);
    if (!p) return false;
    *buf = p;
    *cap = next;
    return true;
}

/* Points from solid towards air. */
static void gradient(DensityFn s, void* u, const int p[3], float g[3])
{
    g[0] = (float)s(u, p[0]-1, p[1], p[2]) - (float)s(u, p[0]+1, p[1], p[2]);
    g[1] = (float)s(u, p[0], p[1]-1, p[2]) - (float)s(u, p[0], p[1]+1, p[2]);
    g[2] = (float)s(u, p[0], p[1], p[2]-1) - (float)s(u, p[0], p[1], p[2]+1);
}

static bool add_vertex(MCMesh* m, DensityFn s, void* u,
                       const int a[3], int axis, float da, float db)
{
    if (!grow((void**)&m->vertices, &m->vertex_cap,
              m->vertex_count + 1, sizeof(MCVertex))) return false;

    int b[3] = { a[0], a[1], a[2] };
    b[axis]++;

    /* Halfway between 127 and 128, so a vertex never lands on a sample. */
    float t = (127.5f - da) / (db - da);

    float ga[3], gb[3], n[3], p[3];
    gradient(s, u, a, ga);
    gradient(s, u, b, gb);
    for (int i = 0; i < 3; i++) {
        n[i] = ga[i] + (gb[i] - ga[i]) * t;
        p[i] = (float)a[i];
    }
    p[axis] += t;

    float len = sqrtf(n[0]*n[0] + n[1]*n[1] + n[2]*n[2]);
    if (len > 0.0f) { n[0] /= len; n[1] /= len; n[2] /= len; }
    else            { n[1] = 1.0f; }

    m->vertices[m->vertex_count++] =
        (MCVertex){ p[0], p[1], p[2], n[0], n[1], n[2] };
    return true;
}

bool mc_build(MCMesh* m, DensityFn sample, void* user)
{
    if (!tris_ready) build_tables();
    m->vertex_count = m->index_count = 0;

    /* One slot per grid edge, so neighbouring cubes share vertices.
     * Stores vertex index + 1; 0 means not created yet. */
    uint32_t* cache = calloc((size_t)EDGE_DIM * EDGE_DIM * EDGE_DIM * 3,
                             sizeof(uint32_t));
    if (!cache) return false;

    bool ok = true;
    for (int y = 0; ok && y < CHUNK_DIM; y++)
    for (int z = 0; ok && z < CHUNK_DIM; z++)
    for (int x = 0; ok && x < CHUNK_DIM; x++)
    {
        uint8_t d[8];
        int mask = 0;
        for (int c = 0; c < 8; c++) {
            d[c] = sample(user, x + CORNER[c][0], y + CORNER[c][1], z + CORNER[c][2]);
            if (d[c] < MC_SOLID) mask |= 1 << c;
        }
        if (mask == 0 || mask == 255) continue;

        for (int i = 0; ok && i < 16 && tris[mask][i] >= 0; i++)
        {
            const int* e = EDGE[tris[mask][i]];
            int a[3] = { x + CORNER[e[0]][0], y + CORNER[e[0]][1], z + CORNER[e[0]][2] };
            uint32_t* slot = &cache[((a[1] * EDGE_DIM + a[2]) * EDGE_DIM + a[0]) * 3 + e[2]];

            if (!*slot) {
                ok = add_vertex(m, sample, user, a, e[2], d[e[0]], d[e[1]]);
                if (!ok) break;
                *slot = m->vertex_count;
            }
            ok = grow((void**)&m->indices, &m->index_cap,
                      m->index_count + 1, sizeof(uint32_t));
            if (ok) m->indices[m->index_count++] = *slot - 1;
        }
    }

    free(cache);
    return ok;
}

void mc_free(MCMesh* m)
{
    free(m->vertices);
    free(m->indices);
    memset(m, 0, sizeof(*m));
}