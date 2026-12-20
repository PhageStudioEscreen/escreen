/* Run with the other settings tests; no Bluetooth adapter or LVGL required. */
#include <assert.h>
#include <stdio.h>
#include <string.h>
#include "settings_model.h"

static settings_model_t m;
static settings_bt_t * const b = &m.bt;
static bt_snapshot_t * const s = &m.bt.state;

static void key(settings_key_t k)
{
    assert(settings_input(&m, k));
}

static void enter(void)
{
    settings_init(&m);
    int i = 0;
    while(i < HOME_COUNT && settings_home[i] != PAGE_BT) i++;
    assert(settings_select(&m, i));
    key(NAV_ENTER);
    assert(m.page == PAGE_BT && s->enabled && b->page == BT_LIST);
}

static int row(int id)
{
    for(int i = 0; i < b->count; i++)
        if(b->rows[i].id == id) return i;
    return -1;
}

static void click(int id)
{
    assert(settings_select(&m, id));
    key(NAV_ENTER);
}

static void stage(void)
{
    uint32_t left = s->flow.duration_ms - s->flow.elapsed_ms;
    assert(left > 0);
    bool countdown = s->flow.waiting && left > 1000;
    assert(settings_tick(&m, left - 1) == countdown);
    assert(settings_tick(&m, 1));
}

static void finish(void)
{
    assert(s->flow.count);
    while(s->flow.step < s->flow.count) {
        assert(!s->flow.waiting && !s->flow.failed);
        stage();
    }
    assert(b->page == BT_LIST);
    stage();
    assert(s->flow.op == BT_IDLE);
}

static void check_listing(void)
{
    enter();
    assert(b->rows[0].group == BT_ACTIVE && b->rows[1].group == BT_SAVED);
    assert(b->device_count == 22 && b->uncommon == 13 && row(BT_MORE) == 9);
    assert(!settings_select(&m, 1)); /* only on the subpage */
    assert(s->devices[b->rows[2].id].type == BT_KEYBOARD);
    assert(s->devices[b->rows[3].id].type == BT_MOUSE);
    assert(s->devices[b->rows[4].id].type == BT_HEADPHONES);
    key(NAV_UP);
    assert(b->focus == BT_REFRESH);
    key(NAV_UP);
    assert(b->focus == BT_MORE);
    key(NAV_ENTER);
    assert(b->page == BT_UNCOMMON_LIST && b->top == 0 && b->count == 13 && b->focus == 1);
    assert(row(BT_MORE) < 0 && row(0) < 0);
    assert(!settings_select(&m, BT_POWER) && !settings_select(&m, BT_SETTINGS));
    bool seen[BT_CAPACITY] = {0};
    for(int i = 0; i < b->count; i++) {
        int id = b->rows[i].id;
        assert(id >= 0 && id < s->count && !seen[id]);
        assert(bt_priority(s->devices[id].type) == BT_UNCOMMON);
        seen[id] = true;
    }
    click(8); /* broadcast-only */
    key(NAV_ENTER);
    assert(b->page == BT_UNCOMMON_LIST && s->flow.op == BT_IDLE && !s->devices[8].paired);
    assert(b->focus == 8 && b->top > 0);
    int top = b->top;
    click(8);
    key(NAV_BACK);
    assert(b->page == BT_UNCOMMON_LIST && b->focus == 8 && b->top == top);
    key(NAV_BACK);
    assert(b->page == BT_LIST && b->focus == BT_MORE && row(8) < 0);
    assert(b->top == b->count - BT_VISIBLE_ROWS);
    key(NAV_UP);
    int keep = b->focus;
    key(NAV_LEFT);
    key(NAV_SCAN);
    assert(s->flow.op == BT_SCANNING && s->devices[2].visible);
    assert(!settings_tick(&m, 700));
    key(NAV_SCAN);
    assert(s->flow.elapsed_ms == 700);
    stage();
    key(NAV_RIGHT);
    assert(b->focus == BT_SETTINGS);
    key(NAV_RIGHT);
    assert(b->focus == keep && !s->devices[2].visible && row(2) >= 0 && row(9) >= 0);
    click(2);
    assert(b->action == BT_UNPAIR);
    key(NAV_BACK);
    key(NAV_SCAN);
    key(NAV_BACK);
    assert(s->flow.op == BT_IDLE && s->scan_generation == 1 && m.page == PAGE_BT);
    key(NAV_SCAN);
    stage();
    assert(s->devices[2].visible && row(9) < 0 && b->focus == 2);
}

