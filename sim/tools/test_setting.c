/* See docs/setting-architecture.md for the headless CMake/CTest command. */
#include <assert.h>
#include <string.h>
#include "settings_model.h"
#include "menus/display/display.h"
#include "menus/more/storage/storage.h"

static settings_model_t m;

static void key(settings_key_t k)
{
    bool handled = settings_input(&m, k);
    assert(handled);
}

static void select_category(settings_page_t page)
{
    int i = 0;
    while(i < HOME_COUNT && settings_home[i] != page) i++;
    assert(settings_select(&m, i));
}

static void check_grid(void)
{
    /* Navigation tests must not open a real hidraw endpoint or inspect the
     * developer's filesystems. The device tests inject their own snapshots. */
    settings_backend_t backend = settings_default_backend;
    backend.read_keyboard      = NULL;
    backend.read_partitions    = NULL;
    settings_init_with_backend(&m, &backend);
    assert(!settings_input(&m, NAV_BACK));
    key(NAV_LEFT);
    assert(m.home == HOME_COUNT - 1);
    key(NAV_UP);
    assert(m.home == HOME_COLUMNS - 1);
    key(NAV_DOWN);
    assert(m.home == HOME_COUNT - 1 && HOME_COUNT == 2 * HOME_COLUMNS);
    key(NAV_RIGHT);
    bool visited[PAGE_COUNT] = {true};
    for(int i = 0; i < HOME_COUNT; i++) {
        assert(m.home == i);
        settings_page_t page = settings_home[i];
        assert(!visited[page] && settings_pages[page]->title && settings_pages[page]->icon);
        visited[page] = true;
        char summary[SETTINGS_SUMMARY_SIZE];
        assert(settings_summary(&m, summary)[0]);
        key(NAV_ENTER);
        settings_page_t category = settings_home[i];
        assert(m.page == category);
        if(!settings_pages[category]->controller) {
            int count = settings_pages[category]->list_rows;
            for(int j = 0; j < (count ? count : TILE_COUNT); j++) {
                char scratch[16];
                assert(settings_select(&m, j));
                settings_item_t item = settings_item(&m, j);
                assert(item.label && settings_value(&m, j, scratch));
                if(item.kind != ITEM_LINK) continue;
                key(NAV_ENTER);
                assert(m.page == item.target && !visited[item.target]);
                if(m.page == PAGE_KEYBOARD_DETAILS) assert(m.keyboard.info.state == KBD_UNAVAILABLE);
                visited[item.target] = true;
                int rows             = settings_pages[m.page]->list_rows;
                for(int t = 0; t < (rows ? rows : TILE_COUNT); t++)
                    assert(settings_item(&m, t).label && settings_value(&m, t, scratch));
                key(NAV_BACK);
                assert(m.page == category && m.tile == j);
            }
        }
        key(NAV_BACK);
        assert(m.page == PAGE_HOME && m.home == i);
        key(NAV_RIGHT);
    }
    for(int i = 0; i < PAGE_COUNT; i++) assert(visited[i]);
}

static void check_more(void)
{
    settings_init(&m);
    select_category(PAGE_MORE);
    key(NAV_ENTER);
    const settings_page_t targets[] = {PAGE_ABOUT, PAGE_LANGUAGE, PAGE_PROXY, PAGE_STORAGE, PAGE_OTA, PAGE_BACKUP, PAGE_SYSTEM};
    assert(settings_pages[PAGE_MORE]->list_rows == 7 && TILE_COUNT == 4);
    for(int row = 0; row < 7; row++) {
        assert(settings_item(&m, m.tile).target == targets[row]);
        key(NAV_DOWN);
    }
    assert(!m.tile);
    key(NAV_UP);
    key(NAV_ENTER);
    assert(m.page == PAGE_SYSTEM && !m.tile);
    const setting_id_t keys[] = {KEY_SYSTEM_RESET, KEY_SYSTEM_RESTART, KEY_SYSTEM_LOADER};
    for(int row = 0; row < 3; row++) {
        assert(m.tile == row && settings_item(&m, row).key == keys[row]);
        key(NAV_DOWN);
    }
    assert(!m.tile && !settings_select(&m, 3) && !settings_item(&m, 3).label);
    key(NAV_LEFT);
    assert(m.tile == 2);
    key(NAV_RIGHT);
    assert(!m.tile);
    key(NAV_BACK);
    assert(m.page == PAGE_MORE && m.tile == 3);
    assert(settings_select(&m, 1));
    key(NAV_ENTER);
    key(NAV_ENTER);
    key(NAV_RIGHT);
    key(NAV_BACK);
    assert(!m.editing && !settings_number(&m, KEY_LANGUAGE_LOCALE));
    key(NAV_ENTER);
    key(NAV_RIGHT);
    key(NAV_ENTER);
    key(NAV_BACK);
    char text[16];
    assert(m.page == PAGE_MORE && m.tile == 1 && !strcmp(settings_value(&m, 1, text), "English"));
    key(NAV_BACK);
    assert(m.page == PAGE_HOME && settings_home[m.home] == PAGE_MORE);
}

static int requests, polls;
static setting_id_t requested;

static system_result_t fake_system_action(settings_data_t * data, setting_id_t action, int * job)
{
    (void)data;
    if(*job) {
        assert(*job == 7 && requested == action);
        *job = 0;
        polls++;
        return SYSTEM_DONE;
    }
    requested = action;
    requests++;
    if(action == KEY_SYSTEM_RESET) return SYSTEM_DONE;
    if(action == KEY_SYSTEM_LOADER) return SYSTEM_FAILED;
    *job = 7;
    return SYSTEM_PENDING;
}

