#include <unistd.h>
#include <stdio.h>
#include <string.h>
#include <stdlib.h>
#include <time.h>
#include <fcntl.h>

#include "pgs_modules.h"
#include "pgs_utils.h"
#include "pgs_startup.h"
#include "pgs_transition.h"
#include "pgs_app_keyboard.h"
#include "theme_preview.h"
#include "theme_restart.h"

#if defined(PC_SIM) && PC_SIM
#include <SDL.h>

/* The SDL backend synthesizes a release after each KEYDOWN, including
 * OS auto-repeat. Keep a held navigation key equivalent to one board press. */
static int SDLCALL filter_repeat(void * unused, SDL_Event * event)
{
    (void)unused;
    if(event->type != SDL_KEYDOWN || !event->key.repeat) return 1;
    switch(event->key.keysym.sym) {
        case SDLK_UP:
        case SDLK_DOWN:
        case SDLK_LEFT:
        case SDLK_RIGHT:
        case SDLK_ESCAPE:
        case SDLK_RETURN:
        case SDLK_KP_ENTER: return 0;
        default: return 1;
    }
}
#endif

static uint32_t randomseed(void)
{
    int fd = open("/dev/urandom", O_RDONLY);
    if(fd < 0) {
        perror("Failed to open /dev/urandom");
        return 0;
    }

    uint32_t random_number;
    ssize_t result = read(fd, &random_number, sizeof(random_number));
    if(result != sizeof(random_number)) {
        perror("Failed to read from /dev/urandom");
        close(fd);
        return 0;
    }

    close(fd);

    return random_number;
}

int main(int argc, char ** argv)
{
    /* A preview must never register as the foreground application. */
    if(argc == 3 && !strcmp(argv[1], "--theme-preview")) _exit(theme_preview_render(argv[2]));
#if !defined(PC_SIM) || !PC_SIM
    if(argc == 2 && !strcmp(argv[1], "--theme-relaunch")) _exit(theme_relaunch_after_exit());
#endif
    pgs_startup_begin("keyboard");
#if defined(PC_SIM) && PC_SIM
    SDL_SetEventFilter(filter_repeat, NULL);
#endif

    srand(randomseed());

    lv_group_t * gmain = lv_group_create();
    lv_obj_set_style_bg_color(lv_screen_active(), lv_color_black(), 0);
    pgs_app_keyboard_init(lv_screen_active(), gmain);

    pgs_startup_ready(gmain, PGS_TRANSITION_MS);

    while(1) {
        pgs_app_keyboard_update();
        usleep(1000 * lv_timer_handler());
    }

    return 0;
}
