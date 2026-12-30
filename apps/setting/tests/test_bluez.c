/* A private message bus, with neither a system BlueZ dependency nor radio I/O. */
#include "backend/device/bluez.h"
#include "settings_model.h"
#include "pgs_paths.h"
#include <glib/gstdio.h>

#include <assert.h>
#include <stdio.h>
#include <string.h>

#define ADAPTER "/org/bluez/hci7"
#define MANAGER "org.freedesktop.DBus.ObjectManager"
#define PROPERTIES "org.freedesktop.DBus.Properties"

static settings_model_t model;
static settings_bt_t * const bt    = &model.bt;
static bt_snapshot_t * const state = &model.bt.state;
static GDBusConnection * service;
static unsigned starts, stops, writes;
static bool powered        = true, visible, reject;
static char local_name[64] = "Fixture";

static void load(settings_data_t * data)
{
    (void)data;
}

static bool stage(settings_data_t * data, setting_id_t key, uint8_t value)
{
    (void)data;
    (void)key;
    (void)value;
    assert(false);
    return false;
}

const settings_backend_t settings_default_backend = {
    .load = load, .stage = stage, .bluetooth = &device_bluetooth_backend};

static void pump(void)
{
    while(g_main_context_iteration(NULL, FALSE)) {
    }
    settings_tick(&model, 5);
    g_usleep(5000);
}

#define WAIT(condition)                                                                                                \
    do {                                                                                                               \
        gint64 until = g_get_monotonic_time() + 4 * G_USEC_PER_SEC;                                                    \
        while(!(condition)) {                                                                                          \
            assert(g_get_monotonic_time() < until);                                                                    \
            pump();                                                                                                    \
        }                                                                                                              \
    } while(0)

static void key(settings_key_t k)
{
    assert(settings_input(&model, k));
}

static void click(int index)
{
    assert(settings_select(&model, index));
    key(NAV_ENTER);
}

static void emit(const char * path, const char * iface, const char * signal, GVariant * params)
{
    assert(g_dbus_connection_emit_signal(service, NULL, path, iface, signal, params, NULL));
}

static void change(const char * path, const char * iface, const char * name, GVariant * v)
{
    GVariantBuilder changed, invalid;
    g_variant_builder_init(&changed, G_VARIANT_TYPE_VARDICT);
    g_variant_builder_init(&invalid, G_VARIANT_TYPE_STRING_ARRAY);
    if(v)
        g_variant_builder_add(&changed, "{sv}", name, v);
    else
        g_variant_builder_add(&invalid, "s", name);
    emit(path, PROPERTIES, "PropertiesChanged", g_variant_new("(sa{sv}as)", iface, &changed, &invalid));
}

static void add_adapter(const char * path)
{
    GVariantBuilder props, interfaces;
    g_variant_builder_init(&props, G_VARIANT_TYPE_VARDICT);
    g_variant_builder_add(&props, "{sv}", "Address", g_variant_new_string("02:00:00:00:00:01"));
    g_variant_builder_add(&props, "{sv}", "Powered", g_variant_new_boolean(powered));
    g_variant_builder_add(&props, "{sv}", "Alias", g_variant_new_string(local_name));
    g_variant_builder_add(&props, "{sv}", "Discoverable", g_variant_new_boolean(visible));
    g_variant_builder_add(&props, "{sv}", "DiscoverableTimeout", g_variant_new_uint32(180));
    g_variant_builder_init(&interfaces, G_VARIANT_TYPE("a{sa{sv}}"));
    g_variant_builder_add(&interfaces, "{sa{sv}}", BLUEZ_ADAPTER, &props);
    emit("/", MANAGER, "InterfacesAdded", g_variant_new("(oa{sa{sv}})", path, &interfaces));
}

static void add_peer(int id)
{
    char path[80], addr[18];
    snprintf(path, sizeof(path), ADAPTER "/dev_%d", id);
    snprintf(addr, sizeof(addr), "02:00:00:00:01:%02x", id & 255);
    GVariantBuilder props, interfaces;
    g_variant_builder_init(&props, G_VARIANT_TYPE_VARDICT);
    g_variant_builder_add(&props, "{sv}", "Adapter", g_variant_new_object_path(ADAPTER));
    g_variant_builder_add(&props, "{sv}", "Address", g_variant_new_string(addr));
    g_variant_builder_add(&props, "{sv}", "AddressType", g_variant_new_string("public"));
    g_variant_builder_add(&props, "{sv}", "Blocked", g_variant_new_boolean(FALSE));
    g_variant_builder_add(&props, "{sv}", "Alias", g_variant_new_string("同名键盘"));
    g_variant_builder_add(&props, "{sv}", "Icon", g_variant_new_string("input-keyboard"));
    g_variant_builder_add(&props, "{sv}", "RSSI", g_variant_new_int16(-49));
    g_variant_builder_add(&props, "{sv}", "Connected", g_variant_new_boolean(id == 0));
    g_variant_builder_add(&props, "{sv}", "Paired", g_variant_new_boolean(id <= 1));
    g_variant_builder_init(&interfaces, G_VARIANT_TYPE("a{sa{sv}}"));
    g_variant_builder_add(&interfaces, "{sa{sv}}", BLUEZ_DEVICE, &props);
    if(id == 0)
        g_variant_builder_add(&interfaces, "{s@a{sv}}", "org.bluez.Battery1",
                              g_variant_new_parsed("{'Percentage': <byte 0>}"));
    emit("/", MANAGER, "InterfacesAdded", g_variant_new("(oa{sa{sv}})", path, &interfaces));
}

static void remove_iface(const char * path, const char * name)
{
    const char * ifaces[] = {name, NULL};
    emit("/", MANAGER, "InterfacesRemoved", g_variant_new("(o^as)", path, ifaces));
}

#define TARGET ADAPTER "/dev_2"
static char *agent_owner, *agent_path;
static GDBusMethodInvocation * pairing;
static int cancelled, connections, removed, profiles, disconnects;
static const char * connect_failure;
static bool fail_connect, rockchip, retry_test, manual_connect, hold_connect, audio_sink;
static GDBusMethodInvocation * held;
static bool hold_remove;
static int answer;

static void response(GObject * source, GAsyncResult * result, gpointer data)
{
    (void)data;
    g_autoptr(GError) error   = NULL;
    g_autoptr(GVariant) value = g_dbus_connection_call_finish(G_DBUS_CONNECTION(source), result, &error);
    answer                    = value ? 1 : -1;
}

