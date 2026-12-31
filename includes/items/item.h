#ifndef ITEM_H
#define ITEM_H

#include <stdint.h>
#include <stdbool.h>

/*
 * Flat runtime item. Type hierarchy (Weapon, Dagger, …) lives in XenoScript.
 * At finalize the host copies resolved stats out of the script object into
 * this struct and retains any behaviour callbacks. Hot path only ever sees
 * Item * / ItemId – no C class tree, no strings.
 */

typedef enum
{
	ITEM_KIND_GENERIC = 0,
	ITEM_KIND_WEAPON,
	ITEM_KIND_CONSUMABLE,
	ITEM_KIND_TOOL,
	ITEM_KIND_ARMOR,
} ItemKind;

typedef struct
{
	ItemKind kind;

	char *id;           /* full id "item.namespace.name", owned */
	char *display_name; /* owned; locale keys later ok */
	int   max_stack;
	float   weight;

	/* Dense index assigned by items_registry_build_dense_table(). 0 = invalid */
	uint32_t dense_id;

	/* Optional resolved stats (0 / unused when not applicable) */
	int   damage;
	float attack_speed;

	/* Optional texture / mesh handles (0 = none). Filled when asset bridge exists. */
	uint32_t icon_id;
	uint32_t mesh_id;

	/*
	 * Opaque retained Xeno function values (onUse, etc.).
	 * Only the scripting bridge interprets these; everyone else treats them
	 * as non-NULL = "has script behaviour".
	 */
	void *script_on_use;
	void *script_on_equip;
	void *script_obj; /* optional retained script instance */
} Item;

/* ------------------------------------------------------------------ */
/*  Script bridge – installed by xeno_runtime, optional                */
/* ------------------------------------------------------------------ */

/* Called when item_use sees a non-NULL script_on_use. */
typedef void (*ItemScriptUseFn)(void *script_fn, void *user, Item *item);

/* Called to release a retained script value on item destroy. */
typedef void (*ItemScriptReleaseFn)(void *script_value);

void item_set_script_bridge(ItemScriptUseFn use_fn, ItemScriptReleaseFn release_fn);

/* ------------------------------------------------------------------ */
/*  API                                                               */
/* ------------------------------------------------------------------ */

void item_destroy(Item *item);
void item_use(Item *item, void *user);
bool item_can_stack_with(const Item *a, const Item *b);

/*
 * Build a runtime item from already-resolved fields.
 * full_id is copied. Registry takes ownership after registry_register.
 */
Item *item_create(const char *full_id, const char *display_name, ItemKind kind,
                  int max_stack, float weight);

/* Pass to registry_create as the free function. */
void item_registry_free(void *entry);

#endif /* ITEM_H */