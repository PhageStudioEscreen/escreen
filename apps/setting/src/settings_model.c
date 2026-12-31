#include "settings_model.h"
#include "menus/display/display.h"
#include "menus/more/storage/storage.h"

#include <stdio.h>
#include <string.h>

void settings_init_with_backend(settings_model_t * m, const settings_backend_t * backend)
{
    memset(m, 0, sizeof(*m));
    m->backend = backend;
    backend->load(&m->data);
    for(int i = PAGE_HOME + 1; i < PAGE_COUNT; i++) {
        const settings_controller_t * controller = settings_pages[i]->controller;
        if(controller && controller->init) controller->init(m);
    }
}

void settings_init(settings_model_t * m)
{
    settings_init_with_backend(m, &settings_default_backend);
}

bool settings_can_edit(const settings_model_t * m, setting_id_t key)
{
    if(key <= KEY_NONE || key >= KEY_COUNT) return false;
    return m->backend->stage ? m->data.preferences.writable[key] : m->backend->write != NULL;
}

bool settings_change(settings_model_t * m, setting_id_t key, uint8_t value)
{
    if(!settings_can_edit(m, key)) return false;
    return m->backend->stage ? m->backend->stage(&m->data, key, value) : m->backend->write(&m->data, key, value);
}

void settings_flush(settings_model_t * m)
{
    if(m->backend->flush) m->backend->flush(&m->data);
}

void settings_refresh(settings_model_t * m)
{
    if(m->backend->refresh) m->backend->refresh(&m->data);
    if(m->page == PAGE_LANGUAGE && m->data.clock.mode && !m->clock.detail && !m->clock.edit) clock_reload(m);
}

static bool supported(const settings_model_t * m, settings_page_t page)
{
    if(page == PAGE_WLAN) return m->wifi.backend != NULL;
    if(!m->backend->stage) return true;
    if(page == PAGE_LANGUAGE) return m->data.clock.mode != CLOCK_LEGACY;
    return page != PAGE_USB || m->data.usb_info.mode != USB_DEMO;
}

uint8_t settings_number(const settings_model_t * m, setting_id_t key)
{
    if(key >= KEY_MIC_GAIN && key <= KEY_MIC_NOISE_REDUCTION) return mic_control_value(m, mic_settings_device(m), key);
    return m->editing && m->edit_key == key ? m->draft : m->data.values[key].number;
}

const char * settings_text(const settings_model_t * m, setting_id_t key)
{
    const char * text = m->data.values[key].text;
    return text && *text ? text : "--";
}

static const char * choice_label(const settings_item_t * item, unsigned value)
{
    if(item->kind == ITEM_DURATION) return value <= item->maximum ? item->durations[value].label : "--";
    return value < CHOICE_LIMIT && item->options[value] ? item->options[value] : "--";
}

const char * settings_choice(const settings_model_t * m, settings_page_t page, setting_id_t key)
{
    unsigned value = settings_number(m, key);
    for(int i = 0; i < PAGE_ITEM_CAPACITY; i++) {
        const settings_item_t * item = settings_pages[page]->items[i];
        if(item && item->key == key) return choice_label(item, value);
    }
    return "--";
}

void settings_readonly(settings_item_t * item, const char * text)
{
    item->kind       = ITEM_INFO;
    item->options[0] = text;
}

/* Keep the existing editable demo when no clock observer was supplied. */
static const settings_controller_t * page_controller(const settings_model_t * m)
{
    if(m->page == PAGE_HOME) return NULL;
    if(m->page == PAGE_USB && m->data.usb_info.mode != USB_DEMO) return &usb_info_controller;
    if(m->page == PAGE_LANGUAGE && m->data.clock.mode != CLOCK_LEGACY) return &clock_controller;
    return settings_pages[m->page]->controller;
}

