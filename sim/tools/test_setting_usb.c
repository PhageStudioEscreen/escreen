/* USB controller and mock provider, without LVGL or a USB gadget. */
#include "settings_model.h"

#include <assert.h>
#include <string.h>

static settings_model_t m;
static settings_usb_t * const u        = &m.usb;
static const usb_network_t * const net = &m.data.usb_network;
static usb_flow_t * const flow         = &m.usb.flow;
static settings_backend_t backend;
static unsigned probes, saves;
static bool reject_save;
static network_ping_state_t answer;
static uint32_t probe_ms;

/* Count commits and drive the existing async contract without starting ping. */
static bool save_network(settings_data_t * data, const usb_network_t * config)
{
    assert(data->values[KEY_USB_ENABLED].number && data->values[KEY_USB_TETHERING].number);
    saves++;
    return !reject_save && settings_default_backend.save_usb_network(data, config);
}

static void probe(settings_data_t * data, const usb_network_t * config)
{
    if(config) {
        assert(config == &data->usb_network && data->values[KEY_USB_TETHERING].number);
        assert(flow->steps[flow->step] == USB_CHECK);
        probes++;
        probe_ms = 0;
    }
    data->usb_ping.state = config ? NET_PING_RUNNING : NET_PING_IDLE;
}

static bool poll_probe(settings_data_t * data, uint32_t elapsed_ms)
{
    if(data->usb_ping.state != NET_PING_RUNNING) return false;
    probe_ms += elapsed_ms;
    if(probe_ms < 2300) return false;
    data->usb_ping.state = answer;
    return true;
}

static void init(void)
{
    probes = saves           = 0;
    answer                   = NET_PING_ONLINE;
    reject_save              = false;
    backend                  = settings_default_backend;
    backend.save_usb_network = save_network;
    backend.ping_usb         = probe;
    backend.poll             = poll_probe;
    settings_init_with_backend(&m, &backend);
}

static void advance(void)
{
    assert(flow->count && flow->duration_ms > flow->elapsed_ms);
    assert(settings_tick(&m, flow->duration_ms - flow->elapsed_ms));
}

static void finish_save(void)
{
    assert(flow->count && !flow->test_only);
    while(flow->count) advance();
    assert(u->focus == USB_CONFIG && !u->error);
}

static void key(settings_key_t k)
{
    assert(settings_input(&m, k));
}

static void click(int id)
{
    assert(settings_select(&m, id));
    key(NAV_ENTER);
}

static void edit(int id, const char * text)
{
    click(id);
    assert(u->editing && usb_submit_ip(u, text));
    assert(!u->editing && !u->error);
}

static void enter(void)
{
    int i = 0;
    while(i < HOME_COUNT && settings_home[i] != PAGE_USB) i++;
    assert(m.page == PAGE_HOME && i < HOME_COUNT);
    click(i);
    assert(m.page == PAGE_USB && u->focus == USB_DEBUG);
}

static void check_initial_network(void)
{
    assert(net->mode == USB_RNDIS);
    assert(!strcmp(net->value[IP_ADDRESS], "192.168.137.100"));
    assert(!strcmp(net->value[IP_ROUTER], "192.168.137.1"));
    assert(!strcmp(net->value[IP_MASK], "255.255.255.0"));
    assert(!strcmp(net->value[IP_DNS], "192.168.137.1"));
}

