#include "menus/bluetooth/bluetooth.h"

#include <string.h>

bool bt_save_name(settings_bt_t * b, const char * name)
{
    if(b->page != BT_EDIT_NAME || !name || !name[strspn(name, " ")] || strlen(name) > BT_NAME_MAX) return false;
    if(!b->backend->rename(&b->state, name)) return false;
    if(b->state.pending == BT_SET_NAME)
        strcpy(b->name_draft, name);
    else
        b->page = BT_LOCAL;
    return true;
}