settings_item_t settings_item(const settings_model_t * m, int index)
{
    const settings_page_def_t * page = settings_pages[m->page];
    if(!page || index < 0 || index >= (page->list_rows ? page->list_rows : TILE_COUNT)) return (settings_item_t){0};
    const settings_controller_t * controller = page_controller(m);
    if(controller && controller->item) return controller->item(m, index);
    if(!page->items[index]) return (settings_item_t){0};
    settings_item_t item = *page->items[index];
    if(item.kind == ITEM_LINK) item.label = settings_pages[item.target]->title;
    if((item.kind == ITEM_LINK || item.kind == ITEM_INFO) && item.key != KEY_NONE)
        item.options[0] = settings_text(m, item.key);
    if(page->resolve) page->resolve(m, &item);
    if(item.kind == ITEM_LINK && !supported(m, item.target)) item.options[0] = "暂不可用";
    return item;
}

const char * settings_percent(unsigned value, char scratch[16])
{
    snprintf(scratch, 16, "%u%%", value);
    return scratch;
}

const char * settings_value(const settings_model_t * m, int index, char scratch[16])
{
    settings_item_t item = settings_item(m, index);
    if(item.key == KEY_BATTERY_LEVEL) return battery_level_text(m, scratch);
    if(item.key == KEY_BATTERY_CHARGING) return battery_charge_text(m);
    if(item.key == KEY_MORE_STORAGE) {
        const storage_partition_t * user = &m->data.partitions[PARTITION_USER];
        if(storage_usage_percent(user) < 0) return "--";
        storage_capacity_text(scratch, user->used_mib);
        return scratch;
    }
    if(item.key == KEY_STORAGE_SYSTEM || item.key == KEY_STORAGE_USER) {
        int partition = item.key == KEY_STORAGE_SYSTEM ? PARTITION_SYSTEM : PARTITION_USER;
        int usage     = storage_usage_percent(&m->data.partitions[partition]);
        return usage < 0 ? "--" : settings_percent(usage, scratch);
    }
    unsigned value = settings_number(m, item.key);
    switch(item.kind) {
        case ITEM_LEVEL: return settings_percent(settings_clamp_level(&item, value), scratch);
        case ITEM_TOGGLE: return value ? "开启" : "关闭";
        case ITEM_DURATION:
        case ITEM_CHOICE: return choice_label(&item, value);
        default: return item.options[0] ? item.options[0] : "--";
    }
}

const char * settings_summary(const settings_model_t * m, char scratch[SETTINGS_SUMMARY_SIZE])
{
    settings_page_t page = settings_home[m->home];
    if(!supported(m, page)) return "暂不可用";
    if(m->backend->stage && (page == PAGE_DISPLAY || page == PAGE_SOUND) && !m->data.preferences.available)
        return "暂无偏好";
    return settings_pages[page]->summary(m, scratch);
}

bool settings_select(settings_model_t * m, int index)
{
    if(m->data.audio_suspended && (m->page == PAGE_SOUND || m->page == PAGE_MICROPHONE)) return false;
    if(index < 0) return false;
    const settings_controller_t * controller = page_controller(m);
    if(m->page == PAGE_HOME) {
        if(index >= HOME_COUNT) return false;
        m->home = index;
    } else if(controller) {
        return controller->select(m, index);
    } else {
        const settings_page_def_t * page = settings_pages[m->page];
        if(index >= (page->list_rows ? page->list_rows : TILE_COUNT) || !page->items[index]) return false;
        if(index != m->tile) m->editing = false;
        m->tile = index;
    }
    return true;
}

static void edit_input(settings_model_t * m, settings_key_t key)
{
    if(key == NAV_BACK) {
        m->editing = false;
    } else if(key == NAV_ENTER) {
        m->write_failed = !settings_change(m, m->edit_key, m->draft);
        m->editing      = m->write_failed;
    } else {
        int step             = key == NAV_LEFT || key == NAV_DOWN ? -1 : 1;
        settings_item_t item = settings_item(m, m->tile);
        if(item.kind == ITEM_LEVEL) {
            int next = m->draft + step * item.step;
            if(next >= item.minimum && next <= item.maximum) m->draft = next;
        } else if(item.kind == ITEM_DURATION) {
            m->draft = settings_cycle(m->draft, item.maximum + 1, step);
        } else {
            int count = 0;
            while(count < CHOICE_LIMIT && item.options[count]) count++;
            if(count) m->draft = settings_cycle(m->draft, count, step);
        }
    }
}

