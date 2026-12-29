#pragma once
#include <gio/gio.h>
#include "pgs_preferences.h"

#define SETTINGS_BUS "com.pgs.Settings1"
#define SETTINGS_OBJECT "/com/pgs/Settings1"
#define SETTINGS_ERROR SETTINGS_BUS ".Error."
#define SETTINGS_REPLY "(suusssa{sv}a{sv}asb)"

GDBusConnection * settings_connect(GCancellable * cancel);
GVariant * pref_dictionary(const preferences_t * p, unsigned mask);
bool pref_unpack(GVariant * dict, preferences_t * p, unsigned * mask);
