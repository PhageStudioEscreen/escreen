#include "backend/device/bluez.h"

#include <string.h>

typedef struct
{
    uint64_t token, binding;
    char address[18], key[65];
    unsigned kind;
    unsigned seen;
} identity_t;

static unsigned address_kind(GDBusProxy * proxy)
{
    g_autoptr(GVariant) addr_type = g_dbus_proxy_get_cached_property(proxy, "AddressType");
    const char * type             = addr_type && g_variant_is_of_type(addr_type, G_VARIANT_TYPE_STRING)
                                        ? g_variant_get_string(addr_type, NULL)
                                        : "";
    return !strcmp(type, "public") ? 1 : !strcmp(type, "random") ? 2 : 0;
}

/* Re-creating a proxy (including an owner restart with identical paths)
 * creates a new identity. An address change also retires the old slot. */
static identity_t * identity(bluez_t * bluez, GDBusProxy * proxy, uint64_t binding)
{
    g_autoptr(GVariant) addr = g_dbus_proxy_get_cached_property(proxy, "Address");
    if(!addr || !g_variant_is_of_type(addr, G_VARIANT_TYPE_STRING)) return NULL;
    const char * text = g_variant_get_string(addr, NULL);
    if(strlen(text) != 17) return NULL;
    for(int i = 0; i < 17; i++)
        if(i % 3 == 2 ? text[i] != ':' : !g_ascii_isxdigit(text[i])) return NULL;
    unsigned kind   = address_kind(proxy);
    identity_t * id = g_object_get_data(G_OBJECT(proxy), "setting-id");
    if(!id || id->binding != binding || id->kind != kind || strcmp(id->address, text)) {
        id          = g_new0(identity_t, 1);
        id->token   = ++bluez->serial;
        id->binding = binding;
        id->kind    = kind;
        if(binding && bluez->discovery) id->seen = bluez->sweep;
        strcpy(id->address, text);
        g_object_set_data_full(G_OBJECT(proxy), "setting-id", id, g_free);
    }
    return id;
}

bool bluez_matches(GDBusProxy * device, uint64_t token)
{
    const identity_t * id    = g_object_get_data(G_OBJECT(device), "setting-id");
    g_autoptr(GVariant) addr = g_dbus_proxy_get_cached_property(device, "Address");
    return id && id->token == token && id->kind == address_kind(device) && addr &&
           g_variant_is_of_type(addr, G_VARIANT_TYPE_STRING) && !strcmp(id->address, g_variant_get_string(addr, NULL));
}

/* Resolve the selected proxy again on the worker. Never synthesize a
 * Device1 object path from a UI row number, name or Bluetooth address. */
GDBusProxy * bluez_target(bluez_t * bluez, uint64_t binding, uint64_t token)
{
    GList * objects    = g_dbus_object_manager_get_objects(bluez->manager);
    GDBusProxy * found = NULL;
    for(GList * it = objects; it; it = it->next) {
        g_autoptr(GDBusInterface) iface = g_dbus_object_get_interface(it->data, BLUEZ_DEVICE);
        if(!iface) continue;
        const identity_t * id = g_object_get_data(G_OBJECT(iface), "setting-id");
        if(id && id->binding == binding && bluez_matches(G_DBUS_PROXY(iface), token)) {
            found = g_object_ref(G_DBUS_PROXY(iface));
            break;
        }
    }
    g_list_free_full(objects, g_object_unref);
    return found;
}

static bool boolean(GDBusProxy * proxy, const char * name, bool * result)
{
    g_autoptr(GVariant) value = g_dbus_proxy_get_cached_property(proxy, name);
    if(!value || !g_variant_is_of_type(value, G_VARIANT_TYPE_BOOLEAN)) return false;
    *result = g_variant_get_boolean(value);
    return true;
}

