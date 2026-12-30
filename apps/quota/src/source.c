#include "source.h"
#include "pgs_utils.h"

#include <errno.h>
#include <fcntl.h>
#include <signal.h>
#include <stdlib.h>
#include <sys/stat.h>
#include <string.h>
#include <sys/prctl.h>
#include <sys/socket.h>
#include <sys/wait.h>
#include <unistd.h>

static pid_t worker;
static int channel;
static uint32_t started, timeout_ms;
static bool pairing;
static quota_trace_t traces[2];

const quota_trace_t * source_trace(int index)
{
    return &traces[index];
}

static bool parse_trace(const cJSON * row, quota_trace_t * trace)
{
    memset(trace, 0, sizeof(*trace));
    trace->step        = 300;
    const cJSON * step = cJSON_GetObjectItemCaseSensitive(row, "step");
    if(cJSON_IsNumber(step) && step->valueint == 7200) trace->step = 7200;
    const cJSON * points = cJSON_GetObjectItemCaseSensitive(row, "points");
    const cJSON * item;
    cJSON_ArrayForEach(item, points)
    {
        int i              = trace->count;
        const cJSON * ts   = cJSON_GetArrayItem(item, 0);
        const cJSON * left = cJSON_GetArrayItem(item, 1);
        if(i >= MAX_POINTS || !cJSON_IsNumber(ts) ||
           !(ts->valuedouble > 0 && ts->valuedouble <= (sizeof(time_t) == 4 ? 2147483647.0 : 253402300799.0)) ||
           !cJSON_IsNumber(left) || left->valueint < 0 || left->valueint > 100)
            return false;
        trace->stamp[i] = (time_t)ts->valuedouble;
        if(i && trace->stamp[i] <= trace->stamp[i - 1]) return false;
        trace->left[i] = left->valueint;
        trace->count++;
    }
    const cJSON * periods = cJSON_GetObjectItemCaseSensitive(row, "periods");
    for(int i = 0; i < PERIODS; i++) {
        const cJSON * bins = cJSON_GetArrayItem(periods, i);
        cJSON_ArrayForEach(item, bins)
        {
            if(trace->length[i] >= MAX_BINS || !cJSON_IsNumber(item) || item->valueint < -1 || item->valueint > 1000000)
                return false;
            trace->bins[i][trace->length[i]++] = item->valueint;
        }
    }
    return true;
}

static bool number(const cJSON * row, const char * name, double max, double * value)
{
    const cJSON * field = cJSON_GetObjectItemCaseSensitive(row, name);
    if(!cJSON_IsNumber(field) || !(field->valuedouble >= 0 && field->valuedouble <= max)) return false;
    *value = field->valuedouble;
    return true;
}

