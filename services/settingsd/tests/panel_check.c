/* Non-installed commissioning tool. No arbitrary path, level or persistent
 * change. Each write mode has its own fixed sequence and a restore process. */
#define _GNU_SOURCE

/* Don't pick up the system curses panel.h in standalone tool builds. */
#include "../display/panel.h"
#include <errno.h>
#include <fcntl.h>
#include <poll.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/file.h>
#include <sys/wait.h>
#include <unistd.h>

static volatile sig_atomic_t interrupted;
static void cancel(int sig)
{
    (void)sig;
    interrupted = 1;
}

int main(int argc, char ** argv)
{
    static const unsigned normal[] = {166, 128, 166};
    static const unsigned low[]    = {64, 38, 13, 3, 1, 13, 64};
    static const unsigned blank[]  = {128, 0, 128};
    bool dark                      = argc == 2 && !strcmp(argv[1], "--low-191");
    bool off                       = argc == 2 && !strcmp(argv[1], "--blank-191");
    bool exercise                  = dark || off || (argc == 2 && !strcmp(argv[1], "--exercise-191"));
    if(argc != 1 && !exercise) {
        fprintf(stderr, "Usage: settings-panel-check [--exercise-191 | --low-191 | --blank-191]\n");
        return 2;
    }
#ifdef SETTINGS_TEST
    const char * root = getenv("PGS_TEST_ROOT");
    if(!root || !*root || chdir(root) || access(".fixture", F_OK)) return 2;
#else
    if(chdir("/")) return 2;
#endif
    char model[128] = {0};
    FILE * file     = fopen("proc/device-tree/model", "rb");
    if(!file) return 2;
    size_t n   = fread(model, 1, sizeof(model), file);
    bool valid = n > 1 && n < sizeof(model) && !ferror(file) && strlen(model) == n - 1;
    fclose(file);
    if(!valid) return 2;
    panel_rule_t rule = {.min = 1, .readback = READ_CACHE, .off = off};
    if(!strcmp(model, "PhageStudio EScreen 1.91")) {
        rule.kind = PANEL_DCS;
        rule.max  = 255;
    } else if(!strcmp(model, "PhageStudio EScreen 2.29") && !exercise) {
        rule.kind = PANEL_PWM;
        rule.max  = 8;
    } else
        return 2;
    int lock = -1;
    if(exercise) {
        lock = open("run/pgs-settingsd.lock", O_RDWR | O_CREAT | O_NOFOLLOW | O_CLOEXEC, 0600);
        if(lock < 0 || flock(lock, LOCK_EX | LOCK_NB)) {
            fprintf(stderr, "Controller busy: stop settingsd before commissioning\n");
            return 2;
        }
    }
    panel_t panel;
    const char * error = panel_find(&panel, rule);
    if(error) {
        fprintf(stderr, "Display unavailable: %s\n", error);
        return 1;
    }
    unsigned initial;
    if(!panel_cached(&panel, &initial) || !initial || initial > rule.max) return 1;
    printf("%s %s cached=%u max=%u (not an optical reading)\n", model, rule.kind == PANEL_DCS ? "DCS" : "PWM", initial,
           rule.max);
    fflush(stdout);
    if(!exercise) return 0;

    if((dark || off) && initial < 64) {
        fprintf(stderr, "Low/off test requires a known visible starting level >=64\n");
        return 2;
    }
    const unsigned * levels = dark ? low : off ? blank : normal;
    unsigned count          = (dark ? sizeof(low) : off ? sizeof(blank) : sizeof(normal)) / sizeof(*levels);
    /* Both processes hold the controller lock. If the command is killed
     * during the step, its independent child still restores the original. */
    signal(SIGTERM, cancel);
    signal(SIGINT, cancel);
    signal(SIGHUP, cancel);
    int done[2];
    if(pipe2(done, O_CLOEXEC)) return 2;
    pid_t parent = getpid();
    pid_t child  = fork();
    if(child < 0) return 2;
    if(!child) {
        close(done[1]);
        /* EOF covers a killed parent. Bound the dark interval even if the
         * operator loses the shell or the parent stops making progress. */
        struct pollfd pipe = {.fd = done[0], .events = POLLIN};
        signal(SIGTERM, SIG_IGN);
        signal(SIGINT, SIG_IGN);
        signal(SIGHUP, SIG_IGN);
        if(poll(&pipe, 1, (int)count * 2000 + 3000) <= 0 && getppid() == parent) kill(parent, SIGKILL);
        pgs_display_t result = {0};
        for(int attempt = 0; attempt < 5; attempt++) {
            if(!panel_write(&panel, rule, initial, &result)) _exit(0);
            usleep(100000);
        }
        _exit(1);
    }
    close(done[0]);
    for(unsigned i = 0; i < count && !interrupted; i++) {
        pgs_display_t result = {0};
        error                = panel_write(&panel, rule, levels[i], &result);
        if(error) break;
        printf("step %u: cached=%u\n", i + 1, result.observed_raw);
        fflush(stdout);
#ifdef SETTINGS_TEST
        usleep(100000);
#else
        sleep(2);
#endif
    }
    close(done[1]);
    int status;
    while(waitpid(child, &status, 0) < 0)
        if(errno != EINTR) return 2;
    if(!WIFEXITED(status) || WEXITSTATUS(status)) {
        fprintf(stderr, "Restore failed; check display and recovery channel\n");
        return 1;
    }
    printf("restored=%u\n", initial);
    if(error) fprintf(stderr, "Step failed: %s\n", error);
    return error || interrupted;
}