static void alias(GDBusProxy * proxy, char * out, size_t size)
{
    g_autoptr(GVariant) value = g_dbus_proxy_get_cached_property(proxy, "Alias");
    if(!value) value = g_dbus_proxy_get_cached_property(proxy, "Name");
    if(!value || !g_variant_is_of_type(value, G_VARIANT_TYPE_STRING)) return;
    const char * name = g_variant_get_string(value, NULL);
    size_t used       = 0;
    for(const char * p = name; *p; p = g_utf8_next_char(p)) {
        gunichar c = g_utf8_get_char(p);
        if(!g_unichar_isprint(c) || g_unichar_type(c) == G_UNICODE_FORMAT) c = '?';
        int bytes = g_unichar_to_utf8(c, NULL);
        if(used + bytes >= size) break;
        used += g_unichar_to_utf8(c, out + used);
    }
    out[used] = 0;
}

static bool blocked(void)
{
#ifdef PGS_BT_FIXTURE
    return false;
#else
    g_autoptr(GDir) dir = g_dir_open("/sys/class/rfkill", 0, NULL);
    if(!dir) return false;
    const char * name;
    int radios  = 0;
    bool denied = false;
    while((name = g_dir_read_name(dir))) {
        g_autofree char * path = g_build_filename("/sys/class/rfkill", name, "type", NULL);
        g_autofree char * type = NULL;
        if(!g_file_get_contents(path, &type, NULL, NULL) || strcmp(g_strchomp(type), "bluetooth")) continue;
        radios++;
        for(int i = 0; i < 2; i++) {
            g_autofree char * file  = g_build_filename("/sys/class/rfkill", name, i ? "hard" : "soft", NULL);
            g_autofree char * value = NULL;
            if(g_file_get_contents(file, &value, NULL, NULL) && *value == '1') denied = true;
        }
    }
    return radios == 1 && denied;
#endif
}

GDBusProxy * bluez_adapter(bluez_t * bluez, bluez_report_t * report)
{
    memset(report, 0, sizeof(*report));
    report->status = BT_SERVICE_DOWN;
    if(!bluez->manager || g_dbus_connection_is_closed(bluez->bus)) return NULL;
    g_autofree char * owner = g_dbus_object_manager_client_get_name_owner(G_DBUS_OBJECT_MANAGER_CLIENT(bluez->manager));
    if(!owner) return NULL;
    GDBusProxy * adapter = NULL;
    GList * objects      = g_dbus_object_manager_get_objects(bluez->manager);
    for(GList * it = objects; it; it = it->next) {
        GDBusInterface * iface = g_dbus_object_get_interface(it->data, BLUEZ_ADAPTER);
        if(!iface) continue;
        if(adapter) {
            g_object_unref(iface);
            g_clear_object(&adapter);
            report->status = BT_MULTIPLE;
            break;
        }
        adapter = G_DBUS_PROXY(iface);
    }
    g_list_free_full(objects, g_object_unref);
    if(report->status == BT_MULTIPLE) return NULL;
    if(!adapter) {
        report->status = BT_NO_ADAPTER;
        return NULL;
    }
    identity_t * id = identity(bluez, adapter, 0);
    if(!id || !boolean(adapter, "Powered", &report->enabled) ||
       !boolean(adapter, "Discoverable", &report->discoverable)) {
        report->status  = BT_UNAVAILABLE;
        report->enabled = false;
        g_object_unref(adapter);
        return NULL;
    }
    if(!report->enabled && blocked()) {
        report->status = BT_BLOCKED;
        g_object_unref(adapter);
        return NULL;
    }
    report->status  = BT_READY;
    report->binding = id->token;
    strcpy(report->address, id->address);
    alias(adapter, report->name, sizeof(report->name));
    g_autoptr(GVariant) timeout = g_dbus_proxy_get_cached_property(adapter, "DiscoverableTimeout");
    if(timeout && g_variant_is_of_type(timeout, G_VARIANT_TYPE_UINT32)) report->timeout = g_variant_get_uint32(timeout);
    return adapter;
}

