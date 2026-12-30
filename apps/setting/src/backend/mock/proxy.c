#include "backend/proxy_backend.h"
#include <stdlib.h>
#include <string.h>

/* The simulated service lives only for this process. No system bus, proxy
 * environment, network operations or configuration files are used. */
static pgs_proxy_snapshot_t stored;

struct pgs_proxy_job
{
    pgs_proxy_event_t reply;
    uint32_t remaining;
};

static const char * scenario(const char * name, const char * fallback)
{
    const char * option = getenv(name);
    return option && *option ? option : fallback;
}

static pgs_proxy_job_t * create(const char * result, uint32_t delay)
{
    pgs_proxy_job_t * job = calloc(1, sizeof(*job));
    if(!job) return NULL;
    job->remaining = delay;
    if(strlen(result) >= sizeof(job->reply.result)) result = "Unknown";
    strcpy(job->reply.result, result);
    return job;
}

static pgs_proxy_job_t * read_config(void)
{
    const char * mode = scenario("PGS_SIM_PROXY", "off");
    if(!stored.epoch[0]) {
        strcpy(stored.epoch, "simulation");
        if(!strcmp(mode, "http") || !strcmp(mode, "socks5") || !strcmp(mode, "mixed")) {
            stored.config = (pgs_proxy_config_t){.enabled = true,
                                                 .host    = "gateway.test",
                                                 .port    = 3128,
                                                 .type    = !strcmp(mode, "socks5")  ? PGS_PROXY_SOCKS5
                                                            : !strcmp(mode, "mixed") ? PGS_PROXY_MIXED
                                                                                     : PGS_PROXY_HTTP};
        }
    }
    const char * code     = scenario("PGS_SIM_PROXY_READ", "OK");
    stored.writable       = strcmp(code, "ReadOnly") != 0;
    bool slow             = !strcmp(code, "Slow");
    pgs_proxy_job_t * job = create(!stored.writable || slow ? "OK" : code, slow ? 2800 : 170);
    if(job) job->reply.snapshot = stored;
    return job;
}

static pgs_proxy_job_t * save(const pgs_proxy_snapshot_t * base, const pgs_proxy_config_t * draft)
{
    const char * code = scenario("PGS_SIM_PROXY_SAVE", "OK");
    if(!stored.writable)
        code = "ReadOnly";
    else if(!pgs_proxy_valid(draft))
        code = "InvalidChange";
    else if(base->revision != stored.revision || strcmp(base->epoch, stored.epoch))
        code = "Conflict";
    if(!strcmp(code, "Conflict")) stored.revision++;
    if(!strcmp(code, "OK") || !strcmp(code, "CommitUncertain")) {
        if(draft->enabled)
            stored.config = *draft;
        else
            stored.config.enabled = false;
        stored.revision++;
    }
    if(!strcmp(code, "Unconfirmed")) code = "CommitUncertain";
    pgs_proxy_job_t * job = create(code, 420);
    if(job) job->reply.snapshot = stored;
    return job;
}

static int network(void)
{
    const char * mode = scenario("PGS_SIM_PROXY_NETWORK", "both");
    if(!strcmp(mode, "none")) return 1;
    if(!strcmp(mode, "usb")) return 2;
    if(!strcmp(mode, "wlan")) return 3;
    return 4;
}

static bool changed(int token)
{
    return token != network();
}

static pgs_proxy_job_t * test(const pgs_proxy_config_t * draft)
{
    const char * code = scenario("PGS_SIM_PROXY_TEST", "OK");
    if(!draft->enabled || !pgs_proxy_valid(draft))
        code = "InvalidChange";
    else if(network() == 1)
        code = "NetworkUnavailable";
    pgs_proxy_job_t * job = create(code, 1400);
    if(job && !strcmp(code, "OK")) {
        job->reply.elapsed_ms  = 236;
        job->reply.http_status = 204; /* Simulate the warmed Google request, not the UI wait. */
    }
    return job;
}

static bool poll_job(pgs_proxy_job_t * job, pgs_proxy_event_t * result, uint32_t elapsed)
{
    if(elapsed < job->remaining) {
        job->remaining -= elapsed;
        return false;
    }
    *result = job->reply;
    return true;
}

static void release(pgs_proxy_job_t * job)
{
    free(job);
}

const proxy_backend_t mock_proxy_backend = {.read    = read_config,
                                            .save    = save,
                                            .test    = test,
                                            .poll    = poll_job,
                                            .release = release,
                                            .watch   = network,
                                            .changed = changed};