static void ask(GDBusConnection * from, const char * method, GVariant * args)
{
    assert(agent_owner && agent_path);
    answer = 0;
    g_dbus_connection_call(from, agent_owner, agent_path, "org.bluez.Agent1", method, args, NULL,
                           G_DBUS_CALL_FLAGS_NONE, 3000, NULL, response, NULL);
}

static void begin_pair(int id)
{
    if(bt->page == BT_LIST) click(id);
    assert(bt->page == BT_DETAIL && bt->focus == id);
    click(BT_PRIMARY);
    WAIT(pairing && state->flow.op == BT_PAIR);
}

static void check_pairing(int id)
{
    begin_pair(id);
    /* A different bus sender or namesake must not answer this challenge. */
    g_autoptr(GDBusConnection) stranger = g_dbus_connection_new_for_address_sync(
        g_getenv("PGS_BT_FIXTURE"),
        G_DBUS_CONNECTION_FLAGS_AUTHENTICATION_CLIENT | G_DBUS_CONNECTION_FLAGS_MESSAGE_BUS_CONNECTION, NULL, NULL,
        NULL);
    assert(stranger);
    ask(stranger, "RequestConfirmation", g_variant_new("(ou)", TARGET, 42U));
    WAIT(answer == -1);
    ask(service, "RequestConfirmation", g_variant_new("(ou)", ADAPTER "/dev_1", 42U));
    WAIT(answer == -1);
    assert(!state->flow.waiting);
    ask(service, "RequestConfirmation", g_variant_new("(ou)", TARGET, 42U));
    WAIT(state->flow.waiting);
    assert(!bt->accept && state->flow.prompt == BT_MATCH_CODE && strlen(state->flow.pin) == 6 &&
           state->flow.pin[0] == '0');
    unsigned stale = state->flow.challenge;
    key(NAV_ENTER); /* default is reject */
    WAIT(answer == -1 && state->flow.op == BT_IDLE);
    assert(!agent_owner && !pairing && state->failure && !state->devices[id].paired);

    begin_pair(id);
    ask(service, "DisplayPinCode", g_variant_new("(os)", TARGET, "000042"));
    WAIT(answer == 1 && state->flow.prompt == BT_DISPLAY_CODE);
    assert(strlen(state->flow.pin) == 6 && state->flow.pin[0] == '0');
    ask(service, "DisplayPasskey", g_variant_new("(ouq)", TARGET, 123U, 2));
    WAIT(answer == 1 && state->flow.entered == 2);
    key(NAV_ENTER);
    assert(state->flow.waiting && !state->devices[id].paired);
    key(NAV_BACK);
    WAIT(!state->flow.count && !agent_owner && !pairing);
    assert(cancelled == 2 && !*state->flow.pin);

    begin_pair(id);
    ask(service, "RequestAuthorization", g_variant_new("(o)", TARGET));
    WAIT(state->flow.waiting);
    g_dbus_connection_call(service, agent_owner, agent_path, "org.bluez.Agent1", "Cancel", NULL, NULL,
                           G_DBUS_CALL_FLAGS_NONE, 2000, NULL, NULL, NULL);
    WAIT(answer == -1 && !state->flow.count);
    assert(!pairing && state->failure && !agent_owner);
    begin_pair(id);
    ask(service, "RequestPasskey", g_variant_new("(o)", TARGET));
    WAIT(answer == -1 && !state->flow.count);
    assert(state->failure && !agent_owner && !pairing);
    begin_pair(id);
    ask(service, "RequestAuthorization", g_variant_new("(o)", TARGET));
    WAIT(state->flow.prompt == BT_AUTHORIZE);
    WAIT(!state->flow.count && answer == -1); /* deadline */
    assert(state->failure && !pairing && !agent_owner);

    begin_pair(id);
    ask(service, "RequestConfirmation", g_variant_new("(ou)", TARGET, 42U));
    WAIT(state->flow.waiting);
    assert(state->flow.challenge != stale && !settings_select(&model, stale));
    key(NAV_RIGHT);
    key(NAV_ENTER);
    WAIT(answer == 1 && !state->flow.waiting);
    ask(service, "AuthorizeService", g_variant_new("(os)", TARGET, "00001812-0000-1000-8000-00805f9b34fb"));
    WAIT(state->flow.prompt == BT_SERVICE);
    assert(!bt->accept && !answer);
    click(state->flow.challenge);
    WAIT(answer == 1 && !state->flow.waiting);
    fail_connect = true;
    change(TARGET, BLUEZ_DEVICE, "Paired", g_variant_new_boolean(TRUE));
    g_dbus_method_invocation_return_value(g_steal_pointer(&pairing), NULL);
    WAIT(!state->flow.count);
    assert(state->failure && state->devices[id].paired && !state->devices[id].connected && connections == 1);
    assert(!agent_owner && !*state->flow.pin);
    fail_connect = false;
    click(BT_PRIMARY);
    WAIT(!state->flow.count);
    assert(!state->failure && state->devices[id].connected && connections == 2 && bt->page == BT_LIST);
    click(id);
    click(BT_PRIMARY);
    WAIT(!state->flow.count);
    assert(!state->failure && state->devices[id].paired && !state->devices[id].connected);
    click(id);
    click(BT_UNPAIR);
    assert(!settings_select(&model, BT_UNPAIR)); /* stale click, not the new confirmation */
    key(NAV_ENTER);
    assert(!removed && !bt->confirm);
    click(BT_UNPAIR);
    click(BT_CONFIRM_FORGET);
    WAIT(!state->flow.count);
    assert(bt->forgotten_ms && bt->page == BT_LIST);
    assert(removed == 1 && !bt_valid_id(state, id) && !state->failure);
    add_peer(2);
    WAIT(bt->device_count == 3);
    id = bt->rows[2].id;
    change(TARGET, BLUEZ_DEVICE, "Icon", NULL);
    WAIT(state->devices[id].type == BT_OTHER);
    assert(state->named[id] && !bt->uncommon && bt->rows[2].id == id);
    change(TARGET, BLUEZ_DEVICE, "Alias", g_variant_new_string("02-00-00-00-01-02"));
    WAIT(bt->uncommon == 1);
    change(TARGET, BLUEZ_DEVICE, "UUIDs",
           g_variant_new_strv((const char *[]){"00001812-0000-1000-8000-00805f9b34fb"}, 1));
    WAIT(state->devices[id].type == BT_HID);
    assert(bt->rows[2].id == id && !bt->uncommon);
    begin_pair(id);
    ask(service, "AuthorizeService", g_variant_new("(os)", TARGET, "unknown"));
    WAIT(answer == -1 && !state->flow.count);
    assert(!pairing && state->failure && !state->devices[id].paired);
    begin_pair(id);
    ask(service, "RequestAuthorization", g_variant_new("(o)", TARGET));
    WAIT(state->flow.prompt == BT_AUTHORIZE);
    stale = state->flow.challenge;
    /* New object at the very same path is not the selected device. */
    uint64_t old_token = state->token[id];
    remove_iface(TARGET, BLUEZ_DEVICE);
    add_peer(2);
    WAIT(!state->flow.count && !agent_owner && answer == -1);
    assert(state->token[id] != old_token && state->failure && !*state->flow.pin && bt->page == BT_LIST);
    assert(pairing && !state->devices[id].paired);
    g_dbus_method_invocation_return_dbus_error(g_steal_pointer(&pairing), "org.bluez.Error.Failed", "replaced");
    begin_pair(bt->rows[2].id);
    ask(service, "RequestConfirmation", g_variant_new("(ou)", TARGET, 42U));
    WAIT(state->flow.waiting);
    assert(!settings_select(&model, stale));
    key(NAV_RIGHT);
    key(NAV_ENTER);
    WAIT(answer == 1 && !state->flow.waiting);
    change(TARGET, BLUEZ_DEVICE, "Paired", g_variant_new_boolean(TRUE));
    g_dbus_method_invocation_return_value(g_steal_pointer(&pairing), NULL);
    WAIT(!state->flow.count);
    assert(!state->failure && state->devices[id].connected && state->devices[id].paired && !agent_owner);
}

