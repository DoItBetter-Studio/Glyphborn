#ifndef FOLIAGE_H
#define FOLIAGE_H

#include "render/camera.h"
#include "maths/mat4.h"

/* Draws baked foliage (data/foliage) as instances. The terrain owns the chunk
 * columns and tells it when to build one; slot identifies it. */
#define FOLIAGE_SLOTS 1024

typedef float (*FoliageHeight)(int x, int z);
typedef int   (*FoliageSolid)(int x, int y, int z);

void foliage_init(void);                    /* after objects_init */
void foliage_free(void);
void foliage_build(int slot, int cx, int cz, FoliageHeight height, FoliageSolid solid);
void foliage_clear(int slot);
void foliage_draw(int slot, const Camera* cam, Mat4 view_projection, float draw_far);

#endif