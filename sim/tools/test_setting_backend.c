/* This binary links the real menu controllers with a test provider only.
 * No LVGL, device, or built-in mock objects are linked. */
#include <assert.h>
#include <string.h>

#include "settings_model.h"
#include "menus/display/display.h"

static settings_model_t m;
static int writes;
static bool reject;

static void load(settings_data_t * data)
{
    data->values[KEY_DISPLAY_BRIGHTNESS].number = 30;
    data->values[KEY_USB_ENABLED].number        = 1;
    data->values[KEY_USB_TETHERING].number      = 1;
    data->values[KEY_USB_STATUS].text           = "未连接";
}

static bool poll_values(settings_data_t * data, uint32_t elapsed_ms)
{
    (void)elapsed_ms;
    data->battery.level_reported              = true;
    data->values[KEY_BATTERY_LEVEL].number    = 32;
    data->values[KEY_BATTERY_CHARGING].number = CHARGE_IDLE;
    return true;
}

static bool write_value(settings_data_t * data, setting_id_t key, uint8_t value)
{
    assert(key == KEY_DISPLAY_BRIGHTNESS || key == KEY_USB_ADB || key == KEY_USB_ENABLED || key == KEY_SOUND_VOLUME ||
           key == KEY_SOUND_MUTE);
    writes++;
    if(reject) return false;
    data->values[key].number = value;
    return true;
}

static void init_wifi(wifi_snapshot_t * s)
{
    static const settings_network_t network = {.ssid = "Test AP", .secure = true, .band = "5 GHz", .channel = 40};
    *s = (wifi_snapshot_t){.networks = &network, .network_count = 1, .enabled = true, .connected = -1, .last = -1};
}

static void scan(wifi_snapshot_t * s)
{
    s->flow.op = WIFI_SCANNING;
}

static void join(wifi_snapshot_t * s, int id, const char * password)
{
    assert(id == 0 && !strcmp(password, "test-only"));
    s->flow = (wifi_flow_t){.op = WIFI_JOINING, .id = id, .count = 1, .steps = {STEP_ASSOCIATE}};
}

static wifi_update_t poll(wifi_snapshot_t * s, uint32_t elapsed_ms)
{
    assert(elapsed_ms == 7);
    if(s->flow.op == WIFI_SCANNING) {
        s->visible_count = 2; /* two observations of the same stable ID */
        s->visible[0] = s->visible[1] = 0;
    } else if(s->flow.op == WIFI_JOINING) {
        s->connected           = s->flow.id;
        s->saved[s->connected] = true;
    } else
        return WIFI_NO_CHANGE;
    s->flow = (wifi_flow_t){0};
    return WIFI_SNAPSHOT;
}

static const wifi_backend_t wifi                  = {.init = init_wifi, .scan = scan, .join = join, .poll = poll};
const settings_backend_t settings_default_backend = {
    .load = load, .write = write_value, .poll = poll_values, .wifi = &wifi};

static void key(settings_key_t k)
{
    assert(settings_input(&m, k));
}

static void open_page(settings_page_t page)
{
    assert(m.page == PAGE_HOME);
    int i = 0;
    while(i < HOME_COUNT && settings_home[i] != page) i++;
    assert(settings_select(&m, i));
    key(NAV_ENTER);
    assert(m.page == page);
}

