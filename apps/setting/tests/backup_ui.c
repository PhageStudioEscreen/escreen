/* Public navigation and the production async runner. All storage is a fixture. */
#include "settings_model.h"
#include <assert.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

static settings_model_t model;
static settings_backup_t * const s = &model.backup;

static void key(settings_key_t k)
{
    assert(settings_input(&model, k));
}
static void tap(int row)
{
    assert(settings_select(&model, row));
    key(NAV_ENTER);
}
static void settle(backup_panel_t panel)
{
    for(int i = 0; i < 1000 && s->data->job; i++) {
        usleep(5000);
        settings_tick(&model, 5);
    }
    assert(!s->data->job && s->panel == panel);
}
static void approve(void)
{
    assert(s->panel == BK_CONFIRM && !s->focus);
    key(NAV_RIGHT);
    key(NAV_ENTER);
    if(s->data->job) {
        assert(!settings_select(&model, 1));
        key(NAV_BACK);
        assert(model.page == PAGE_BACKUP);
    }
}
int main(void)
{
    settings_init(&model);
    int home = 0;
    while(home < HOME_COUNT && settings_home[home] != PAGE_MORE) home++;
    tap(home);
    assert(model.page == PAGE_MORE);
    tap(5);
    assert(model.page == PAGE_BACKUP);
    settle(BK_HOME);
    assert(!s->data->count && !s->data->schedule.enabled);
    tap(0);
    assert(s->panel == BK_PICK && s->data->include[0] && !s->data->include[1]);
    tap(0);
    key(NAV_ENTER);
    assert(s->panel == BK_PICK);
    tap(0);
    approve();
    settle(BK_HOME);
    assert(s->data->count == 1 && !s->data->records[0].locked);
    tap(2);
    tap(0);
    assert(s->draft.enabled);
    tap(1);
    tap(0);
    tap(7);
    assert(s->panel == BK_PLAN && s->draft.days == 126);
    assert(settings_select(&model, 2));
    key(NAV_RIGHT);
    assert(settings_select(&model, 3));
    key(NAV_LEFT);
    assert(settings_select(&model, 4));
    key(NAV_RIGHT);
    tap(5);
    approve();
    settle(BK_HOME);
    assert(s->data->schedule.enabled && s->data->schedule.keep == 4 && s->data->schedule.minute == 119);
    tap(1);
    tap(0);
    settle(BK_DETAIL);
    assert(s->data->item_count == 1 && !strcmp(s->data->items[0].key, "system"));
    tap(1);
    approve();
    settle(BK_HOME);
    assert(s->data->records[0].locked);
    tap(1);
    tap(0);
    settle(BK_DETAIL);
    assert(!settings_select(&model, 2));
    tap(0);
    settle(BK_CONFIRM);
    approve();
    settle(BK_HOME);
    assert(s->data->queued);
    tap(3);
    approve();
    settle(BK_HOME);
    assert(!s->data->queued);
    tap(1);
    tap(0);
    settle(BK_DETAIL);
    tap(1);
    approve();
    settle(BK_HOME);
    assert(!s->data->records[0].locked);
    tap(1);
    tap(0);
    settle(BK_DETAIL);
    tap(2);
    key(NAV_BACK);
    assert(s->panel == BK_DETAIL);
    tap(2);
    approve();
    settle(BK_HOME);
    assert(!s->data->count);
    if(getenv("BACKUP_BAD_REPLY")) {
        tap(0);
        tap(0);
        approve();
        settle(BK_FAILED);
        key(NAV_ENTER);
        settle(BK_HOME);
        assert(s->data->count == 1);
        assert(!setenv("CHECK_TRUST", "valid", 1));
        tap(1);
        tap(0);
        settle(BK_DETAIL);
        tap(0);
        settle(BK_CONFIRM);
        assert(s->data->grant_count == 2 && !s->grant && !s->focus);
        assert(strlen(s->data->grants[0].fingerprint) == 64);
        assert(strstr(s->data->grants[1].scope, "timer"));
        approve();
        assert(s->grant == 1 && !s->focus && !s->data->job);
        approve();
        assert(s->grant == 2 && !s->focus && !s->data->job);
        key(NAV_BACK);
        assert(s->panel == BK_DETAIL);
        assert(!setenv("CHECK_TRUST", "broken", 1));
        tap(0);
        settle(BK_FAILED);
        assert(!unsetenv("CHECK_TRUST"));
    }
    key(NAV_BACK);
    assert(model.page == PAGE_MORE && !s->data && model.tile == 5);
    tap(5);
    key(NAV_BACK);
    assert(model.page == PAGE_MORE && !s->data);
    assert(unsetenv("PGS_BACKUP_TEST_TOOL") == 0);
    tap(5);
    settle(BK_FAILED);
    key(NAV_BACK);
    assert(model.page == PAGE_MORE && !s->data);
    key(NAV_BACK);
    return 0;
}
