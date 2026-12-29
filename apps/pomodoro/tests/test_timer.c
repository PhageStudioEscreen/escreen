#include <assert.h>
#include "pomodoro.h"

static pomodoro_t fresh(void)
{
    pomodoro_t t = {.prefs = {.minutes = {25, 5, 15}, .rounds = DEFAULT_ROUNDS, .bell = true}};
    pomodoro_day(&t, 20261228);
    pomodoro_select(&t, FOCUS);
    return t;
}

static void test_pause_and_reset(void)
{
    pomodoro_t t = fresh();
    assert(t.state == READY && t.remaining == 1500000);
    uint32_t start = UINT32_MAX - 500;
    pomodoro_toggle(&t, start);
    assert(!pomodoro_tick(&t, start + 1023));
    pomodoro_toggle(&t, start + 1023);
    assert(!pomodoro_tick(&t, start + 50000));
    assert(t.state == PAUSED && t.remaining == 1500000 - 1023);
    pomodoro_toggle(&t, start + 50000);
    t.prefs.minutes[FOCUS] = 1;
    assert(!pomodoro_tick(&t, start + 51001));
    assert(t.remaining == 1500000 - 2024);
    pomodoro_select(&t, FOCUS);
    assert(t.state == READY && t.remaining == 60000 && t.completed == 0);
    assert(!pomodoro_tick(&t, 2000000));
}

static void test_cycles(int interval)
{
    pomodoro_t t   = fresh();
    t.prefs.rounds = interval;
    uint32_t now   = 0;
    for(int round = 1; round <= 2 * interval + 1; round++) {
        pomodoro_toggle(&t, now);
        assert(t.state == RUNNING && t.phase == FOCUS);
        now += 1500000;
        assert(!pomodoro_tick(&t, now - 1) && t.remaining == 1);
        assert(pomodoro_tick(&t, now));
        enum phase expected = round % interval ? SHORT_BREAK : LONG_BREAK;
        assert(t.phase == expected); /* Selection must change before Enter. */
        now += 2000;
        assert(!pomodoro_tick(&t, now));
        assert(t.state == FINISHED && !t.remaining && t.completed == round);
        pomodoro_toggle(&t, now);
        assert(t.state == RUNNING && t.phase == expected);
        assert(t.remaining == (expected == LONG_BREAK ? 900000 : 300000));
        now += t.remaining + 250;
        assert(pomodoro_tick(&t, now));
        assert(t.state == FINISHED && t.phase == FOCUS && t.completed == round);
    }
    pomodoro_toggle(&t, now);
    pomodoro_day(&t, 20261229);
    assert(!t.completed && t.state == RUNNING);
    assert(pomodoro_tick(&t, now + t.duration));
    assert(t.completed == 1 && t.phase == (interval == 1 ? LONG_BREAK : SHORT_BREAK));
}

int main(void)
{
    test_pause_and_reset();
    assert(DEFAULT_ROUNDS == 4);
    for(int interval = 1; interval <= MAX_ROUNDS; interval++) test_cycles(interval);
    return 0;
}
