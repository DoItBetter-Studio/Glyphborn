#include "items/items_registry.h"

#include <stdlib.h>
#include <stdint.h>

Registry *g_items = NULL;

static uint32_t s_count = 0;

bool items_registry_init(void)
{
	if (g_items)
		return true;

	g_items = registry_create("item", item_registry_free);
	return g_items != NULL;
}

void items_registry_shutdown(void)
{
	s_count = 0;

	registry_destroy(g_items);
	g_items = NULL;
}

bool items_registry_build_dense_table(void)
{
	if (!g_items)
		return false;

	for (uint32_t i = 0; i < registry_count(g_items); i++) {
		((Item*)registry_at(g_items, i))->dense_id = i + 1;
	}
	return true;
}

Item *item_from_id(ItemId id)
{
	return id == ITEM_ID_INVALID ? NULL : registry_at(g_items, id - 1);
}

ItemId item_id_from_string(const char *full_id)
{
	uint32_t i = registry_index_of(g_items, full_id);
	return i == UINT32_MAX ? ITEM_ID_INVALID : i + 1;
}

uint32_t items_registry_count(void)
{
	return registry_count(g_items);
}