bool settings_tick(settings_model_t * m, uint32_t elapsed_ms)
{
    settings_page_t visible = m->page == PAGE_HOME ? settings_home[m->home] : m->page;
    m->data.input_watched   = !m->data.audio_suspended && m->page == PAGE_MICROPHONE;
    m->data.audio_watched   = !m->data.audio_suspended && (visible == PAGE_SOUND || visible == PAGE_MICROPHONE);
    m->data.audio_changed   = false;
    m->data.clock_watched   = m->page == PAGE_MORE || m->page == PAGE_LANGUAGE;
    bool watch_usb          = visible == PAGE_USB && !m->data.audio_suspended && m->data.usb_info.mode != USB_DEMO;
    if(watch_usb != m->data.usb_watched) {
        m->data.usb_watched = watch_usb;
        m->data.usb_session++;
        m->data.usb_refresh = false;
        m->usb.refresh_ms   = 0;
        if(watch_usb) {
            if(m->backend->stage && m->data.preferences.context) m->data.usb_info = (usb_info_t){.mode = USB_READING};
            m->data.request_info = true;
        }
    }
    m->data.info_watched = watch_usb || m->page == PAGE_MORE || m->page == PAGE_ABOUT || m->page == PAGE_STORAGE ||
                           m->page == PAGE_LANGUAGE;
    m->data.keyboard_watched = m->page == PAGE_KEYBOARD_DETAILS;
    m->data.battery_watched  = m->page == PAGE_BATTERY;
    m->data.battery_visible =
        m->data.battery_watched || (m->page == PAGE_HOME && settings_home[m->home] == PAGE_BATTERY);
    m->data.keyboard_changed = m->data.battery_changed = false;
    m->data.preferences_changed = m->data.info_changed = m->data.display_changed = false;
    bool changed = m->backend->poll && m->backend->poll(&m->data, elapsed_ms);
    /* A skipped test can still have a child to reap after leaving WLAN. */
    bool wifi_home = m->page == PAGE_HOME && settings_home[m->home] == PAGE_WLAN &&
                     m->wifi.state.observation.status != WLAN_INTERACTIVE;
    bool wifi_changed = false;
    /* Start the observer even when the Bluetooth tile isn't selected.
     * Only the selected tile should be repainted by its publications. */
    if(m->page != PAGE_BT && m->bt.state.status == BT_PROBING && !m->bt.state.context)
        bt_poll(&m->bt, elapsed_ms);
    else if(m->page == PAGE_HOME && settings_home[m->home] == PAGE_BT && m->bt.state.status != BT_INTERACTIVE)
        changed |= bt_poll(&m->bt, elapsed_ms);
    if(m->page != PAGE_WLAN && (m->wifi.state.poll_pending || wifi_home))
        wifi_changed = settings_wifi_tick(&m->wifi, elapsed_ms) && wifi_home;
    const settings_controller_t * controller = page_controller(m);
    /* A background change to an ordinary tile must not recreate a custom
     * page's input field or interrupt an in-progress animation. */
    if(m->backend->stage && changed) {
        m->battery_internal = m->data.preferences.internal;
        m->mic_filter       = m->data.preferences.mic;
        if(m->page == PAGE_BATTERY) {
            if(!m->battery_internal)
                m->tile = BATTERY_READ_ONLY;
            else if(m->tile == BATTERY_READ_ONLY)
                m->tile = BATTERY_WARNING;
        }
        if(m->page == PAGE_DISPLAY && !display_row_enabled(m, m->tile)) m->tile = DISPLAY_BRIGHTNESS;
        bool prefs = m->page == PAGE_MICROPHONE || m->page == PAGE_HOME || m->page == PAGE_DISPLAY ||
                     m->page == PAGE_SOUND || m->page == PAGE_BATTERY || (m->page == PAGE_SYSTEM && !m->system.confirm);
        changed = (m->data.audio_changed && m->data.audio_watched) ||
                  (m->data.battery_changed && m->data.battery_visible) || (m->data.preferences_changed && prefs) ||
                  (m->data.display_changed && m->page == PAGE_DISPLAY) ||
                  (m->data.info_changed &&
                   (m->data.info_watched || (m->page == PAGE_HOME && settings_home[m->home] == PAGE_MORE)));
    }
    if(m->page == PAGE_MORE) changed |= proxy_tick(m, elapsed_ms);
    if(controller && controller->tick) return controller->tick(m, elapsed_ms) || (changed && m->backend->stage);
    return changed || wifi_changed;
}

