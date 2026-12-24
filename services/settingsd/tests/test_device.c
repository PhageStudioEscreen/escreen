#include "pgs_settings.h"
#include "wire.h"
#include "settings_model.h"
#include "menus/display/display.h"
#include "menus/display/dim/option.h"
#include "menus/display/timeout/option.h"

#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

static settings_model_t m;

static void wait_idle(void)
{
    for(int i = 0; i < 1500; i++) {
        settings_tick(&m, 5);
        if(m.data.preferences.available && !m.data.preferences.busy) return;
        usleep(5000);
    }
    fprintf(stderr, "Timed out: %s\n", m.data.preferences.notice);
    abort();
}

static pgs_settings_event_t next_event(pgs_settings_t * c)
{
    pgs_settings_event_t e;
    for(int i = 0; i < 1500; i++) {
        if(pgs_settings_poll(c, &e)) return e;
        usleep(5000);
    }
    abort();
}

static void open_page(settings_page_t page)
{
    assert(m.page == PAGE_HOME);
    for(int i = 0; i < HOME_COUNT; i++) {
        if(settings_home[i] != page) continue;
        assert(settings_select(&m, i) && settings_input(&m, NAV_ENTER) && m.page == page);
        return;
    }
    abort();
}

static void check_levels(int normal, int dim)
{
    assert(settings_number(&m, KEY_DISPLAY_BRIGHTNESS) == normal);
    assert(settings_number(&m, KEY_DISPLAY_DIM_LEVEL) == dim);
}

static void check_presets(int field, const settings_item_t * item)
{
    uint32_t seconds;
    for(unsigned i = 0; i <= item->maximum; i++) {
        assert(pref_seconds(field, i, &seconds) && seconds == item->durations[i].seconds);
        assert(pref_preset(field, seconds) == (int)i);
    }
    assert(!pref_seconds(field, item->maximum + 1, &seconds));
}