static void check_system(void)
{
    settings_backend_t backend = settings_default_backend;
    backend.system_action      = fake_system_action;
    backend.read_partitions    = NULL;
    settings_init_with_backend(&m, &backend);
    select_category(PAGE_MORE);
    key(NAV_ENTER);
    key(NAV_UP);
    key(NAV_ENTER);
    assert(m.page == PAGE_SYSTEM && !settings_select(&m, SYSTEM_PROCEED));
    for(int row = 0; row < SYSTEM_ROWS; row++) {
        int before = requests;
        assert(settings_select(&m, row) && settings_item(&m, row).kind == ITEM_ACTION);
        key(NAV_ENTER);
        assert(m.system.confirm == SYSTEM_CANCEL && !settings_select(&m, (row + 1) % SYSTEM_ROWS));
        key(NAV_ENTER);
        assert(!m.system.confirm && requests == before && m.tile == row);
        key(NAV_ENTER);
        key(NAV_RIGHT);
        key(NAV_SCAN);
        assert(m.system.confirm == SYSTEM_PROCEED && requests == before);
        key(NAV_BACK);
        assert(!m.system.confirm && requests == before && m.tile == row);
        key(NAV_ENTER);
        assert(m.system.confirm == SYSTEM_CANCEL && settings_select(&m, SYSTEM_PROCEED));
        key(NAV_ENTER);
        assert(!m.system.confirm && requests == before + 1 && requested == settings_item(&m, row).key);
        if(row == SYSTEM_RESTART) {
            assert(m.system.result == SYSTEM_PENDING && !settings_select(&m, SYSTEM_RESET));
            key(NAV_ENTER);
            key(NAV_BACK);
            assert(m.page == PAGE_SYSTEM && requests == before + 1);
            assert(settings_tick(&m, 1) && polls == 1 && m.system.result == SYSTEM_DONE);
            assert(!settings_select(&m, SYSTEM_LOADER));
            key(NAV_ENTER);
            key(NAV_RIGHT);
            key(NAV_ENTER);
            assert(m.tile == SYSTEM_RESTART && !m.system.confirm && requests == before + 1);
            key(NAV_BACK);
            key(NAV_ENTER);
            assert(m.page == PAGE_SYSTEM && m.system.result == SYSTEM_IDLE);
        } else {
            assert(m.system.result == (row == SYSTEM_RESET ? SYSTEM_DONE : SYSTEM_FAILED));
        }
        assert(!settings_tick(&m, 1000) && requests == before + 1);
    }
    key(NAV_BACK);
    assert(m.page == PAGE_MORE && m.tile == 3);
    key(NAV_ENTER);
    assert(!m.system.confirm && m.system.result == SYSTEM_IDLE);
}

static void sample_partitions(storage_partition_t partitions[PARTITION_COUNT])
{
    partitions[PARTITION_SYSTEM] = (storage_partition_t){.used_mib = 438, .total_mib = 1434};
    partitions[PARTITION_USER]   = (storage_partition_t){.used_mib = 102, .total_mib = 2150};
}

static void check_storage(void)
{
    settings_backend_t backend = settings_default_backend;
    backend.read_partitions    = sample_partitions;
    settings_init_with_backend(&m, &backend);
    select_category(PAGE_MORE);
    key(NAV_ENTER);
    char text[16];
    assert(settings_select(&m, 2) && !strcmp(settings_value(&m, 2, text), "102 MiB"));
    m.data.partitions[PARTITION_USER].used_mib = 0; /* The detail must refresh. */
    key(NAV_ENTER);
    assert(m.page == PAGE_STORAGE && !m.tile && !settings_select(&m, 2));
    assert(!strcmp(settings_item(&m, 0).label, "系统分区") && !strcmp(settings_value(&m, 0, text), "31%"));
    key(NAV_DOWN);
    assert(m.tile == 1 && !strcmp(settings_item(&m, 1).label, "用户分区"));
    assert(!strcmp(settings_value(&m, 1, text), "5%"));
    key(NAV_DOWN);
    assert(m.tile == 0);
    storage_partition_t * system = &m.data.partitions[PARTITION_SYSTEM];
    storage_capacity_text(text, system->used_mib);
    assert(!strcmp(text, "438 MiB"));
    storage_capacity_text(text, system->total_mib);
    assert(!strcmp(text, "1.4 GiB"));
    system->used_mib = 0;
    assert(!strcmp(settings_value(&m, 0, text), "0%"));
    system->used_mib = system->total_mib;
    assert(!strcmp(settings_value(&m, 0, text), "100%"));
    system->total_mib = 0;
    assert(!strcmp(settings_value(&m, 0, text), "--"));
    m.data.partitions[PARTITION_USER] = (storage_partition_t){.used_mib = 1001, .total_mib = 1000};
    assert(!strcmp(settings_value(&m, 1, text), "--"));
    key(NAV_BACK);
    assert(m.page == PAGE_MORE && m.tile == 2 && !strcmp(settings_value(&m, 2, text), "--"));
}

static void check_summaries(void)
{
    char scratch[SETTINGS_SUMMARY_SIZE];
    settings_init(&m);
    select_category(PAGE_APPS);
    assert(!strcmp(settings_summary(&m, scratch), "暂无应用")); /* no resource catalog in this fixture */
    select_category(PAGE_BATTERY);
    assert(!strcmp(settings_summary(&m, scratch), "共享 · 约 80% · 充电中"));
    select_category(PAGE_BT);
    assert(!strcmp(settings_summary(&m, scratch), "1 台已连接"));
}

static keyboard_info_t reported;
static int keyboard_reads;

static void read_keyboard(keyboard_info_t * info)
{
    keyboard_reads++;
    *info = reported;
}

