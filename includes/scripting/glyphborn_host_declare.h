#ifndef GLYPHBORN_HOST_DECLARE_H
#define GLYPHBORN_HOST_DECLARE_H

#include "checker.h"
#include "compiler.h"

/* Declare Glyphborn host functions to checker + compiler host table.
 * Call AFTER stdlib_declare_host_fns, BEFORE parsing mod source.
 * Indices must match glyphborn_register_host_fns order. */
void glyphborn_declare_host_fns(Checker *checker, CompilerHostTable *host_table);

#endif