static void open_page(settings_model_t * m, settings_page_t page)
{
    if(!supported(m, page)) return;
    if(m->page == PAGE_MORE) proxy_close(m);
    m->page = page;
    if(page == PAGE_MORE) proxy_read(m);
    m->tile = 0;
    if(page == PAGE_MORE || page == PAGE_STORAGE || page == PAGE_ABOUT) m->data.request_info = true;
    if((page == PAGE_MORE || page == PAGE_STORAGE) && m->backend->read_partitions)
        m->backend->read_partitions(m->data.partitions);
    const settings_controller_t * controller = page_controller(m);
    if(controller && controller->enter) controller->enter(m);
}

static void leave_page(settings_model_t * m)
{
    if(m->page == PAGE_MORE || m->page == PAGE_PROXY) proxy_close(m);
    if(m->page == PAGE_LANGUAGE) clock_close(m);
    if(m->page == PAGE_BACKUP) backup_close(m);
    if(m->page == PAGE_OTA) ota_close(m);
    settings_flush(m);
    settings_page_t category = settings_home[m->home];
    if(m->page == category)
        m->page = PAGE_HOME;
    else {
        m->page = category;
        m->tile = m->parent_tile;
        if(category == PAGE_MORE) proxy_read(m);
    }
}

static bool handle_input(settings_model_t * m, settings_key_t key)
{
    m->write_failed                          = false;
    bool home                                = m->page == PAGE_HOME;
    const settings_controller_t * controller = page_controller(m);
    if(controller) {
        if(m->backend->stage && !m->data.preferences.available && (m->page == PAGE_DISPLAY || m->page == PAGE_SOUND) &&
           key != NAV_BACK)
            return true;
        if(!controller->input(m, key)) leave_page(m);
        return true;
    }
    if(key == NAV_SCAN) return true;
    int * cursor             = home ? &m->home : &m->tile;
    settings_page_t category = settings_home[m->home];
    int rows                 = home ? 0 : settings_pages[m->page]->list_rows;
    if(m->editing) {
        edit_input(m, key);
    } else if(rows && (key == NAV_UP || key == NAV_DOWN || key == NAV_LEFT || key == NAV_RIGHT)) {
        const uint8_t * order = settings_pages[m->page]->order;
        int row               = *cursor;
        if(order) {
            row = 0;
            while(row < rows && order[row] != *cursor) row++;
        }
        row     = settings_cycle(row, rows, key == NAV_UP || key == NAV_LEFT ? -1 : 1);
        *cursor = order ? order[row] : row;
    } else if(key == NAV_UP || key == NAV_DOWN) {
        int columns = home ? HOME_COLUMNS : 2;
        *cursor += *cursor < columns ? columns : -columns;
        if(home && *cursor >= HOME_COUNT) *cursor = HOME_COUNT - 1;
    } else if(key == NAV_LEFT || key == NAV_RIGHT) {
        *cursor = settings_cycle(*cursor, home ? HOME_COUNT : TILE_COUNT, key == NAV_LEFT ? -1 : 1);
    } else if(key == NAV_BACK || (!home && settings_item(m, m->tile).kind == ITEM_INFO)) {
        if(home) return false;
        leave_page(m);
    } else if(home) {
        open_page(m, category);
    } else {
        settings_item_t item = settings_item(m, m->tile);
        uint8_t value        = settings_number(m, item.key);
        if(item.kind == ITEM_LINK) {
            m->parent_tile = m->tile;
            open_page(m, item.target);
        } else if(item.kind == ITEM_TOGGLE) {
            m->write_failed = !settings_change(m, item.key, !value);
        } else {
            m->edit_key = item.key;
            m->draft    = value;
            m->editing  = true;
        }
    }
    return true;
}