static void check_keyboard(void)
{
    settings_backend_t backend = settings_default_backend;
    backend.read_keyboard      = read_keyboard;
    settings_init_with_backend(&m, &backend);
    select_category(PAGE_KEYBOARD);
    char text[SETTINGS_SUMMARY_SIZE];
    assert(!strcmp(settings_summary(&m, text), "UART-HID"));
    reported = (keyboard_info_t){.state               = KBD_ENUMERATED,
                                 .vendor              = 0x1234,
                                 .product             = 0x00ab,
                                 .has_version         = true,
                                 .version             = 0x0102,
                                 .baudrate            = 1000000,
                                 .hid_version         = 0x0100,
                                 .escreen_version     = 1,
                                 .has_escreen_version = true,
                                 .uart                = "UART3",
                                 .reports             = {.known     = true,
                                                         .numbered  = {true, true},
                                                         .bytes     = {32, 32},
                                                         .supported = {[KBD_STANDARD] = true, [KBD_ESCREEN] = true}},
                                 .count_valid         = {true, false, true},
                                 .counts              = {0, 0, 12345678901ULL},
                                 .name                = "serial4-0 1234:00AB",
                                 .port                = "serial4-0",
                                 .hidraw              = "hidraw3"};
    key(NAV_ENTER);
    assert(m.page == PAGE_KEYBOARD && settings_pages[m.page]->list_rows == 1);
    assert(settings_item(&m, 0).target == PAGE_KEYBOARD_DETAILS && !strcmp(settings_item(&m, 0).label, "详细信息"));
    assert(!settings_select(&m, 1) && !settings_select(&m, KEYBOARD_TAB_BASE));
    key(NAV_LEFT);
    key(NAV_SCAN);
    settings_tick(&m, 2000);
    assert(!keyboard_reads && !m.tile && settings_select(&m, 0));
    key(NAV_ENTER);
    assert(m.page == PAGE_KEYBOARD_DETAILS && m.keyboard.page == KEYBOARD_DEVICE && keyboard_reads == 1);
    const char * expected[] = {"serial4-0 1234:00AB", "0x1234 / 0x00AB", "0x0102", "0x0001"};
    for(int i = 0; i < TILE_COUNT; i++) {
        assert(settings_item(&m, i).kind == ITEM_INFO && !settings_select(&m, i));
        assert(!strcmp(settings_value(&m, i, text), expected[i]));
    }
    key(NAV_RIGHT);
    assert(m.keyboard.page == KEYBOARD_LINK && !strcmp(settings_value(&m, 0, text), "UART3  ·  serial4-0"));
    assert(!strcmp(settings_value(&m, 1, text), "1000000 baud"));
    assert(!strcmp(settings_value(&m, 2, text), "1.00") && !strcmp(settings_value(&m, 3, text), "32 B / 32 B"));
    key(NAV_RIGHT);
    assert(m.keyboard.page == KEYBOARD_FEATURES && !strcmp(settings_value(&m, 0, text), "支持"));
    key(NAV_RIGHT);
    assert(m.keyboard.page == KEYBOARD_STATS && !strcmp(settings_value(&m, 0, text), "0 次"));
    assert(!strcmp(settings_value(&m, 1, text), "--") && !strcmp(settings_value(&m, 2, text), "12345678901 次"));
    assert(!strcmp(settings_value(&m, 3, text), "81.58 / 77.50 kB/s"));
    assert(keyboard_payload_bytes_per_second(&reported, KBD_RX) == 81579);
    assert(keyboard_payload_bytes_per_second(&reported, KBD_TX) == 77500);
    reported.reports.numbered[KBD_RX] = false;
    reported.reports.bytes[KBD_RX]    = 8;
    reported.reports.bytes[KBD_TX]    = 0;
    assert(settings_tick(&m, 1000) && m.keyboard.page == KEYBOARD_STATS);
    assert(!strcmp(settings_value(&m, 3, text), "57.14 / -- kB/s"));
    reported.baudrate = 0;
    key(NAV_SCAN);
    assert(!strcmp(settings_value(&m, 3, text), "--"));
    key(NAV_RIGHT);
    assert(m.keyboard.page == KEYBOARD_DEVICE);
    key(NAV_LEFT);
    assert(m.keyboard.page == KEYBOARD_STATS);
    assert(settings_select(&m, KEYBOARD_TAB_BASE + KEYBOARD_LINK));
    assert(!settings_select(&m, KEYBOARD_TAB_BASE + KEYBOARD_PAGES));
    assert(m.page == PAGE_KEYBOARD_DETAILS && !m.editing && !m.write_failed);
    assert(!settings_tick(&m, 1000)); /* No rebuild for an unchanged snapshot. */
    reported = (keyboard_info_t){.state = KBD_NOT_ENUMERATED, .baudrate = 115200};
    assert(!settings_tick(&m, 999) && settings_tick(&m, 1));
    assert(!strcmp(settings_item(&m, 1).label, "配置波特率") && !strcmp(settings_value(&m, 1, text), "115200 baud"));
    key(NAV_LEFT);
    for(int i = 0; i < TILE_COUNT; i++) assert(!strcmp(settings_value(&m, i, text), "--"));
    reported = (keyboard_info_t){.state = KBD_NO_INTERFACE};
    key(NAV_SCAN);
    assert(!strcmp(settings_value(&m, 3, text), "--") && !m.keyboard.info.hidraw[0]);
    key(NAV_LEFT);
    key(NAV_BACK);
    assert(m.page == PAGE_KEYBOARD && !m.tile);
    int reads = keyboard_reads;
    settings_tick(&m, 2000);
    assert(keyboard_reads == reads);
    key(NAV_ENTER);
    assert(m.page == PAGE_KEYBOARD_DETAILS && m.keyboard.page == KEYBOARD_DEVICE);
    key(NAV_BACK);
    key(NAV_BACK);
    assert(m.page == PAGE_HOME && settings_home[m.home] == PAGE_KEYBOARD);
}

static void check_edit(void)
{
    settings_init(&m);
    select_category(PAGE_USB);
    key(NAV_ENTER);
    assert(settings_select(&m, USB_DEBUG));
    key(NAV_ENTER);
    assert(!settings_number(&m, KEY_USB_ADB));
    settings_init(&m);
    assert(settings_number(&m, KEY_USB_ADB)); /* no persistence */
}

static void check_sound(void)
{
    char text[SETTINGS_SUMMARY_SIZE];
    settings_init(&m);
    select_category(PAGE_SOUND);
    key(NAV_ENTER);
    assert(m.tile == SOUND_VOLUME && !m.sound.mute_focus && !m.sound.picking);
    assert(!strcmp(settings_value(&m, SOUND_OUTPUT, text), "系统声卡"));
    assert(!strcmp(settings_summary(&m, text), "45%"));
    assert(!settings_select(&m, SOUND_MUTE + 1));
    key(NAV_RIGHT);
    assert(!m.editing && settings_number(&m, KEY_SOUND_VOLUME) == 50);
    key(NAV_UP);
    assert(m.sound.mute_focus);
    key(NAV_ENTER);
    assert(!strcmp(settings_summary(&m, text), "静音") && settings_number(&m, KEY_SOUND_VOLUME) == 50);
    key(NAV_RIGHT);
    assert(!m.sound.mute_focus && m.tile == SOUND_VOLUME);
    key(NAV_LEFT);
    assert(settings_number(&m, KEY_SOUND_VOLUME) == 45 && settings_number(&m, KEY_SOUND_MUTE));
    assert(sound_set_volume(&m, 101) && settings_number(&m, KEY_SOUND_VOLUME) == 100);
    key(NAV_RIGHT);
    assert(settings_number(&m, KEY_SOUND_VOLUME) == 100);
    assert(sound_set_volume(&m, 0));
    key(NAV_LEFT);
    assert(!settings_number(&m, KEY_SOUND_VOLUME) && settings_number(&m, KEY_SOUND_MUTE));
    assert(sound_set_volume(&m, 44) && settings_number(&m, KEY_SOUND_VOLUME) == 45);
    key(NAV_DOWN);
    key(NAV_DOWN);
    assert(m.tile == SOUND_KEYS);
    key(NAV_ENTER);
    key(NAV_DOWN);
    assert(m.tile == SOUND_SYSTEM);
    key(NAV_ENTER);
    assert(settings_number(&m, KEY_SOUND_KEYS) && !settings_number(&m, KEY_SOUND_SYSTEM));
    key(NAV_LEFT);
    assert(m.sound.mute_focus);
    key(NAV_ENTER);
    key(NAV_RIGHT);
    assert(!m.sound.mute_focus && m.tile == SOUND_SYSTEM && !settings_number(&m, KEY_SOUND_MUTE));
    assert(!strcmp(settings_summary(&m, text), "45%"));
    assert(settings_select(&m, SOUND_MUTE));
    key(NAV_ENTER);
    key(NAV_BACK);
    assert(m.page == PAGE_HOME && !strcmp(settings_summary(&m, text), "静音"));
    key(NAV_ENTER);
    assert(settings_number(&m, KEY_SOUND_KEYS) && !settings_number(&m, KEY_SOUND_SYSTEM));
    assert(m.tile == SOUND_VOLUME && !m.sound.mute_focus);
}