static void check_pairing(void)
{
    enter();
    click(6); /* keyboard requires confirmation */
    key(NAV_ENTER);
    assert(s->flow.op == BT_PAIR && s->flow.count == 4);
    stage();
    assert(s->flow.waiting && s->flow.code < 1000000);
    key(NAV_BACK);
    assert(!s->devices[6].paired && s->devices[0].connected && b->page == BT_DETAIL);
    key(NAV_ENTER);
    stage();
    stage();
    assert(s->flow.failed && !s->devices[6].paired);
    key(NAV_ENTER);
    stage();
    assert(s->flow.waiting);
    key(NAV_ENTER);
    assert(settings_tick(&m, 1)); /* redraw the next stage without resetting the arc */
    assert(!s->flow.waiting && s->flow.steps[s->flow.step] == BT_BOND);
    finish();
    assert(s->devices[6].paired && s->devices[6].connected && b->focus == 6);
    click(5); /* mouse */
    key(NAV_ENTER);
    finish();
    click(3); /* headset */
    key(NAV_ENTER);
    finish();
    assert(s->devices[0].connected && s->devices[3].connected && s->devices[5].connected);
    assert(b->top == 0);
    char scratch[SETTINGS_SUMMARY_SIZE];
    assert(!strcmp(settings_summary(&m, scratch), "4 台已连接"));
    click(6);
    key(NAV_ENTER);
    assert(s->flow.op == BT_DISCONNECT);
    finish();
    assert(!s->devices[6].connected && s->devices[6].paired && b->rows[row(6)].group == BT_SAVED);
    click(6);
    key(NAV_ENTER);
    assert(s->flow.op == BT_CONNECT && s->flow.count == 2);
    finish();
    click(6);
    click(BT_UNPAIR);
    assert(b->confirm && s->devices[6].paired);
    key(NAV_BACK);
    assert(b->page == BT_DETAIL && !b->confirm);
    key(NAV_ENTER);
    key(NAV_ENTER);
    stage();
    key(NAV_BACK); /* even halfway through a forget, cancellation is atomic */
    assert(s->devices[6].connected && s->devices[6].paired);
    key(NAV_ENTER);
    key(NAV_ENTER);
    finish();
    assert(!s->devices[6].paired && !s->devices[6].connected && s->devices[0].connected);
    assert(b->rows[row(6)].group == BT_NEARBY);
}

static void check_audio_output(void)
{
    enum { KEYBOARD = 0, HEADSET = 3, SPEAKER = 7 };
    char status[SETTINGS_SUMMARY_SIZE];
    enter();
    assert(s->audio_output == BT_SYSTEM_AUDIO && !strcmp(bt_output_name(b), "系统声卡"));
    click(KEYBOARD);
    assert(!settings_select(&m, BT_AUDIO));
    key(NAV_BACK);
    click(HEADSET);
    assert(!settings_select(&m, BT_AUDIO)); /* not connected */
    key(NAV_ENTER);
    stage();
    assert(s->audio_output == BT_SYSTEM_AUDIO);
    finish();
    assert(s->audio_output == HEADSET);
    click(SPEAKER);
    key(NAV_ENTER);
    finish();
    assert(s->audio_output == HEADSET); /* second link cannot steal playback */
    click(SPEAKER);
    assert(b->action == BT_AUDIO);
    key(NAV_ENTER);
    assert(s->devices[HEADSET].connected && s->devices[SPEAKER].connected);
    assert(s->audio_output == SPEAKER && !strcmp(bt_output_name(b), s->devices[SPEAKER].name));
    assert(strstr(settings_pages[PAGE_SOUND]->status(&m, status), s->devices[SPEAKER].name));
    b->backend->set_audio_output(s, KEYBOARD);
    assert(s->audio_output == SPEAKER);
    click(BT_AUDIO);
    assert(s->audio_output == BT_SYSTEM_AUDIO && s->devices[SPEAKER].connected);
    assert(strstr(settings_pages[PAGE_SOUND]->status(&m, status), "系统声卡"));
    key(NAV_ENTER);
    key(NAV_RIGHT);
    assert(b->action == BT_UNPAIR);
    key(NAV_LEFT);
    assert(b->action == BT_AUDIO);
    key(NAV_LEFT);
    assert(b->action == BT_PRIMARY);
    key(NAV_ENTER);
    key(NAV_BACK);
    assert(s->audio_output == SPEAKER); /* cancelling disconnection */
    key(NAV_ENTER);
    finish();
    assert(s->audio_output == HEADSET && !s->devices[SPEAKER].connected);
    click(HEADSET);
    click(BT_UNPAIR);
    key(NAV_ENTER);
    finish();
    assert(s->devices[KEYBOARD].connected && s->audio_output == BT_SYSTEM_AUDIO);
    click(SPEAKER);
    key(NAV_ENTER);
    finish();
    assert(s->audio_output == SPEAKER);
    click(BT_POWER);
    finish();
    assert(!s->enabled && s->audio_output == BT_SYSTEM_AUDIO && !strcmp(bt_output_name(b), "系统声卡"));
}

