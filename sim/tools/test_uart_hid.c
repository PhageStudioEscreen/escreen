/* Exercise the UART-HID sysfs reader without opening an input or serial device. */
#include "backend/common/uart_hid.h"

#include <assert.h>
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

#define PORT "bus/serial/devices/serial6-0"
#define HID PORT "/0013:1234:00AB.0007"
#define VERSION HID "/input/input28/id/version"
#define COMPATIBLE PORT "/of_node/compatible"
#define BAUD PORT "/of_node/baudrate"
#define DIAG PORT "/uart_hid"

static void put(const char * path, const char * data, size_t size)
{
    FILE * f = fopen(path, "wb");
    assert(f && fwrite(data, 1, size, f) == size && !fclose(f));
}

#define WRITE(path, literal) put(path, literal, sizeof(literal) - 1)

static void check_reports(void)
{
    /* Eight modifiers + reserved byte + six-key array = 8 bytes, plus ID.
     * The second keyboard collection advertises an independent NKRO bitmap. */
    static const uint8_t desc[] = {0x05, 1,    0x09, 6,    0xa1, 1,    0x85, 1,    0x05, 7,    0x75, 1,    0x95, 8,
                                   0x81, 2,    0x75, 8,    0x95, 1,    0x81, 1,    0x95, 6,    0x81, 0,    0xc0, 0x05,
                                   1,    0x09, 6,    0xa1, 1,    0x85, 6,    0x05, 7,    0x75, 1,    0x95, 152,  0x81,
                                   2,    0xc0, 0x06, 0xa0, 0xff, 0x09, 0xa1, 0xa1, 1,    0x75, 8,    0x85, 13,   0x09,
                                   0xa2, 0x95, 32,   0x81, 2,    0x85, 14,   0x09, 0xa3, 0x95, 22,   0x91, 2,    0xc0};
    keyboard_reports_t r;
    assert(uart_hid_reports(&r, desc, sizeof(desc)) && r.known);
    assert(r.bytes[KBD_RX] == 33 && r.bytes[KBD_TX] == 23 && r.numbered[KBD_RX] && r.numbered[KBD_TX]);
    assert(r.supported[KBD_STANDARD] && r.supported[KBD_NKRO] && r.supported[KBD_ESCREEN] && !r.supported[KBD_VIA]);
    assert(!r.monitor_input && r.query_v1);
    /* Monitor ID 15 is meaningful only in the FFB0:B1 collection. */
    uint8_t monitor[] = {0x06, 0xb0, 0xff, 0x09, 0xb1, 0xa1, 1, 0x85, 15, 0x09, 0xb2, 0x95, 8, 0x75, 8, 0x81, 2, 0xc0};
    assert(uart_hid_reports(&r, monitor, sizeof(monitor)) && r.monitor_input);
    for(unsigned i = 0; i < 4; i++) {
        unsigned offset = (unsigned[]){1, 8, 10, 12}[i];
        monitor[offset]++;
        assert(uart_hid_reports(&r, monitor, sizeof(monitor)) && !r.monitor_input);
        monitor[offset]--;
    }
    monitor[12] = 7;
    assert(uart_hid_reports(&r, monitor, sizeof(monitor)) && r.monitor_input);
    uint8_t other[sizeof(desc)];
    memcpy(other, desc, sizeof(desc));
    /* A capability label alone does not authorize v1. */
    other[sizeof(desc) - 4] = 21;
    assert(uart_hid_reports(&r, other, sizeof(other)) && r.supported[KBD_ESCREEN] && !r.query_v1);
    other[sizeof(desc) - 4] = 22;
    uint8_t tail[sizeof(desc) + 4];
    memcpy(tail, desc, sizeof(desc) - 1);
    memcpy(tail + sizeof(desc) - 1, (uint8_t[]){0x95, 1, 0x91, 1, 0xc0}, 5);
    assert(uart_hid_reports(&r, tail, sizeof(tail)) && r.supported[KBD_ESCREEN] && !r.query_v1);
    other[sizeof(desc) - 6] = 0xa4; /* Same report ID but a different vendor usage. */
    assert(uart_hid_reports(&r, other, sizeof(other)) && !r.supported[KBD_ESCREEN] && !r.query_v1);
    /* The IDs alone must not authorize a version request. */
    static const uint8_t split[] = {0x06, 0xa0, 0xff, 0x09, 0xa1, 0xa1, 1,    0x75, 8,    0x85, 13,
                                    0x09, 0xa2, 0x95, 32,   0x81, 2,    0xc0, 0x09, 0xa1, 0xa1, 1,
                                    0x85, 14,   0x09, 0xa3, 0x95, 22,   0x91, 2,    0xc0};
    assert(uart_hid_reports(&r, split, sizeof(split)) && !r.supported[KBD_ESCREEN] && !r.query_v1);
    /* The same pair remains unrelated even inside a shared outer collection. */
    uint8_t nested[sizeof(split) + 3] = {0xa1, 2};
    memcpy(nested + 2, split, sizeof(split));
    nested[sizeof(nested) - 1] = 0xc0;
    assert(uart_hid_reports(&r, nested, sizeof(nested)) && !r.supported[KBD_ESCREEN] && !r.query_v1);
    /* Two physical collections in one application, on the other hand, are valid. */
    static const uint8_t physical[] = {0x06, 0xa0, 0xff, 0x09, 0xa1, 0xa1, 1,    0x75, 8,    0xa1, 0,
                                       0x85, 13,   0x09, 0xa2, 0x95, 32,   0x81, 2,    0xc0, 0xa1, 0,
                                       0x85, 14,   0x09, 0xa3, 0x95, 22,   0x91, 2,    0xc0, 0xc0};
    assert(uart_hid_reports(&r, physical, sizeof(physical)) && r.supported[KBD_ESCREEN]);
    static const uint8_t padded[] = {0x06, 0xa0, 0xff, 0x09, 0xa1, 0xa1, 1,  0x75, 8,  0x85,
                                     13,   0x09, 0xa2, 0x95, 32,   0x81, 2,  0x85, 14, 0x95,
                                     1,    0x91, 1,    0x09, 0xa3, 0x95, 22, 0x91, 2,  0xc0};
    assert(uart_hid_reports(&r, padded, sizeof(padded)) && !r.supported[KBD_ESCREEN] && !r.query_v1);
    assert(r.bytes[KBD_TX] == 24);
    assert(!uart_hid_reports(&r, desc, sizeof(desc) - 1) && !r.known && !r.bytes[KBD_RX]);
    static const uint8_t oversized[] = {0x05, 1,    0x09, 2,    0xa1, 1,    0x75, 32,
                                        0x97, 0xff, 0xff, 0xff, 0xff, 0x81, 2,    0xc0};
    assert(!uart_hid_reports(&r, oversized, sizeof(oversized)));
}

