#include "settings_model.h"
#include "pgs_paths.h"
#include <unistd.h>
#include <errno.h>
#include <fcntl.h>
#include <sys/file.h>
#include <assert.h>
#include <stdlib.h>
#include <string.h>

static settings_model_t m;
static settings_usb_t * const u = &m.usb;
static usb_control_t * const tx = &m.data.usb_control;

static void key(settings_key_t k)
{
    m.data.feedback = FEEDBACK_NONE;
    assert(settings_input(&m, k));
}

static void tap(int id)
{
    assert(settings_select(&m, id));
    key(NAV_ENTER);
}

static char store[PGS_PATH_MAX];

static void restart(const char * mode)
{
    unsetenv("PGS_SIM_USB_FAULT");
    unsetenv("PGS_SIM_USB_TEST");
    if(mode)
        assert(!setenv("PGS_SIM_USB", mode, 1));
    else
        unsetenv("PGS_SIM_USB");
    settings_init(&m);
    int home = 0;
    while(home < HOME_COUNT && settings_home[home] != PAGE_USB) home++;
    tap(home);
    settings_tick(&m, 10);
    assert(m.page == PAGE_USB && m.data.usb_watched);
}

static void init(const char * mode)
{
    assert(!unlink(store) || errno == ENOENT);
    restart(mode);
}

static void config(void)
{
    tap(USB_SHARE);
    assert(u->detail && m.tile == USB_SHARE);
    key(NAV_ENTER);
    assert(usb_configuring(u) && u->focus == USB_ADDRESS);
}

static void edit(int id, const char * value)
{
    tap(id);
    assert(u->editing && !settings_select(&m, USB_SAVE));
    assert(usb_submit_ip(u, value) && !u->editing);
}

static void start_trial(bool rebind)
{
    if(rebind) {
        assert(u->prompt == USB_ASK_CANCEL && !settings_select(&m, USB_ACCEPT));
        tap(USB_ASK_START);
    }
    assert(tx->phase == USB_APPLYING && tx->rebind == rebind);
    key(NAV_ENTER);
    assert(!settings_select(&m, USB_ACCEPT));
    settings_tick(&m, tx->remaining_ms - 1);
    assert(tx->phase == USB_APPLYING);
    assert(settings_tick(&m, 1) && tx->phase == USB_TRYING && tx->remaining_ms == 30000 && !u->keep);
    assert(!settings_select(&m, USB_SAVE) && !settings_select(&m, USB_TOGGLE) && !settings_select(&m, USB_ASK_START));
}

static void check_network(void)
{
    init(NULL);
    config();
    assert(!usb_config_dirty(&m) && !settings_select(&m, USB_SAVE));
    key(NAV_UP);
    assert(u->focus == USB_WINDOWS);
    key(NAV_UP);
    assert(u->focus == USB_TEST);
    key(NAV_ENTER);
    assert(tx->phase == USB_TESTING && !settings_select(&m, USB_TEST));
    key(NAV_BACK);
    assert(tx->phase == USB_IDLE);
    tap(USB_ADDRESS);
    assert(!usb_submit_ip(u, "192.168.137.1000") && u->editing);
    key(NAV_BACK);
    edit(USB_ADDRESS, "192.168.137.1");
    tap(USB_SAVE);
    assert(u->focus == USB_GATEWAY && u->error && tx->phase == USB_IDLE);
    edit(USB_ADDRESS, "192.168.2.100");
    edit(USB_GATEWAY, "192.168.2.1");
    tap(USB_SAVE);
    assert(u->error && strstr(u->error, "WLAN") && u->focus == USB_ADDRESS);
    key(NAV_BACK);
    assert(u->confirm == IP_KEEP_EDITING);
    assert(!settings_select(&m, USB_TEST));
    key(NAV_ENTER);
    assert(!u->confirm && usb_config_dirty(&m));
    key(NAV_BACK);
    tap(IP_DISCARD);
    assert(!usb_configuring(u) && u->detail);
    tap(USB_CONFIG);
    edit(USB_ADDRESS, "192.168.137.101");
    assert(!settings_select(&m, USB_TEST));
    key(NAV_SCAN);
    assert(tx->phase == USB_IDLE);
    tap(USB_SAVE);
    start_trial(false);
    assert(!strcmp(m.data.usb_info.address, "192.168.137.101/24") && m.data.usb_info.adb);
    assert(!strcmp(m.data.usb_network.value[IP_ADDRESS], "192.168.137.100"));
    key(NAV_ENTER); /* safe default */
    assert(tx->phase == USB_IDLE && !tx->saved && !usb_config_dirty(&m));
    assert(!strcmp(m.data.usb_info.address, "192.168.137.100/24"));
    edit(USB_ADDRESS, "192.168.137.102");
    edit(USB_MASK, "255.255.255.128");
    edit(USB_DNS, "192.168.137.2");
    tap(USB_SAVE);
    start_trial(false);
    assert(!strcmp(m.data.usb_info.address, "192.168.137.102/25"));
    assert(!setenv("PGS_SIM_USB_TEST", "dns", 1));
    key(NAV_RIGHT);
    key(NAV_ENTER);
    assert(tx->phase == USB_TESTING && tx->saved && m.data.feedback == FEEDBACK_SAVED);
    assert(!settings_select(&m, USB_ACCEPT));
    settings_tick(&m, 2000);
    assert(tx->phase == USB_REPORT && tx->result == USB_NO_DNS);
    tap(USB_DISMISS);
    assert(!usb_config_dirty(&m) && !strcmp(m.data.usb_network.value[IP_DNS], "192.168.137.2"));
    key(NAV_BACK);
    assert(u->detail && m.tile == USB_SHARE);
    key(NAV_BACK);
    assert(!u->detail && m.tile == USB_SHARE);
    key(NAV_BACK);
    assert(m.page == PAGE_HOME);
    key(NAV_ENTER);
    config();
    assert(!strcmp(u->draft.value[IP_ADDRESS], "192.168.137.102"));
    assert(!strcmp(u->draft.value[IP_MASK], "255.255.255.128"));
}

