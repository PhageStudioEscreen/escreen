#include "backend/proxy_backend.h"

#include <errno.h>
#include <linux/rtnetlink.h>
#include <sys/socket.h>
#include <unistd.h>

static bool poll_job(pgs_proxy_job_t * job, pgs_proxy_event_t * result, uint32_t elapsed)
{
    (void)elapsed;
    return pgs_proxy_poll(job, result);
}

/* Passive invalidation, not interface selection or a reachability probe.
 * Subscribe only during a test and while its result is visible. */
static int watch(void)
{
    int fd = socket(AF_NETLINK, SOCK_RAW | SOCK_CLOEXEC | SOCK_NONBLOCK, NETLINK_ROUTE);
    if(fd < 0) return 0;
    struct sockaddr_nl addr = {.nl_family = AF_NETLINK,
                               .nl_groups = RTMGRP_LINK | RTMGRP_IPV4_IFADDR | RTMGRP_IPV6_IFADDR | RTMGRP_IPV4_ROUTE |
                                            RTMGRP_IPV6_ROUTE};
    if(bind(fd, (struct sockaddr *)&addr, sizeof(addr)) < 0) {
        close(fd);
        return 0;
    }
    return fd + 1;
}

static bool changed(int token)
{
    char byte;
    return recv(token - 1, &byte, 1, MSG_DONTWAIT) >= 0 || (errno != EAGAIN && errno != EWOULDBLOCK && errno != EINTR);
}

static void unwatch(int token)
{
    close(token - 1);
}

const proxy_backend_t device_proxy_backend = {.read    = pgs_proxy_read,
                                              .save    = pgs_proxy_save,
                                              .test    = pgs_proxy_test,
                                              .poll    = poll_job,
                                              .release = pgs_proxy_free,
                                              .watch   = watch,
                                              .changed = changed,
                                              .unwatch = unwatch};