static void check_display_levels(void)
{
    char text[SETTINGS_SUMMARY_SIZE];
    settings_init(&m);
    select_category(PAGE_DISPLAY);
    key(NAV_ENTER);
    assert(m.tile == DISPLAY_BRIGHTNESS && !strcmp(settings_summary(&m, text), "65%"));
    assert(display_level(&m, DISPLAY_DIM_LEVEL) == 20);
    assert(!settings_select(&m, -1) && !settings_select(&m, TILE_COUNT));
    assert(display_set_level(&m, DISPLAY_BRIGHTNESS, 50));
    assert(display_level(&m, DISPLAY_DIM_LEVEL) == 15); /* 50 * 20/65, rounded once */
    assert(display_set_level(&m, DISPLAY_BRIGHTNESS, 65));
    assert(display_level(&m, DISPLAY_DIM_LEVEL) == 20);
    const char * labels[] = {"屏幕亮度", "息屏时间", "变暗亮度", "变暗时间"};
    for(int i = 0; i < TILE_COUNT; i++) {
        assert(m.tile == i && !strcmp(settings_item(&m, i).label, labels[i]));
        key(NAV_DOWN);
    }
    assert(m.tile == DISPLAY_BRIGHTNESS);
    key(NAV_RIGHT);
    assert(!m.editing && m.data.values[KEY_DISPLAY_BRIGHTNESS].number == 70);
    assert(display_level(&m, DISPLAY_DIM_LEVEL) == 22);
    key(NAV_DOWN);
    assert(m.tile == DISPLAY_OFF_TIME && display_level(&m, DISPLAY_BRIGHTNESS) == 70);
    key(NAV_DOWN);
    key(NAV_LEFT);
    assert(m.tile == DISPLAY_DIM_LEVEL && display_level(&m, DISPLAY_DIM_LEVEL) == 21);
    key(NAV_UP);
    key(NAV_UP);
    key(NAV_LEFT);
    assert(m.tile == DISPLAY_BRIGHTNESS && !m.editing && display_level(&m, DISPLAY_BRIGHTNESS) == 65);
    assert(!display_set_level(&m, DISPLAY_OFF_TIME, 10));
    assert(display_set_level(&m, DISPLAY_DIM_LEVEL, 100));
    assert(display_level(&m, DISPLAY_DIM_LEVEL) == 39 && !strcmp(settings_value(&m, m.tile, text), "39%"));
    key(NAV_RIGHT);
    assert(display_level(&m, DISPLAY_DIM_LEVEL) == 39);
    assert(display_set_level(&m, DISPLAY_BRIGHTNESS, 0));
    assert(display_level(&m, DISPLAY_BRIGHTNESS) == 5 && display_level(&m, DISPLAY_DIM_LEVEL) == 3);
    assert(display_row_enabled(&m, DISPLAY_DIM_LEVEL));
    key(NAV_LEFT);
    assert(display_level(&m, DISPLAY_BRIGHTNESS) == 5);
    assert(display_set_level(&m, DISPLAY_BRIGHTNESS, 105));
    assert(display_level(&m, DISPLAY_BRIGHTNESS) == 100 && display_level(&m, DISPLAY_DIM_LEVEL) == 60);
    key(NAV_BACK);
    assert(m.page == PAGE_HOME && !strcmp(settings_summary(&m, text), "100%"));
    key(NAV_ENTER);

    /* Every attainable level must survive a trip through minimum brightness
     * without cumulative rounding, including a 1% dim at 5% normal. */
    for(unsigned screen = 5; screen <= 100; screen += 5) {
        unsigned limit = screen * 60 / 100;
        assert(display_set_level(&m, DISPLAY_BRIGHTNESS, screen));
        assert(settings_item(&m, DISPLAY_DIM_LEVEL).maximum == limit);
        for(unsigned dim = 1; dim <= limit; dim++) {
            assert(display_set_level(&m, DISPLAY_DIM_LEVEL, dim));
            assert(display_level(&m, DISPLAY_DIM_LEVEL) == dim);
            assert(display_set_level(&m, DISPLAY_BRIGHTNESS, 5));
            unsigned low = settings_number(&m, KEY_DISPLAY_DIM_LEVEL);
            assert(low >= 1 && low <= 3);
            assert(display_set_level(&m, DISPLAY_BRIGHTNESS, screen));
            assert(settings_number(&m, KEY_DISPLAY_DIM_LEVEL) == dim && dim < screen);
        }
    }
}

