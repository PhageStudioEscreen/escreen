#pragma once
#include <gio/gio.h>
#include "pgs_preferences.h"
#include "pgs_display.h"

#define SETTINGS_BUS "com.pgs.Settings1"
#define SETTINGS_OBJECT "/com/pgs/Settings1"
#define SETTINGS_ERROR SETTINGS_BUS ".Error."
#define SETTINGS_REPLY "(suusssa{sv}a{sv}asb)"

GDBusConnection * settings_connect(GCancellable * cancel);
GVariant * pref_dictionary(const preferences_t * p, unsigned mask);
bool pref_unpack(GVariant * dict, preferences_t * p, unsigned * mask);

GVariant * display_pack(const pgs_display_t * d);
bool display_unpack(GVariant * caps, pgs_display_t * out);
