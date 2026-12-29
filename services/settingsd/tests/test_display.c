#include "display.h"
#include "wire.h"
#include "pgs_mount.h"
#include "pgs_wake.h"
#include <sys/wait.h>
#include "backend/common/storage.h"
#include "backend/device/about.h"

#include <assert.h>
#include <fcntl.h>
#include <string.h>

/* Use separate processes. A process never conflicts with its own POSIX
 * record locks; an in-process mock would miss a broken handshake. */
static void wake_gate(void)
{
    int cwd                = open(".", O_DIRECTORY | O_RDONLY | O_CLOEXEC);
    g_autofree char * root = g_dir_make_tmp("pgs-gate-XXXXXX", NULL);
    assert(cwd >= 0 && root && !chdir(root) && !g_mkdir_with_parents("run", 0700));
    int app = pgs_wake_open();
    assert(app >= 0 && pgs_wake_foreground(app, true));
    int signal[2], ack[2];
    assert(!pipe(signal) && !pipe(ack));
    pid_t child = fork();
    assert(child >= 0);
    char c;
    if(!child) {
        close(signal[0]);
        close(ack[1]);
        close(app);
        int service = pgs_wake_open();
        assert(service >= 0 && pgs_wake_owner(service) == getppid());
        assert(!pgs_wake_foreground(service, true));
        assert(pgs_wake_begin(service));
        assert(write(signal[1], "a", 1) == 1 && read(ack[0], &c, 1) == 1);
        assert(pgs_wake_end(service, 500));
        assert(write(signal[1], "b", 1) == 1 && read(ack[0], &c, 1) == 1);
        assert(pgs_wake_owner(service) == 0 && pgs_wake_begin(service));
        _exit(0); /* kernel drops shield on worker death */
    }
    close(signal[1]);
    close(ack[0]);
    assert(read(signal[0], &c, 1) == 1 && pgs_wake_blocked(app, 451));
    assert(write(ack[1], "x", 1) == 1 && read(signal[0], &c, 1) == 1);
    assert(pgs_wake_blocked(app, 499) && pgs_wake_blocked(app, 500) && !pgs_wake_blocked(app, 501));
    assert(pgs_wake_foreground(app, false) && write(ack[1], "x", 1) == 1);
    int status;
    assert(waitpid(child, &status, 0) == child && WIFEXITED(status) && !WEXITSTATUS(status));
    assert(!pgs_wake_blocked(app, 601));
    close(signal[0]);
    close(ack[1]);
    close(app);
    assert(!unlink("run/pgs-wake-v1") && !rmdir("run"));
    assert(!fchdir(cwd) && !close(cwd) && !rmdir(root));
}

