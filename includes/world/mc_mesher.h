#ifndef MC_MESHER_H
#define MC_MESHER_H

#include <stdbool.h>
#include <stdint.h>

#define CHUNK_DIM     32
#define CHUNK_SAMPLES (CHUNK_DIM * CHUNK_DIM * CHUNK_DIM)   /* 32 KB */
#define MC_SOLID      128   /* density >= MC_SOLID is ground */

static inline int chunk_index(int x, int y, int z)
{
    return x + CHUNK_DIM * (z + CHUNK_DIM * y);
}

/* Returns density at chunk-local coords. Must handle -1..CHUNK_DIM+1,
 * reading from neighbouring chunks when outside 0..CHUNK_DIM-1. */
typedef uint8_t (*DensityFn)(void* user, int x, int y, int z);

typedef struct { float x, y, z, nx, ny, nz; } MCVertex;

typedef struct {
    MCVertex* vertices;
    uint32_t* indices;
    uint32_t  vertex_count, index_count;
    uint32_t  vertex_cap, index_cap;
} MCMesh;

/* mesh must be zeroed before first use; buffers are reused on later calls.
 * Triangles wind counter-clockwise seen from the air side.
 * Returns false if out of memory. */
bool mc_build(MCMesh* mesh, DensityFn sample, void* user);
void mc_free(MCMesh* mesh);

#endif