static void exercise(void)
{
    check_presets(PREF_DIM_TIMEOUT, &dim_option);
    check_presets(PREF_OFF_TIMEOUT, &timeout_option);
    settings_init(&m);
    wait_idle();
    assert(m.battery_internal && m.mic_filter.loaded);
    pgs_settings_t * observer  = pgs_settings_open();
    pgs_settings_event_t event = next_event(observer);
    assert(event.snapshot.prefs.revision == 1);
    assert(event.snapshot.display.valid && !strcmp(event.snapshot.display.status, "PreferencesOnly"));
    open_page(PAGE_DISPLAY);
    check_levels(65, 20);
    for(int i = 0; i < 3; i++) assert(settings_input(&m, NAV_LEFT));
    check_levels(50, 15);
    settings_tick(&m, 490);
    assert(!pgs_settings_poll(observer, &event));
    /* Leaving the page flushes even before the last debounce interval. */
    assert(settings_input(&m, NAV_BACK));
    assert(m.page == PAGE_HOME && m.data.preferences.busy);
    wait_idle();
    event = next_event(observer);
    assert(!event.job && event.snapshot.prefs.revision == 2 && event.snapshot.prefs.value[PREF_DIM] == 15);
    open_page(PAGE_DISPLAY);
    assert(display_set_level(&m, DISPLAY_BRIGHTNESS, 5));
    settings_flush(&m);
    wait_idle();
    check_levels(5, 2);
    /* A new edit while the previous request is outstanding must survive. */
    assert(display_set_level(&m, DISPLAY_BRIGHTNESS, 30));
    settings_flush(&m);
    assert(display_set_level(&m, DISPLAY_BRIGHTNESS, 65));
    settings_flush(&m);
    wait_idle();
    check_levels(65, 20);
    assert(settings_change(&m, KEY_DISPLAY_TIMEOUT, 4));
    assert(settings_change(&m, KEY_DISPLAY_DIM, 8));
    settings_flush(&m);
    wait_idle();
    assert(settings_number(&m, KEY_DISPLAY_TIMEOUT) == 4 && settings_number(&m, KEY_DISPLAY_DIM) == 8);
    assert(settings_input(&m, NAV_BACK));
    open_page(PAGE_SOUND);
    assert(sound_set_volume(&m, 0));
    assert(settings_change(&m, KEY_SOUND_MUTE, 1));
    assert(settings_change(&m, KEY_SOUND_KEYS, 1));
    assert(settings_change(&m, KEY_SOUND_SYSTEM, 0));
    wait_idle();
    assert(!settings_number(&m, KEY_SOUND_VOLUME) && settings_number(&m, KEY_SOUND_MUTE));
    assert(settings_number(&m, KEY_SOUND_KEYS) && !settings_number(&m, KEY_SOUND_SYSTEM));
    assert(settings_input(&m, NAV_BACK));
    open_page(PAGE_BATTERY);
    assert(battery_set_warning(&m, 3) && settings_change(&m, KEY_BATTERY_SAVER, 1));
    wait_idle();
    assert(settings_number(&m, KEY_BATTERY_WARNING) == 3);
    assert(settings_input(&m, NAV_BACK));
    open_page(PAGE_MORE);
    assert(settings_select(&m, 3) && settings_input(&m, NAV_ENTER) && m.page == PAGE_SYSTEM);
    assert(settings_input(&m, NAV_ENTER) && m.system.confirm == SYSTEM_CANCEL);
    assert(settings_input(&m, NAV_ENTER) && !m.system.confirm && !m.data.preferences.busy);
    assert(settings_input(&m, NAV_ENTER));
    /* Change from another writer invalidates the open confirmation. */
    pgs_settings_t * writer = pgs_settings_open();
    event                   = next_event(writer);
    assert(event.snapshot.prefs.value[PREF_OFF_TIMEOUT] == 1800 && event.snapshot.prefs.value[PREF_WARNING] == 30);
    preferences_t p      = event.snapshot.prefs;
    p.value[PREF_VOLUME] = 55;
    assert(pgs_settings_apply(writer, &event.snapshot, &p, PREF_BIT(PREF_VOLUME)));
    event = next_event(writer);
    assert(event.job && event.result == PGS_SETTINGS_OK);
    for(int i = 0; i < 1000 && settings_number(&m, KEY_SOUND_VOLUME) != 55; i++) {
        settings_tick(&m, 1);
        usleep(1000);
    }
    assert(m.system.confirm == SYSTEM_CANCEL && settings_number(&m, KEY_SOUND_VOLUME) == 55);
    assert(settings_input(&m, NAV_RIGHT) && settings_input(&m, NAV_ENTER));
    wait_idle();
    assert(m.system.result == SYSTEM_FAILED && settings_number(&m, KEY_SOUND_VOLUME) == 55);
    assert(m.data.preferences.failed);
    assert(settings_input(&m, NAV_ENTER) && settings_input(&m, NAV_RIGHT) && settings_input(&m, NAV_ENTER));
    assert(m.system.result == SYSTEM_PENDING && m.system.job);
    wait_idle();
    assert(m.system.result == SYSTEM_DONE && settings_number(&m, KEY_SOUND_VOLUME) == 45);
    /* A successful reset must clear the prior conflict, not block MENU. */
    assert(!m.data.preferences.failed && !m.data.preferences.busy && !m.data.preferences.notice);
    assert(settings_number(&m, KEY_DISPLAY_TIMEOUT) == 1 && settings_number(&m, KEY_BATTERY_WARNING) == 2);
    check_levels(65, 20);
    pgs_settings_close(writer);
    pgs_settings_close(observer);
    m.backend->close(&m.data);
}

static void battery_during_edit(void)
{
    settings_init(&m);
    wait_idle();
    open_page(PAGE_DISPLAY);
    check_levels(65, 20);
    assert(display_set_level(&m, DISPLAY_BRIGHTNESS, 50));
    check_levels(50, 15);
    /* Pause the debounce clock while the independent hardware clock
     * crosses a dim deadline and a different battery sample arrives. */
    puts("draft");
    fflush(stdout);
    for(int i = 0; i < 1000 && settings_number(&m, KEY_BATTERY_LEVEL) != 72; i++) {
        settings_tick(&m, 0);
        usleep(5000);
    }
    assert(m.data.battery.level_reported && settings_number(&m, KEY_BATTERY_LEVEL) == 72);
    assert(m.data.preferences.busy && !m.data.preferences.failed);
    check_levels(50, 15);
    settings_flush(&m);
    wait_idle();
    assert(!m.data.preferences.failed);
    check_levels(50, 15);
    assert(settings_input(&m, NAV_BACK));
    open_page(PAGE_MORE);
    assert(settings_select(&m, 3) && settings_input(&m, NAV_ENTER) && m.page == PAGE_SYSTEM);
    assert(settings_input(&m, NAV_ENTER) && m.system.confirm == SYSTEM_CANCEL);
    puts("confirm");
    fflush(stdout);
    for(int i = 0; i < 1000 && settings_number(&m, KEY_BATTERY_LEVEL) != 81; i++) {
        settings_tick(&m, 5);
        usleep(5000);
    }
    assert(settings_number(&m, KEY_BATTERY_LEVEL) == 81 && m.system.confirm == SYSTEM_CANCEL);
    assert(settings_input(&m, NAV_RIGHT) && settings_input(&m, NAV_ENTER));
    wait_idle();
    assert(m.system.result == SYSTEM_DONE);
    check_levels(65, 20);
    assert(settings_number(&m, KEY_BATTERY_LEVEL) == 81);
    m.backend->close(&m.data);
}

