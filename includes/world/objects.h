#ifndef OBJECTS_H
#define OBJECTS_H

#include <stdbool.h>
#include "render/camera.h"
#include "maths/mat4.h"

/* Static objects placed in the world. Types are listed, one name per line, in
 * data/objects/objects.txt; each needs <name>.gbmsh and <name>.gbmat. */
typedef struct {
    DVec3 position;
    float yaw, scale;
    int   type;
} WorldObject;

void         objects_init(void);             /* needs a GL context */
void         objects_free(void);
int          objects_type_count(void);       /* types that have a mesh */
const char*  objects_type_name(int type);

int          objects_add(WorldObject object);        /* index, or -1 */
void         objects_remove(int index);
WorldObject* objects_get(int index);
int          objects_count(void);
/* Nearest object hit by a ray, or -1. distance receives how far. */
int          objects_pick(DVec3 from, const float dir[3], float reach, float* distance);

/* tint: 0 normal, 1 highlighted, 2 preview */
void objects_draw(const Camera* cam, Mat4 view_projection, float draw_far, int highlight);
void objects_draw_one(const Camera* cam, Mat4 view_projection, float draw_far,
                      const WorldObject* object, int tint);

/* The GPU mesh of a type, for instancing. radius is its horizontal reach. */
bool objects_type_mesh(int type, unsigned* vbo, unsigned* ebo, int* count,
                       unsigned textures[4], float* height, float* radius);
/* The <name>_lod1 mesh, if there is one */
bool objects_type_lod1(int type, unsigned* vbo, unsigned* ebo, int* count);
/* Binds a set of four maps to texture units 0..3, leaving unit 0 active */
void objects_bind_maps(const unsigned textures[4]);
/* A 1 x 1 stand-in for a missing map: 1 normal, 2 rough/metal, 3 emission */
unsigned objects_default_map(int map);

/* Average colours (0xAABBGGRR) of the atlas halves: bark left, leaves right.
 * leaf is 0 if the model has no material. */
void objects_type_colours(int type, unsigned* bark, unsigned* leaf);

bool objects_save(const char* path);
bool objects_load(const char* path);    /* false only if the file is damaged */

#endif