int main(void)
{
    check_reports();
    int cwd     = open(".", O_DIRECTORY | O_RDONLY);
    char root[] = "/tmp/pgs-uart-hid.XXXXXX";
    assert(cwd >= 0 && mkdtemp(root) && !chdir(root));
    keyboard_info_t info;
    uart_hid_read(&info, ".");
    assert(info.state == KBD_UNAVAILABLE);
    const char * dirs[] = {
        "bus",        "bus/serial",         "bus/serial/devices",    PORT,          PORT "/of_node",      HID,
        HID "/input", HID "/input/input28", HID "/input/input28/id", HID "/hidraw", HID "/hidraw/hidraw7"};
    size_t count = sizeof(dirs) / sizeof(dirs[0]);
    for(size_t i = 0; i < count; i++) assert(!mkdir(dirs[i], 0700));

    WRITE(COMPATIBLE, "pgs,hid-over-uart-other\0");
    WRITE(BAUD, "\x00\x0f\x42\x40");
    WRITE(HID "/uevent", "HID_ID=0013:00001234:000000AB\nHID_NAME=serial6-0 1234:00AB\n");
    WRITE(VERSION, "010a\n");
    uart_hid_read(&info, ".");
    assert(info.state == KBD_NO_INTERFACE && !info.baudrate);
    WRITE(COMPATIBLE, "other,device\0pgs,hid-over-uart\0");
    uart_hid_read(&info, ".");
    assert(info.state == KBD_ENUMERATED && info.vendor == 0x1234 && info.product == 0xab);
    assert(info.baudrate == 1000000 && info.has_version && info.version == 0x010a);
    assert(!strcmp(info.name, "serial6-0 1234:00AB") && !strcmp(info.port, "serial6-0") &&
           !strcmp(info.hidraw, "hidraw7"));
    assert(!info.count_valid[KBD_ERRORS] && !info.reports.known);
    assert(!mkdir(DIAG, 0700));
    WRITE(HID "/report_descriptor", "\x05\x01\x09\x02\xa1\x01\x75\x08\x95\x09\x81\x02\xc0");
    WRITE(DIAG "/hid_version", "0x0100\n");
    WRITE(DIAG "/input_max", "8\n");
    WRITE(DIAG "/errors", "0\n");
    WRITE(DIAG "/timeouts", "18446744073709551616\n");
    WRITE(DIAG "/reenumerations", "4294967296\n");
    uart_hid_read(&info, ".");
    assert(info.hid_version == 256 && info.reports.supported[KBD_MOUSE] && info.reports.bytes[KBD_RX] == 8);
    assert(info.count_valid[KBD_ERRORS] && !info.counts[KBD_ERRORS] && !info.count_valid[KBD_TIMEOUTS]);
    assert(info.count_valid[KBD_REENUMERATIONS] && info.counts[KBD_REENUMERATIONS] == 4294967296ULL);
    assert(!unlink(HID "/report_descriptor") && !unlink(DIAG "/hid_version") && !unlink(DIAG "/input_max"));
    assert(!unlink(DIAG "/errors") && !unlink(DIAG "/timeouts") && !unlink(DIAG "/reenumerations") && !rmdir(DIAG));
    WRITE(BAUD, "\x01\x02");
    WRITE(VERSION, "fffff\n");
    uart_hid_read(&info, ".");
    assert(info.state == KBD_ENUMERATED && !info.baudrate && !info.has_version);
    assert(!unlink(BAUD));
    uart_hid_read(&info, ".");
    assert(info.baudrate == 115200);

    WRITE(HID "/uevent", "HID_ID=0003:00001234:000000AB\nHID_NAME=USB\n");
    uart_hid_read(&info, ".");
    assert(info.state == KBD_NOT_ENUMERATED && !info.name[0] && !info.hidraw[0] && !info.vendor);
    WRITE(HID "/uevent", "HID_ID=0013:00001234:000000A:\n");
    uart_hid_read(&info, ".");
    assert(info.state == KBD_NOT_ENUMERATED);
    assert(!unlink(HID "/uevent") && !unlink(VERSION) && !unlink(COMPATIBLE));
    while(count) assert(!rmdir(dirs[--count]));
    assert(!fchdir(cwd) && !close(cwd) && !rmdir(root));
    return 0;
}