static void master_power(void)
{
    char scratch[SETTINGS_SUMMARY_SIZE];
    init();
    enter();
    assert(usb_enabled(&m) && usb_network_enabled(&m));
    click(USB_DEBUG);
    click(USB_TRANSFER);
    click(USB_CONFIG);
    assert(!settings_select(&m, USB_POWER)); /* cannot bypass the editor */
    click(USB_MAC_LINUX);
    edit(USB_DNS, "1.1.1.1");
    click(USB_SAVE);
    finish_save();
    assert(m.data.usb_ping.state == NET_PING_ONLINE);
    key(NAV_LEFT);
    assert(u->focus == USB_POWER);
    key(NAV_ENTER);
    assert(!usb_enabled(&m) && !usb_can_configure(&m) && !usb_network_enabled(&m));
    assert(m.data.usb_ping.state == NET_PING_IDLE && !strcmp(settings_summary(&m, scratch), "已关闭"));
    assert(!settings_number(&m, KEY_USB_ADB) && settings_number(&m, KEY_USB_MTP));
    assert(settings_number(&m, KEY_USB_TETHERING));
    for(int id = USB_DEBUG; id <= USB_TEST; id++) assert(!settings_select(&m, id));
    key(NAV_UP);
    key(NAV_DOWN);
    key(NAV_RIGHT);
    key(NAV_SCAN);
    assert(u->focus == USB_POWER && !flow->count);
    key(NAV_ENTER);
    key(NAV_RIGHT);
    assert(usb_enabled(&m) && u->focus == USB_CONFIG);
    assert(usb_network_enabled(&m) && !settings_number(&m, KEY_USB_ADB) && settings_number(&m, KEY_USB_MTP));
    key(NAV_ENTER);
    assert(u->draft.mode == USB_ECM && !strcmp(u->draft.value[IP_DNS], "1.1.1.1"));
    key(NAV_BACK);
    click(USB_POWER);
    key(NAV_BACK);
    assert(m.page == PAGE_HOME && !usb_enabled(&m));
    key(NAV_ENTER);
    assert(m.page == PAGE_USB && u->focus == USB_POWER);
    click(USB_POWER);
    key(NAV_DOWN);
    assert(u->focus == USB_DEBUG && probes == 1 && saves == 1);
}

