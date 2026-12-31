#ifndef MATERIAL_H
#define MATERIAL_H

#include <stdint.h>

#define GBMAT_MAGIC 0x544D4247  // "GBMT"
#define GBMAT_VERSION 2

#define GBMAT_ALBEDO             0
#define GBMAT_NORMAL             1
#define GBMAT_ROUGHNESS_METALLIC 2
#define GBMAT_EMISSION           3

#define GBMAT_MAP_COUNT          4

typedef struct {
    uint32_t width;
    uint32_t height;
    uint32_t* pixels; // RGBA8
    uint32_t gpu_handle;
} GbTexture;

typedef struct {
	uint8_t mask;
	GbTexture textures[4];
} GbMaterial;

GbMaterial* gb_material_load(const uint8_t* data);
void gb_material_free(GbMaterial* material);

#endif // !MATERIAL_H