static void method(GDBusConnection * connection, const char * sender, const char * path, const char * interface,
                   const char * name, GVariant * params, GDBusMethodInvocation * invocation, gpointer data)
{
    (void)connection;
    (void)sender;
    (void)path;
    (void)interface;
    (void)params;
    (void)data;
    if(!strcmp(name, "GetManagedObjects")) {
        g_dbus_method_invocation_return_value(invocation, g_variant_new("(a{oa{sa{sv}}})", NULL));
        return;
    }
    if(!strcmp(name, "RegisterAgent")) {
        const char *object, *capability;
        g_variant_get(params, "(&o&s)", &object, &capability);
        assert(!agent_owner && !strcmp(capability, "DisplayYesNo"));
        agent_owner = g_strdup(sender);
        agent_path  = g_strdup(object);
    } else if(!strcmp(name, "UnregisterAgent")) {
        const char * object;
        g_variant_get(params, "(&o)", &object);
        assert(!strcmp(sender, agent_owner) && !strcmp(object, agent_path));
        g_clear_pointer(&agent_owner, g_free);
        g_clear_pointer(&agent_path, g_free);
    } else if(!strcmp(name, "Pair")) {
        assert(!pairing && agent_owner && !strcmp(sender, agent_owner) && !strcmp(path, TARGET));
        pairing = invocation;
        return;
    } else if(!strcmp(name, "CancelPairing")) {
        assert(!rockchip);
        assert(pairing && !strcmp(sender, agent_owner) && !strcmp(path, TARGET));
        cancelled++;
        g_dbus_method_invocation_return_dbus_error(g_steal_pointer(&pairing), "org.bluez.Error.AuthenticationCanceled",
                                                   "cancelled");
    } else if(!strcmp(name, "ConnectProfile")) {
        const char * uuid;
        g_variant_get(params, "(&s)", &uuid);
        assert(!strcmp(path, TARGET) && !strcmp(uuid, BLUEZ_AUDIO_SINK));
        profiles++;
    } else if(!strcmp(name, "Connect") || !strcmp(name, "Disconnect")) {
        assert(!strcmp(path, TARGET));
        if(rockchip) {
            const char * kind;
            g_variant_get(params, "(&s)", &kind);
            assert(!strcmp(kind, audio_sink && !strcmp(name, "Connect") ? "bredr" : "auto"));
        }
        bool on = !strcmp(name, "Connect");
        if(!on) disconnects++;
        if(on) {
            connections++;
            if(retry_test && !manual_connect)
                assert(!agent_owner && !pairing);
            else
                assert(agent_owner && !strcmp(sender, agent_owner));
            if(hold_connect) {
                assert(!held);
                held = invocation;
                return;
            }
            if(connect_failure) {
                g_dbus_method_invocation_return_dbus_error(invocation, "org.bluez.Error.Failed", connect_failure);
                return;
            }
            if(fail_connect) {
                g_dbus_method_invocation_return_dbus_error(invocation, "org.bluez.Error.Failed", "offline");
                return;
            }
        }
        change(TARGET, BLUEZ_DEVICE, "Connected", g_variant_new_boolean(on));
    } else if(!strcmp(name, "RemoveDevice")) {
        const char * object;
        g_variant_get(params, "(&o)", &object);
        assert(!strcmp(object, TARGET) && !strcmp(path, ADAPTER));
        removed++;
        if(hold_remove) {
            assert(!held);
            held = invocation;
            return;
        }
        if(reject) {
            g_dbus_method_invocation_return_dbus_error(invocation, "org.bluez.Error.Failed", "unavailable");
            return;
        }
        remove_iface(TARGET, BLUEZ_DEVICE);
    } else if(!strcmp(name, "StartDiscovery"))
        starts++;
    else if(!strcmp(name, "StopDiscovery"))
        stops++;
    else
        assert(false);
    g_dbus_method_invocation_return_value(invocation, NULL);
}

static gboolean set(GDBusConnection * connection, const char * sender, const char * path, const char * interface,
                    const char * property, GVariant * value, GError ** error, gpointer data)
{
    (void)connection;
    (void)sender;
    (void)data;
    writes++;
    if(reject) {
        g_set_error_literal(error, G_DBUS_ERROR, G_DBUS_ERROR_ACCESS_DENIED, "rejected");
        return FALSE;
    }
    if(!strcmp(property, "Alias"))
        g_strlcpy(local_name, g_variant_get_string(value, NULL), sizeof(local_name));
    else if(!strcmp(property, "Powered"))
        powered = g_variant_get_boolean(value);
    else if(!strcmp(property, "Discoverable"))
        visible = g_variant_get_boolean(value);
    else
        assert(false);
    change(path, interface, property, value);
    return TRUE;
}

