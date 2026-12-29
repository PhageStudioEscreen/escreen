#include "settings_model.h"
#include "reset/option.h"
#include "restart/option.h"
#include "loader/option.h"

static void enter(settings_model_t * m)
{
    m->system = (settings_system_t){0};
}

static bool select_item(settings_model_t * m, int id)
{
    settings_system_t * s = &m->system;
    if(s->result == SYSTEM_PENDING || system_reboot_sent(s, m->tile)) return false;
    if(s->confirm) {
        if(id != SYSTEM_CANCEL && id != SYSTEM_PROCEED) return false;
        s->confirm = id;
    } else {
        if(id < 0 || id >= SYSTEM_ROWS) return false;
        m->tile   = id;
        s->result = SYSTEM_IDLE;
    }
    return true;
}

static void run_action(settings_model_t * m)
{
    settings_system_t * s = &m->system;
    setting_id_t action   = settings_item(m, m->tile).key;
    s->result = m->backend->system_action ? m->backend->system_action(&m->data, action, &s->job) : SYSTEM_FAILED;
    /* A missing token would restart the operation on every tick. */
    if(s->result == SYSTEM_PENDING && s->job <= 0) s->result = SYSTEM_FAILED;
    if(s->result != SYSTEM_PENDING) s->job = 0;
    if(s->result == SYSTEM_DONE && action == KEY_SYSTEM_RESET && !m->backend->stage) usb_test_reset(m);
}

static bool input(settings_model_t * m, settings_key_t key)
{
    settings_system_t * s = &m->system;
    if(s->result == SYSTEM_PENDING || key == NAV_SCAN) return true;
    if(system_reboot_sent(s, m->tile)) return key != NAV_BACK;
    if(s->confirm) {
        if(key == NAV_BACK) {
            s->confirm = 0;
        } else if(key == NAV_ENTER) {
            bool proceed = s->confirm == SYSTEM_PROCEED;
            s->confirm   = 0;
            if(proceed) run_action(m);
        } else {
            s->confirm = key == NAV_RIGHT || key == NAV_DOWN ? SYSTEM_PROCEED : SYSTEM_CANCEL;
        }
    } else if(key == NAV_BACK) {
        return false;
    } else if(key == NAV_ENTER) {
        if(m->backend->prepare_action && !m->backend->prepare_action(&m->data, settings_item(m, m->tile).key)) {
            s->result = SYSTEM_IDLE;
            return true;
        }
        s->result  = SYSTEM_IDLE;
        s->confirm = SYSTEM_CANCEL;
    } else {
        int step = key == NAV_UP || key == NAV_LEFT ? -1 : 1;
        select_item(m, settings_cycle(m->tile, SYSTEM_ROWS, step));
    }
    return true;
}

static bool tick(settings_model_t * m, uint32_t elapsed_ms)
{
    (void)elapsed_ms;
    if(m->system.result != SYSTEM_PENDING) return false;
    run_action(m);
    return m->system.result != SYSTEM_PENDING;
}

static const settings_controller_t controller = {.enter = enter, .select = select_item, .input = input, .tick = tick};

const settings_page_def_t more_system_page = {
    .title     = "系统管理",
    .list_rows = SYSTEM_ROWS,
    .items     = {[SYSTEM_RESET] = &reset_option, [SYSTEM_RESTART] = &restart_option, [SYSTEM_LOADER] = &loader_option},
    .controller = &controller,
};
