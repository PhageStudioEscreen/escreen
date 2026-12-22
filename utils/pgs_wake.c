#include "pgs_wake.h"
#include <errno.h>
#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>

/* The foreground owns byte 0 while all of its readers can suppress a
 * gesture. The display worker owns byte 1 from BEFORE blanking until all
 * buttons are up. No input is grabbed, recorded or replayed: the system
 * power-key daemon must keep receiving the original physical events. */
enum { FOREGROUND, SHIELD };

int pgs_wake_open(void)
{
#ifdef SETTINGS_TEST
    const char * path = "run/pgs-wake-v1";
#else
    const char * path = "/run/pgs-wake-v1";
#endif
    int fd = open(path, O_RDWR | O_CREAT | O_NONBLOCK | O_CLOEXEC | O_NOFOLLOW, 0600);
    if(fd < 0) return -1;
    struct stat st;
    if(fstat(fd, &st) || !S_ISREG(st.st_mode) || st.st_nlink != 1 || st.st_uid != geteuid() || (st.st_mode & 0077)) {
        close(fd);
        return -1;
    }
    return fd;
}

static bool claim(int fd, int byte, bool held)
{
    struct flock l = {.l_type = held ? F_WRLCK : F_UNLCK, .l_whence = SEEK_SET, .l_start = byte, .l_len = 1};
    return fcntl(fd, F_SETLK, &l) == 0;
}

static pid_t owner(int fd, int byte)
{
    struct flock l = {.l_type = F_WRLCK, .l_whence = SEEK_SET, .l_start = byte, .l_len = 1};
    int rc;
    do rc = fcntl(fd, F_GETLK, &l);
    while(rc < 0 && errno == EINTR);
    if(rc < 0) return -1;
    return l.l_type == F_UNLCK ? 0 : l.l_pid;
}

bool pgs_wake_foreground(int fd, bool active)
{
    return claim(fd, FOREGROUND, active);
}

pid_t pgs_wake_owner(int fd)
{
    return owner(fd, FOREGROUND);
}

bool pgs_wake_begin(int fd)
{
    return claim(fd, SHIELD, true);
}

bool pgs_wake_end(int fd, uint64_t through_us)
{
    /* Drop queued old events even when a reader was descheduled for the
     * entire gesture. Store only the monotonic cutoff, in volatile /run. */
    ssize_t n;
    do n = pwrite(fd, &through_us, sizeof(through_us), 0);
    while(n < 0 && errno == EINTR);
    return claim(fd, SHIELD, false) && n == sizeof(through_us);
}

bool pgs_wake_blocked(int fd, uint64_t event_us)
{
    if(fd < 0) return false;
    if(owner(fd, SHIELD) > 0) return true;
    uint64_t through;
    ssize_t n;
    do n = pread(fd, &through, sizeof(through), 0);
    while(n < 0 && errno == EINTR);
    return n == sizeof(through) && event_us <= through;
}