static void wake_sources(void)
{
    int cwd                = open(".", O_DIRECTORY | O_RDONLY | O_CLOEXEC);
    g_autofree char * root = g_dir_make_tmp("pgs-wake-XXXXXX", NULL);
    assert(cwd >= 0 && root && !chdir(root));
    const char * dirs[] = {"sys",
                           "sys/dev",
                           "sys/dev/char",
                           "sys/devices",
                           "sys/devices/serial6-0",
                           "sys/devices/serial6-0/of_node",
                           "sys/devices/serial6-0/event9",
                           "sys/devices/serial6-01",
                           "sys/devices/serial6-01/event9",
                           "sys/bus",
                           "sys/bus/serial",
                           "sys/bus/serial/devices"};
    size_t count        = G_N_ELEMENTS(dirs);
    for(size_t i = 0; i < count; i++) assert(!g_mkdir_with_parents(dirs[i], 0700));
    const char * port = "sys/bus/serial/devices/serial6-0";
    const char * dt   = "sys/devices/serial6-0/of_node/compatible";
    const char * node = "sys/dev/char/13:73";
    const char list[] = "vendor,other\0pgs,hid-over-uart";
    assert(!symlink("../../../devices/serial6-0", port));
    assert(!symlink("../../devices/serial6-0/event9", node));
    assert(g_file_set_contents(dt, list, sizeof(list), NULL));
    assert(activity_uart_source("serial6-0", 13, 73));
    assert(!activity_uart_source("serial6-0", 13, 74));
    assert(!activity_uart_source("serial6-0/../serial6-0", 13, 73));
    assert(g_file_set_contents(dt, list, sizeof(list) - 1, NULL));
    assert(!activity_uart_source("serial6-0", 13, 73));
    assert(g_file_set_contents(dt, "pgs,hid-over-uart-other", sizeof("pgs,hid-over-uart-other"), NULL));
    assert(!activity_uart_source("serial6-0", 13, 73));
    assert(g_file_set_contents(dt, list, sizeof(list), NULL));
    assert(!unlink(node) && !symlink("../../devices/serial6-01/event9", node));
    assert(!activity_uart_source("serial6-0", 13, 73));
    assert(!unlink(node) && !unlink(dt) && !unlink(port));
    while(count) assert(!rmdir(dirs[--count]));
    assert(!fchdir(cwd) && !close(cwd) && !rmdir(root));

    activity_t a = {.shielded = true, .held = true};
    activity_finish_wake(&a, 600000000);
    assert(a.shielded && !a.release_by); /* no time limit on sleep */
    a.waking = true;
    activity_finish_wake(&a, 601000000);
    activity_finish_wake(&a, 630999999);
    assert(a.shielded && a.waking);
    activity_finish_wake(&a, 631000000);
    assert(!a.shielded && !a.waking && a.held); /* timeout never fakes a key release */
    a = (activity_t){.waking = true, .shielded = true, .last = 123};
    activity_finish_wake(&a, 456);
    assert(!a.shielded && !a.waking && a.last == 123);
}

static void mapping(void)
{
    unsigned total = 0;
    for(unsigned m = 1; m <= 255; m = m == 1 ? 8 : m == 8 ? 255 : 256) {
        panel_rule_t rule = {.max = m, .min = 1};
        unsigned last     = 0;
        for(unsigned p = 1; p <= 100; p++) {
            unsigned raw = panel_map(rule, p);
            assert(raw >= last && raw >= 1 && raw <= m);
            last = raw;
        }
        assert(last == m);
        for(unsigned b = 5; b <= 100; b += 5)
            for(unsigned dim = 1; dim <= b * 60 / 100; dim++) {
                preferences_t prefs = {
                    .value = {
                        [PREF_BRIGHTNESS] = b, [PREF_DIM] = dim, [PREF_DIM_TIMEOUT] = 30, [PREF_OFF_TIMEOUT] = 300}};
                assert(pref_valid(&prefs));
                unsigned active = panel_map(rule, b), dark = panel_map(rule, dim);
                assert(active >= dark && dark > 0);
                assert(display_target(rule, &prefs, 29999999, true, true) == active);
                assert(display_target(rule, &prefs, 30000000, true, true) == dark);
                assert(display_target(rule, &prefs, 299999999, true, true) == dark);
                assert(display_target(rule, &prefs, 300000000, true, true) == 0);
                assert(display_target(rule, &prefs, 301000000, true, false) == dark);
                assert(display_target(rule, &prefs, 301000000, false, false) == active);
                total++;
            }
    }
    assert(total == 3 * 630);
    panel_rule_t rule = {.max = 255, .min = 13};
    assert(panel_map(rule, 1) == 13 && panel_map(rule, 65) == 166 && panel_map(rule, 50) == 128);
    preferences_t p = {.value = {[PREF_BRIGHTNESS] = 65, [PREF_DIM] = 20}};
    unsigned valid = 0, invalid = 0;
    for(int i = 0; pref_seconds(PREF_DIM_TIMEOUT, i, &p.value[PREF_DIM_TIMEOUT]); i++) {
        for(int j = 0; pref_seconds(PREF_OFF_TIMEOUT, j, &p.value[PREF_OFF_TIMEOUT]); j++) {
            if(!pref_valid(&p)) {
                invalid++;
                continue;
            }
            unsigned end = p.value[PREF_OFF_TIMEOUT] ? 0 : p.value[PREF_DIM_TIMEOUT] ? 51 : 166;
            assert(display_target(rule, &p, UINT64_MAX, true, true) == end);
            valid++;
        }
    }
    assert(valid == 53 && invalid == 1);
}