static bt_type_t classify(GDBusProxy * device)
{
    static const struct
    {
        const char * icon;
        bt_type_t type;
    } types[]                = {{"input-keyboard", BT_KEYBOARD}, {"input-mouse", BT_MOUSE},
                                {"input-gaming", BT_GAMEPAD},    {"audio-headphones", BT_HEADPHONES},
                                {"audio-headset", BT_HEADSET},   {"audio-card", BT_SPEAKER},
                                {"audio-speakers", BT_SPEAKER},  {"phone", BT_PHONE},
                                {"computer", BT_LAPTOP},         {"printer", BT_PRINTER},
                                {"camera-photo", BT_CAMERA},     {"input-tablet", BT_TABLET},
                                {"video-display", BT_TV}};
    g_autoptr(GVariant) icon = g_dbus_proxy_get_cached_property(device, "Icon");
    if(icon && g_variant_is_of_type(icon, G_VARIANT_TYPE_STRING))
        for(unsigned i = 0; i < G_N_ELEMENTS(types); i++)
            if(!strcmp(types[i].icon, g_variant_get_string(icon, NULL))) return types[i].type;
    g_autoptr(GVariant) appearance = g_dbus_proxy_get_cached_property(device, "Appearance");
    if(appearance && g_variant_is_of_type(appearance, G_VARIANT_TYPE_UINT16)) {
        unsigned value = g_variant_get_uint16(appearance);
        if(value == 961) return BT_KEYBOARD;
        if(value == 962) return BT_MOUSE;
        if(value == 963 || value == 964) return BT_GAMEPAD;
        if(value >> 6 == 15) return BT_HID;
        if(value >> 6 == 3) return BT_WATCH;
    }
    g_autoptr(GVariant) services = g_dbus_proxy_get_cached_property(device, "UUIDs");
    if(services && g_variant_is_of_type(services, G_VARIANT_TYPE_STRING_ARRAY)) {
        GVariantIter iter;
        const char * uuid;
        g_variant_iter_init(&iter, services);
        while(g_variant_iter_next(&iter, "&s", &uuid)) {
            if(!g_ascii_strcasecmp(uuid, "00001812-0000-1000-8000-00805f9b34fb") ||
               !g_ascii_strcasecmp(uuid, "00001124-0000-1000-8000-00805f9b34fb"))
                return BT_HID;
        }
    }
    return BT_OTHER;
}