static void own(bool enable)
{
    g_autoptr(GVariant) reply =
        g_dbus_connection_call_sync(service, "org.freedesktop.DBus", "/org/freedesktop/DBus", "org.freedesktop.DBus",
                                    enable ? "RequestName" : "ReleaseName",
                                    enable ? g_variant_new("(su)", "org.bluez", 0U) : g_variant_new("(s)", "org.bluez"),
                                    G_VARIANT_TYPE("(u)"), 0, 1000, NULL, NULL);
    assert(reply);
}

static void follow_named_result(void)
{
    settings_bt_t list = {.page = BT_LIST, .focus = -1, .follow_first = true};
    bt_snapshot_t * s  = &list.state;
    s->enabled         = true;
    s->status          = BT_READY;
    s->flow.op         = BT_SCANNING;
    s->devices[0]      = (bt_device_t){.type = BT_OTHER, .visible = true};
    s->token[0]        = 1;
    s->count           = 1;
    bt_rebuild(&list);
    assert(list.focus == BT_MORE);
    s->devices[1] = (bt_device_t){.type = BT_OTHER, .visible = true};
    s->token[1]   = 2;
    s->named[1]   = true;
    s->count      = 2;
    bt_rebuild(&list);
    assert(list.focus == 1 && !list.follow_first && list.uncommon == 1);
    list.focus = BT_MORE;
    bt_rebuild(&list);
    assert(list.focus == BT_MORE);
}

static void exercise(void)
{
    follow_named_result();
    settings_init(&model);
    int index = 0;
    while(index < HOME_COUNT && settings_home[index] != PAGE_BT) index++;
    click(index);
    assert(model.page == PAGE_BT);
    WAIT(state->status == BT_SERVICE_DOWN);
    own(true);
    WAIT(state->status == BT_NO_ADAPTER);
    add_adapter(ADAPTER);
    WAIT(state->status == BT_READY && starts == 1);
    assert(state->enabled && state->flow.op == BT_SCANNING && !state->discoverable);
    assert(bt->focus == BT_REFRESH);
    key(NAV_SCAN);
    gint64 added = g_get_monotonic_time();
    add_peer(0);
    WAIT(bt->device_count == 1);
    printf("BlueZ to model: %" G_GINT64_FORMAT " ms\n", (g_get_monotonic_time() - added) / 1000);
    assert(g_get_monotonic_time() - added < 400000);
    assert(bt->focus == bt->rows[0].id);
    add_peer(1);
    add_peer(2);
    WAIT(bt->device_count == 3);
    assert(bt->rows[0].group == BT_ACTIVE && bt->rows[1].group == BT_SAVED && bt->rows[2].group == BT_NEARBY);
    int active = bt->rows[0].id, saved = bt->rows[1].id;
    assert(state->devices[active].battery == 0 && state->devices[saved].battery == -1);
    assert(state->devices[active].type == BT_KEYBOARD && state->token[active] != state->token[saved]);
    click(saved);
    assert(bt->page == BT_DETAIL && bt_action_available(bt, BT_UNPAIR) && starts == 1);
    assert(!stops && state->flow.op == BT_SCANNING);
    change(ADAPTER "/dev_1", BLUEZ_DEVICE, "RSSI", g_variant_new_int16(-65));
    change(ADAPTER "/dev_0", "org.bluez.Battery1", "Percentage", NULL);
    WAIT(state->devices[active].battery < 0);
    assert(bt->page == BT_DETAIL && bt->focus == saved);
    change(ADAPTER "/dev_1", BLUEZ_DEVICE, "Address", g_variant_new_string("02:00:00:00:02:11"));
    WAIT(bt->page == BT_LIST);
    check_pairing(bt->rows[2].id);
    assert(stops == 1);
    click(BT_SETTINGS);
    click(BT_NAME);
    assert(!bt_save_name(bt, "\n") && !bt_save_name(bt, "　") && !bt_save_name(bt, "\xff"));
    reject = true;
    assert(bt_save_name(bt, "保留草稿"));
    assert(state->pending == BT_SET_NAME && !strcmp(state->name, "Fixture"));
    WAIT(!state->pending);
    assert(bt->page == BT_EDIT_NAME && state->failure && !strcmp(bt->name_draft, "保留草稿"));
    reject = false;
    assert(bt_save_name(bt, "测试屏"));
    WAIT(!state->pending);
    assert(!state->failure && !strcmp(state->name, "测试屏") && bt->page == BT_LOCAL);
    change(ADAPTER, BLUEZ_ADAPTER, "DiscoverableTimeout", g_variant_new_uint32(0));
    WAIT(!state->discoverable_timeout);
    click(BT_DISCOVERABLE);
    WAIT(!state->pending);
    assert(!visible && state->failure && writes == 2);
    change(ADAPTER, BLUEZ_ADAPTER, "DiscoverableTimeout", g_variant_new_uint32(180));
    WAIT(state->discoverable_timeout == 180);
    click(BT_DISCOVERABLE);
    WAIT(!state->pending);
    assert(state->discoverable && visible);
    click(BT_DISCOVERABLE);
    WAIT(!state->pending);
    assert(!state->discoverable && !visible);
    key(NAV_BACK);
    click(BT_POWER);
    WAIT(!state->pending);
    assert(!state->enabled && state->count == 0);
    click(BT_POWER);
    WAIT(starts == 2 && state->enabled);
    WAIT(state->scan_generation == 1 && stops == 2);
    for(int i = 3; i < 39; i++) add_peer(i);
    WAIT(state->truncated && bt->device_count == BT_CAPACITY);
    assert(bt->rows[0].group == BT_ACTIVE && bt->rows[1].group == BT_ACTIVE && bt->rows[2].group == BT_SAVED);
    add_adapter("/org/bluez/hci3");
    WAIT(state->status == BT_MULTIPLE && !bt->count);
    remove_iface("/org/bluez/hci3", BLUEZ_ADAPTER);
    WAIT(state->status == BT_READY);
    uint64_t old = state->binding;
    click(BT_SETTINGS);
    click(BT_NAME);
    own(false);
    WAIT(state->status == BT_SERVICE_DOWN && bt->page == BT_LIST);
    own(true);
    WAIT(state->status == BT_NO_ADAPTER);
    add_adapter(ADAPTER);
    WAIT(state->status == BT_READY);
    assert(state->binding != old && !state->count && writes == 6);
    key(NAV_SCAN);
    WAIT(starts == 3);
    assert(bt->focus == BT_REFRESH);
    key(NAV_ENTER); /* cancel from the empty list, never turn off the radio */
    assert(state->flow.op == BT_IDLE && state->enabled);
    key(NAV_BACK);
    WAIT(stops == 3);
    assert(model.page == PAGE_HOME);
    bt->backend->close(state);
    assert(!state->context);
}