static quota_status_t parse(const cJSON * json, quota_result_t * result)
{
    const cJSON * network = cJSON_GetObjectItemCaseSensitive(json, "network");
    if(network) {
        if(!cJSON_IsArray(network) || cJSON_GetArraySize(network) != 2) return QUOTA_INVALID;
        for(int i = 0; i < 2; i++) {
            const cJSON * status = cJSON_GetArrayItem(network, i);
            if(!cJSON_IsNumber(status) || status->valueint < -3 || status->valueint > 599) return QUOTA_INVALID;
            result->network[i] = status->valueint;
        }
        return QUOTA_OK;
    }
    const char * plan = cJSON_GetStringValue(cJSON_GetObjectItemCaseSensitive(json, "plan"));
    if(plan && strlen(plan) < sizeof(result->plan)) strcpy(result->plan, plan);
    const char * error = cJSON_GetStringValue(cJSON_GetObjectItemCaseSensitive(json, "error"));
    if(error) {
        static const struct
        {
            const char * name;
            quota_status_t status;
        } errors[] = {{"login", QUOTA_LOGIN},
                      {"offline", QUOTA_OFFLINE},
                      {"timeout", QUOTA_TIMEOUT},
                      {"empty", QUOTA_EMPTY},
                      {"storage", QUOTA_STORAGE},
                      {"expired", QUOTA_EXPIRED},
                      {"denied", QUOTA_DENIED},
                      {"busy", QUOTA_BUSY},
                      {"tls", QUOTA_TLS},
                      {"clock", QUOTA_CLOCK},
                      {"clock_skew", QUOTA_CLOCK_SKEW},
                      {"ca", QUOTA_CA},
                      {"hostname", QUOTA_HOSTNAME},
                      {"usage_network", QUOTA_USAGE_NETWORK},
                      {"local", QUOTA_LOCAL}};
        for(size_t i = 0; i < sizeof(errors) / sizeof(errors[0]); i++)
            if(!strcmp(error, errors[i].name)) return errors[i].status;
        return QUOTA_INVALID;
    }
    const char * code = cJSON_GetStringValue(cJSON_GetObjectItemCaseSensitive(json, "code"));
    if(pairing && code) {
        double seconds;
        size_t n = strlen(code);
        if(n < 4 || n >= sizeof(result->code) || strspn(code, "ABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789-") != n ||
           !number(json, "seconds", 900, &seconds) || seconds < 1)
            return QUOTA_INVALID;
        memcpy(result->code, code, n + 1);
        result->seconds = (int)seconds;
        return QUOTA_CODE;
    }
    if(pairing && cJSON_IsTrue(cJSON_GetObjectItemCaseSensitive(json, "approved"))) return QUOTA_APPROVED;
    const cJSON * rows = cJSON_GetObjectItemCaseSensitive(json, "windows");
    if(!cJSON_IsArray(rows) || cJSON_GetArraySize(rows) < 1 || cJSON_GetArraySize(rows) > 2) return QUOTA_INVALID;
    const cJSON * row;
    cJSON_ArrayForEach(row, rows)
    {
        double left, minutes, reset;
        if(!number(row, "left", 100, &left) || !number(row, "minutes", 525600, &minutes) ||
           !number(row, "reset", sizeof(time_t) == 4 ? 2147483647.0 : 253402300799.0, &reset))
            return QUOTA_INVALID;
        double level = 0, eta = 0, reserve = 0;
        number(row, "reserve", 100, &reserve);
        number(row, "level", 4, &level);
        number(row, "eta", 10000000, &eta);
        if(!parse_trace(row, &traces[result->count])) return QUOTA_INVALID;
        quota_window_t * w  = &result->windows[result->count++];
        *w                  = (quota_window_t){.left    = (int)left,
                                               .minutes = (int)minutes,
                                               .reset   = (time_t)reset,
                                               .level   = (int)level,
                                               .eta     = (int)eta,
                                               .reserve = (int)reserve,
                                               .speed   = {-1, -1},
                                               .budget  = -1};
        const cJSON * speed = cJSON_GetObjectItemCaseSensitive(row, "speed");
        for(int i = 0; i < 2; i++) {
            const cJSON * v = cJSON_GetArrayItem(speed, i);
            if(cJSON_IsNumber(v) && v->valueint >= 0 && v->valueint <= 100) w->speed[i] = v->valueint;
        }
        const cJSON * budget = cJSON_GetObjectItemCaseSensitive(row, "budget");
        const cJSON *total = cJSON_GetArrayItem(budget, 0), *spent = cJSON_GetArrayItem(budget, 1);
        if(cJSON_IsNumber(total) && cJSON_IsNumber(spent) && total->valueint >= 0 && total->valueint <= 10000 &&
           spent->valueint >= 0 && spent->valueint <= 10000) {
            w->budget = total->valueint;
            w->spent  = spent->valueint;
        }
    }
    if(cJSON_GetObjectItemCaseSensitive(json, "cached_at")) {
        double stamp;
        if(!number(json, "cached_at", sizeof(time_t) == 4 ? 2147483647.0 : 253402300799.0, &stamp) || stamp <= 0 ||
           stamp > time(NULL))
            return QUOTA_CLOCK_SKEW;
        result->cached_at = (time_t)stamp;
        return QUOTA_CACHED;
    }
    double recovered = 0;
    if(number(json, "recovered", result->count, &recovered)) result->recovered = (int)recovered;
    double alert = 0;
    if(number(json, "alert", result->count, &alert)) result->alert = (int)alert;
    result->history_error = cJSON_IsTrue(cJSON_GetObjectItemCaseSensitive(json, "history_error"));
    return QUOTA_OK;
}

bool source_has_session(void)
{
    char path[PGS_PATH_MAX];
    return pgs_data_file(path, "session.json") && access(path, F_OK) == 0;
}

#if defined(PC_SIM) && PC_SIM
/* BoardDuet strips proxy environment variables. A developer may opt in to
 * the local HTTPS proxy in a private, untracked file outside resources/. */
