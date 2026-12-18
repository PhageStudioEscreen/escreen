#include "core/page.h"

/* The same list declares the page symbols, indexes them by ID and orders
 * the home grid. No page arithmetic or register-at-startup constructors. */
#define CATEGORY(id, name) extern const settings_page_def_t name##_page;
#define SUBPAGE CATEGORY
#include "menus/registry.def"
#undef CATEGORY

const settings_page_def_t * const settings_pages[PAGE_COUNT] = {
#define CATEGORY(id, name) [PAGE_##id] = &name##_page,
#include "menus/registry.def"
#undef CATEGORY
#undef SUBPAGE
};

const settings_page_t settings_home[HOME_COUNT] = {
#define CATEGORY(id, name) PAGE_##id,
#define SUBPAGE(id, name)
#include "menus/registry.def"
#undef CATEGORY
#undef SUBPAGE
};