static void wire(void)
{
    pgs_display_t d              = {.sequence        = 42,
                                    .valid           = true,
                                    .can_set         = true,
                                    .max_raw         = 255,
                                    .min_visible_raw = 13,
                                    .driver          = "dcs",
                                    .mode            = "Active",
                                    .status          = "Verified",
                                    .readback        = "hardware",
                                    .requested_raw   = 166,
                                    .observed_raw    = 166,
                                    .has_request     = true,
                                    .has_observation = true};
    const pgs_display_t verified = d;
    for(int test = 0; test < 12; test++) {
        if(test >= 5) d = verified;
        if(test == 1) strcpy(d.readback, "cached");
        if(test == 2) {
            strcpy(d.status, "Accepted");
            d.observed_raw = 256;
        }
        if(test == 3) d.observed_raw = 166;
        if(test == 5) d.can_set = false;
        if(test == 6) d.requested_raw = d.observed_raw = 1;
        if(test == 7) strcpy(d.mode, "Off");
        if(test == 8) d.sequence = 0;
        if(test == 9) {
            strcpy(d.status, "Accepted");
            strcpy(d.readback, "cached");
            strcpy(d.mode, "Off");
            d.can_off       = true;
            d.requested_raw = d.observed_raw = 0;
        }
        if(test == 11) {
            strcpy(d.mode, "Off");
            d.can_off       = true;
            d.requested_raw = d.observed_raw = 0; /* unprepared and off are indistinguishable */
        }
        GVariantBuilder caps;
        g_variant_builder_init(&caps, G_VARIANT_TYPE_VARDICT);
        if(test != 4) g_variant_builder_add(&caps, "{sv}", "display", display_pack(&d));
        if(test == 10) g_variant_builder_add(&caps, "{sv}", "display", display_pack(&d));
        GVariant * v = g_variant_ref_sink(g_variant_builder_end(&caps));
        pgs_display_t out;
        bool ok = display_unpack(v, &out);
        assert(ok == (test == 0 || test == 3 || test == 9));
        if(ok)
            assert(out.valid && out.sequence == 42 && out.observed_raw == d.observed_raw && out.can_set);
        else
            assert(!out.valid);
        g_variant_unref(v);
    }
}

static void partitions(void)
{
    storage_partition_t data = platform_capacity(262144, 65536, 4096);
    assert(data.total_mib == 1024 && data.used_mib == 768);
    assert(!platform_capacity(0, 0, 4096).total_mib);
    assert(!platform_capacity(1, 2, 4096).total_mib);
    assert(!platform_capacity(UINT64_MAX, 5, 4096).total_mib);
    assert(platform_capacity(1024, 0, 4096).used_mib == 4);
    char mounts[] = "12 1 179:3 / / rw - ext4 /dev/root rw\n"
                    "13 1 179:3 /sub /userdata rw - ext4 /dev/root rw\n"
                    "14 1 179:4 / /userdata ro,relatime shared:1 - ext4 /dev/mmcblk0p4 ro\n"
                    "15 1 0:32 / /userdata rw - tmpfs tmpfs rw\n";
    FILE * f      = fmemopen(mounts, sizeof(mounts) - 1, "r");
    assert(f);
    assert(!pgs_mount_matches(f, 12, 179, 3));
    rewind(f);
    assert(!pgs_mount_matches(f, 13, 179, 3));
    rewind(f);
    assert(pgs_mount_matches(f, 14, 179, 4));
    rewind(f);
    assert(!pgs_mount_matches(f, 14, 179, 9));
    rewind(f);
    assert(!pgs_mount_matches(f, 15, 0, 32));
    fclose(f);
}

