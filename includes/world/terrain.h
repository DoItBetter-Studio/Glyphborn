#ifndef TERRAIN_H
#define TERRAIN_H

#include "render/camera.h"
#include "maths/mat4.h"

/* Marching cubes terrain: streaming, editor and rendering. Needs a current GL context. */
void terrain_init(Camera* cam);
void terrain_update(Camera* cam, float delta_time);
void terrain_render(const Camera* cam, Mat4 view, Mat4 projection);
/* Height of the imported ground at a world position */
float terrain_ground_height(double x, double z);
void terrain_ui(void);   /* editor panel, between ui_begin/end_frame */
void terrain_free(void);

#endif