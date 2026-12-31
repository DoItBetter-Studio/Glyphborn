/*
 * glyphborn_host_table.h — Shared name/signature table for Glyphborn host fns
 *
 * Included by both:
 *   - glyphborn_host_register.c  (VM / engine)
 *   - glyphborn_host_declare.c   (compiler / xenoc)
 *
 * Registration order on the VM must be:
 *   0              print          (xeno_runtime / xenovm)
 *   1 .. N         stdlib math    (stdlib_register_host_fns)
 *   N+1            __array_grow
 *   N+2            assert
 *   N+3 ..         Glyphborn hosts (this table, in order)
 *
 * Compiler declare must assign the same indices or OP_CALL_HOST is wrong.
 */
#ifndef GLYPHBORN_HOST_TABLE_H
#define GLYPHBORN_HOST_TABLE_H

#include "ast.h"
#include "../../externals/xenoscript/source/stdlib/stdlib_math_table.h"

/* print(0) + math[0..COUNT-1] + __array_grow + assert */
#define GLYPHBORN_HOST_INDEX_BASE \
    (1 + STDLIB_MATH_COUNT + 2)

typedef struct {
	const char *name;
	int         return_kind;
	int         param_count;
	int         param_kinds[4];
} GlyphbornHostEntry;

/*
 * Host surface (raw). Game-facing Xeno API should wrap these in stdlib-style
 * .xeno modules so mods don't call __host_* directly.
 *
 * __host_item_register(namespace: string, name: string, item: any): string
 *   Builds a flat C Item from the script object fields, queues/registers it,
 *   returns the full id (caller may ignore).
 *
 * __host_items_finalize(): void
 *   deferred_manager_finalize_all + items_registry_build_dense_table
 *   (or only the items dense rebuild if finalize is global elsewhere)
 */
static const GlyphbornHostEntry GLYPHBORN_HOST_TABLE[] = {
	{ "__host_deferred_create", TYPE_VOID, 2, { TYPE_INT, TYPE_STRING, 0, 0 } },
	{ "__host_deferred_register", TYPE_STRING, 4, { TYPE_INT, TYPE_STRING, TYPE_STRING, TYPE_ANY } }, 
};

#define GLYPHBORN_HOST_COUNT \
	(int)(sizeof(GLYPHBORN_HOST_TABLE) / sizeof(GLYPHBORN_HOST_TABLE[0]))

#endif /* GLYPHBORN_HOST_TABLE_H */