static void check_local_and_uncommon(void)
{
    enter();
    click(BT_MORE);
    click(4);
    key(NAV_ENTER);
    stage();
    assert(s->flow.waiting);
    key(NAV_ENTER);
    assert(settings_tick(&m, 10000));
    assert(s->devices[4].connected && b->rows[row(4)].group == BT_ACTIVE);
    assert(b->page == BT_LIST);
    click(4);
    key(NAV_ENTER);
    finish();
    assert(b->page == BT_LIST && b->rows[row(4)].group == BT_SAVED);
    assert(!settings_select(&m, BT_NAME) && !settings_select(&m, BT_DISCOVERABLE));
    key(NAV_LEFT);
    assert(b->focus == BT_POWER);
    key(NAV_DOWN);
    assert(b->focus == BT_SETTINGS);
    key(NAV_ENTER);
    assert(b->page == BT_LOCAL && b->action == BT_NAME && s->enabled);
    assert(!settings_select(&m, BT_POWER));
    key(NAV_ENTER);
    key(NAV_BACK);
    assert(b->page == BT_LOCAL && b->action == BT_NAME);
    key(NAV_ENTER);
    assert(b->page == BT_EDIT_NAME && !bt_save_name(b, "   ") && !bt_save_name(b, "1234567890123456789012345"));
    assert(bt_save_name(b, "My Radio"));
    assert(b->page == BT_LOCAL);
    key(NAV_DOWN);
    key(NAV_ENTER);
    assert(s->discoverable);
    key(NAV_BACK);
    assert(b->page == BT_LIST && b->focus == BT_SETTINGS);
    key(NAV_RIGHT);
    assert(b->focus == 4);
    key(NAV_SCAN);
    stage();
    assert(s->discoverable && row(6) >= 0);
    click(BT_SETTINGS);
    click(BT_DISCOVERABLE);
    assert(!s->discoverable && b->page == BT_LOCAL);
    click(BT_DISCOVERABLE);
    key(NAV_BACK);
    click(BT_POWER);
    key(NAV_BACK);
    assert(s->enabled && s->discoverable && s->devices[0].connected);
    click(BT_POWER);
    finish();
    assert(!s->enabled && !s->discoverable && !s->devices[0].connected && s->devices[0].paired);
    assert(!settings_select(&m, BT_DISCOVERABLE));
    click(BT_SETTINGS);
    key(NAV_DOWN);
    assert(b->page == BT_LOCAL && b->action == BT_NAME && !settings_select(&m, BT_DISCOVERABLE));
    key(NAV_BACK);
    key(NAV_LEFT);
    key(NAV_SCAN);
    assert(!b->count && s->flow.op == BT_IDLE);
    key(NAV_ENTER);
    assert(s->enabled && s->flow.op == BT_SCANNING);
    stage();
    assert(!strcmp(s->name, "My Radio") && b->rows[row(0)].group == BT_SAVED);
    key(NAV_BACK);
    assert(m.page == PAGE_HOME);
}