static bool peer(bluez_t * bluez, GDBusObject * object, const char * adapter, const bluez_report_t * report,
                 bluez_peer_t * d)
{
    g_autoptr(GDBusInterface) iface = g_dbus_object_get_interface(object, BLUEZ_DEVICE);
    if(!iface) return false;
    GDBusProxy * dev           = G_DBUS_PROXY(iface);
    g_autoptr(GVariant) parent = g_dbus_proxy_get_cached_property(dev, "Adapter");
    if(!parent || !g_variant_is_of_type(parent, G_VARIANT_TYPE_OBJECT_PATH) ||
       strcmp(adapter, g_variant_get_string(parent, NULL)))
        return false;
    identity_t * id = identity(bluez, dev, report->binding);
    if(!id) return false;
    d->known_link  = boolean(dev, "Connected", &d->connected);
    d->known_pair  = boolean(dev, "Paired", &d->paired);
    d->known_block = boolean(dev, "Blocked", &d->blocked);
    bool connectable;
    if(boolean(dev, "Connectable", &connectable) && !connectable && !d->paired && !d->connected) d->blocked = true;
    g_autoptr(GVariant) rssi = g_dbus_proxy_get_cached_property(dev, "RSSI");
    if(rssi && g_variant_is_of_type(rssi, G_VARIANT_TYPE_INT16)) {
        d->rssi = g_variant_get_int16(rssi);
        if(d->rssi < -127 || d->rssi >= 0) d->rssi = 0;
        if(bluez->discovery) id->seen = bluez->sweep;
    }
    d->visible = d->rssi || (id->seen && id->seen == bluez->sweep);
    if(!d->paired && !d->visible && !d->connected) return false;
    d->token = id->token;
    strcpy(d->address, id->address);
    alias(dev, d->name, sizeof(d->name));
    /* BlueZ uses a hyphenated address as Alias until a name arrives. */
    char fallback[18];
    strcpy(fallback, d->address);
    g_strdelimit(fallback, ":", '-');
    d->named = *d->name && g_ascii_strcasecmp(fallback, d->name) && g_ascii_strcasecmp(d->address, d->name);
    d->type  = classify(dev);
    if(d->type == BT_HEADSET && bluez_audio_sink(dev)) d->type = BT_HEADPHONES;
    d->battery                        = -1;
    g_autoptr(GDBusInterface) battery = g_dbus_object_get_interface(object, "org.bluez.Battery1");
    if(battery) {
        g_autoptr(GVariant) pct = g_dbus_proxy_get_cached_property(G_DBUS_PROXY(battery), "Percentage");
        if(pct && g_variant_is_of_type(pct, G_VARIANT_TYPE_BYTE) && g_variant_get_byte(pct) <= 100)
            d->battery = g_variant_get_byte(pct);
    }
    if(id->kind && d->paired && !*id->key) {
        /* Only paired identities need a persistent reference. Cache it for
         * this proxy generation, never derive identity from a list row. */
        g_autofree char * tuple =
            g_strdup_printf("%s/%s/%s", report->address, id->kind == 1 ? "public" : "random", d->address);
        g_autofree char * normalized = g_ascii_strdown(tuple, -1);
        g_autofree char * key        = g_compute_checksum_for_string(G_CHECKSUM_SHA256, normalized, -1);
        g_strlcpy(id->key, key, sizeof(id->key));
    }
    strcpy(d->key, id->key);
    if(d->connected && bluez_audio_sink(dev)) {
        d->transport = bluez_audio_transport(bluez, g_dbus_proxy_get_object_path(dev));
        if(!d->transport) d->transport = "音频未就绪";
        return true;
    }
    if(id->kind == 2) d->transport = "BLE";
    return true;
}

static int priority(const bluez_peer_t * d, uint64_t retain)
{
    return d->token == retain ? 0 : d->connected ? 1 : d->paired ? 2 : d->named ? 3 : 4;
}

void bluez_devices(bluez_t * bluez, GDBusProxy * adapter, const bluez_report_t * previous, bluez_report_t * report)
{
    /* Retain stable slots even when ObjectManager returns another order.
     * Admit a higher-priority device before dropping anything at capacity. */
    GList * objects         = g_dbus_object_manager_get_objects(bluez->manager);
    bluez_peer_t * selected = bluez->selected;
    int count               = 0;
    for(GList * it = objects; it; it = it->next) {
        bluez_peer_t d = {0};
        if(!peer(bluez, it->data, g_dbus_proxy_get_object_path(adapter), report, &d)) continue;
        if(count < BT_CAPACITY)
            selected[count++] = d;
        else {
            report->truncated = true;
            int worst         = 0;
            for(int i = 1; i < count; i++)
                if(priority(&selected[i], bluez->retain) > priority(&selected[worst], bluez->retain)) worst = i;
            if(priority(&d, bluez->retain) < priority(&selected[worst], bluez->retain)) selected[worst] = d;
        }
    }
    g_list_free_full(objects, g_object_unref);
    for(int i = 0; i < count; i++) {
        for(int slot = 0; slot < BT_CAPACITY; slot++) {
            if(previous->peers[slot].token != selected[i].token) continue;
            report->peers[slot] = selected[i];
            selected[i].token   = 0;
            break;
        }
    }
    int next = 0;
    for(int i = 0; i < count; i++) {
        if(!selected[i].token) continue;
        while(report->peers[next].token) next++;
        report->peers[next++] = selected[i];
    }
}