static void switches(void)
{
    char scratch[SETTINGS_SUMMARY_SIZE];
    init();
    enter();
    check_initial_network();
    assert(!strcmp(settings_item(&m, USB_DEBUG).label, "USB 调试"));
    assert(!strcmp(settings_item(&m, USB_SHARE).label, "USB共享网络"));
    assert(!strcmp(settings_summary(&m, scratch), "已连接 · Windows"));
    assert(!settings_select(&m, USB_MASK) && !settings_select(&m, USB_SAVE + 1));
    key(NAV_ENTER);
    key(NAV_DOWN);
    key(NAV_ENTER);
    assert(!settings_number(&m, KEY_USB_ADB) && settings_number(&m, KEY_USB_MTP));
    assert(settings_number(&m, KEY_USB_TETHERING));
    click(USB_SHARE);
    assert(!usb_network_enabled(&m) && !usb_can_configure(&m));
    assert(!strcmp(settings_summary(&m, scratch), "已连接"));
    assert(!settings_number(&m, KEY_USB_ADB) && settings_number(&m, KEY_USB_MTP));
    assert(!settings_select(&m, USB_CONFIG) && !settings_select(&m, USB_SAVE));
    key(NAV_RIGHT);
    key(NAV_SCAN);
    assert(u->focus == USB_SHARE && !flow->count && !saves && !probes);
    key(NAV_DOWN);
    assert(u->focus == USB_DEBUG); /* skip the disabled row in both directions */
    key(NAV_UP);
    assert(u->focus == USB_SHARE);
    key(NAV_LEFT);
    key(NAV_ENTER);
    key(NAV_ENTER);
    key(NAV_RIGHT);
    assert(u->focus == USB_SHARE && !usb_can_configure(&m));
    key(NAV_ENTER);
    assert(usb_can_configure(&m) && !flow->count && !probes && !saves);
    key(NAV_DOWN);
    assert(u->focus == USB_CONFIG);
    key(NAV_RIGHT);
    assert(u->focus == USB_WINDOWS && !settings_select(&m, USB_DEBUG));
    key(NAV_RIGHT);
    key(NAV_ENTER);
    assert(u->draft.mode == USB_ECM && net->mode == USB_RNDIS);
    key(NAV_DOWN);
    assert(u->focus == USB_GATEWAY);
    key(NAV_DOWN);
    assert(u->focus == USB_DNS);
    key(NAV_LEFT);
    key(NAV_ENTER);
    assert(u->editing && u->focus == USB_MASK && !settings_select(&m, USB_SAVE));
    assert(!usb_submit_ip(u, "255.0.255.0") && u->error && u->editing);
    assert(!usb_submit_ip(u, "0.0.0.0") && !usb_submit_ip(u, "255.255.255.255"));
    key(NAV_BACK);
    assert(!u->editing && !u->error && !strcmp(u->draft.value[IP_MASK], "255.255.255.0"));
    key(NAV_UP);
    assert(u->focus == USB_ADDRESS);
    key(NAV_ENTER);
    assert(usb_submit_ip(u, "192.168.8.1"));
    edit(USB_GATEWAY, "192.168.8.2");
    edit(USB_DNS, "1.1.1.1");
    key(NAV_BACK);
    assert(u->confirm == IP_KEEP_EDITING && !settings_select(&m, USB_SAVE));
    key(NAV_ENTER);
    assert(!u->confirm && u->focus == USB_DNS && !strcmp(u->draft.value[IP_DNS], "1.1.1.1"));
    key(NAV_BACK);
    click(IP_DISCARD);
    assert(u->focus == USB_CONFIG);
    check_initial_network();
    key(NAV_DOWN);
    assert(u->focus == USB_DEBUG);
    key(NAV_UP);
    key(NAV_ENTER);
    click(USB_MAC_LINUX);
    edit(USB_GATEWAY, "192.168.8.2"); /* can switch subnet in any order */
    edit(USB_ADDRESS, "192.168.8.1");
    edit(USB_MASK, "255.255.255.252");
    edit(USB_DNS, "1.1.1.1"); /* a resolver outside the USB subnet is valid */
    key(NAV_DOWN);
    assert(u->focus == USB_SAVE);
    key(NAV_ENTER);
    assert(flow->count == 5 && flow->steps[0] == USB_STOP);
    finish_save();
    assert(probes == 1 && saves == 1);
    assert(u->focus == USB_CONFIG && net->mode == USB_ECM);
    assert(!strcmp(net->value[IP_ADDRESS], "192.168.8.1") && !strcmp(net->value[IP_MASK], "255.255.255.252"));
    assert(!strcmp(net->value[IP_ROUTER], "192.168.8.2") && !strcmp(net->value[IP_DNS], "1.1.1.1"));
    click(USB_SHARE);
    assert(!settings_select(&m, USB_CONFIG) && m.data.usb_ping.state == NET_PING_IDLE);
    assert(net->mode == USB_ECM && !strcmp(net->value[IP_ADDRESS], "192.168.8.1"));
    click(USB_SHARE);
    assert(usb_can_configure(&m) && probes == 1 && saves == 1);
    assert(!strcmp(settings_summary(&m, scratch), "已连接 · macOS / Linux"));
    key(NAV_BACK);
    enter();
    click(USB_CONFIG);
    assert(u->focus == USB_MAC_LINUX && !memcmp(u->draft.value, net->value, sizeof(net->value)));
    key(NAV_UP);
    assert(u->focus == USB_TEST);
    key(NAV_DOWN);
    assert(u->focus == USB_MAC_LINUX);
    click(USB_WINDOWS);
    click(USB_SAVE);
    finish_save();
    assert(net->mode == USB_RNDIS && !strcmp(net->value[IP_ROUTER], "192.168.8.2"));
    assert(!settings_number(&m, KEY_USB_ADB) && settings_number(&m, KEY_USB_MTP));
}

static void reject_field(int id, const char * value)
{
    edit(id, value);
    click(USB_SAVE);
    assert(u->error && u->focus == id && !u->editing);
    check_initial_network();
}

