#include "models/material.h"
#include <stdlib.h>
#include <string.h>
#include <stdio.h>

GbMaterial* gb_material_load(const uint8_t* data)
{
    const uint8_t* ptr = data;

    uint32_t magic = *(uint32_t*)ptr; ptr += sizeof(uint32_t);
    uint16_t version = *(uint16_t*)ptr; ptr += sizeof(uint16_t);

    if (magic != GBMAT_MAGIC || version != GBMAT_VERSION) {
        fprintf(stderr, "Invalid material magic or version: 0x%08X v%d\n", magic, version);
        return NULL;
    }

    GbMaterial* material = calloc(1, sizeof(GbMaterial));
    if (!material) return NULL;

    material->mask = *ptr++;

    if (!(material->mask & (1u << GBMAT_ALBEDO)) || (material->mask & 0xF0)) {
        free(material);
        return NULL;
    }

    for (int i = 0; i < GBMAT_MAP_COUNT; i++) {
        if (!(material->mask & (1u << i)))
            continue;

        GbTexture* texture = &material->textures[i];

        texture->width = *(uint32_t*)ptr; ptr += sizeof(uint32_t);
        texture->height = *(uint32_t*)ptr; ptr += sizeof(uint32_t);

        if (!texture->width || !texture->height) {
            gb_material_free(material);
            return NULL;
        }

        size_t pixel_count = (size_t)texture->width * texture->height;
        if (pixel_count > SIZE_MAX / sizeof(uint32_t)) {
            gb_material_free(material);
            return NULL;
        }

        size_t pixel_bytes = pixel_count * sizeof(uint32_t);

        texture->pixels = malloc(pixel_bytes);
        if (!texture->pixels) {
            gb_material_free(material);
            return NULL;
        }

        memcpy(texture->pixels, ptr, pixel_bytes);
        ptr += pixel_bytes;
    }

    return material;
}

void gb_material_free(GbMaterial* material)
{
    if (!material) return;

    for (int i = 0; i < GBMAT_MAP_COUNT; i++)
        free(material->textures[i].pixels);

    free(material);
}