static void check_display_times(void)
{
    const char * off[] = {"3 分钟", "5 分钟", "10 分钟", "15 分钟", "30 分钟", "永不"};
    const char * dim[] = {"15 秒", "20 秒", "25 秒", "30 秒", "45 秒", "1 分钟", "2 分钟", "3 分钟", "永不"};
    char text[16];
    settings_init(&m);
    select_category(PAGE_DISPLAY);
    key(NAV_ENTER);
    assert(!strcmp(settings_value(&m, DISPLAY_OFF_TIME, text), "5 分钟"));
    assert(!strcmp(settings_value(&m, DISPLAY_DIM_TIME, text), "30 秒"));
    assert(!display_time_allowed(&m, DISPLAY_OFF_TIME, DISPLAY_OFF_NEVER + 1));
    assert(!display_time_allowed(&m, DISPLAY_DIM_TIME, DISPLAY_DIM_NEVER + 1));

    key(NAV_DOWN);
    key(NAV_LEFT);
    key(NAV_LEFT);
    for(unsigned i = 0; i <= DISPLAY_OFF_NEVER; i++) {
        assert(!strcmp(settings_value(&m, DISPLAY_OFF_TIME, text), off[i]));
        key(NAV_RIGHT);
    }
    assert(settings_number(&m, KEY_DISPLAY_TIMEOUT) == DISPLAY_OFF_NEVER);
    assert(settings_select(&m, DISPLAY_DIM_TIME));
    for(int i = 0; i < 5; i++) key(NAV_LEFT);
    for(unsigned i = 0; i <= DISPLAY_DIM_NEVER; i++) {
        assert(!strcmp(settings_value(&m, DISPLAY_DIM_TIME, text), dim[i]));
        key(NAV_RIGHT);
    }
    assert(settings_number(&m, KEY_DISPLAY_DIM) == DISPLAY_DIM_NEVER);
    assert(!settings_select(&m, DISPLAY_DIM_LEVEL) && !display_set_level(&m, DISPLAY_DIM_LEVEL, 25));
    key(NAV_UP);
    assert(m.tile == DISPLAY_OFF_TIME);
    key(NAV_DOWN);
    assert(m.tile == DISPLAY_DIM_TIME);
    key(NAV_LEFT); /* dim after 3 minutes, never turn off */
    assert(settings_number(&m, KEY_DISPLAY_DIM) == 7 && display_row_enabled(&m, DISPLAY_DIM_LEVEL));
    assert(display_level(&m, DISPLAY_DIM_LEVEL) == 20);
    assert(settings_select(&m, DISPLAY_OFF_TIME));
    for(int i = 0; i < 6; i++) key(NAV_LEFT);
    assert(settings_number(&m, KEY_DISPLAY_TIMEOUT) == 1); /* 5 min, not simultaneous */
    assert(settings_select(&m, DISPLAY_DIM_TIME));
    key(NAV_LEFT); /* 2 min */
    assert(settings_select(&m, DISPLAY_OFF_TIME));
    key(NAV_LEFT); /* now 3 min is allowed */
    assert(settings_number(&m, KEY_DISPLAY_TIMEOUT) == 0);
    assert(settings_select(&m, DISPLAY_DIM_TIME));
    key(NAV_RIGHT); /* skip 3 min and go to never */
    assert(settings_number(&m, KEY_DISPLAY_DIM) == DISPLAY_DIM_NEVER);
    key(NAV_LEFT);
    assert(settings_number(&m, KEY_DISPLAY_DIM) == 6 && settings_number(&m, KEY_DISPLAY_TIMEOUT) == 0);
    key(NAV_BACK);
    assert(m.page == PAGE_HOME && !m.editing);

    /* The only forbidden pair is the simultaneous three-minute deadline.
     * Check both directions for every possible setting of the other timer. */
    for(unsigned i = 0; i <= DISPLAY_OFF_NEVER; i++) {
        for(unsigned j = 0; j <= DISPLAY_DIM_NEVER; j++) {
            m.data.values[KEY_DISPLAY_TIMEOUT].number = i;
            m.data.values[KEY_DISPLAY_DIM].number     = j;
            bool valid                                = i != 0 || j != 7;
            assert(display_time_allowed(&m, DISPLAY_OFF_TIME, i) == valid);
            assert(display_time_allowed(&m, DISPLAY_DIM_TIME, j) == valid);
            for(int direction = -1; direction <= 1; direction += 2) {
                int next_off = display_next_time(&m, DISPLAY_OFF_TIME, direction);
                int next_dim = display_next_time(&m, DISPLAY_DIM_TIME, direction);
                /* A synthetic invalid pair is not reachable from the UI.
                 * Left at the minimum is disabled, not an automatic write. */
                if(!valid && direction == -1)
                    assert(next_off == 0);
                else
                    assert(display_time_allowed(&m, DISPLAY_OFF_TIME, next_off));
                assert(display_time_allowed(&m, DISPLAY_DIM_TIME, next_dim));
            }
        }
    }
}

static void advance_stage(settings_wifi_t * w)
{
    const wifi_flow_t * f = &w->state.flow;
    uint32_t duration     = f->duration_ms;
    if(f->step < f->count && f->steps[f->step] == STEP_CHECK && w->state.ping.state != NET_PING_RUNNING)
        duration = NETWORK_CHECK_MIN_MS;
    uint32_t remaining = duration - f->elapsed_ms;
    assert(remaining > 0);
    assert(!settings_wifi_tick(w, remaining - 1));
    assert(settings_wifi_tick(w, 1));
}

static void finish_flow(settings_wifi_t * w)
{
    assert(w->state.flow.count > 0);
    while(w->state.flow.step < w->state.flow.count) advance_stage(w);
    assert(!w->details);
    advance_stage(w); /* result stays visible before returning to the list */
    assert(w->state.flow.op == WIFI_IDLE);
}

static void select_network(settings_wifi_t * w, int id)
{
    int i = 0;
    while(i < w->count && w->ids[i] != id) i++;
    assert(i < w->count);
    settings_select(&m, i + 1);
    key(NAV_ENTER);
    assert(w->details && w->action == WIFI_CONNECT);
}