static void add_transport(const char * path, const char * device)
{
    GVariantBuilder props, interfaces;
    g_variant_builder_init(&props, G_VARIANT_TYPE_VARDICT);
    g_variant_builder_add(&props, "{sv}", "Device", g_variant_new_object_path(device));
    g_variant_builder_add(&props, "{sv}", "UUID", g_variant_new_string("0000110A-0000-1000-8000-00805F9B34FB"));
    g_variant_builder_add(&props, "{sv}", "Codec", g_variant_new_byte(0));
    g_variant_builder_init(&interfaces, G_VARIANT_TYPE("a{sa{sv}}"));
    g_variant_builder_add(&interfaces, "{sa{sv}}", "org.bluez.MediaTransport1", &props);
    emit("/", MANAGER, "InterfacesAdded", g_variant_new("(oa{sa{sv}})", path, &interfaces));
}

static void exercise_audio(void)
{
    settings_init(&model);
    int index = 0;
    while(index < HOME_COUNT && settings_home[index] != PAGE_BT) index++;
    click(index);
    own(true);
    WAIT(state->status == BT_NO_ADAPTER);
    add_adapter(ADAPTER);
    WAIT(starts == 1);
    add_peer(2);
    change(TARGET, BLUEZ_DEVICE, "Paired", g_variant_new_boolean(TRUE));
    change(TARGET, BLUEZ_DEVICE, "Icon", g_variant_new_string("audio-headset"));
    audio_sink = true;
    change(TARGET, BLUEZ_DEVICE, "UUIDs", g_variant_new_strv((const char *[]){BLUEZ_AUDIO_SINK}, 1));
    WAIT(bt->device_count == 1 && state->devices[0].paired && state->devices[0].type == BT_HEADPHONES);
    click(0);
    click(BT_PRIMARY);
    WAIT(!state->flow.count);
    assert(state->failure && !connections && state->devices[0].paired);
    change(ADAPTER, BLUEZ_ADAPTER, "UUIDs", g_variant_new_strv((const char *[]){BLUEZ_AUDIO_SOURCE}, 1));
    change(ADAPTER, BLUEZ_ADAPTER, "Alias", g_variant_new_string("Ready"));
    WAIT(!strcmp(state->name, "Ready"));
    click(BT_PRIMARY);
    WAIT(connections == 1);
    add_transport(ADAPTER "/other/sep/fd0", ADAPTER "/other");
    for(int i = 0; i < 20; i++) pump();
    assert(state->flow.count);
    add_transport(TARGET "/sep/fd1", TARGET);
    WAIT(!state->flow.count);
    assert(!state->failure && state->devices[0].connected && !strcmp(state->devices[0].transport, "A2DP · SBC"));
    click(0);
    click(BT_PRIMARY);
    WAIT(disconnects == 1);
    /* Connected=false can precede removal of the old transport. Don't
     * declare a successful disconnect and reuse that stale A2DP channel. */
    for(int i = 0; i < 50; i++) pump();
    assert(state->flow.op == BT_DISCONNECT);
    remove_iface(TARGET "/sep/fd1", "org.bluez.MediaTransport1");
    WAIT(!state->flow.count);
    assert(!state->failure && !state->devices[0].connected && state->devices[0].paired);

    /* Reconnect without clearing the bond. A plain Connect can succeed
     * with only the control link; request the missing audio profile once. */
    click(0);
    click(BT_PRIMARY);
    WAIT(connections == 2);
    WAIT(profiles == 1);
    assert(state->flow.count && !pairing && !removed);
    add_transport(TARGET "/sep/fd3", TARGET);
    WAIT(!state->flow.count);
    assert(!state->failure && state->devices[0].paired && state->devices[0].connected);
    assert(!strcmp(state->devices[0].transport, "A2DP · SBC"));
    click(0);
    click(BT_PRIMARY);
    WAIT(disconnects == 2);
    remove_iface(TARGET "/sep/fd3", "org.bluez.MediaTransport1");
    WAIT(!state->flow.count);
    assert(!state->failure && !state->devices[0].connected && state->devices[0].paired);
    click(0);
    static const struct
    {
        const char *reason, *hint;
    } errors[] = {{"br-connection-refused", "拒绝"},
                  {"br-connection-page-timeout", "超时"},
                  {"br-connection-busy", "忙"},
                  {"br-connection-profile-unavailable", "音频协议"},
                  {"br-connection-key-missing", "配对信息"}};
    for(unsigned i = 0; i < G_N_ELEMENTS(errors); i++) {
        int before      = connections;
        connect_failure = errors[i].reason;
        click(BT_PRIMARY);
        WAIT(!state->flow.count);
        assert(state->failure && strstr(state->failure, errors[i].hint) && state->devices[0].paired);
        assert(connections == before + 1 && profiles == 1 && !removed && !pairing && !agent_owner);
    }
    connect_failure = NULL;
    int expected    = connections + 1;
    click(BT_PRIMARY);
    WAIT(connections == expected);
    add_transport(TARGET "/sep/fd4", TARGET);
    WAIT(!state->flow.count);
    assert(!state->failure && state->devices[0].connected && profiles == 1);
    click(0);
    click(BT_PRIMARY);
    WAIT(disconnects == 3);
    remove_iface(TARGET "/sep/fd4", "org.bluez.MediaTransport1");
    WAIT(!state->flow.count);
    assert(!state->failure && !state->devices[0].connected && state->devices[0].paired);
    /* A previous disconnect can still own the transport even though
     * Connected is already false when the user opens the detail page. */
    add_transport(TARGET "/sep/late", TARGET);
    change(ADAPTER, BLUEZ_ADAPTER, "Alias", g_variant_new_string("Releasing"));
    WAIT(!strcmp(state->name, "Releasing"));
    click(0);
    click(BT_UNPAIR);
    key(NAV_RIGHT);
    key(NAV_ENTER);
    WAIT(!state->flow.count);
    assert(!removed && state->failure && state->devices[0].paired);
    remove_iface(TARGET "/sep/late", "org.bluez.MediaTransport1");
    key(NAV_BACK);
    if(!rockchip) {
        bt->backend->close(state);
        return;
    }
    change(TARGET, BLUEZ_DEVICE, "Paired", g_variant_new_boolean(FALSE));
    WAIT(!state->devices[0].paired);
    /* Pair established the signalling link, but not the audio stream. */
    begin_pair(0);
    change(TARGET, BLUEZ_DEVICE, "Paired", g_variant_new_boolean(TRUE));
    change(TARGET, BLUEZ_DEVICE, "Connected", g_variant_new_boolean(TRUE));
    g_dbus_method_invocation_return_value(g_steal_pointer(&pairing), NULL);
    WAIT(profiles == 2);
    assert(state->flow.count && connections == expected);
    add_transport(TARGET "/sep/fd2", TARGET);
    WAIT(!state->flow.count);
    assert(!state->failure && state->devices[0].connected && !strcmp(state->devices[0].transport, "A2DP · SBC"));
    remove_iface(TARGET "/sep/fd2", "org.bluez.MediaTransport1");
    change(TARGET, BLUEZ_DEVICE, "Paired", g_variant_new_boolean(FALSE));
    change(TARGET, BLUEZ_DEVICE, "Connected", g_variant_new_boolean(FALSE));
    WAIT(!state->devices[0].connected && !state->devices[0].paired);
    begin_pair(0);
    key(NAV_BACK);
    WAIT(!state->flow.count && !state->binding);
    assert(!cancelled && !removed);
    g_dbus_method_invocation_return_dbus_error(g_steal_pointer(&pairing), "org.bluez.Error.Canceled", "sender gone");
    g_clear_pointer(&agent_owner, g_free);
    g_clear_pointer(&agent_path, g_free);
    bt->backend->close(state);
}