int main(void)
{
    settings_init(&m);
    open_page(PAGE_BATTERY);
    assert(battery_level(&m) < 0 && settings_tick(&m, 7));
    assert(battery_level(&m) == 30 && !strcmp(battery_charge_text(&m), "未充电"));
    key(NAV_ENTER);
    key(NAV_RIGHT);
    assert(m.page == PAGE_BATTERY && !writes);
    key(NAV_BACK);
    open_page(PAGE_DISPLAY);
    reject = true;
    key(NAV_RIGHT);
    assert(!m.editing && m.write_failed && writes == 1 && settings_number(&m, KEY_DISPLAY_BRIGHTNESS) == 30);
    reject = false;
    key(NAV_RIGHT);
    assert(!m.editing && !m.write_failed && writes == 2 && m.data.values[KEY_DISPLAY_BRIGHTNESS].number == 35);
    key(NAV_DOWN);
    assert(m.tile == DISPLAY_OFF_TIME && writes == 2);
    key(NAV_BACK);

    open_page(PAGE_USB);
    char scratch[SETTINGS_SUMMARY_SIZE];
    assert(!strcmp(settings_summary(&m, scratch), "未连接"));
    assert(usb_network_enabled(&m) && !usb_can_configure(&m)); /* optional network provider not installed */
    assert(!settings_select(&m, USB_CONFIG));
    key(NAV_UP);
    assert(m.usb.focus == USB_SHARE); /* skip unavailable configuration */
    assert(settings_select(&m, USB_DEBUG));
    reject = true;
    key(NAV_ENTER);
    assert(m.write_failed && writes == 3 && !settings_number(&m, KEY_USB_ADB));
    reject = false;
    key(NAV_ENTER);
    assert(!m.write_failed && writes == 4 && settings_number(&m, KEY_USB_ADB) == 1);
    key(NAV_LEFT);
    reject = true;
    key(NAV_ENTER);
    assert(m.write_failed && writes == 5 && usb_enabled(&m) && settings_number(&m, KEY_USB_ADB));
    reject = false;
    key(NAV_ENTER);
    assert(!m.write_failed && writes == 6 && !usb_enabled(&m) && settings_number(&m, KEY_USB_ADB));
    reject = true;
    key(NAV_ENTER);
    assert(m.write_failed && writes == 7 && !usb_enabled(&m) && !settings_select(&m, USB_DEBUG));
    reject = false;
    key(NAV_ENTER);
    assert(!m.write_failed && writes == 8 && usb_enabled(&m) && settings_number(&m, KEY_USB_ADB));
    key(NAV_BACK);

    open_page(PAGE_SOUND);
    assert(!m.bt.backend && sound_current_output(&m) == SOUND_LOCAL);
    reject = true;
    key(NAV_RIGHT);
    assert(m.write_failed && writes == 9 && !settings_number(&m, KEY_SOUND_VOLUME));
    assert(settings_select(&m, SOUND_MUTE));
    key(NAV_ENTER);
    assert(m.write_failed && writes == 10 && !settings_number(&m, KEY_SOUND_MUTE));
    reject = false;
    key(NAV_ENTER);
    assert(!m.write_failed && writes == 11 && settings_number(&m, KEY_SOUND_MUTE));
    assert(settings_select(&m, SOUND_OUTPUT));
    key(NAV_ENTER);
    assert(m.sound.picking && m.sound.count == 1 && m.sound.focus == SOUND_LOCAL);
    assert(!settings_select(&m, 0) && !settings_select(&m, SOUND_LOCAL + 1));
    key(NAV_SCAN);
    key(NAV_DOWN);
    key(NAV_ENTER);
    assert(!m.sound.picking && !m.write_failed && m.tile == SOUND_OUTPUT);
    key(NAV_BACK);

    open_page(PAGE_WLAN);
    assert(m.wifi.count == 0 && m.wifi.cursor == 0);
    assert(!settings_tick(&m, 7)); /* unrelated updates do not redraw WLAN */
    key(NAV_SCAN);
    assert(settings_tick(&m, 7));
    assert(m.wifi.count == 1 && m.wifi.group_size[WIFI_NEARBY] == 1);
    key(NAV_RIGHT);
    key(NAV_ENTER);
    key(NAV_ENTER);
    assert(m.wifi.password && settings_wifi_submit_password(&m.wifi, "test-only"));
    assert(settings_tick(&m, 7) && !m.wifi.details);
    assert(!strcmp(settings_summary(&m, scratch), "Test AP"));
    assert(m.wifi.group_size[WIFI_CURRENT] == 1 && m.wifi.group_size[WIFI_NEARBY] == 0);
    return 0;
}