static void check_trial(void)
{
    init(NULL);
    config();
    tap(USB_MAC_LINUX);
    tap(USB_SAVE);
    key(NAV_ENTER);
    assert(tx->phase == USB_IDLE && !u->prompt && u->draft.mode == USB_ECM);
    tap(USB_SAVE);
    tap(USB_ASK_START);
    key(NAV_BACK);
    assert(tx->phase == USB_IDLE && m.data.usb_network.mode == USB_RNDIS);
    tap(USB_SAVE);
    start_trial(true);
    assert(m.data.usb_info.network == USB_NET_ECM && m.data.usb_network.mode == USB_RNDIS);
    key(NAV_RIGHT);
    m.data.feedback = FEEDBACK_NONE;
    settings_tick(&m, 29999);
    assert(tx->phase == USB_TRYING && tx->remaining_ms == 1 && !m.data.feedback);
    settings_tick(&m, 1);
    assert(tx->phase == USB_IDLE && m.data.usb_info.network == USB_NET_RNDIS && !m.data.feedback);
    assert(!settings_select(&m, USB_ACCEPT) && !usb_config_dirty(&m) && !u->keep);
    tap(USB_MAC_LINUX);
    tap(USB_SAVE);
    start_trial(true);
    tap(USB_ACCEPT);
    assert(m.data.usb_network.mode == USB_ECM && tx->phase == USB_TESTING);
    key(NAV_BACK);
    assert(tx->saved && m.data.usb_info.network == USB_NET_ECM);
    tap(USB_WINDOWS);
    tap(USB_SAVE);
    start_trial(true);
    m.data.audio_suspended = true;
    settings_tick(&m, 10);
    assert(tx->phase == USB_IDLE && m.data.usb_info.network == USB_NET_ECM && !usb_config_dirty(&m));
    m.data.audio_suspended = false;
    settings_tick(&m, 10);
    edit(USB_ADDRESS, "192.168.137.88");
    tap(USB_SAVE);
    settings_tick(&m, UINT32_MAX);
    assert(tx->phase == USB_IDLE && !strcmp(m.data.usb_info.address, "192.168.137.100/24"));
}