static void check_device_catalog(void)
{
    enter();
    assert(!bt_device_icon(BT_OTHER) && !bt_device_icon((bt_type_t)999));
    assert(!strcmp(bt_type_name((bt_type_t)-1), "未知设备"));
    assert(!strcmp(bt_device_name(&(bt_device_t){.type = BT_OTHER}), "未知设备"));
    assert(!strcmp(bt_device_name(&(bt_device_t){.type = BT_OTHER, .address = "00:12"}), "00:12"));
    bool seen[BT_TYPE_COUNT] = {false};
    for(int i = 0; i < s->count; i++) {
        const bt_device_t * d = &s->devices[i];
        if(!d->visible) continue;
        assert((unsigned)d->type < BT_TYPE_COUNT);
        if(row(i) < 0) {
            assert(b->page == BT_LIST);
            click(BT_MORE);
        }
        seen[d->type] = true;
        assert(row(i) >= 0);
        click(i);
        assert(b->page == BT_DETAIL && b->focus == i);
        key(NAV_BACK);
        if(b->page == BT_UNCOMMON_LIST) key(NAV_LEFT);
        assert(b->page == BT_LIST);
    }
    for(int i = 0; i < BT_TYPE_COUNT; i++) {
        assert(seen[i]);
        if(i == BT_OTHER) continue;
        const char * path = bt_device_icon(i);
        assert(path);
        for(int j = 0; j < i; j++)
            if(j != BT_OTHER) assert(strcmp(path, bt_device_icon(j)));
        char filename[128];
        snprintf(filename, sizeof(filename), "resources/icons/%s", path);
        FILE * file = fopen(filename, "rb");
        unsigned char header[26];
        assert(file && fread(header, 1, sizeof(header), file) == sizeof(header));
        fclose(file);
        assert(!memcmp(header, "\x89PNG\r\n\x1a\n", 8));
        assert(!memcmp(header + 16, "\0\0\0\x60\0\0\0\x60\x08\x06", 10)); /* 96 x 96, 8-bit RGBA */
    }
}

/* A provider can publish an updated snapshot while a detail or editor
 * is open, even if the UI did not initiate the change. */
static bool publish(bt_snapshot_t * snapshot, uint32_t elapsed_ms)
{
    (void)snapshot;
    (void)elapsed_ms;
    return true;
}

static void open_category(settings_page_t page)
{
    assert(m.page == PAGE_HOME);
    int i = 0;
    while(i < HOME_COUNT && settings_home[i] != page) i++;
    click(i);
    assert(m.page == page);
}

static unsigned route_changes;

static void record_output(bt_snapshot_t * snapshot, int id)
{
    assert(snapshot->flow.op == BT_IDLE);
    assert(id == BT_SYSTEM_AUDIO || bt_can_play(snapshot, id));
    route_changes++;
    settings_default_backend.bluetooth->set_audio_output(snapshot, id);
}

