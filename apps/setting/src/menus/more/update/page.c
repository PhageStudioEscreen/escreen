#include "settings_model.h"

bool ota_busy(const ota_data_t * s)
{
    return s->phase == OTA_CHECKING || s->phase == OTA_DOWNLOADING || s->phase == OTA_VERIFYING ||
           s->phase == OTA_REBOOTING;
}
void ota_close(settings_model_t * m)
{
    if(m->backend->ota) m->backend->ota->close(&m->ota.data);
    m->ota = (settings_ota_t){0};
}
static void start(settings_model_t * m, ota_op_t op)
{
    ota_data_t * s = &m->ota.data;
    m->ota.elapsed = 0;
    if(!m->backend->ota || !m->backend->ota->start(s, op)) {
        s->phase = OTA_ERROR;
        s->error = "此系统没有在线更新服务";
    } else if(op != OTA_STATUS || !ota_busy(s))
        s->phase = OTA_CHECKING;
}
static void enter(settings_model_t * m)
{
    ota_close(m);
    start(m, OTA_STATUS);
}
static bool select_row(settings_model_t * m, int index)
{
    if(m->ota.confirm) {
        if(index != 0 && index != 1) return false;
        m->ota.proceed = index == 1;
        return true;
    }
    if(m->ota.data.job || ota_busy(&m->ota.data)) return false;
    if(index != 0 && !(index == 1 && *m->ota.data.cleanup_token)) return false;
    m->ota.cleanup = index == 1;
    return true;
}
static bool input(settings_model_t * m, settings_key_t key)
{
    settings_ota_t * o = &m->ota;
    if(o->installing || o->data.phase == OTA_REBOOTING) return true;
    if(o->confirm) {
        if(key == NAV_BACK || key == NAV_ENTER) {
            o->confirm = false;
            if(key == NAV_ENTER && o->proceed) {
                start(m, o->cleanup ? OTA_RELEASE : OTA_INSTALL);
                o->installing = o->data.job != NULL;
            }
            o->proceed = false;
            if(!o->installing) o->cleanup = false;
        } else if(key != NAV_SCAN)
            o->proceed = key == NAV_RIGHT || key == NAV_DOWN;
        return true;
    }
    if(key == NAV_BACK) return false;
    if(o->data.job || ota_busy(&o->data)) return true;
    if(key == NAV_SCAN) {
        o->cleanup = false;
        start(m, OTA_STATUS);
        return true;
    }
    if(key == NAV_LEFT || key == NAV_UP || key == NAV_RIGHT || key == NAV_DOWN) {
        if(*o->data.cleanup_token) o->cleanup = !o->cleanup;
        return true;
    }
    if(key == NAV_ENTER && (o->cleanup || o->data.installable)) {
        o->confirm = true;
        return true;
    }
    if(key == NAV_ENTER) start(m, o->data.phase == OTA_AVAILABLE && !o->data.missing_mib ? OTA_DOWNLOAD : OTA_CHECK);
    return true;
}
static bool tick(settings_model_t * m, uint32_t elapsed)
{
    ota_data_t * s = &m->ota.data;
    if(s->job) {
        bool done = m->backend->ota->poll(s);
        if(done) {
            m->ota.installing = false;
            m->ota.cleanup    = false;
        }
        return done;
    }
    if(s->phase == OTA_REBOOTING) return false;
    if(!ota_busy(s)) return false;
    m->ota.elapsed += elapsed;
    if(m->ota.elapsed < 2000) return false;
    start(m, OTA_STATUS);
    return s->phase == OTA_ERROR;
}
static const settings_controller_t controller = {.enter = enter, .input = input, .select = select_row, .tick = tick};
static const settings_item_t action           = {.kind = ITEM_ACTION, .label = "检查更新"};
const settings_page_def_t more_update_page    = {
       .title = "系统更新", .list_rows = 1, .items = {&action}, .controller = &controller};
