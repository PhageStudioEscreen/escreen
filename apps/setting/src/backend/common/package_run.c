#include "deploy.h"

#include <errno.h>
#include <fcntl.h>
#include <poll.h>
#include <pthread.h>
#include <signal.h>
#include <spawn.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>

extern char ** environ;

/* The manager accepts 2048 bytes. Inventory includes up to 96 descriptions
 * (two languages and escaped Unicode); diagnostics are much smaller. */
enum { REQUEST_MAX = 2048, RESPONSE_MAX = 2 * 1024 * 1024, LOG_MAX = 16384, ARGS_MAX = 32 };
struct package_log
{
    char * argv[ARGS_MAX];
    char request[REQUEST_MAX + 1];
    char args[8192];
    unsigned refs;
    int result;
    bool writing, cancelled, json;
    char output[];
};

static void unref(struct package_log * log)
{
    if(__atomic_sub_fetch(&log->refs, 1, __ATOMIC_ACQ_REL)) return;
    free(log);
}

void package_release(struct package_log ** slot)
{
    struct package_log * log = *slot;
    *slot                    = NULL;
    if(!log) return;
    if(!log->writing) __atomic_store_n(&log->cancelled, true, __ATOMIC_RELEASE);
    unref(log);
}

static int launch(struct package_log * log, int sockets[2], pid_t * pid)
{
    /* Finish stdin before spawning: the request is small and the peer is
     * still open. No shell, inherited terminal, or process-wide SIGPIPE change. */
    size_t n = strlen(log->request);
    if((n && send(sockets[0], log->request, n, MSG_NOSIGNAL) != (ssize_t)n) || shutdown(sockets[0], SHUT_WR)) return -4;
    int capture = log->json ? STDOUT_FILENO : STDERR_FILENO;
    posix_spawn_file_actions_t actions;
    if(posix_spawn_file_actions_init(&actions)) return -4;
    int err = posix_spawn_file_actions_adddup2(&actions, sockets[1], STDIN_FILENO);
    if(!err) err = posix_spawn_file_actions_adddup2(&actions, sockets[1], capture);
    if(!err)
        err = posix_spawn_file_actions_addopen(&actions, log->json ? STDERR_FILENO : STDOUT_FILENO, "/dev/null",
                                               O_WRONLY, 0);
    if(!err) err = posix_spawn(pid, log->argv[0], &actions, NULL, log->argv, environ);
    posix_spawn_file_actions_destroy(&actions);
    return !err ? 0 : err == ENOENT ? -3 : -4;
}

/* Always drain stderr, even once the diagnostic buffer fills. Never accept
 * a truncated JSON response. A child can close its stream before exiting. */
static int collect(struct package_log * log, int fd, pid_t * pid)
{
    bool json   = log->json;
    size_t used = 0, limit = *log->request ? RESPONSE_MAX : LOG_MAX;
    struct timespec now;
    clock_gettime(CLOCK_MONOTONIC, &now);
    time_t deadline      = now.tv_sec + (json && !log->writing ? 60 : 300);
    struct pollfd stream = {.fd = fd, .events = POLLIN};
    for(;;) {
        if(__atomic_load_n(&log->cancelled, __ATOMIC_ACQUIRE)) return -4;
        clock_gettime(CLOCK_MONOTONIC, &now);
        if(now.tv_sec >= deadline) return -2;
        if(stream.fd < 0) {
            int status;
            pid_t done = waitpid(*pid, &status, WNOHANG);
            if(done > 0 || (done < 0 && errno != EINTR)) {
                *pid = 0;
                if(done < 0 || !WIFEXITED(status)) return -4;
                return WEXITSTATUS(status) ? -1 : 1;
            }
        }
        int ready = poll(&stream, 1, stream.fd < 0 ? 5 : 100);
        if(ready < 0 && errno != EINTR) return -4;
        if(ready <= 0) continue;
        char bytes[8192];
        ssize_t n = recv(fd, bytes, sizeof(bytes), MSG_DONTWAIT);
        if(n < 0) {
            if(errno == EINTR || errno == EAGAIN) continue;
            /* A pre-deploy CLI rejects the subcommand without consuming
             * stdin, which resets the socket instead of returning EOF. */
            if(errno == ECONNRESET && json && !used) {
                stream.fd = -1;
                continue;
            }
            return -4;
        }
        if(!n) {
            stream.fd = -1;
            continue;
        }
        if(json && ((size_t)n > limit - used || memchr(bytes, 0, n))) return -4;
        size_t copy = (size_t)n > limit - used ? limit - used : (size_t)n;
        memcpy(log->output + used, bytes, copy);
        used += copy;
        log->output[used] = 0;
    }
}

static void * run(void * arg)
{
    struct package_log * log = arg;
    int sockets[2], result = -4;
    pid_t pid = 0;
    if(!socketpair(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC, 0, sockets)) {
        result = launch(log, sockets, &pid);
        close(sockets[1]);
        if(!result)
            result = collect(log, sockets[0], &pid);
        else
            pid = 0;
        close(sockets[0]);
    }
    /* A confirmed write may still be committing. Losing the reader or a
     * timeout must not kill it or cause a retry. Reap off the UI thread. */
    if(pid > 0 && !log->writing) {
        /* The CLI handles TERM to discard incomplete cache objects. Give it
         * a short grace period before reporting cancellation and releasing
         * the package lock to another operation. */
        kill(pid, SIGTERM);
        for(int i = 0; i < 20; i++) {
            pid_t done = waitpid(pid, NULL, WNOHANG);
            if(done > 0 || (done < 0 && errno == ECHILD)) {
                pid = 0;
                break;
            }
            usleep(25000);
        }
        if(pid > 0) kill(pid, SIGKILL);
    }
    __atomic_store_n(&log->result, result, __ATOMIC_RELEASE);
    if(pid > 0)
        while(waitpid(pid, NULL, 0) < 0 && errno == EINTR) {
        }
    unref(log);
    return NULL;
}

struct package_log * package_run(char * const argv[], const char * input, bool writing)
{
    if(!argv[0] || (input && strlen(input) > REQUEST_MAX)) return NULL;
    struct package_log * log = malloc(sizeof(*log) + (input && *input ? RESPONSE_MAX : LOG_MAX) + 1);
    if(!log) return NULL;
    memset(log, 0, sizeof(*log));
    log->refs    = 2;
    log->writing = writing;
    log->json    = input != NULL;
    if(input) strcpy(log->request, input);
    log->output[0] = 0;
    size_t used    = 0;
    for(int i = 0; argv[i]; i++) {
        size_t n = strlen(argv[i]) + 1;
        if(i >= ARGS_MAX - 1 || n > sizeof(log->args) - used) goto fail;
        log->argv[i] = memcpy(log->args + used, argv[i], n);
        used += n;
    }
    pthread_t worker;
    if(pthread_create(&worker, NULL, run, log)) goto fail;
    pthread_detach(worker);
    return log;
fail:
    free(log);
    return NULL;
}

int package_result(struct package_log * log, bool cancel, const char ** text)
{
    if(text) *text = "";
    if(!log) return -4;
    if(cancel && !log->writing) __atomic_store_n(&log->cancelled, true, __ATOMIC_RELEASE);
    int result = __atomic_load_n(&log->result, __ATOMIC_ACQUIRE);
    if(result && text) *text = log->output;
    return result;
}