static void check_networks(void)
{
    settings_init(&m);
    settings_wifi_t * w = &m.wifi;
    key(NAV_ENTER);
    assert(w->count == 10 && w->group_size[WIFI_CURRENT] == 1 && w->group_size[WIFI_SAVED] == 2);
    assert(w->group_size[WIFI_NEARBY] == 7);
    bool seen[WIFI_CAPACITY] = {false};
    bool low_band = false, high_band = false;
    for(int i = 1; i <= w->count; i++) {
        int id = w->ids[i - 1];
        assert(id >= 0 && id < w->state.network_count && !seen[id]);
        seen[id]                     = true;
        const settings_network_t * n = &w->state.networks[id];
        assert(n->mbps && n->standard && n->router);
        if(n->channel <= 14)
            low_band = true;
        else
            high_band = true;
        settings_select(&m, i);
        key(NAV_ENTER);
        assert(w->details && w->action == WIFI_CONNECT);
        key(NAV_BACK);
        assert(!w->details && w->cursor == i);
    }
    assert(low_band && high_band);
    key(NAV_SCAN);
    assert(w->state.flow.op == WIFI_SCANNING && w->state.scan_generation == 0);
    assert(!settings_wifi_tick(w, 500));
    key(NAV_SCAN);
    assert(w->state.flow.elapsed_ms == 500);
    key(NAV_BACK);
    assert(w->state.flow.op == WIFI_IDLE && w->state.scan_generation == 0 && m.page == PAGE_WLAN);
    key(NAV_SCAN);
    key(NAV_ENTER);
    assert(w->details && w->state.flow.op == WIFI_IDLE);
    key(NAV_BACK);
    key(NAV_DOWN);
    assert(w->cursor == w->count + 1);
    key(NAV_ENTER);
    assert(w->state.flow.op == WIFI_SCANNING && w->group_size[WIFI_SAVED] == 2);
    advance_stage(w);
    assert(w->count == 10 && w->state.saved[1] && w->group_size[WIFI_SAVED] == 1);
    assert(w->group_size[WIFI_NEARBY] == 8);
    for(int i = 0; i < w->count; i++) assert(w->ids[i] != 1);
    settings_select(&m, 3);
    int id = w->ids[2];
    assert(!w->state.saved[id]);
    key(NAV_ENTER);
    key(NAV_ENTER);
    assert(w->state.flow.op == WIFI_JOINING && !w->state.networks[id].secure);
    assert(w->state.flow.count == 4 && w->state.flow.steps[2] == STEP_IP); /* no authentication */
    finish_flow(w);
    assert(w->state.connected == id && w->state.saved[id] && w->cursor == 1);
    for(int i = 1; i < w->count; i++) assert(w->ids[i] != id);
    key(NAV_ENTER);
    key(NAV_RIGHT);
    key(NAV_ENTER);
    assert(!w->state.auto_join[id]);
    key(NAV_RIGHT);
    key(NAV_ENTER);
    assert(w->confirm && w->state.saved[id]);
    key(NAV_BACK);
    assert(!w->confirm && w->details && w->state.saved[id]);
    key(NAV_ENTER);
    key(NAV_ENTER);
    assert(w->state.flow.op == WIFI_FORGETTING && w->state.saved[id]);
    finish_flow(w);
    assert(!w->details && !w->state.saved[id] && w->state.connected == -1);
    key(NAV_LEFT);
    key(NAV_ENTER);
    assert(!w->state.enabled && !w->count);
    key(NAV_ENTER);
    assert(w->state.flow.op == WIFI_JOINING && w->state.connected == -1);
    finish_flow(w);
    assert(w->state.enabled && w->state.connected == 0);
    assert(w->cursor == 0);
    key(NAV_ENTER);
    assert(w->state.flow.op == WIFI_DISABLING && w->state.connected == 0);
    finish_flow(w);
    assert(!w->state.enabled && !w->count && w->state.connected == -1);
}

static void check_wifi_focus(void)
{
    settings_init(&m);
    settings_wifi_t * w = &m.wifi;
    key(NAV_ENTER);
    assert(!settings_select(&m, -1) && !settings_select(&m, w->count + 1));
    key(NAV_DOWN);
    key(NAV_DOWN);
    assert(w->ids[w->cursor - 1] == 2); /* Workshop */
    key(NAV_LEFT);
    key(NAV_SCAN);
    advance_stage(w);
    assert(w->cursor == 0);
    key(NAV_RIGHT);
    assert(w->cursor == 2 && w->ids[w->cursor - 1] == 2);
    key(NAV_SCAN);
    advance_stage(w);
    assert(w->cursor == 3 && w->ids[w->cursor - 1] == 2);
    key(NAV_UP); /* Home disappears on the next scan. */
    key(NAV_LEFT);
    key(NAV_SCAN);
    advance_stage(w);
    key(NAV_RIGHT);
    assert(w->cursor == 1);

    select_network(w, 4);
    assert(!settings_select(&m, WIFI_AUTO) && !settings_select(&m, WIFI_FORGET));
    assert(w->action == WIFI_CONNECT);
    key(NAV_BACK);
    select_network(w, 0);
    key(NAV_RIGHT);
    key(NAV_ENTER); /* Studio no longer auto-joins; Home is out of range. */
    key(NAV_BACK);
    key(NAV_LEFT);
    key(NAV_ENTER);
    key(NAV_BACK); /* cancel disabling */
    assert(w->state.enabled && w->state.connected == 0);
    key(NAV_ENTER);
    finish_flow(w);
    assert(!settings_select(&m, 1));
    key(NAV_ENTER);
    assert(w->state.enabled && w->state.connected == -1 && w->state.flow.op == WIFI_IDLE);
    key(NAV_RIGHT);
    assert(w->cursor == 1);
}

static void check_wifi_password_and_switch(void)
{
    settings_init(&m);
    settings_wifi_t * w = &m.wifi;
    key(NAV_ENTER);
    select_network(w, 4); /* Pixel Hotspot, new WPA2 network */
    key(NAV_ENTER);
    assert(w->password && !w->state.saved[4]);
    assert(!settings_wifi_tick(w, 60000));
    assert(!settings_wifi_submit_password(w, ""));
    assert(!settings_wifi_submit_password(w, "aaaaaaa"));
    char limit[WIFI_PASSWORD_MAX + 2];
    memset(limit, 'a', sizeof(limit) - 1);
    limit[sizeof(limit) - 1] = '\0';
    assert(!settings_wifi_submit_password(w, limit));
    key(NAV_BACK);
    assert(w->details && w->state.connected == 0 && w->state.flow.op == WIFI_IDLE);
    assert(!settings_wifi_submit_password(w, "aaaaaaaa"));
    key(NAV_ENTER);
    limit[WIFI_PASSWORD_MAX] = '\0';
    assert(settings_wifi_submit_password(w, limit));
    assert(w->state.flow.op == WIFI_JOINING && w->state.flow.count == 5);
    assert(settings_wifi_tick(w, w->state.flow.duration_ms + 150));
    assert(w->state.flow.step == 1 && w->state.flow.elapsed_ms == 150);
    key(NAV_SCAN);
    key(NAV_ENTER);
    key(NAV_BACK);
    assert(w->state.flow.op == WIFI_IDLE && w->details && w->state.connected == 0 && !w->state.saved[4]);
    key(NAV_ENTER);
    assert(settings_wifi_submit_password(w, "aaaaaaaa"));
    const wifi_step_t steps[] = {STEP_DISCONNECT, STEP_ASSOCIATE, STEP_AUTH, STEP_IP, STEP_CHECK};
    for(unsigned i = 0; i < WIFI_STEP_COUNT; i++) {
        assert(w->state.flow.step == i && w->state.flow.steps[i] == steps[i]);
        if(steps[i] == STEP_CHECK)
            assert(w->state.connected == 4 && w->state.saved[4] && !w->details);
        else
            assert(w->state.connected == 0 && !w->state.saved[4]);
        advance_stage(w);
    }
    assert(w->state.connected == 4 && w->state.saved[4] && w->state.auto_join[4] && w->cursor == 1);
    key(NAV_BACK); /* result can be dismissed but not rolled back */
    assert(w->state.flow.op == WIFI_IDLE && w->state.connected == 4);
    select_network(w, 4);
    key(NAV_ENTER);
    assert(w->state.flow.op == WIFI_LEAVING && w->state.connected == 4);
    finish_flow(w);
    assert(w->state.connected == -1 && w->state.saved[4] && w->group_size[WIFI_CURRENT] == 0);
    select_network(w, 4);
    key(NAV_ENTER);
    assert(w->state.flow.op == WIFI_JOINING && w->state.flow.steps[0] == STEP_ASSOCIATE);
    finish_flow(w);
    assert(w->state.connected == 4);
    select_network(w, 1); /* saved network, switch directly without a prompt */
    key(NAV_ENTER);
    assert(w->state.flow.op == WIFI_JOINING && w->state.flow.steps[0] == STEP_DISCONNECT);
    assert(settings_wifi_tick(w, 60000)); /* A long frame cannot time out a just-started probe. */
    assert(w->state.flow.steps[w->state.flow.step] == STEP_CHECK && !w->state.flow.elapsed_ms);
    finish_flow(w);
    assert(w->state.flow.op == WIFI_IDLE && w->state.connected == 1 && w->state.last == 1);
    /* Home is absent from the second scan but still connected. */
    key(NAV_SCAN);
    advance_stage(w);
    assert(w->count == w->state.network_count && w->ids[0] == 1);
    for(int i = 1; i < w->count; i++) assert(w->ids[i] != 1);
}

