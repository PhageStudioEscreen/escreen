#pragma once

#include <stdbool.h>
#include <stdint.h>

enum phase { FOCUS, SHORT_BREAK, LONG_BREAK, PHASES };
enum state { READY, RUNNING, PAUSED, FINISHED };

typedef struct
{
    int minutes[PHASES];
    int rounds; /* Completed focus sessions per long break. */
    bool bell;
    char tone[256]; /* File name, never a path or a list index. */
} preferences_t;

typedef struct
{
    preferences_t prefs;
    enum phase phase; /* At FINISHED this is already the next selection. */
    enum state state;
    uint32_t duration, remaining, last_tick;
    int day, completed;
} pomodoro_t;

enum { DEFAULT_ROUNDS = 4, MAX_ROUNDS = 8, MAX_MINUTES = 90 };

void pomodoro_select(pomodoro_t * timer, enum phase phase);
void pomodoro_toggle(pomodoro_t * timer, uint32_t now);
void pomodoro_day(pomodoro_t * timer, int day);
/* Call before processing input. True only on the transition to FINISHED. */
bool pomodoro_tick(pomodoro_t * timer, uint32_t now);
