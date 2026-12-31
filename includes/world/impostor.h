#ifndef IMPOSTOR_H
#define IMPOSTOR_H

#include <stdbool.h>

/* Pictures of a model from the front (left half) and side (right half),
 * used to draw it far away. */
void impostor_init(void);
void impostor_free(void);

/* vao holds the mesh (position, normal, uv); maps are its PBRLite textures.
 * background (0xAABBGGRR) fills the empty space so edges don't darken.
 * albedo gets coverage in alpha; normal gets model space directions. */
bool impostor_capture(unsigned vao, int indices, const unsigned maps[4],
                      float height, float radius, unsigned background,
                      unsigned* albedo, unsigned* normal);

#endif