static void advance_to_wifi_check(settings_wifi_t * w)
{
    const wifi_flow_t * f = &w->state.flow;
    assert(f->op == WIFI_JOINING);
    while(f->step < f->count && f->steps[f->step] != STEP_CHECK) advance_stage(w);
    assert(f->step < f->count && !f->elapsed_ms);
}

static void check_wifi_connectivity(void)
{
    settings_init(&m);
    settings_wifi_t * w = &m.wifi;
    wifi_snapshot_t * s = &w->state;
    wifi_flow_t * f     = &s->flow;
    key(NAV_ENTER);
    m.data.usb_ping.state = NET_PING_ONLINE;
    select_network(w, 3); /* open network */
    key(NAV_ENTER);
    advance_to_wifi_check(w);
    assert(s->connected == 3 && s->saved[3] && w->cursor == 1 && s->ping.state != NET_PING_IDLE);
    /* Supply deterministic results without launching a network child. */
    s->ping.state = NET_PING_RUNNING;
    assert(!settings_tick(&m, 2400));
    s->ping.state = NET_PING_NO_REPLY;
    assert(settings_tick(&m, 1));
    assert(f->step == f->count && s->connected == 3 && s->saved[3]);
    advance_stage(w);
    assert(s->ping.state == NET_PING_NO_REPLY && m.data.usb_ping.state == NET_PING_ONLINE);
    key(NAV_SCAN);
    advance_stage(w);
    assert(s->ping.state == NET_PING_NO_REPLY && s->connected == 3);

    select_network(w, 0);
    key(NAV_ENTER);
    advance_stage(w);
    key(NAV_BACK);
    assert(w->details && s->connected == 3 && s->ping.state == NET_PING_NO_REPLY);
    key(NAV_ENTER);
    advance_to_wifi_check(w);
    assert(s->connected == 0 && s->ping.state != NET_PING_NO_REPLY);
    s->ping.state = NET_PING_RUNNING;
    key(NAV_BACK); /* skip the check, not the local connection */
    assert(f->step == f->count && s->connected == 0 && s->ping.state == NET_PING_IDLE);
    key(NAV_BACK);
    assert(f->op == WIFI_IDLE && !w->details && w->cursor == 1);

    select_network(w, 3);
    key(NAV_ENTER);
    advance_to_wifi_check(w);
    s->ping.state = NET_PING_RUNNING;
    assert(!settings_tick(&m, NETWORK_CHECK_TIMEOUT_MS - 1));
    assert(settings_tick(&m, 1) && f->step == f->count);
    assert(s->ping.state == NET_PING_NO_REPLY && s->connected == 3);
    advance_stage(w);
    key(NAV_LEFT);
    key(NAV_ENTER);
    finish_flow(w);
    assert(s->ping.state == NET_PING_IDLE && s->connected == -1);
    key(NAV_ENTER); /* auto-join must also test, but keep focus on the switch */
    advance_to_wifi_check(w);
    s->ping.state = NET_PING_ONLINE;
    finish_flow(w);
    assert(!w->cursor && s->connected >= 0 && s->ping.state == NET_PING_ONLINE);
    key(NAV_RIGHT);
    select_network(w, s->connected);
    key(NAV_UP);
    key(NAV_ENTER);
    key(NAV_DOWN);
    key(NAV_ENTER); /* unchanged lease keeps the result */
    assert(s->ping.state == NET_PING_ONLINE);
    key(NAV_ENTER);
    key(NAV_RIGHT);
    key(NAV_UP);
    key(NAV_ENTER); /* do not claim the new static IP was already tested */
    assert(s->ip[s->connected].manual && s->ping.state == NET_PING_IDLE);
}

static void check_invalid_ip(void)
{
    settings_init(&m);
    settings_wifi_t * w  = &m.wifi;
    wifi_ip_editor_t * e = &w->editor;
    key(NAV_ENTER);
    select_network(w, 0);
    key(NAV_UP);
    key(NAV_ENTER);
    assert(!settings_select(&m, IP_ADDRESS)); /* read-only in DHCP */
    key(NAV_RIGHT);
    key(NAV_DOWN);
    key(NAV_ENTER);
    assert(!settings_wifi_submit_ip(w, "0.0.0.0"));
    assert(!settings_wifi_submit_ip(w, "127.0.0.1"));
    assert(!settings_wifi_submit_ip(w, "239.1.2.3"));
    assert(!settings_wifi_submit_ip(w, "255.255.255.255"));
    assert(!settings_wifi_submit_ip(w, "192.168.200.1234"));
    key(NAV_BACK);
    const char * invalid[] = {"192.168.2.0", "192.168.2.255", "192.168.2.1", "192.168.3.33"};
    for(unsigned i = 0; i < sizeof(invalid) / sizeof(invalid[0]); i++) {
        assert(settings_select(&m, IP_ADDRESS));
        key(NAV_ENTER);
        assert(settings_wifi_submit_ip(w, invalid[i]));
        assert(settings_select(&m, IP_SAVE));
        key(NAV_ENTER);
        assert(e->open && e->error && !w->state.ip[0].manual);
    }
    /* The draft survives a rejected save; changing the router fixes it. */
    assert(e->focus == IP_ROUTER);
    key(NAV_ENTER);
    assert(settings_wifi_submit_ip(w, "192.168.3.1"));
    assert(settings_select(&m, IP_SAVE));
    key(NAV_ENTER);
    assert(!e->open && w->state.ip[0].manual && !strcmp(w->state.ip[0].value[IP_ADDRESS], "192.168.3.33"));
    key(NAV_ENTER);
    key(NAV_DOWN);
    key(NAV_ENTER);
    assert(settings_wifi_submit_ip(w, "192.168.3.44"));
    key(NAV_UP);
    key(NAV_LEFT);
    key(NAV_DOWN);
    key(NAV_ENTER);
    assert(!w->state.ip[0].manual && !strcmp(w->state.ip[0].value[IP_ADDRESS], "192.168.3.33"));
}

