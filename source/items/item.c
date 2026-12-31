#include "items/item.h"

#include <stdlib.h>
#include <string.h>

static char *damascus_strdup(const char *s)
{
	if (!s)
		return NULL;
	size_t n = strlen(s) + 1;
	char *p = malloc(n);
	if (p)
		memcpy(p, s, n);
	return p;
}

static ItemScriptUseFn s_script_use = NULL;
static ItemScriptReleaseFn s_script_release = NULL;

void item_set_script_bridge(ItemScriptUseFn use_fn, ItemScriptReleaseFn release_fn)
{
	s_script_use = use_fn;
	s_script_release = release_fn;
}

void item_destroy(Item *item)
{
	if (!item)
		return;

	if (s_script_release)
	{
		if (item->script_on_use)
			s_script_release(item->script_on_use);
		if (item->script_on_equip)
			s_script_release(item->script_on_equip);
		if (item->script_obj)
			s_script_release(item->script_obj);
	}

	free(item->id);
	free(item->display_name);
	free(item);
}

void item_use(Item *item, void *user)
{
	if (!item)
		return;

	if (item->script_on_use && s_script_use)
	{
		s_script_use(item->script_on_use, user, item);
		return;
	}

	/* Native / data-only items: kind-specific defaults can go here later */
	(void)user;
}

bool item_can_stack_with(const Item *a, const Item *b)
{
	if (!a || !b || a->kind != b->kind)
		return false;
	if (a->max_stack <= 1)
		return false;
	if (!a->id || !b->id)
		return false;
	return strcmp(a->id, b->id) == 0;
}

Item *item_create(const char *full_id, const char *display_name, ItemKind kind,
                  int max_stack, float weight)
{
	if (!full_id)
		return NULL;

	Item *item = calloc(1, sizeof(*item));
	if (!item)
		return NULL;

	item->kind = kind;
	item->id = damascus_strdup(full_id);
	item->display_name = damascus_strdup(display_name ? display_name : full_id);
	item->max_stack = max_stack > 0 ? max_stack : 1;
	item->weight = weight;
	item->dense_id = 0;

	if (!item->id || !item->display_name)
	{
		item_destroy(item);
		return NULL;
	}
	return item;
}

void item_registry_free(void *entry)
{
	item_destroy((Item *)entry);
}