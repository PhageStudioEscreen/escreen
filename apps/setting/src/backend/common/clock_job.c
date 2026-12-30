#include "backend/clock_backend.h"
#include <pthread.h>
#include <stdlib.h>
#include <string.h>

struct clock_job
{
    clock_backend_t backend;
    bool saving, ready;
    unsigned refs;
    pgs_clock_snapshot_t base, draft;
    clock_reply_t reply;
};

void clock_job_release(clock_job_t * job)
{
    if(job && !__atomic_sub_fetch(&job->refs, 1, __ATOMIC_ACQ_REL)) free(job);
}

/* No model or LVGL pointers cross into the worker. Dropping a read on Back
 * never waits for D-Bus, and an old reply cannot reach the next editor. */
static void * run(void * arg)
{
    clock_job_t * job          = arg;
    pgs_clock_snapshot_t value = {0};
    const char * result = job->saving ? job->backend.save(&job->base, job->draft.timezone, job->draft.hour_24, &value)
                                      : job->backend.read(&value);
    if(!result || strlen(result) >= sizeof(job->reply.result)) result = "Offline";
    strcpy(job->reply.result, result);
    if(!strcmp(result, "OK")) job->reply.snapshot = value;
    __atomic_store_n(&job->ready, true, __ATOMIC_RELEASE);
    clock_job_release(job);
    return NULL;
}

clock_job_t * clock_job_start(const clock_backend_t * backend, const pgs_clock_snapshot_t * base,
                              const pgs_clock_snapshot_t * draft)
{
    if(!backend || !backend->read || (draft && (!base || !backend->save))) return NULL;
    clock_job_t * job = calloc(1, sizeof(*job));
    if(!job) return NULL;
    job->refs    = 2;
    job->backend = *backend;
    if(draft) {
        job->saving = true;
        job->base   = *base;
        job->draft  = *draft;
    }
    pthread_t worker;
    if(pthread_create(&worker, NULL, run, job)) {
        free(job);
        return NULL;
    }
    pthread_detach(worker);
    return job;
}

bool clock_job_poll(clock_job_t * job, clock_reply_t * reply)
{
    if(!job || !__atomic_load_n(&job->ready, __ATOMIC_ACQUIRE)) return false;
    *reply = job->reply;
    return true;
}
