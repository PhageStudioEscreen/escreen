#include "system.h"

#if defined(PGS_SETTING_DEVICE_POWER) && PGS_SETTING_DEVICE_POWER && !defined(PC_SIM) &&                               \
    !defined(PGS_SETTING_TESTS_ONLY)
#include <errno.h>
#include <spawn.h>
#include <sys/wait.h>
#include <unistd.h>

extern char ** environ;

system_result_t platform_reboot(bool loader, int * job)
{
    if(!*job) {
        /* The SDK BusyBox passes "loader" to RESTART2 after orderly shutdown.
         * No shell, user-provided arguments or fallback to a forced restart. */
        char * argv[] = {"/sbin/reboot", loader ? "loader" : NULL, NULL};
        pid_t pid;
        if(posix_spawn(&pid, argv[0], NULL, NULL, argv, environ)) return SYSTEM_FAILED;
        *job = pid;
        return SYSTEM_PENDING;
    }
    int status;
    pid_t result = waitpid(*job, &status, WNOHANG);
    if(!result || (result < 0 && errno == EINTR)) return SYSTEM_PENDING;
    *job = 0;
    return result > 0 && WIFEXITED(status) && !WEXITSTATUS(status) ? SYSTEM_DONE : SYSTEM_FAILED;
}
#else
system_result_t platform_reboot(bool loader, int * job)
{
    (void)loader;
    (void)job;
    return SYSTEM_PREVIEW;
}
#endif