static void check_sound_picker(void)
{
    enum { KEYBOARD = 0, HEADPHONES = 3, SPEAKER = 7, MIC = 18, HEADSET = 20 };
    settings_init(&m);
    open_category(PAGE_SOUND);
    click(SOUND_MUTE);
    click(SOUND_OUTPUT);
    assert(m.sound.picking && m.sound.count == 1 && m.sound.focus == SOUND_LOCAL);
    assert(!settings_select(&m, HEADPHONES) && !settings_select(&m, SPEAKER));
    assert(!settings_select(&m, SOUND_LOCAL + 1) && !sound_set_volume(&m, 90));
    key(NAV_UP);
    key(NAV_SCAN);
    assert(m.sound.focus == SOUND_LOCAL && s->flow.op == BT_IDLE && !s->scan_generation);
    key(NAV_BACK);
    key(NAV_BACK);

    /* Pairing and connection live on the Bluetooth page only. */
    open_category(PAGE_BT);
    click(HEADPHONES);
    key(NAV_ENTER);
    finish();
    click(SPEAKER);
    key(NAV_ENTER);
    finish();
    assert(s->audio_output == HEADPHONES && s->devices[SPEAKER].connected);
    key(NAV_BACK);

    /* A route-only provider is sufficient. Connected devices need not
     * advertise, and nearby/saved devices are not playback targets. */
    const bt_backend_t * original  = b->backend;
    bt_backend_t provider          = {.set_audio_output = record_output, .poll = publish};
    b->backend                     = &provider;
    route_changes                  = 0;
    s->devices[HEADPHONES].visible = false;
    s->devices[HEADSET].paired     = true;
    s->devices[MIC].connected      = true;
    open_category(PAGE_SOUND);
    click(SOUND_OUTPUT);
    assert(m.sound.count == 3 && m.sound.focus == HEADPHONES);
    assert(m.sound.ids[0] == SOUND_LOCAL && m.sound.ids[1] == HEADPHONES && m.sound.ids[2] == SPEAKER);
    assert(!settings_select(&m, HEADSET) && !settings_select(&m, KEYBOARD) && !settings_select(&m, MIC));
    key(NAV_SCAN);
    key(NAV_DOWN);
    assert(m.sound.focus == SPEAKER && !route_changes);
    key(NAV_ENTER);
    assert(!m.sound.picking && m.tile == SOUND_OUTPUT && s->audio_output == SPEAKER && route_changes == 1);
    assert(s->flow.op == BT_IDLE && s->devices[HEADPHONES].connected && s->devices[SPEAKER].connected);
    assert(settings_number(&m, KEY_SOUND_MUTE) && settings_number(&m, KEY_SOUND_VOLUME) == 45);
    click(SOUND_OUTPUT);
    click(SPEAKER);
    assert(!m.sound.picking && route_changes == 1); /* no redundant switch */
    click(SOUND_OUTPUT);
    click(SOUND_LOCAL);
    assert(s->audio_output == BT_SYSTEM_AUDIO && route_changes == 2 && s->devices[SPEAKER].connected);
    click(SOUND_OUTPUT);
    key(NAV_UP);
    assert(m.sound.focus == SPEAKER);
    key(NAV_BACK);
    assert(!m.sound.picking && s->audio_output == BT_SYSTEM_AUDIO && route_changes == 2);
    click(SOUND_OUTPUT);
    click(HEADPHONES);
    assert(s->audio_output == HEADPHONES && route_changes == 3 && s->flow.op == BT_IDLE);

    /* Losing a link between focus and confirmation must not start a
     * connection or accidentally switch to the next row. */
    click(SOUND_OUTPUT);
    key(NAV_DOWN);
    s->devices[SPEAKER].connected = false;
    key(NAV_ENTER);
    assert(m.sound.picking && m.write_failed && m.sound.focus == HEADPHONES && m.sound.count == 2);
    assert(route_changes == 3 && s->audio_output == HEADPHONES && s->flow.op == BT_IDLE);
    key(NAV_BACK);
    key(NAV_BACK);
    b->backend = original;
    open_category(PAGE_BT);
    click(BT_POWER);
    finish();
    key(NAV_BACK);
    open_category(PAGE_SOUND);
    click(SOUND_OUTPUT);
    assert(m.sound.count == 1 && m.sound.focus == SOUND_LOCAL && !settings_select(&m, HEADPHONES));
    key(NAV_SCAN);
    key(NAV_DOWN);
    key(NAV_ENTER);
    assert(!s->enabled && s->flow.op == BT_IDLE && !m.sound.picking && s->audio_output == BT_SYSTEM_AUDIO);
}

static void ignore_output(bt_snapshot_t * snapshot, int id)
{
    (void)snapshot;
    (void)id;
}

static void check_sound_changes(void)
{
    settings_init(&m);
    bt_backend_t provider     = *b->backend;
    provider.poll             = publish;
    provider.set_audio_output = ignore_output;
    b->backend                = &provider;
    s->count                  = BT_CAPACITY;
    for(int i = 0; i < BT_CAPACITY; i++)
        s->devices[i] = (bt_device_t){.type = BT_HEADSET, .connected = true, .paired = true};
    open_category(PAGE_SOUND);
    click(SOUND_OUTPUT);
    assert(m.sound.count == BT_CAPACITY + 1);
    for(int i = 0; i < BT_CAPACITY; i++) {
        key(NAV_DOWN);
        assert(m.sound.focus == i && i >= m.sound.top && i < m.sound.top + SOUND_DEVICE_ROWS);
    }
    key(NAV_ENTER);
    assert(m.write_failed && m.sound.picking && s->audio_output == BT_SYSTEM_AUDIO);
    s->audio_output = 2;
    s->count        = 4; /* focused slot disappeared */
    assert(settings_tick(&m, 10));
    assert(m.sound.focus == 2 && m.sound.top == 0 && !settings_select(&m, 31));
    s->devices[2].connected = false;
    assert(settings_tick(&m, 10));
    assert(sound_current_output(&m) == SOUND_LOCAL && m.sound.focus == SOUND_LOCAL);
    s->enabled = false;
    assert(settings_tick(&m, 10) && m.sound.count == 1 && m.sound.focus == SOUND_LOCAL);
    settings_init(&m);
}