static void pause_ms(int ms)
{
    gint64 until = g_get_monotonic_time() + ms * 1000;
    do {
        pump();
    } while(g_get_monotonic_time() < until);
}

static void open_retry(void)
{
    settings_init(&model);
    int index = 0;
    while(index < HOME_COUNT && settings_home[index] != PAGE_BT) index++;
    click(index);
    WAIT(state->status == BT_NO_ADAPTER);
    add_adapter(ADAPTER);
    WAIT(state->status == BT_READY && state->flow.op == BT_SCANNING);
    add_peer(2);
    change(TARGET, BLUEZ_DEVICE, "Paired", g_variant_new_boolean(TRUE));
    WAIT(bt->device_count == 1 && state->devices[0].paired);
}

static void exercise_retry(void)
{
    own(true);
    open_retry();
    bt_device_t * d = &state->devices[0];
    click(0);
    assert(bt->action == BT_PRIMARY && d->retry == BT_RETRY_OFF);
    click(BT_UNPAIR);
    key(NAV_RIGHT);
    change(TARGET, BLUEZ_DEVICE, "Connected", g_variant_new_boolean(TRUE));
    WAIT(d->connected);
    assert(!bt->confirm && !bt->accept && !removed);
    change(TARGET, BLUEZ_DEVICE, "Connected", g_variant_new_boolean(FALSE));
    WAIT(!d->connected);
    key(NAV_BACK);
    click(0);
    key(NAV_RIGHT);
    assert(bt->action == BT_RECONNECT);
    key(NAV_RIGHT);
    assert(bt->action == BT_UNPAIR);
    key(NAV_LEFT);
    pause_ms(350);
    assert(!connections && !writes);
    key(NAV_ENTER);
    assert(state->pending == BT_SET_RETRY);
    WAIT(!state->pending);
    assert(!state->failure && d->retry == BT_RETRY_WAIT);
    /* A native reconnect during the grace period wins. */
    change(TARGET, BLUEZ_DEVICE, "Connected", g_variant_new_boolean(TRUE));
    WAIT(d->connected && d->retry == BT_RETRY_ON);
    pause_ms(350);
    assert(!connections);
    g_autofree char * record = pgs_read_data("bluetooth-reconnect.v1");
    assert(record && !strstr(record, "02:00:00") && !strstr(record, TARGET));

    /* An app restart may restore only a still paired, matching peer. */
    bt->backend->close(state);
    open_retry();
    WAIT(d->connected && d->retry == BT_RETRY_ON);
    assert(connections == 1 && !agent_owner && !pairing && !writes);
    fail_connect = true;
    change(TARGET, BLUEZ_DEVICE, "Connected", g_variant_new_boolean(FALSE));
    WAIT(d->retry == BT_RETRY_FAILED);
    pause_ms(600);
    assert(connections == 4 && !d->connected);
    fail_connect   = false;
    manual_connect = true;
    click(0);
    click(BT_PRIMARY);
    WAIT(!state->flow.count && d->connected);
    manual_connect = false;
    assert(d->retry == BT_RETRY_ON && connections == 5);
    click(0);
    click(BT_PRIMARY);
    WAIT(!state->flow.count && !d->connected);
    pause_ms(600);
    assert(connections == 5 && d->retry == BT_RETRY_PAUSED);

    /* Explicit off/on re-arms. The same alias and path with a different
     * physical identity must not inherit the old preference. */
    click(0);
    click(BT_RECONNECT);
    WAIT(!state->pending && d->retry == BT_RETRY_OFF);
    click(BT_RECONNECT);
    WAIT(!state->pending && d->retry == BT_RETRY_WAIT);
    change(TARGET, BLUEZ_DEVICE, "Address", g_variant_new_string("02:00:00:00:03:11"));
    WAIT(bt->page == BT_LIST && d->retry == BT_RETRY_OFF);
    pause_ms(350);
    assert(connections == 5);
    bt->backend->foreground(state, false);
    change(TARGET, BLUEZ_DEVICE, "Address", g_variant_new_string("02:00:00:00:01:02"));
    WAIT(d->retry == BT_RETRY_PAUSED);
    pause_ms(350);
    assert(connections == 5);
    change(TARGET, BLUEZ_DEVICE, "Blocked", g_variant_new_boolean(TRUE));
    WAIT(d->pairing == BT_BROADCAST_ONLY);
    bt->backend->foreground(state, true);
    pause_ms(350);
    assert(connections == 5);
    change(TARGET, BLUEZ_DEVICE, "Blocked", g_variant_new_boolean(FALSE));
    WAIT(d->connected && d->retry == BT_RETRY_ON);
    assert(connections == 6);

    /* Failed intent removal must stop Forget before its irreversible call. */
    click(0);
    char path[PGS_PATH_MAX];
    assert(pgs_data_file(path, "bluetooth-reconnect.v1"));
    assert(!g_remove(path) && !g_mkdir(path, 0700));
    click(BT_UNPAIR);
    key(NAV_RIGHT);
    key(NAV_ENTER);
    WAIT(!state->flow.count);
    assert(state->failure && !removed && d->retry == BT_RETRY_ON);
    assert(!g_rmdir(path));
    reject = true;
    click(BT_UNPAIR);
    key(NAV_RIGHT);
    key(NAV_ENTER);
    assert(state->flow.count == 2 && !state->flow.step && state->flow.steps[0] == BT_DROP &&
           state->flow.steps[1] == BT_REMOVE);
    WAIT(!state->flow.count);
    assert(removed == 1 && state->failure && d->paired && d->retry == BT_RETRY_OFF);
    assert(disconnects == 2 && !d->connected);
    reject = false;
    change(TARGET, BLUEZ_DEVICE, "Connected", g_variant_new_boolean(FALSE));
    pause_ms(350);
    assert(connections == 6);
    hold_remove = true;
    click(BT_UNPAIR);
    key(NAV_RIGHT);
    key(NAV_ENTER);
    WAIT(held && state->flow.committed);
    key(NAV_BACK); /* A submitted RemoveDevice cannot be revoked. */
    pause_ms(150);
    assert(state->flow.count && removed == 2);
    remove_iface(TARGET, BLUEZ_DEVICE);
    g_dbus_method_invocation_return_value(g_steal_pointer(&held), NULL);
    hold_remove = false;
    WAIT(!state->flow.count && !bt_valid_id(state, 0));
    assert(removed == 2 && !state->failure && bt->forgotten_ms);
    assert(settings_tick(&model, 2300) && !bt->forgotten_ms);
    bt->backend->close(state);
    open_retry();
    pause_ms(350);
    assert(connections == 6);
    assert(!state->devices[0].connected && d->retry == BT_RETRY_OFF);

    /* A pending link must not block the settings UI or register an agent.
     * A late reply must not resurrect a disabled policy. */
    hold_connect = true;
    click(0);
    click(BT_RECONNECT);
    WAIT(held && d->retry == BT_RETRY_BUSY);
    assert(!state->flow.count && !agent_owner && !settings_select(&model, BT_PRIMARY));
    click(BT_RECONNECT);
    WAIT(!state->pending && d->retry == BT_RETRY_OFF);
    g_dbus_method_invocation_return_value(g_steal_pointer(&held), NULL);
    pause_ms(450);
    assert(connections == 7 && !d->connected && !agent_owner);

    /* An ambiguous reply cannot authorize another Connect. */
    click(BT_RECONNECT);
    WAIT(held && d->retry == BT_RETRY_BUSY);
    g_dbus_method_invocation_return_dbus_error(g_steal_pointer(&held), "org.bluez.Error.InProgress", "busy");
    WAIT(d->retry == BT_RETRY_FAILED);
    pause_ms(550);
    assert(connections == 8);
    click(BT_RECONNECT);
    WAIT(!state->pending && d->retry == BT_RETRY_OFF);
    click(BT_RECONNECT);
    WAIT(held && d->retry == BT_RETRY_BUSY);
    own(false);
    WAIT(state->status == BT_SERVICE_DOWN && !bt->device_count);
    g_dbus_method_invocation_return_value(g_steal_pointer(&held), NULL);
    assert(connections == 9);
    bt->backend->close(state);

    /* With no local A2DP source a saved audio sink must not get a bare ACL
     * request. An explicitly confirmed power cycle resets the wait. */
    own(true);
    open_retry();
    audio_sink = true;
    change(TARGET, BLUEZ_DEVICE, "UUIDs", g_variant_new_strv((const char *[]){BLUEZ_AUDIO_SINK}, 1));
    WAIT(d->retry == BT_RETRY_FAILED);
    assert(connections == 9 && !agent_owner);
    change(ADAPTER, BLUEZ_ADAPTER, "Powered", g_variant_new_boolean(FALSE));
    WAIT(!state->enabled && !state->count);
    change(ADAPTER, BLUEZ_ADAPTER, "UUIDs", g_variant_new_strv((const char *[]){BLUEZ_AUDIO_SOURCE}, 1));
    change(ADAPTER, BLUEZ_ADAPTER, "Powered", g_variant_new_boolean(TRUE));
    WAIT(held && d->retry == BT_RETRY_BUSY);
    bt->backend->close(state);
    assert(!state->context && !agent_owner && connections == 10);
    g_dbus_method_invocation_return_value(g_steal_pointer(&held), NULL);

    /* A partial preference file must activate none of its entries and must
     * not be silently overwritten when the user tries to change a switch. */
    g_autofree char * malformed = g_strconcat(record, "partial", NULL);
    assert(pgs_write_data("bluetooth-reconnect.v1", malformed, strlen(malformed)));
    open_retry();
    pause_ms(350);
    assert(connections == 10 && d->retry == BT_RETRY_OFF);
    click(0);
    click(BT_RECONNECT);
    WAIT(!state->pending);
    assert(state->failure && d->retry == BT_RETRY_OFF);
    g_autofree char * after = pgs_read_data("bluetooth-reconnect.v1");
    assert(after && !strcmp(after, malformed));
    bt->backend->close(state);
}