static void addresses(void)
{
    init();
    enter();
    click(USB_CONFIG);
    assert(!usb_submit_ip(u, "10.0.0.1"));
    click(USB_ADDRESS);
    const char * invalid[] = {NULL,        "",          "10.1.1",  "10.0.0.256",
                              "127.0.0.1", "224.0.0.1", "0.0.0.0", "192.168.200.1234"};
    for(unsigned i = 0; i < sizeof(invalid) / sizeof(invalid[0]); i++)
        assert(!usb_submit_ip(u, invalid[i]) && u->editing && u->error);
    key(NAV_BACK);
    reject_field(USB_ADDRESS, "192.168.137.0");
    reject_field(USB_ADDRESS, "192.168.137.255");
    edit(USB_ADDRESS, "192.168.137.100");
    click(USB_GATEWAY);
    assert(!usb_submit_ip(u, "127.0.0.1") && u->error && u->editing);
    key(NAV_BACK);
    reject_field(USB_GATEWAY, "192.168.137.100"); /* screen != PC */
    reject_field(USB_GATEWAY, "192.168.138.1");
    reject_field(USB_GATEWAY, "192.168.137.0");
    reject_field(USB_GATEWAY, "192.168.137.255");
    edit(USB_GATEWAY, "192.168.137.1");
    click(USB_DNS);
    assert(!usb_submit_ip(u, "") && !usb_submit_ip(u, "0.0.0.0") && !usb_submit_ip(u, "224.0.0.1"));
    assert(u->editing && u->error && !strcmp(u->draft.value[IP_DNS], "192.168.137.1"));
    key(NAV_BACK);
    reject_field(USB_DNS, "192.168.137.255");
    edit(USB_DNS, "192.168.137.1");
    click(USB_SAVE);
    finish_save();
    assert(u->focus == USB_CONFIG && !u->error);
    check_initial_network();
    click(USB_CONFIG);
    edit(USB_ADDRESS, "192.168.137.255");
    edit(USB_MASK, "255.255.252.0"); /* the same address is usable with a wider mask */
    click(USB_SAVE);
    finish_save();
    assert(!strcmp(net->value[IP_ADDRESS], "192.168.137.255"));
    click(USB_CONFIG);
    edit(USB_ADDRESS, "192.168.1.129");
    edit(USB_GATEWAY, "192.168.1.128");
    edit(USB_MASK, "255.255.255.254"); /* both /31 endpoints are usable */
    edit(USB_DNS, "192.168.1.128");
    click(USB_SAVE);
    finish_save();
    assert(!strcmp(net->value[IP_ROUTER], "192.168.1.128") && !strcmp(net->value[IP_DNS], "192.168.1.128"));
}

static void save_failure(void)
{
    init();
    reject_save = true;
    enter();
    click(USB_CONFIG);
    click(USB_MAC_LINUX);
    edit(USB_ADDRESS, "192.168.2.100");
    click(USB_SAVE);
    assert(saves == 0 && u->error && u->focus == USB_GATEWAY);
    edit(USB_GATEWAY, "192.168.2.1");
    edit(USB_DNS, "8.8.8.8");
    click(USB_SAVE);
    assert(!saves && !probes && flow->count);
    while(flow->count) advance();
    assert(saves == 1 && u->error && u->focus == USB_SAVE && u->draft.mode == USB_ECM);
    assert(!probes && !strcmp(u->draft.value[IP_ADDRESS], "192.168.2.100"));
    check_initial_network();
    reject_save = false;
    key(NAV_ENTER);
    finish_save();
    assert(saves == 2 && !u->error && u->focus == USB_CONFIG && net->mode == USB_ECM);
    assert(!strcmp(net->value[IP_ROUTER], "192.168.2.1") && !strcmp(net->value[IP_DNS], "8.8.8.8"));
}

static void draft_and_discard(void)
{
    init();
    enter();
    m.data.usb_ping.state = NET_PING_ONLINE;
    click(USB_CONFIG);
    click(USB_MAC_LINUX);
    assert(usb_config_dirty(&m) && !settings_select(&m, USB_TEST));
    key(NAV_SCAN);
    assert(!flow->count && !probes && !saves && m.data.usb_ping.state == NET_PING_ONLINE);
    key(NAV_UP);
    assert(u->focus == USB_SAVE);
    key(NAV_RIGHT);
    assert(u->focus == USB_SAVE);
    key(NAV_BACK);
    assert(u->confirm == IP_KEEP_EDITING && !settings_select(&m, USB_ADDRESS));
    key(NAV_RIGHT);
    key(NAV_SCAN);
    assert(u->confirm == IP_DISCARD && !probes);
    key(NAV_BACK);
    assert(!u->confirm && u->focus == USB_SAVE && u->draft.mode == USB_ECM);
    click(USB_WINDOWS);
    edit(USB_DNS, "123.123.123.123");
    edit(USB_DNS, "192.168.137.1");
    assert(!usb_config_dirty(&m) && usb_test_enabled(&m));
    key(NAV_BACK);
    assert(!u->confirm && u->focus == USB_CONFIG);
    click(USB_CONFIG);
    edit(USB_ADDRESS, "192.168.137.99");
    key(NAV_BACK);
    key(NAV_LEFT);
    key(NAV_ENTER);
    assert(!u->confirm && u->focus == USB_CONFIG && !probes && !saves);
    assert(m.data.usb_ping.state == NET_PING_ONLINE);
    click(USB_CONFIG);
    assert(!usb_config_dirty(&m));
    check_initial_network();
}