static void check_async_changes(void)
{
    enter();
    key(NAV_SCAN);
    click(BT_SETTINGS);
    click(BT_NAME);
    assert(b->page == BT_EDIT_NAME && s->flow.op == BT_SCANNING);
    assert(!settings_tick(&m, 2000)); /* the in-progress text field survives */
    assert(s->scan_generation == 1 && s->flow.op == BT_IDLE);
    assert(bt_save_name(b, "Fixture 2"));
    key(NAV_BACK);
    assert(row(9) >= 0 && row(8) < 0);
    click(9);
    key(NAV_ENTER);
    s->devices[9].visible = false;
    assert(settings_tick(&m, 5000));
    assert(!s->devices[9].paired && !s->devices[9].connected && b->page == BT_LIST);
    assert(s->devices[0].connected && s->audio_output == BT_SYSTEM_AUDIO);

    /* The local Enter key cannot acknowledge a real keyboard's passkey. */
    click(6);
    key(NAV_ENTER);
    stage();
    s->simulated = false;
    key(NAV_ENTER);
    assert(s->flow.waiting && !s->devices[6].paired);
    key(NAV_BACK);
    key(NAV_BACK);
    s->simulated = true;

    bt_backend_t provider = *b->backend;
    provider.poll         = publish;
    b->backend            = &provider;
    click(2); /* offline saved device: the primary button must be inert */
    assert(!settings_select(&m, BT_PRIMARY));
    key(NAV_ENTER);
    assert(b->confirm);
    s->devices[2].paired = false;
    assert(settings_tick(&m, 1));
    assert(!b->confirm && b->page == BT_LIST && row(2) < 0);
    s->devices[20].paired = s->devices[20].connected = true;
    bt_rebuild(b);
    click(20);
    assert(b->action == BT_AUDIO);
    s->devices[20].connected = false;
    assert(settings_tick(&m, 1));
    assert(b->action == BT_PRIMARY && !settings_select(&m, BT_AUDIO));
    key(NAV_BACK);
    click(3);
    s->count = 0;
    assert(settings_tick(&m, 1));
    assert(b->page == BT_LIST && b->device_count == 0 && b->focus == BT_REFRESH);
    key(NAV_DOWN);
    assert(b->focus == BT_REFRESH);
    settings_init(&m);
}

static void check_uncommon_refresh(void)
{
    enter();
    click(BT_MORE);
    click(4);
    key(NAV_ENTER);
    stage();
    key(NAV_BACK); /* cancel pairing, then return to the same device */
    key(NAV_BACK);
    assert(b->page == BT_UNCOMMON_LIST && b->focus == 4);
    key(NAV_SCAN);
    stage();
    assert(b->page == BT_UNCOMMON_LIST && b->focus == 4 && row(8) == -1);
    key(NAV_SCAN);
    key(NAV_BACK);
    assert(b->page == BT_UNCOMMON_LIST && s->flow.op == BT_IDLE);
    key(NAV_LEFT);
    assert(b->page == BT_LIST && b->focus == BT_MORE);
    key(NAV_RIGHT);
    assert(b->page == BT_UNCOMMON_LIST && b->top == 0);

    for(int i = 0; i < s->count; i++) s->devices[i].visible = false;
    bt_rebuild(b);
    assert(!b->count && b->focus == BT_REFRESH);
    key(NAV_ENTER);
    key(NAV_DOWN);
    assert(!b->count && s->flow.op == BT_SCANNING);
    stage();
    assert(b->count && b->page == BT_UNCOMMON_LIST);
    key(NAV_BACK);
    assert(b->page == BT_LIST && b->focus == BT_MORE);
}

static void check_controller_limits(void)
{
    enter();
    s->count = BT_CAPACITY;
    for(int i = 0; i < BT_CAPACITY; i++) s->devices[i] = (bt_device_t){.type = BT_OTHER, .visible = true};
    bt_rebuild(b);
    assert(b->uncommon == BT_CAPACITY && b->focus == BT_MORE);
    key(NAV_ENTER);
    assert(b->page == BT_UNCOMMON_LIST && b->count == BT_CAPACITY);
    for(int i = 0; i < BT_CAPACITY; i++) {
        if(i) key(NAV_DOWN);
        assert(b->focus == i && row(i) >= b->top && row(i) < b->top + BT_VISIBLE_ROWS);
    }
    key(NAV_DOWN);
    assert(b->focus == BT_REFRESH);
    key(NAV_UP);
    assert(b->focus == BT_CAPACITY - 1);
}

int main(void)
{
    check_device_catalog();
    check_async_changes();
    check_controller_limits();
    check_uncommon_refresh();
    check_listing();
    check_pairing();
    check_audio_output();
    check_sound_picker();
    check_sound_changes();
    check_local_and_uncommon();
    return 0;
}