static void check_switches(void)
{
    init(NULL);
    tap(USB_TRANSFER);
    tap(USB_TOGGLE);
    start_trial(true);
    tap(USB_ACCEPT);
    assert(tx->saved && m.data.usb_info.mtp && settings_number(&m, KEY_USB_MTP));
    key(NAV_UP);
    tap(USB_TOGGLE);
    start_trial(true);
    key(NAV_BACK);
    assert(m.data.usb_info.adb && settings_number(&m, KEY_USB_ADB));
    key(NAV_UP);
    tap(USB_TOGGLE);
    start_trial(true);
    settings_tick(&m, 3000); /* deliberate detachment is expected */
    tap(USB_ACCEPT);
    assert(!usb_enabled(&m) && !m.data.usb_info.adb && !m.data.usb_info.mtp);
    assert(settings_number(&m, KEY_USB_MTP) && settings_number(&m, KEY_USB_ADB));
    key(NAV_DOWN);
    assert(!settings_select(&m, USB_TOGGLE));
    key(NAV_UP);
    key(NAV_ENTER);
    start_trial(true);
    tap(USB_ACCEPT);
    assert(usb_enabled(&m) && m.data.usb_info.adb && m.data.usb_info.mtp && usb_network_enabled(&m));
    assert(!setenv("PGS_SIM_USB_FAULT", "busy", 1));
    tap(USB_TOGGLE);
    tap(USB_ASK_START);
    assert(tx->phase == USB_IDLE && tx->failed && usb_enabled(&m));
    unsetenv("PGS_SIM_USB_FAULT");
    key(NAV_UP);
    key(NAV_LEFT);
    key(NAV_ENTER);
    start_trial(true);
    tap(USB_ACCEPT);
    assert(!usb_network_enabled(&m) && m.data.usb_info.network == USB_NET_NONE && !settings_select(&m, USB_CONFIG));
    tap(USB_TOGGLE);
    start_trial(true);
    tap(USB_ACCEPT);
    assert(usb_network_enabled(&m) && tx->phase == USB_TESTING);
    key(NAV_BACK);
    assert(m.data.usb_info.route == USB_YES && !strcmp(m.data.usb_info.gateway, "192.168.137.1"));
}

static void check_failures(void)
{
    init("missing");
    tap(USB_SHARE);
    assert(!settings_select(&m, USB_CONFIG) && !usb_managed(&m));
    init("offline");
    config();
    assert(!settings_select(&m, USB_TEST));
    edit(USB_ADDRESS, "192.168.137.120");
    assert(!settings_select(&m, USB_SAVE) && !settings_select(&m, USB_TEST));
    assert(tx->phase == USB_IDLE && usb_config_dirty(&m));
    init(NULL);
    config();
    const char * tests[]   = {"ok", "gateway", "dns", "offline", "timeout"};
    usb_result_t results[] = {USB_REACHABLE, USB_NO_GATEWAY, USB_NO_DNS, USB_NO_INTERNET, USB_TIMEOUT};
    for(unsigned i = 0; i < sizeof(tests) / sizeof(tests[0]); i++) {
        assert(!setenv("PGS_SIM_USB_TEST", tests[i], 1));
        tap(USB_TEST);
        assert(tx->phase == USB_TESTING && m.wifi.state.enabled);
        settings_tick(&m, tx->remaining_ms);
        assert(tx->phase == USB_REPORT && tx->result == results[i] && !tx->saved);
        tap(USB_DISMISS);
    }
    assert(!setenv("PGS_SIM_USB_FAULT", "apply", 1));
    edit(USB_ADDRESS, "192.168.137.123");
    tap(USB_SAVE);
    settings_tick(&m, 700);
    assert(tx->phase == USB_IDLE && tx->failed && !strcmp(m.data.usb_info.address, "192.168.137.100/24"));
    assert(usb_config_dirty(&m) && !strcmp(u->draft.value[IP_ADDRESS], "192.168.137.123"));
    assert(!setenv("PGS_SIM_USB_FAULT", "save", 1));
    tap(USB_SAVE);
    start_trial(false);
    tap(USB_ACCEPT);
    assert(tx->phase == USB_IDLE && tx->failed && !tx->saved && !strcmp(m.data.usb_info.address, "192.168.137.100/24"));
    assert(!setenv("PGS_SIM_USB_FAULT", "drop", 1));
    tap(USB_SAVE);
    start_trial(false);
    settings_tick(&m, 2000);
    assert(tx->phase == USB_IDLE && tx->failed && m.data.usb_info.link == USB_DETACHED);
    assert(!*m.data.usb_info.address && !settings_select(&m, USB_ACCEPT));
    assert(!strcmp(m.data.usb_network.value[IP_ADDRESS], "192.168.137.100"));
}

static void expect_unchanged(const char * expected)
{
    char * current = read_text_file(store);
    assert(current && !strcmp(current, expected));
    free(current);
}

