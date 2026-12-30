#include "menus/audio/feedback/feedback.h"
#include <math.h>

/* Second-order oscillators keep the two-second render cheap on the board. */
typedef struct
{
    double previous, current, coefficient;
} oscillator_t;

static oscillator_t oscillator(double hz)
{
    double step = 6.28318530718 * hz / FEEDBACK_RATE;
    return (oscillator_t){-sin(step), 0, 2 * cos(step)};
}

static double sample(oscillator_t * osc)
{
    double y      = osc->current;
    osc->current  = osc->coefficient * y - osc->previous;
    osc->previous = y;
    return y;
}

/* Each strike rings into the next; the upper partial fades first so
 * the tail is soft rather than a continuous high-pitched beep. */
static unsigned preview(double amplitude, int16_t * stereo)
{
    static const struct
    {
        unsigned start_ms, length_ms;
        double hz, level;
    } strikes[] = {
        {0, 690, 440.00, 1.00},
        {260, 730, 659.25, 0.88},
        {590, 700, 830.61, 0.76},
        {970, 1030, 554.37, 0.96},
    };
    const unsigned ms     = FEEDBACK_RATE / 1000;
    const unsigned attack = 14 * ms, release = 180 * ms;
    for(unsigned i = 0; i < FEEDBACK_MAX_FRAMES; i++) stereo[2 * i] = stereo[2 * i + 1] = 0;
    for(unsigned n = 0; n < sizeof(strikes) / sizeof(strikes[0]); n++) {
        unsigned first    = strikes[n].start_ms * ms;
        unsigned frames   = strikes[n].length_ms * ms;
        oscillator_t body = oscillator(strikes[n].hz);
        oscillator_t edge = oscillator(2.006 * strikes[n].hz);
        /* +6 dB for the audition only. Keep normal UI sounds unchanged. */
        double gain = 3500.0 * 1.995262315 * amplitude * strikes[n].level;
        for(unsigned i = 0; i < frames && first + i < FEEDBACK_MAX_FRAMES; i++) {
            unsigned left = frames - 1 - i;
            double tail   = (double)left / (frames - 1);
            double ramp   = i < attack ? (double)i / attack : left < release ? (double)left / release : 1.0;
            double env    = ramp * ramp * (3 - 2 * ramp) * (0.28 + 0.72 * tail * tail * tail);
            double wave   = sample(&body) + 0.16 * tail * tail * sample(&edge);
            unsigned pos  = 2 * (first + i);
            int16_t mixed = stereo[pos] + (int16_t)(gain * env * wave);
            stereo[pos] = stereo[pos + 1] = mixed;
        }
    }
    return FEEDBACK_MAX_FRAMES;
}

unsigned feedback_samples(feedback_event_t event, unsigned percent, int16_t * stereo)
{
    if(!percent || percent > 100) return 0;
    /* The device passes 100: the real mixer applies the curve exactly once.
     * SDL needs the equivalent gain at the same quantized softvol step. */
    double amplitude = pow(10.0, (playback_softvol(percent) - 100) / 40.0);
    if(event == FEEDBACK_VOLUME || event == FEEDBACK_TEST) return preview(amplitude, stereo);
    if(event != FEEDBACK_KEY && event != FEEDBACK_SAVED) return 0;
    bool key        = event == FEEDBACK_KEY;
    unsigned frames = key ? 1152 : 3840;
    double gain     = (key ? 1700.0 : 2100.0) * amplitude;
    for(unsigned i = 0; i < frames; i++) {
        double t      = (double)i / FEEDBACK_RATE;
        double x      = (double)i / (frames - 1);
        double attack = i < 96 ? (double)i / 96 : 1.0;
        double env    = attack * (1 - x) * (1 - x);
        double wave   = key ? sin(6.28318530718 * t * (1550 - 680 * x)) : sin(6.28318530718 * t * 880);
        stereo[2 * i] = stereo[2 * i + 1] = (int16_t)(gain * env * wave);
    }
    return frames;
}