static void information(void)
{
    platform_info_t info;
    g_autofree char * root = g_dir_make_tmp("pgs-info-XXXXXX", NULL);
    assert(root && g_setenv("PGS_TEST_ROOT", root, TRUE));
    g_autofree char * marker = g_build_filename(root, ".fixture", NULL);
    assert(g_file_set_contents(marker, "", 0, NULL));
    g_autofree char * dt         = g_build_filename(root, "proc/device-tree", NULL);
    g_autofree char * kernel     = g_build_filename(root, "proc/sys/kernel", NULL);
    g_autofree char * model      = g_build_filename(dt, "model", NULL);
    g_autofree char * compatible = g_build_filename(dt, "compatible", NULL);
    g_autofree char * mem        = g_build_filename(root, "proc/meminfo", NULL);
    g_autofree char * release    = g_build_filename(kernel, "osrelease", NULL);
    assert(!g_mkdir_with_parents(dt, 0700) && !g_mkdir_with_parents(kernel, 0700));
    static const char names[] = "rockchip,rk3506g-demo-display-control\0rockchip,rk3506";
    assert(g_file_set_contents(model, "PhageStudio EScreen 1.91", sizeof("PhageStudio EScreen 1.91"), NULL));
    assert(g_file_set_contents(compatible, names, sizeof(names), NULL));
    assert(g_file_set_contents(mem, "MemTotal:     89444 kB\nSwapTotal: 131072 kB\n", -1, NULL));
    assert(g_file_set_contents(release, "6.1.99-pgs-test\n", -1, NULL));
    device_read_info(&info);
    assert(!strcmp(info.model, "PhageStudio EScreen 1.91") && !strcmp(info.label, "EScreen 1.91"));
    assert(!strcmp(info.memory, "87 MiB") && !strcmp(info.soc, "RK3506") && !strcmp(info.kernel, "6.1.99-pgs-test"));
    assert(g_file_set_contents(model, "bad\0trailing", 12, NULL));
    assert(g_file_set_contents(compatible, "rockchip,rk3506", -1, NULL));
    assert(g_file_set_contents(mem, "MemTotal: -2 kB\n", -1, NULL));
    device_read_info(&info);
    assert(!info.model[0] && !info.soc[0] && !info.memory[0] && info.kernel[0]);
    assert(g_file_set_contents(model, "PhageStudio EScreen 1.91", -1, NULL)); /* truncated DT property */
    assert(g_file_set_contents(mem, "MemTotal: 1234 kB\nMemTotal: 4567 kB\n", -1, NULL));
    device_read_info(&info);
    assert(!info.model[0] && !info.label[0] && !info.memory[0]);
    assert(g_file_set_contents(model, "PhageStudio EScreen 2.29", sizeof("PhageStudio EScreen 2.29"), NULL));
    assert(g_file_set_contents(mem, "MemTotal: 18446744073709551000 kB\n", -1, NULL));
    device_read_info(&info);
    assert(!strcmp(info.label, "EScreen 2.29") && !info.memory[0]);
    unlink(marker);
    unlink(model);
    unlink(compatible);
    unlink(mem);
    unlink(release);
    rmdir(dt);
    rmdir(kernel);
    g_autofree char * sys  = g_build_filename(root, "proc/sys", NULL);
    g_autofree char * proc = g_build_filename(root, "proc", NULL);
    rmdir(sys);
    rmdir(proc);
    rmdir(root);
}

int main(void)
{
    wake_gate();
    wake_sources();
    mapping();
    wire();
    partitions();
    information();
    return 0;
}
