#include "scripting/glyphborn_host_declare.h"
#include "scripting/glyphborn_host_table.h"

#include <string.h>

void glyphborn_declare_host_fns(Checker *checker, CompilerHostTable *host_table)
{
	if (!checker || !host_table) return;

	for (int i = 0; i < GLYPHBORN_HOST_COUNT; i++) {
		const GlyphbornHostEntry *e = &GLYPHBORN_HOST_TABLE[i];
		int host_index = GLYPHBORN_HOST_INDEX_BASE + i;

		Type params[4];
		memset(params, 0, sizeof(params));
		for (int p = 0; p < e->param_count && p < 4; p++) {
			params[p].kind = (TypeKind)e->param_kinds[p];
			params[p].element_type = NULL;
		}

		Type ret;
		memset(&ret, 0, sizeof(ret));
		ret.kind = e->return_kind;

		checker_declare_host(checker, e->name, ret, e->param_count > 0 ? params : NULL, e->param_count);

		bool has_any = false;
		for (int p = 0; p < e->param_count && p < 4; p++) {
			if (e->param_kinds[p] == TYPE_ANY) {
				has_any = true;
				break;
			}
		}
		if (has_any)
			compiler_host_table_add_any(host_table, e->name, host_index, e->param_count, e->param_kinds);
		else
			compiler_host_table_add(host_table, e->name, host_index, e->param_count, e->param_kinds);
	}
}