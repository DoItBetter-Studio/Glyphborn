
#ifndef GLYPHBORN_HOST_REGISTER_H
#define GLYPHBORN_HOST_REGISTER_H

#include "vm.h"

/* Register Glyphborn host functions on the VM.
 * Call AFTER print and stdlib_register_host_fns, BEFORE running mods. */
void glyphborn_register_host_fns(XenoVM *vm);

#endif