#include "scripting/glyphborn_host_register.h"
#include "scripting/glyphborn_host_table.h"
#include "items/item.h"
#include "items/items_registry.h"
#include "core/registry.h"
#include "core/registry_id.h"
#include "vm.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

enum {
	REGISTRY_ITEM		= 0,
	REIGSTRY_MATERIAL,
	REGISTRY_SKILL,
};

/* ------------------------------------------------------------------ */
/*  Field helpers – walk ClassDef by name                              */
/* ------------------------------------------------------------------ */

static char *damascus_strdup(const char *s)
{
    if (!s) return NULL;
    size_t n = strlen(s) + 1;
    char *p = malloc(n);
    if (p) memcpy(p, s, n);
    return p;
}

static int field_slot(const ClassDef *cd, const char *name)
{
	if (!cd || !name)
		return -1;
	for (int i = 0; i < cd->field_count; i++) {
		if (cd->fields[i].is_static)
			continue;
		if (strcmp(cd->fields[i].name, name) == 0)
			return cd->fields[i].instance_slot;
	}
	return -1;
}

static XenoObject *obj_obj_field(XenoObject *obj, const char *name)
{
	int slot = field_slot(obj->class_def, name);
	if (slot < 0) return NULL;
	return val_as_obj(obj->fields[slot]);
}

static const char *obj_str_field(XenoObject *obj, const char *name)
{
	int slot = field_slot(obj->class_def, name);
	if (slot < 0)
		return NULL;
	Value v = obj->fields[slot];
	if (v.is_null || !v.s)
		return NULL;
	return v.s;
}

static int64_t obj_int_field(XenoObject *obj, const char *name, int64_t fallback)
{
	int slot = field_slot(obj->class_def, name);
	if (slot < 0)
		return fallback;
	Value v = obj->fields[slot];
	if (v.is_null)
		return fallback;
	return (int64_t)v.i;
}

static double obj_float_field(XenoObject *obj, const char *name, double fallback)
{
	int slot = field_slot(obj->class_def, name);
	if (slot < 0)
		return fallback;
	Value v = obj->fields[slot];
	if (v.is_null)
		return fallback;
	return v.f;
}

static ItemKind kind_from_class(const ClassDef *cd)
{
	if (!cd)
		return ITEM_KIND_GENERIC;
	/* Walk name / parent chain lightly via class name */
	const char *n = cd->name;
	if (strstr(n, "Weapon") || strstr(n, "Dagger") || strstr(n, "Sword"))
		return ITEM_KIND_WEAPON;
	if (strstr(n, "Consumable") || strstr(n, "Food") || strstr(n, "Potion"))
		return ITEM_KIND_CONSUMABLE;
	if (strstr(n, "Armor")) return ITEM_KIND_ARMOR;
	if (strstr(n, "Tool"))	return ITEM_KIND_TOOL;
	return ITEM_KIND_GENERIC;
}

/* Item script object → C Item (nested _props) */
static Item *item_from_script_object(XenoObject *obj, const char *modid, const char *name)
{
	if (!obj || !obj->class_def || !modid || !name) return NULL;

	XenoObject *props = obj_obj_field(obj, "_props");
	const char *display = props ? obj_str_field(props, "_name") : NULL;
	if (!display) display = name;

	int max_stack = props ? (int)obj_int_field(props, "_max_stack", 1) : 1;
	if (max_stack < 1) max_stack = 1;

	double weight = props ? obj_float_field(props, "_weight", 0.0) : 0.0;
	if (weight < 0.0) weight = 0.0;

	char *full_id = registry_id_make_full("item", modid, name);
	if (!full_id) return NULL;

	Item *item = item_create(full_id, display, kind_from_class(obj->class_def), max_stack, (float)weight);

	free(full_id);
	if (!item) return NULL;

	item->script_obj = obj;
	return item;
}

/* ---------- deferred slot cache ---------- */

typedef struct {
	int					kind;
	char			   *modid;
	DeferredRegister   *deferred_register;
} DeferredSlot;

static DeferredSlot	*s_slots;
static int			 s_slot_count;
static int			 s_slot_cap;

static Registry *registry_for_kind(int kind)
{
	switch (kind) {
		case REGISTRY_ITEM: return g_items;
		default:			return NULL;
	}
}

