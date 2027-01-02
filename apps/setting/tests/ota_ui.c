#include "settings_model.h"
#include <assert.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

static settings_model_t model;
static void key(settings_key_t k)
{
    assert(settings_input(&model, k));
}

static void settle(ota_phase_t phase)
{
    for(int i = 0; i < 1000 && model.ota.data.job; i++) {
        usleep(5000);
        settings_tick(&model, 5);
    }
    assert(!model.ota.data.job && model.ota.data.phase == phase);
}

int main(void)
{
    settings_init(&model);
    int slot = 0;
    while(slot < HOME_COUNT && settings_home[slot] != PAGE_MORE) slot++;
    assert(settings_select(&model, slot));
    key(NAV_ENTER);
    assert(model.page == PAGE_MORE && settings_select(&model, 6));
    key(NAV_ENTER);
    assert(model.page == PAGE_OTA && !settings_select(&model, 0));
    settle(OTA_IDLE);
    key(NAV_ENTER);
    key(NAV_ENTER);
    settle(OTA_AVAILABLE);
    assert(model.ota.data.missing_mib == 1244 && model.ota.data.free_mib == 420);
    key(NAV_ENTER); /* No download while the device reports insufficient space. */
    settle(OTA_VERIFIED);
    assert(!model.ota.data.installable);
    key(NAV_LEFT);
    key(NAV_ENTER);
    assert(model.ota.cleanup && model.ota.confirm && !model.ota.proceed);
    key(NAV_BACK);
    assert(!model.ota.confirm && !model.ota.data.job);
    assert(settings_select(&model, 1));
    key(NAV_ENTER);
    assert(model.ota.cleanup && !model.ota.proceed);
    key(NAV_RIGHT);
    key(NAV_ENTER);
    settle(OTA_IDLE);
    assert(model.ota.data.cleaned && !model.ota.cleanup);
    key(NAV_ENTER);
    settle(OTA_AVAILABLE);
    assert(!strcmp(model.ota.data.version, "0.9.3") && model.ota.data.total == 1024);
    key(NAV_ENTER);
    settle(OTA_CHECKING);
    assert(!settings_select(&model, 0));
    key(NAV_ENTER);
    settings_tick(&model, 2100);
    settle(OTA_DOWNLOADING);
    assert(model.ota.data.done == 512 && model.ota.data.speed == 128);
    key(NAV_BACK);
    assert(!model.ota.data.job && model.page == PAGE_MORE && model.tile == 6);
    key(NAV_ENTER);
    settle(OTA_VERIFIED);
    key(NAV_ENTER);
    assert(model.ota.confirm && !model.ota.proceed);
    key(NAV_ENTER);
    assert(!model.ota.confirm && !model.ota.data.job);
    key(NAV_ENTER);
    key(NAV_RIGHT);
    key(NAV_BACK);
    assert(!model.ota.confirm && !model.ota.data.job);
    key(NAV_ENTER);
    assert(settings_select(&model, 1));
    key(NAV_ENTER);
    assert(model.ota.installing);
    key(NAV_ENTER);
    settle(OTA_ERROR);
    assert(strstr(model.ota.data.error, "校验失败"));
    key(NAV_ENTER);
    settle(OTA_ERROR);
    assert(!*model.ota.data.token);
    key(NAV_BACK);
    unsetenv("PGS_OTA_TEST_TOOL");
    key(NAV_ENTER);
    settle(OTA_ERROR);
    key(NAV_BACK);
    assert(model.page == PAGE_MORE);
    return 0;
}