/* Only compare navigation state around a dispatched action. Never infer
 * keystrokes from redraws, typed content, discovery or other background data. */
typedef struct
{
    int page, home, tile, focus, action, panel, subpanel;
} navigation_t;

static navigation_t navigation(const settings_model_t * m)
{
    navigation_t n = {.page = m->page, .home = m->home, .tile = m->tile};
    switch(m->page) {
        case PAGE_SOUND:
        case PAGE_MICROPHONE: {
            const settings_audio_t * a = m->page == PAGE_SOUND ? &m->sound : &m->microphone;
            n.focus                    = a->focus;
            n.action                   = a->mute_focus;
            n.panel                    = a->picking;
            n.subpanel                 = a->pcm_detail || a->diagnostics;
            break;
        }
        case PAGE_BACKUP:
            n.focus  = m->backup.focus;
            n.panel  = m->backup.panel;
            n.action = m->backup.grant;
            break;
        case PAGE_PROXY:
            n.tile     = m->proxy.draft.enabled;
            n.panel    = m->proxy.panel;
            n.focus    = m->proxy.focus;
            n.action   = m->proxy.choice;
            n.subpanel = m->proxy.confirm;
            break;
        case PAGE_LANGUAGE:
            n.panel  = m->clock.detail;
            n.action = m->clock.twelve;
            n.focus  = m->clock.zone;
            break;
        case PAGE_KEYBOARD_DETAILS: n.panel = m->keyboard.page; break;
        case PAGE_WLAN:
            n.focus    = m->wifi.cursor;
            n.action   = m->wifi.action;
            n.panel    = m->wifi.details;
            n.subpanel = m->wifi.local.open;
            break;
        case PAGE_APPS:
            n.focus  = m->apps.selected;
            n.panel  = m->apps.screen;
            n.action = m->apps.screen == APPS_DETAIL ? (int)m->apps.action : m->apps.home_index;
            switch(m->apps.screen) {
                case APPS_VERSIONS: n.subpanel = m->apps.version_index; break;
                case APPS_LOCAL: n.subpanel = m->apps.local_index; break;
                case APPS_CACHE: n.subpanel = m->apps.cache_index; break;
                case APPS_SOURCES: n.subpanel = m->apps.source_index; break;
                case APPS_SOURCE_DETAIL: n.subpanel = m->apps.source_action; break;
                case APPS_CONFIRM:
                case APPS_LOCAL_CONFIRM:
                case APPS_TRUST:
                case APPS_CLEAN:
                case APPS_REMOVE: n.subpanel = m->apps.confirm; break;
                default: break;
            }
            break;
        case PAGE_USB:
            n.focus    = m->usb.focus;
            n.panel    = m->usb.detail;
            n.action   = m->usb.prompt ? m->usb.prompt : m->usb.confirm;
            n.subpanel = m->usb.editing || m->usb.keep || m->usb.toggle_focus;
            break;
        case PAGE_SYSTEM: n.action = m->system.confirm; break;
        default: break;
    }
    return n;
}

bool settings_input(settings_model_t * m, settings_key_t key)
{
    if(m->data.audio_suspended && (m->page == PAGE_SOUND || m->page == PAGE_MICROPHONE)) return true;
    navigation_t before = navigation(m);
    bool handled        = handle_input(m, key);
    if(handled && !m->write_failed && !m->data.feedback && key != NAV_SCAN) {
        navigation_t after = navigation(m);
        if(memcmp(&before, &after, sizeof(before))) m->data.feedback = FEEDBACK_KEY;
    }
    return handled;
}