static void toggle_and_restart(int id)
{
    tap(id);
    tap(USB_TOGGLE);
    start_trial(true);
    tap(USB_ACCEPT);
    assert(tx->saved);
    restart(NULL);
}

static void check_restart(void)
{
    init(NULL);
    config();
    edit(USB_ADDRESS, "192.168.137.123");
    edit(USB_GATEWAY, "192.168.137.2");
    edit(USB_MASK, "255.255.255.128");
    edit(USB_DNS, "192.168.137.3");
    tap(USB_MAC_LINUX);
    tap(USB_SAVE);
    start_trial(true);
    assert(access(store, F_OK) != 0);
    tap(USB_ACCEPT);
    assert(tx->saved && tx->phase == USB_TESTING);
    restart(NULL); /* Confirmed, even when the subsequent test has not finished. */
    assert(!strcmp(m.data.usb_info.address, "192.168.137.123/25"));
    assert(!strcmp(m.data.usb_info.gateway, "192.168.137.2"));
    assert(!strcmp(m.data.usb_network.value[IP_DNS], "192.168.137.3"));
    assert(m.data.usb_info.network == USB_NET_ECM && tx->phase == USB_IDLE && !tx->saved);
    assert(tx->revision == 1 && !u->editing && !u->confirm && !tx->remaining_ms);
    char * previous = read_text_file(store);
    assert(previous && !strstr(previous, "usb0") && !strstr(previous, "remaining_ms"));
    /* No graceful exit: discard the whole model, without calling Cancel. */
    config();
    edit(USB_ADDRESS, "192.168.137.44");
    restart(NULL);
    config();
    assert(!strcmp(u->draft.value[IP_ADDRESS], "192.168.137.123"));
    tap(USB_WINDOWS);
    tap(USB_SAVE);
    tap(USB_ASK_START);
    assert(tx->phase == USB_APPLYING);
    restart(NULL);
    config();
    tap(USB_WINDOWS);
    tap(USB_SAVE);
    start_trial(true);
    key(NAV_RIGHT);
    assert(tx->candidate.network.mode == USB_RNDIS && u->keep);
    expect_unchanged(previous);
    restart("offline");
    assert(m.data.usb_info.link == USB_DETACHED && !*m.data.usb_info.address);
    assert(m.data.usb_network.mode == USB_ECM && tx->revision == 1 && tx->phase == USB_IDLE);
    restart(NULL);
    config();
    edit(USB_ADDRESS, "192.168.137.44");
    tap(USB_SAVE);
    start_trial(false);
    int lock = open(pgs_paths()->data, O_RDONLY | O_DIRECTORY);
    assert(lock >= 0 && !flock(lock, LOCK_EX | LOCK_NB));
    tap(USB_ACCEPT);
    assert(tx->failed && !tx->saved && usb_config_dirty(&m) && m.data.feedback != FEEDBACK_SAVED);
    assert(!close(lock));
    expect_unchanged(previous);
    tap(USB_SAVE);
    start_trial(false);
    assert(!setenv("PGS_SIM_USB_FAULT", "save", 1));
    tap(USB_ACCEPT);
    assert(tx->failed && !tx->saved && tx->revision == 1);
    expect_unchanged(previous);
    restart(NULL);
    config();
    edit(USB_ADDRESS, "192.168.137.44");
    tap(USB_SAVE);
    start_trial(false);
    settings_tick(&m, USB_TRIAL_MS);
    expect_unchanged(previous);
    edit(USB_ADDRESS, "192.168.137.44");
    tap(USB_SAVE);
    start_trial(false);
    assert(!setenv("PGS_SIM_USB_FAULT", "drop", 1));
    settings_tick(&m, 2000);
    expect_unchanged(previous);
    free(previous);

    restart(NULL);
    assert(!strcmp(m.data.usb_info.address, "192.168.137.123/25"));
    toggle_and_restart(USB_TRANSFER);
    assert(m.data.usb_info.mtp);
    toggle_and_restart(USB_DEBUG);
    assert(!m.data.usb_info.adb);
    toggle_and_restart(USB_SHARE);
    assert(!usb_network_enabled(&m) && m.data.usb_info.network == USB_NET_NONE);
    toggle_and_restart(USB_POWER);
    assert(!usb_enabled(&m) && !m.data.usb_info.mtp && settings_number(&m, KEY_USB_MTP));
    assert(!settings_number(&m, KEY_USB_ADB) && !settings_number(&m, KEY_USB_TETHERING));
    assert(!strcmp(m.data.usb_network.value[IP_DNS], "192.168.137.3"));
    restart("offline");
    tap(USB_POWER);
    tap(USB_TOGGLE);
    tap(USB_ASK_START);
    assert(tx->phase == USB_IDLE && tx->failed && !usb_enabled(&m));
    restart(NULL);
    toggle_and_restart(USB_POWER);
    assert(usb_enabled(&m) && m.data.usb_info.mtp && !m.data.usb_info.adb);
    toggle_and_restart(USB_SHARE);
    assert(m.data.usb_info.network == USB_NET_ECM && !strcmp(m.data.usb_info.address, "192.168.137.123/25"));
    assert(tx->revision == 7);

    char * confirmed = read_text_file(store);
    int job          = 0;
    assert(m.backend->system_action(&m.data, KEY_SYSTEM_RESET, &job) == SYSTEM_DONE);
    assert(m.data.usb_control.revision == 7 && !strcmp(m.data.usb_info.address, "192.168.137.123/25"));
    expect_unchanged(confirmed);
    free(confirmed);
}