static void fixture_attribute(const char * dir, const char * name, const char * value)
{
    g_autofree char * path = g_build_filename(dir, name, NULL);
    if(value)
        assert(g_file_set_contents(path, value, -1, NULL));
    else
        assert(!g_remove(path));
}

static void exercise_hid(const char * tmp)
{
    g_autofree char * event = g_build_filename(tmp, "event73", NULL);
    g_autofree char * dir   = g_build_filename(event, "device", NULL);
    g_autofree char * id    = g_build_filename(dir, "id", NULL);
    g_autofree char * caps  = g_build_filename(dir, "capabilities", NULL);
    assert(!g_mkdir_with_parents(id, 0700) && !g_mkdir(caps, 0700));
    const char * local = "02:00:00:00:00:01";
    bluez_peer_t peer  = {.address = "02:00:00:00:01:02", .type = BT_KEYBOARD};
    fixture_attribute(dir, "id/bustype", "0003\n");
    fixture_attribute(dir, "phys", local);
    fixture_attribute(dir, "uniq", peer.address);
    fixture_attribute(dir, "capabilities/ev", "120013\n");
    fixture_attribute(dir, "capabilities/key", "ff 50000000\n");
    assert(strstr(bluez_input_status(local, &peer), "未确认"));
    fixture_attribute(dir, "id/bustype", "0005\n");
    assert(strstr(bluez_input_status(local, &peer), "键盘"));
    assert(strstr(bluez_input_status("02:00:00:00:00:02", &peer), "未确认"));
    fixture_attribute(dir, "uniq", "02:00:00:00:01:03");
    assert(strstr(bluez_input_status(local, &peer), "未确认"));
    fixture_attribute(dir, "uniq", peer.address);
    peer.type = BT_MOUSE;
    assert(strstr(bluez_input_status(local, &peer), "未确认"));
    fixture_attribute(dir, "capabilities/ev", "17");
    fixture_attribute(dir, "capabilities/key", sizeof(unsigned long) == 8 ? "10000 0 0 0 0" : "10000 0 0 0 0 0 0 0 0");
    fixture_attribute(dir, "capabilities/rel", "103");
    assert(strstr(bluez_input_status(local, &peer), "鼠标"));
    fixture_attribute(dir, "capabilities/rel", NULL);
    assert(strstr(bluez_input_status(local, &peer), "未确认"));
    fixture_attribute(dir, "capabilities/ev", NULL);
    fixture_attribute(dir, "capabilities/key", NULL);
    fixture_attribute(dir, "id/bustype", NULL);
    fixture_attribute(dir, "phys", NULL);
    fixture_attribute(dir, "uniq", NULL);
    assert(!g_rmdir(caps) && !g_rmdir(id) && !g_rmdir(dir) && !g_rmdir(event));
    assert(strstr(bluez_input_status(local, &peer), "未确认"));
}

