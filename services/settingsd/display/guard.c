#define _GNU_SOURCE
#include "guard.h"
#include "store.h"
#include <errno.h>
#include <fcntl.h>
#include <glib.h>
#include <poll.h>
#include <signal.h>
#include <sys/prctl.h>
#include <sys/wait.h>
#include <unistd.h>

static volatile sig_atomic_t stopping;
static void terminate(int signal)
{
    (void)signal;
    stopping = 1;
}

/* Only enabled for commissioned panels allowing Off. Never race an old
 * writer: reap the child (closing its input shield) before the rescue write. */
int guard_start(int * heartbeat)
{
    panel_rule_t rule = store_panel_rule();
    if(!rule.off) return -1;
    struct sigaction action = {.sa_handler = terminate};
    sigemptyset(&action.sa_mask);
    sigaction(SIGTERM, &action, NULL);
    sigaction(SIGINT, &action, NULL);
    prctl(PR_SET_NAME, "pgs-bl-guard", 0, 0, 0);
    for(int attempt = 0; attempt < 3 && !stopping; attempt++) {
        int pipefd[2];
        if(pipe2(pipefd, O_CLOEXEC | O_NONBLOCK) < 0) return 2;
        pid_t pid = fork();
        if(pid < 0) {
            close(pipefd[0]);
            close(pipefd[1]);
            return 2;
        }
        if(!pid) {
            signal(SIGTERM, SIG_DFL);
            signal(SIGINT, SIG_DFL);
            signal(SIGPIPE, SIG_IGN);
            prctl(PR_SET_NAME, "pgs-settingsd", 0, 0, 0);
            close(pipefd[0]);
            *heartbeat = pipefd[1];
            return -1;
        }
        close(pipefd[1]);
        struct pollfd watch = {.fd = pipefd[0], .events = POLLIN};
        gint64 deadline     = g_get_monotonic_time() + 5000000;
        int status          = 0;
        bool term_sent      = false;
        for(;;) {
            pid_t done = waitpid(pid, &status, WNOHANG);
            if(done == pid) break;
            if(done < 0 && errno != EINTR) {
                close(watch.fd);
                return 2;
            }
            if(stopping && !term_sent) {
                kill(pid, SIGTERM);
                term_sent = true;
                deadline  = g_get_monotonic_time() + 2000000;
            }
            char buf[256];
            if(poll(&watch, 1, 100) > 0 && read(watch.fd, buf, sizeof(buf)) > 0 && !term_sent)
                deadline = g_get_monotonic_time() + 3000000;
            if(g_get_monotonic_time() >= deadline) {
                kill(pid, SIGKILL);
                while(waitpid(pid, &status, 0) < 0)
                    if(errno != EINTR) {
                        close(watch.fd);
                        return 2;
                    }
                break;
            }
        }
        close(watch.fd);
        if(WIFEXITED(status) && WEXITSTATUS(status) == 0) return 0;
        bool restored = panel_restore(rule, rule.rescue);
        if(!restored) g_printerr("settingsd: display recovery failed\n");
        /* An intentional exit (including bus closure) is never a crash
         * restart, even if the worker requested one last rescue attempt. */
        if(stopping || (WIFEXITED(status) && WEXITSTATUS(status) == GUARD_RESTORE_FAILED))
            return restored ? 0 : GUARD_RESTORE_FAILED;
        usleep(300000);
    }
    return stopping ? 0 : 2;
}