static void check_storage(void)
{
    init(NULL);
    char * original = pgs_read_config(pgs_paths());
    assert(original);
    /* A legacy or incomplete object must never restore partial switches. */
    const char * bad[] = {
        "{", "{}", "{\"schema_version\":1,\"enabled\":false}",
        "{\"schema_version\":1,\"revision\":3,\"enabled\":false,\"adb\":false,\"mtp\":true,"
        "\"network\":{\"enabled\":true,\"mode\":\"ecm\",\"address\":\"10.0.0.1\",\"gateway\":\"10.0.0.1\","
        "\"mask\":\"255.255.255.0\",\"dns\":\"10.0.0.2\"}}",
        "{\"schema_version\":2}"};
    for(unsigned i = 0; i < sizeof(bad) / sizeof(bad[0]); i++) {
        assert(pgs_write_data("usb-sim.json", bad[i], strlen(bad[i])));
        restart(NULL);
        assert(tx->failed && tx->notice && usb_enabled(&m) && m.data.usb_info.adb && !m.data.usb_info.mtp);
        assert(!tx->revision && !strcmp(m.data.usb_info.address, "192.168.137.100/24"));
        expect_unchanged(bad[i]);
    }
    tap(USB_TRANSFER);
    tap(USB_TOGGLE);
    start_trial(true);
    tap(USB_ACCEPT);
    assert(tx->failed && !tx->saved);
    expect_unchanged("{\"schema_version\":2}");
    assert(!unlink(store) && !symlink("config.json", store));
    restart(NULL);
    assert(tx->failed);
    tap(USB_TRANSFER);
    tap(USB_TOGGLE);
    start_trial(true);
    tap(USB_ACCEPT);
    assert(!tx->saved && tx->failed);
    char * current = pgs_read_config(pgs_paths());
    assert(current && !strcmp(current, original));
    free(original);
    free(current);
    assert(!unlink(store));
}

static void check_concurrent(void)
{
    init(NULL);
    static settings_model_t second;
    settings_init(&second);
    toggle_and_restart(USB_TRANSFER);
    char * saved = read_text_file(store);
    assert(saved);
    m        = second;
    int home = 0;
    while(home < HOME_COUNT && settings_home[home] != PAGE_USB) home++;
    tap(home);
    tap(USB_DEBUG);
    tap(USB_TOGGLE);
    start_trial(true);
    tap(USB_ACCEPT);
    assert(!tx->saved && tx->failed);
    expect_unchanged(saved);
    free(saved);
    restart(NULL);
    assert(m.data.usb_info.adb && m.data.usb_info.mtp);
}

int main(void)
{
    char root[] = "/tmp/setting-usb-data.XXXXXX";
    assert(mkdtemp(root) && !setenv("PGS_DATA_DIR", root, 1) && !setenv("PGS_SHARE_DIR", ".", 1));
    assert(pgs_paths_init("setting") && pgs_data_file(store, "usb-sim.json"));
    check_restart();
    check_storage();
    check_concurrent();
    check_network();
    check_trial();
    check_switches();
    check_failures();
    assert(!unlink(store) || errno == ENOENT);
    assert(!unlink(pgs_paths()->config) && !rmdir(pgs_paths()->data));
    char apps[PGS_PATH_MAX];
    assert(pgs_path_join(apps, root, "apps") && !rmdir(apps) && !rmdir(root));
    return 0;
}