static void battery_projection(void)
{
    settings_init(&m);
    wait_idle();
    open_page(PAGE_BATTERY);
    for(int i = 0; i < 600 && !m.data.battery.level_reported; i++) {
        settings_tick(&m, 5);
        usleep(5000);
    }
    char text[SETTINGS_SUMMARY_SIZE];
    assert(!m.battery_internal && m.data.battery.level_reported);
    assert(!strcmp(settings_summary(&m, text), "共享 · 约 80% · 状态未知"));
    assert(!settings_can_edit(&m, KEY_BATTERY_SAVER));
    settings_tick(&m, 5);
    puts("battery ready");
    fflush(stdout);
    for(int i = 0; i < 600 && settings_number(&m, KEY_BATTERY_LEVEL) != 95; i++) {
        settings_tick(&m, 5);
        usleep(5000);
    }
    assert(!strcmp(settings_summary(&m, text), "共享 · 90% 以上 · 充电中"));
    assert(settings_input(&m, NAV_BACK));
    open_page(PAGE_KEYBOARD);
    assert(settings_input(&m, NAV_ENTER));
    for(int i = 0; i < 600 && !m.keyboard.info.has_escreen_version; i++) {
        settings_tick(&m, 5);
        usleep(5000);
    }
    assert(m.keyboard.info.has_escreen_version && m.keyboard.info.escreen_version == 1);
    assert(settings_input(&m, NAV_RIGHT));
    puts("battery updated");
    fflush(stdout);
    for(int i = 0; i < 600 && (m.data.battery.level_reported || m.keyboard.info.has_escreen_version); i++) {
        settings_tick(&m, 5);
        usleep(5000);
    }
    assert(!m.data.battery.level_reported && !m.keyboard.info.has_escreen_version);
    assert(m.keyboard.page == KEYBOARD_LINK && !m.data.preferences.failed);
    m.backend->close(&m.data);
}

static void burst(const char * epoch, uint64_t generation)
{
    g_autoptr(GDBusConnection) bus = settings_connect(NULL);
    assert(bus);
    unsigned sent = 0, denied = 0;
    for(int i = 0; i < 24; i++) {
        g_autoptr(GError) error = NULL;
        g_autoptr(GVariant) reply =
            g_dbus_connection_call_sync(bus, SETTINGS_BUS, SETTINGS_OBJECT, SETTINGS_BUS, "RequestKeyboardRefresh",
                                        g_variant_new("(sts)", epoch, generation, "details"), G_VARIANT_TYPE("()"),
                                        G_DBUS_CALL_FLAGS_NONE, 2000, NULL, &error);
        if(reply)
            sent++;
        else {
            g_autofree char * name = g_dbus_error_get_remote_error(error);
            assert(name && !strcmp(name, SETTINGS_ERROR "NotReady"));
            denied++;
        }
    }
    assert(sent && denied);
}

int main(int argc, char ** argv)
{
    assert(getenv("PGS_TEST_BUS_ADDRESS"));
    if(argc == 1)
        exercise();
    else if(argc == 4 && !strcmp(argv[1], "burst"))
        burst(argv[2], g_ascii_strtoull(argv[3], NULL, 10));
    else if(!strcmp(argv[1], "mixed"))
        battery_during_edit();
    else if(!strcmp(argv[1], "battery"))
        battery_projection();
    else if(!strcmp(argv[1], "restart")) {
        pgs_settings_t * c         = pgs_settings_open();
        pgs_settings_event_t first = next_event(c);
        assert(first.snapshot.has_values);
        puts("watching");
        fflush(stdout);
        pgs_settings_event_t absent = next_event(c);
        assert(absent.result == PGS_SETTINGS_OFFLINE);
        puts("offline");
        fflush(stdout);
        pgs_settings_event_t fresh = next_event(c);
        assert(fresh.snapshot.has_values && strcmp(first.snapshot.epoch, fresh.snapshot.epoch));
        assert(pgs_settings_reset(c, &first.snapshot));
        assert(next_event(c).result == PGS_SETTINGS_CONFLICT);
        pgs_settings_close(c);
    } else {
        settings_init(&m);
        wait_idle();
        assert(settings_change(&m, KEY_SOUND_MUTE, 1));
        wait_idle();
        assert(m.data.preferences.failed && settings_number(&m, KEY_SOUND_MUTE));
        m.backend->close(&m.data);
    }
    return 0;
}