static void simulator_network(char path[PGS_PATH_MAX])
{
    if(!pgs_paths()->source || getenv("HTTPS_PROXY") || getenv("https_proxy") ||
       !pgs_path_join(path, pgs_paths()->dir, ".sim-https-proxy"))
        return;
    int fd = open(path, O_RDONLY | O_NOFOLLOW | O_CLOEXEC | O_NONBLOCK);
    if(fd < 0) return;
    struct stat st;
    char value[256];
    if(fstat(fd, &st) == 0 && S_ISREG(st.st_mode) && st.st_uid == geteuid() && !(st.st_mode & 077) && st.st_size > 7 &&
       st.st_size < (off_t)sizeof(value) && read(fd, value, st.st_size) == st.st_size) {
        value[st.st_size]             = 0;
        value[strcspn(value, "\r\n")] = 0;
        if(!strncmp(value, "http://", 7) && !strpbrk(value + 7, "/@?# ")) setenv("https_proxy", value, 0);
    }
    close(fd);
}
#endif

quota_status_t source_start(quota_action_t action)
{
    if(worker > 0) return QUOTA_BUSY;
    char script[PGS_PATH_MAX], path[PGS_PATH_MAX];
    if(action == CHECK_NETWORK)
        strcpy(path, "-");
    else if(!pgs_data_file(path, "session.json"))
        return QUOTA_STORAGE;
    if(action == QUERY && access(path, F_OK) != 0) return errno == ENOENT ? QUOTA_LOGIN : QUOTA_STORAGE;
#if defined(PC_SIM) && PC_SIM
    simulator_network(script);
#endif
    if(!pgs_path_join(script, pgs_paths()->dir, "resources/codex_limits.py") || access(script, R_OK) != 0)
        return QUOTA_MISSING;
    const char * operation = action == PAIR            ? "pair"
                             : action == LOGOUT        ? "logout"
                             : action == CHECK_NETWORK ? "check"
                                                       : "query";
    int pair[2];
    if(socketpair(AF_UNIX, SOCK_SEQPACKET | SOCK_CLOEXEC, 0, pair) < 0) return QUOTA_OFFLINE;
    pid_t parent = getpid();
    pid_t pid    = fork();
    if(pid == 0) {
        if(prctl(PR_SET_PDEATHSIG, SIGKILL) != 0 || getppid() != parent) _exit(127);
        close(pair[0]);
        int nullfd = open("/dev/null", O_WRONLY);
        if(dup2(pair[1], STDIN_FILENO) < 0 || dup2(pair[1], STDOUT_FILENO) < 0 || dup2(nullfd, STDERR_FILENO) < 0)
            _exit(127);
        execl("/usr/bin/python3", "python3", "-I", "-B", script, operation, path, (char *)NULL);
        _exit(127);
    }
    close(pair[1]);
    if(pid < 0) {
        close(pair[0]);
        return QUOTA_OFFLINE;
    }
    channel    = pair[0];
    worker     = pid;
    pairing    = action == PAIR;
    started    = lv_tick_get();
    timeout_ms = action == QUERY ? 35000 : 15000;
    return QUOTA_LOADING;
}

void source_cancel(void)
{
    if(worker <= 0) return;
    close(channel);
    kill(worker, SIGKILL);
    while(waitpid(worker, NULL, 0) < 0 && errno == EINTR) {
    }
    worker = 0;
}

bool source_poll(quota_result_t * result)
{
    if(worker <= 0) return false;
    static char buffer[8192];
    ssize_t n           = recv(channel, buffer, sizeof(buffer) - 1, MSG_DONTWAIT);
    quota_result_t next = {0};
    if(n < 0 && (errno == EAGAIN || errno == EINTR)) {
        if(lv_tick_elaps(started) < timeout_ms) return false;
        next.status = QUOTA_TIMEOUT;
    } else if(n <= 0)
        next.status = QUOTA_MISSING;
    else {
        buffer[n]    = 0;
        cJSON * json = cJSON_ParseWithOpts(buffer, NULL, true);
        next.status  = parse(json, &next);
        cJSON_Delete(json);
    }
    started = lv_tick_get();
    if(next.status == QUOTA_CODE)
        timeout_ms = next.seconds * 1000U;
    else if(next.status == QUOTA_APPROVED && send(channel, "1", 1, MSG_NOSIGNAL) == 1) {
        pairing    = false;
        timeout_ms = 45000;
    } else {
        if(next.status == QUOTA_APPROVED) next.status = QUOTA_OFFLINE;
        source_cancel();
    }
    *result = next;
    return true;
}
