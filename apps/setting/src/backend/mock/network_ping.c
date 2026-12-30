#include "backend/mock/network_ping.h"

#include <errno.h>
#include <fcntl.h>
#include <signal.h>
#include <spawn.h>
#include <stdlib.h>
#include <sys/wait.h>
#include <unistd.h>

extern char ** environ;

/* Legacy simulated WLAN only. USB never consults the host route. */
struct network_ping_job
{
    pid_t pid;
    bool fallback, stopping;
};

static void finish(network_ping_t * probe, network_ping_state_t result)
{
    free(probe->job);
    probe->job   = NULL;
    probe->state = result;
}

static void launch(network_ping_t * probe, bool fallback)
{
    /* Fixed numeric public addresses, never the gateway, DNS field or user
     * input. Both iputils and the SDK's BusyBox support these time limits. */
    char * const argv[]           = {"/bin/ping", "-n", "-q", "-c", fallback ? "1" : "2",
                                     "-W",        "1",  "-w", "3",  fallback ? "1.1.1.1" : "223.5.5.5",
                                     NULL};
    struct network_ping_job * job = probe->job;
    job->fallback                 = fallback;
    job->stopping                 = false;
    posix_spawn_file_actions_t actions;
    int error = posix_spawn_file_actions_init(&actions);
    if(!error) {
        error = posix_spawn_file_actions_addopen(&actions, STDOUT_FILENO, "/dev/null", O_WRONLY, 0);
        if(!error) error = posix_spawn(&job->pid, argv[0], &actions, NULL, argv, environ);
        posix_spawn_file_actions_destroy(&actions);
    }
    if(error) finish(probe, NET_PING_UNAVAILABLE);
}

static void request(network_ping_t * probe, network_ping_state_t state)
{
    probe->state = state;
    if(probe->job) {
        /* Reap asynchronously before starting the most recent request. */
        if(!probe->job->stopping) kill(probe->job->pid, SIGKILL);
        probe->job->stopping = true;
    } else if(probe->state == NET_PING_RUNNING) {
        probe->job = calloc(1, sizeof(*probe->job));
        if(probe->job)
            launch(probe, false);
        else
            probe->state = NET_PING_UNAVAILABLE;
    }
}

void mock_ping_cancel(network_ping_t * probe)
{
    request(probe, NET_PING_IDLE);
}

void mock_ping_wifi(network_ping_t * probe)
{
#ifdef PC_SIM
    request(probe, NET_PING_RUNNING);
#else
    /* Mock SSIDs have no corresponding device interface. Never count a
     * reply over an unrelated board interface as a successful WLAN check. */
    request(probe, NET_PING_UNAVAILABLE);
#endif
}

bool mock_ping_poll(network_ping_t * probe)
{
    struct network_ping_job * job = probe->job;
    if(!job) return false;
    int status;
    pid_t result = waitpid(job->pid, &status, WNOHANG);
    if(!result || (result < 0 && errno == EINTR)) return false;
    if(job->stopping) {
        if(probe->state == NET_PING_RUNNING)
            launch(probe, false);
        else
            finish(probe, probe->state);
    } else if(result < 0 || !WIFEXITED(status) || WEXITSTATUS(status) > 1) {
        finish(probe, NET_PING_UNAVAILABLE);
    } else if(WEXITSTATUS(status) == 0) {
        finish(probe, NET_PING_ONLINE);
    } else if(!job->fallback) {
        launch(probe, true);
    } else {
        finish(probe, NET_PING_NO_REPLY);
    }
    return probe->state != NET_PING_RUNNING && probe->state != NET_PING_IDLE;
}