int main(int argc, char ** argv)
{
    retry_test                  = argc == 2 && g_str_has_prefix(argv[1], "--retry");
    rockchip                    = argc == 2 && g_str_has_suffix(argv[1], "-rockchip");
    g_autofree char * tmp       = g_dir_make_tmp("setting-bt-XXXXXX", NULL);
    g_autofree char * root_path = g_get_current_dir();
    assert(tmp && g_setenv("PGS_DATA_DIR", tmp, TRUE) && g_setenv("PGS_SHARE_DIR", root_path, TRUE));
    assert(pgs_paths_init("setting"));
    assert(g_setenv("PGS_BT_INPUT_FIXTURE", tmp, TRUE));
    exercise_hid(tmp);
    assert(!strcmp(bt_type_name(BT_HEADSET), "耳机"));
    assert(!strcmp(bt_type_name(BT_HEADSET), bt_type_name(BT_HEADPHONES)));
    g_autoptr(GTestDBus) bus = g_test_dbus_new(G_TEST_DBUS_NONE);
    g_test_dbus_up(bus);
    const char * address = g_test_dbus_get_bus_address(bus);
    assert(g_setenv("PGS_BT_FIXTURE", address, TRUE));
    service = g_dbus_connection_new_for_address_sync(
        address, G_DBUS_CONNECTION_FLAGS_AUTHENTICATION_CLIENT | G_DBUS_CONNECTION_FLAGS_MESSAGE_BUS_CONNECTION, NULL,
        NULL, NULL);
    assert(service);
    const char * addr     = rockchip ? "<arg name='ADDR_TYPE' type='s' direction='in'/>" : "";
    g_autofree char * xml = g_strdup_printf(
        "<node><interface name='" MANAGER "'><method name='GetManagedObjects'>"
        "<arg type='a{oa{sa{sv}}}' direction='out'/></method></interface>"
        "<interface name='" BLUEZ_ADAPTER "'><method name='StartDiscovery'/><method name='StopDiscovery'/>"
        "<method name='RemoveDevice'><arg type='o'/></method>"
        "<property name='Powered' type='b' access='readwrite'/>"
        "<property name='Discoverable' type='b' access='readwrite'/>"
        "<property name='Alias' type='s' access='readwrite'/></interface>"
        "<interface name='org.bluez.AgentManager1'>"
        "<method name='RegisterAgent'><arg type='o'/><arg type='s'/></method>"
        "<method name='UnregisterAgent'><arg type='o'/></method></interface>"
        "<interface name='" BLUEZ_DEVICE "'><method name='Pair'/><method name='CancelPairing'>%s</method>"
        "<method name='ConnectProfile'><arg type='s'/></method>"
        "<method name='Connect'>%s</method><method name='Disconnect'>%s</method></interface></node>",
        addr, addr, addr);
    g_autoptr(GDBusNodeInfo) info = g_dbus_node_info_new_for_xml(xml, NULL);
    assert(info);
    static const GDBusInterfaceVTable table = {.method_call = method, .set_property = set};
    guint root    = g_dbus_connection_register_object(service, "/", info->interfaces[0], &table, NULL, NULL, NULL);
    guint adapter = g_dbus_connection_register_object(service, ADAPTER, info->interfaces[1], &table, NULL, NULL, NULL);
    guint manager =
        g_dbus_connection_register_object(service, "/org/bluez", info->interfaces[2], &table, NULL, NULL, NULL);
    guint dev = g_dbus_connection_register_object(service, TARGET, info->interfaces[3], &table, NULL, NULL, NULL);
    assert(root && adapter && manager && dev);
    if(retry_test)
        exercise_retry();
    else if(rockchip || (argc == 2 && !strcmp(argv[1], "--audio")))
        exercise_audio();
    else
        exercise();
    g_dbus_connection_unregister_object(service, dev);
    g_dbus_connection_unregister_object(service, manager);
    g_dbus_connection_unregister_object(service, adapter);
    g_dbus_connection_unregister_object(service, root);
    g_dbus_connection_close_sync(service, NULL, NULL);
    g_object_unref(service);
    g_test_dbus_down(bus);
    g_autofree char * apps   = g_build_filename(tmp, "apps", NULL);
    g_autofree char * policy = g_build_filename(pgs_paths()->data, "bluetooth-reconnect.v1", NULL);
    g_remove(policy);
    g_remove(pgs_paths()->config);
    assert(!g_rmdir(pgs_paths()->data) && !g_rmdir(apps) && !g_rmdir(tmp));
    return 0;
}
