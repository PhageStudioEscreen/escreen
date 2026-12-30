#define _GNU_SOURCE
#include "backend/device/radio_ipc.h"

#include <poll.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <sys/un.h>
#include <unistd.h>

static const char * endpoint(void)
{
#ifdef PGS_BT_FIXTURE
    return getenv("PGS_RADIO_TEST_SOCKET");
#else
    return RADIO_SOCKET;
#endif
}

bool radio_managed(void)
{
#ifdef PGS_BT_FIXTURE
    return endpoint() != NULL;
#else
    return access(RADIO_PROGRAM, X_OK) == 0 || access(RADIO_SOCKET, F_OK) == 0;
#endif
}

static bool exchange(const radio_request_t * request, void * data, size_t size)
{
    struct sockaddr_un addr = {.sun_family = AF_UNIX};
    const char * path       = endpoint();
    if(!path || g_strlcpy(addr.sun_path, path, sizeof(addr.sun_path)) >= sizeof(addr.sun_path)) return false;
    int fd = socket(AF_UNIX, SOCK_SEQPACKET | SOCK_CLOEXEC | SOCK_NONBLOCK, 0);
    if(fd < 0) return false;
    struct ucred peer;
    socklen_t len      = sizeof(peer);
    struct pollfd wait = {.fd = fd, .events = POLLIN};
    bool ok            = !connect(fd, (struct sockaddr *)&addr, sizeof(addr)) &&
              !getsockopt(fd, SOL_SOCKET, SO_PEERCRED, &peer, &len) && len == sizeof(peer) && peer.uid == geteuid() &&
              send(fd, request, sizeof(*request), MSG_NOSIGNAL) == sizeof(*request) &&
              poll(&wait, 1, request->action == '?' ? 350 : 3000) > 0 &&
              recv(fd, data, size, MSG_TRUNC) == (ssize_t)size;
    close(fd);
    return ok;
}

bool radio_command(char action, const bluez_peer_t * peer)
{
    radio_request_t request = {.action = action};
    if(!*peer->key) return action != '+';
    memcpy(request.key, peer->key, sizeof(request.key));
    char result;
    return exchange(&request, &result, 1) && result == '1';
}

bool radio_read(bluez_report_t * report)
{
    radio_request_t request            = {.action = '?'};
    g_autofree radio_status_t * states = g_new0(radio_status_t, BT_CAPACITY);
    if(!exchange(&request, states, BT_CAPACITY * sizeof(*states))) return false;
    for(int i = 0; i < BT_CAPACITY; i++) {
        bluez_peer_t * d = &report->peers[i];
        if(!d->paired || !*d->key) continue;
        for(int n = 0; n < BT_CAPACITY; n++) {
            if(memcmp(d->key, states[n].key, sizeof(d->key))) continue;
            if(states[n].retry <= BT_RETRY_FAILED) d->retry = states[n].retry;
            break;
        }
    }
    return true;
}
