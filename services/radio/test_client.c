/* Link the exact client used by the application; exit after each action. */
#include "backend/device/radio_ipc.h"
#include <assert.h>
#include <stdio.h>

int main(int argc, char ** argv)
{
    assert(argc == 3 && strlen(argv[2]) == 64 && radio_managed());
    g_autofree bluez_report_t * report = g_new0(bluez_report_t, 1);
    bluez_peer_t * peer                = &report->peers[7];
    peer->paired                       = true;
    strcpy(peer->key, argv[2]);
    if(*argv[1] == '?') {
        assert(radio_read(report));
        printf("%d\n", peer->retry);
    } else {
        assert(radio_command(*argv[1], peer));
    }
    return 0;
}