static void change_mode(void)
{
    init();
    enter();
    click(USB_CONFIG);
    click(USB_MAC_LINUX);
    click(USB_SAVE);
    assert(!settings_select(&m, USB_DNS));
    key(NAV_ENTER);
    key(NAV_SCAN);
    assert(flow->count == 5 && flow->steps[0] == USB_STOP && !flow->step);
    advance();
    key(NAV_BACK);
    assert(!flow->count && u->focus == USB_SAVE && usb_config_dirty(&m) && !saves && !probes);
    check_initial_network();

    key(NAV_ENTER);
    const usb_step_t stages[] = {USB_STOP, USB_ENUMERATE, USB_CONNECT, USB_APPLY, USB_CHECK};
    for(unsigned i = 0; i < 4; i++) {
        assert(flow->step == i && flow->steps[i] == stages[i] && !saves && !probes);
        assert(!settings_tick(&m, flow->duration_ms - 1));
        assert(settings_tick(&m, 1));
    }
    assert(net->mode == USB_ECM && saves == 1 && probes == 1 && flow->steps[flow->step] == USB_CHECK);
    assert(!settings_tick(&m, 2299) && m.data.usb_ping.state == NET_PING_RUNNING);
    assert(settings_tick(&m, 1) && m.data.usb_ping.state == NET_PING_ONLINE);
    assert(flow->step == flow->count);
    advance();
    assert(!flow->count && u->focus == USB_CONFIG);
    click(USB_SHARE);
    assert(m.data.usb_ping.state == NET_PING_IDLE);
}

static void connectivity(void)
{
    init();
    enter();
    click(USB_CONFIG);
    edit(USB_DNS, "1.1.1.1");
    answer = NET_PING_NO_REPLY;
    click(USB_SAVE);
    assert(flow->count == 2 && flow->steps[0] == USB_APPLY && flow->steps[1] == USB_CHECK && !probes);
    advance();
    assert(saves == 1 && probes == 1);
    advance();
    assert(flow->step == flow->count && !u->error && m.data.usb_ping.state == NET_PING_NO_REPLY);
    key(NAV_BACK);
    assert(u->focus == USB_CONFIG && !strcmp(net->value[IP_DNS], "1.1.1.1"));
    click(USB_CONFIG);
    key(NAV_UP);
    key(NAV_RIGHT);
    assert(u->focus == USB_TEST);
    key(NAV_UP);
    assert(u->focus == USB_DNS);
    key(NAV_DOWN);
    key(NAV_ENTER);
    assert(flow->test_only && flow->count == 1 && probes == 2 && saves == 1);
    key(NAV_BACK);
    assert(u->focus == USB_TEST && !flow->count && m.data.usb_ping.state == NET_PING_IDLE);
    answer = NET_PING_UNAVAILABLE;
    key(NAV_SCAN);
    advance();
    assert(m.data.usb_ping.state == NET_PING_UNAVAILABLE && !u->error);
    advance();
    assert(u->focus == USB_TEST && probes == 3 && saves == 1);

    answer = NET_PING_RUNNING; /* provider never finishes */
    click(USB_SAVE);
    advance();
    advance();
    assert(u->timed_out && flow->step == flow->count && !u->error && saves == 2);
    advance();
    click(USB_CONFIG);
    edit(USB_DNS, "8.8.8.8");
    click(USB_SAVE);
    advance();
    key(NAV_BACK); /* skip only the probe, not the successful save */
    assert(!u->timed_out && flow->step == flow->count && m.data.usb_ping.state == NET_PING_IDLE);
    advance();
    assert(!strcmp(net->value[IP_DNS], "8.8.8.8") && u->focus == USB_CONFIG && saves == 3);

    backend.ping_usb = NULL;
    click(USB_CONFIG);
    assert(!settings_select(&m, USB_TEST));
    click(USB_SAVE);
    assert(flow->count == 1);
    finish_save();
}

int main(void)
{
    master_power();
    switches();
    addresses();
    save_failure();
    draft_and_discard();
    change_mode();
    connectivity();
    return 0;
}