static DeferredRegister *deferred_get_or_create(int kind, const char *modid)
{
	Registry *target = registry_for_kind(kind);
	if (!target || !modid || !modid[0]) return NULL;

	for (int i = 0; i < s_slot_count; i++) {
		if (s_slots[i].kind == kind && strcmp(s_slots[i].modid, modid) == 0)
			return s_slots[i].deferred_register;
	}

	DeferredRegister *dr = deferred_register_create(target, modid);
	if (!dr) return NULL;

	if (s_slot_count == s_slot_cap) {
		int nc = s_slot_cap ? s_slot_cap * 2 : 8;
		DeferredSlot *n = realloc(s_slots, (size_t)nc * sizeof(*n));
		if (!n) return dr;
		s_slots = n;
		s_slot_cap = nc;
	}
	s_slots[s_slot_count].kind = kind;
	s_slots[s_slot_count].modid = damascus_strdup(modid);
	s_slots[s_slot_count].deferred_register = dr;
	s_slot_count++;
	return dr;
}

static void *deferred_identity_factory(void *user_data)
{
	return user_data;
}

/* ------------------------------------------------------------------ */
/*  Host implementations                                               */
/* ------------------------------------------------------------------ */

static XenoResult host_deferred_create(XenoVM *vm, int argc, Value *argv, Value *out)
{
	(void)out;
	if (argc != 2) {
		xeno_vm_error(vm, "__host_deferred_create expects (int, string)");
		return XENO_RUNTIME_ERROR;
	}
	int kind = (int)argv[0].i;
	const char *modid = val_as_str(argv[1]);
	if (!modid || !deferred_get_or_create(kind, modid)) {
		xeno_vm_error(vm, "__host_deferred_create failed");
		return XENO_RUNTIME_ERROR;
	}
	return XENO_OK;
}

static XenoResult host_deferred_register(XenoVM *vm, int argc, Value *argv, Value *out)
{
	if (argc != 4) {
		xeno_vm_error(vm, "__host_deferred_register expects (int, string, string, object)");
		return XENO_RUNTIME_ERROR;
	}

	int kind = (int)argv[0].i;
	const char *modid = val_as_str(argv[1]);
	const char *name  = val_as_str(argv[2]);
	XenoObject *obj   = val_as_obj(argv[3]);

	if (!modid || !name || !obj) {
		xeno_vm_error(vm, "__host_deferred_register: bad args");
		return XENO_RUNTIME_ERROR;
	}

	DeferredRegister *dr = deferred_get_or_create(kind, modid);
	if (!dr) {
		xeno_vm_error(vm, "__host_deferred_register: no deferred register");
		return XENO_RUNTIME_ERROR;
	}

	void *entry = NULL;
	switch (kind) {
	case REGISTRY_ITEM:
		entry = item_from_script_object(obj, modid, name);
		break;
	default:
		xeno_vm_error(vm, "__host_deferred_register: unsupported kind");
		return XENO_RUNTIME_ERROR;
	}
	if (!entry) {
		xeno_vm_error(vm, "__host_deferred_register: build failed");
		return XENO_RUNTIME_ERROR;
	}

	char *full = deferred_register(dr, name, deferred_identity_factory, entry);
	if (!full) {
		if (kind == REGISTRY_ITEM)
			item_destroy((Item *)entry);
		xeno_vm_error(vm, "__host_deferred_register: duplicate or OOM");
		return XENO_RUNTIME_ERROR;
	}

	/* full id string for script; xeno_str should take ownership or copy */
	*out = xeno_str(full); /* if xeno_str copies, free(full) after */
	return XENO_OK;
}

static XenoHostFn const GLYPHBORN_HOST_FNS[] = {
	host_deferred_create,
	host_deferred_register,
};

void glyphborn_register_host_fns(XenoVM *vm)
{
	if (!vm)
		return;

	if (GLYPHBORN_HOST_COUNT != (int)(sizeof(GLYPHBORN_HOST_FNS) / sizeof(GLYPHBORN_HOST_FNS[0]))) {
		fprintf(stderr, "[Glyphborn] host table/fn count mismatch\n");
		return;
	}

	for (int i = 0; i < GLYPHBORN_HOST_COUNT; i++) {
		const GlyphbornHostEntry *e = &GLYPHBORN_HOST_TABLE[i];
		int kinds[4];
		memcpy(kinds, e->param_kinds, sizeof(kinds));
		int idx = xeno_register_fn_typed(vm, e->name, GLYPHBORN_HOST_FNS[i],
		                                 e->return_kind, e->param_count,
		                                 e->param_count > 0 ? kinds : NULL);
		if (idx < 0) {
			fprintf(stderr, "[Glyphborn] failed to register host '%s'\n", e->name);
			continue;
		}
		/* Optional: assert idx == GLYPHBORN_HOST_INDEX_BASE + i when print+stdlib already registered */
		if (idx != GLYPHBORN_HOST_INDEX_BASE + i) {
			fprintf(stderr,
			        "[Glyphborn] warning: host '%s' got index %d, table expected %d "
			        "(print/stdlib registration order changed?)\n",
			        e->name, idx, GLYPHBORN_HOST_INDEX_BASE + i);
		}
	}
}