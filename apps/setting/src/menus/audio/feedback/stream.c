#include "menus/audio/feedback/stream.h"
#include "menus/audio/feedback/feedback.h"
#include <errno.h>

bool feedback_stream(const feedback_stream_t * out, const int16_t * samples, unsigned frames, uint32_t start)
{
    unsigned sent     = 0;
    bool recovered    = false;
    uint32_t duration = frames * 1000u / FEEDBACK_RATE;
    while(sent < frames && !out->cancelled() && out->clock_ms() - start < duration + 200) {
        long n = out->write(out->pcm, samples + sent * 2, frames - sent);
        if(n == -EPIPE && !recovered) {
            /* One underrun: continue from the first unsubmitted frame.
             * Never rewind a partial sound or replay a drained one. */
            if(out->prepare(out->pcm) < 0) return false;
            recovered = true;
        } else if(!n || n == -EAGAIN || n == -EINTR)
            out->wait(out->pcm);
        else if(n < 0 || (unsigned long)n > frames - sent)
            return false;
        else
            sent += (unsigned)n;
    }
    while(sent == frames && !out->cancelled() && out->clock_ms() - start < duration + 350) {
        int rc = out->drain(out->pcm);
        if(!rc) return true;
        if(rc != -EAGAIN && rc != -EINTR) break;
        out->wait(out->pcm);
    }
    return false;
}
