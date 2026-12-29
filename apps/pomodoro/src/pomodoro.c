#include "pomodoro.h"

void pomodoro_select(pomodoro_t * timer, enum phase phase)
{
    timer->phase    = phase;
    timer->state    = READY;
    timer->duration = timer->remaining = timer->prefs.minutes[phase] * 60000u;
}

void pomodoro_toggle(pomodoro_t * timer, uint32_t now)
{
    if(timer->state == RUNNING) {
        timer->state = PAUSED;
        return;
    }
    if(timer->state == FINISHED) pomodoro_select(timer, timer->phase);
    timer->last_tick = now;
    timer->state     = RUNNING;
}

void pomodoro_day(pomodoro_t * timer, int day)
{
    if(day && day != timer->day) {
        timer->day       = day;
        timer->completed = 0;
    }
}

bool pomodoro_tick(pomodoro_t * timer, uint32_t now)
{
    if(timer->state != RUNNING) return false;

    /* Unsigned subtraction also works across an LVGL tick rollover. */
    uint32_t elapsed = now - timer->last_tick;
    timer->last_tick = now;
    if(elapsed < timer->remaining) {
        timer->remaining -= elapsed;
        return false;
    }

    timer->remaining = 0;
    timer->state     = FINISHED;
    /* Keep 00:00 visible, but move the selection before any further input. */
    if(timer->phase == FOCUS) {
        timer->completed++;
        timer->phase = timer->completed % timer->prefs.rounds ? SHORT_BREAK : LONG_BREAK;
    } else {
        timer->phase = FOCUS;
    }
    return true;
}