static void check_ip_settings(void)
{
    settings_init(&m);
    settings_wifi_t * w  = &m.wifi;
    wifi_ip_editor_t * e = &w->editor;
    key(NAV_ENTER);
    select_network(w, 1);
    key(NAV_LEFT);
    assert(w->action == WIFI_FORGET); /* no IP configuration while offline */
    key(NAV_BACK);
    select_network(w, 0);
    key(NAV_UP);
    assert(w->action == WIFI_IP);
    key(NAV_ENTER);
    assert(e->open && e->focus == IP_MODE && !e->draft.manual);
    assert(!wifi_ip_dirty(w)); /* a prefilled DHCP lease isn't an edit */
    key(NAV_RIGHT);
    assert(wifi_ip_dirty(w));
    key(NAV_LEFT);
    key(NAV_BACK);
    assert(!e->open && w->details && w->action == WIFI_IP);
    key(NAV_ENTER);
    key(NAV_DOWN);
    assert(e->focus == IP_SAVE); /* DHCP is read-only */
    key(NAV_UP);
    key(NAV_RIGHT);
    key(NAV_DOWN);
    key(NAV_ENTER);
    assert(e->editing && e->focus == IP_ADDRESS);
    assert(!settings_wifi_submit_ip(w, "192.168.2.300"));
    assert(!settings_wifi_submit_ip(w, "192.168.2"));
    assert(settings_wifi_submit_ip(w, "192.168.2.99"));
    key(NAV_BACK);
    assert(e->confirm == IP_KEEP_EDITING && !settings_select(&m, IP_SAVE) && !settings_select(&m, IP_ADDRESS));
    key(NAV_ENTER);
    assert(e->open && !e->confirm && e->focus == IP_ADDRESS && !strcmp(e->draft.value[IP_ADDRESS], "192.168.2.99"));
    key(NAV_BACK);
    key(NAV_RIGHT);
    key(NAV_SCAN);
    assert(e->confirm == IP_DISCARD && w->state.flow.op == WIFI_IDLE);
    key(NAV_BACK);
    assert(!e->confirm && e->open && wifi_ip_dirty(w));
    key(NAV_BACK);
    assert(settings_select(&m, IP_DISCARD));
    key(NAV_ENTER);
    assert(!e->open && !w->state.ip[0].manual);
    key(NAV_ENTER);
    key(NAV_ENTER);
    assert(e->draft.manual && !strcmp(e->draft.value[IP_ADDRESS], w->state.networks[0].ip));
    key(NAV_DOWN);
    key(NAV_ENTER);
    assert(settings_wifi_submit_ip(w, "192.168.2.88"));
    key(NAV_RIGHT);
    key(NAV_ENTER);
    assert(e->focus == IP_ROUTER && settings_wifi_submit_ip(w, "192.168.2.254"));
    key(NAV_DOWN);
    key(NAV_ENTER);
    assert(e->focus == IP_DNS && settings_wifi_submit_ip(w, "192.168.2.53"));
    key(NAV_LEFT);
    key(NAV_ENTER);
    assert(e->focus == IP_MASK && !settings_wifi_submit_ip(w, "255.0.255.0"));
    assert(!settings_wifi_submit_ip(w, "255.255.255.255")); /* no space for a distinct router */
    assert(!settings_wifi_submit_ip(w, "0.0.0.0"));
    key(NAV_BACK);
    assert(!e->editing && e->open && !strcmp(e->draft.value[IP_MASK], "255.255.255.0"));
    key(NAV_DOWN);
    key(NAV_ENTER);
    assert(!e->open && w->state.ip[0].manual && !w->state.ip[1].manual);
    assert(!strcmp(settings_wifi_ip(&w->state.networks[0], &w->state.ip[0], IP_ADDRESS), "192.168.2.88"));
    assert(!strcmp(settings_wifi_ip(&w->state.networks[0], &w->state.ip[0], IP_ROUTER), "192.168.2.254"));
    key(NAV_ENTER);
    assert(settings_select(&m, IP_DNS));
    key(NAV_ENTER);
    assert(settings_wifi_submit_ip(w, "123.123.123.123") && wifi_ip_dirty(w));
    key(NAV_ENTER);
    assert(settings_wifi_submit_ip(w, "192.168.2.53") && !wifi_ip_dirty(w));
    key(NAV_BACK);
    assert(!e->open);
    key(NAV_ENTER);
    key(NAV_LEFT);
    key(NAV_DOWN);
    key(NAV_ENTER);
    assert(!w->state.ip[0].manual &&
           !strcmp(settings_wifi_ip(&w->state.networks[0], &w->state.ip[0], IP_ADDRESS), w->state.networks[0].ip));
    key(NAV_ENTER);
    key(NAV_RIGHT);
    assert(!strcmp(e->draft.value[IP_DNS], "192.168.2.53"));
    key(NAV_UP);
    key(NAV_ENTER);
    key(NAV_LEFT);
    key(NAV_ENTER);
    key(NAV_ENTER);
    assert(w->state.flow.op == WIFI_FORGETTING);
    finish_flow(w);
    assert(!w->state.ip[0].manual && !w->state.ip[0].value[IP_ADDRESS][0]);
}

int main(void)
{
    check_grid();
    check_more();
    check_system();
    check_storage();
    check_summaries();
    check_keyboard();
    check_edit();
    check_sound();
    check_display_levels();
    check_display_times();
    check_networks();
    check_wifi_focus();
    check_wifi_password_and_switch();
    check_wifi_connectivity();
    check_invalid_ip();
    check_ip_settings();
    return 0;
}
