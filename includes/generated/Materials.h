// Auto-generated. DO NOT EDIT.

#ifndef MATERIALS_H
#define MATERIALS_H

#include "generated/Blob.h"
#include "platform/platform.h"
#include <stdint.h>
#include <stddef.h>

#define MATERIALS_BODY_OFFSET  UINT64_C(0x0000000001686000)
#define MATERIALS_BODY_SIZE    UINT64_C(0x000000000001000F)
#define MATERIALS_EYE_OFFSET  UINT64_C(0x0000000001697000)
#define MATERIALS_EYE_SIZE    UINT64_C(0x000000000000100F)

extern Blob g_Materials[];
extern const size_t g_Materials_Count;
void Materials_init(void);

#endif // MATERIALS_H
