#define _GNU_SOURCE
#include "theme_preview.h"
#include "pgs_app_keyboard.h"
#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <inttypes.h>
#include <png.h>
#include <signal.h>
#include <spawn.h>
#include <sys/prctl.h>
#include <sys/resource.h>
#include <sys/wait.h>
#include <unistd.h>

enum { OUTPUT_FD = 3, MAX_PNG = 128 * 1024, TIMEOUT_MS = 8000 };

/* Local cache tags, not authentication. Include the source directory so
 * bundled and imported themes with identical display names never collide. */
static uint64_t mix(uint64_t hash, const void * data, size_t size)
{
    const uint8_t * p = data;
    while(size--) hash = (hash ^ *p++) * UINT64_C(1099511628211);
    return hash;
}

/* Metadata only, no decoders or media reads during discovery. Combining
 * per-file tags with XOR makes the result independent of readdir order. */
static uint64_t tree_tag(const char * path, unsigned depth)
{
    DIR * dir = opendir(path);
    if(!dir) return 0;
    uint64_t result = 0;
    struct dirent * item;
    while((item = readdir(dir))) {
        if(item->d_name[0] == '.') continue;
        struct stat st;
        if(fstatat(dirfd(dir), item->d_name, &st, AT_SYMLINK_NOFOLLOW)) continue;
        char child[PGS_PATH_MAX];
        if(!pgs_path_join(child, path, item->d_name)) continue;
        if(S_ISDIR(st.st_mode) && depth) result ^= tree_tag(child, depth - 1);
        if(!S_ISREG(st.st_mode)) continue;
        uint64_t tag = mix(1, child, strlen(child));
        tag          = mix(tag, &st.st_size, sizeof(st.st_size));
        tag          = mix(tag, &st.st_mtim.tv_sec, sizeof(st.st_mtim.tv_sec));
        result ^= mix(tag, &st.st_mtim.tv_nsec, sizeof(st.st_mtim.tv_nsec));
    }
    closedir(dir);
    return result;
}

static uint64_t revision(const char * config)
{
    char dir[PGS_PATH_MAX];
    strcpy(dir, config);
    *strrchr(dir, '/') = 0;
    return tree_tag(dir, 8) ^ UINT64_C(0x0300000000000000);
}

static void display_name(char * name, const char * raw)
{
    size_t n = 0;
    for(unsigned i = 0; raw[n] && i < THEME_CHARS; ++i) {
        n++;
        while(((unsigned char)raw[n] & 0xc0) == 0x80) n++;
        if(n > 4 * (i + 1)) {
            strcpy(name, "无效名称");
            return;
        }
    }
    memcpy(name, raw, n);
    name[n] = 0;
}

bool theme_preview_read(const theme_entry_t * entry, uint8_t * bgra)
{
    char path[PGS_PATH_MAX];
    if(!pgs_path_join(path, pgs_paths()->data, entry->cache)) return false;
    int fd = open(path, O_RDONLY | O_CLOEXEC | O_NOFOLLOW | O_NONBLOCK);
    if(fd < 0) return false;
    FILE * file = fdopen(fd, "rb");
    if(!file) {
        close(fd);
        return false;
    }
    struct stat st;
    png_image image = {.version = PNG_IMAGE_VERSION};
    bool ok         = !fstat(fd, &st) && S_ISREG(st.st_mode) && st.st_size <= MAX_PNG &&
              png_image_begin_read_from_stdio(&image, file) && image.width == PREVIEW_WIDTH &&
              image.height == PREVIEW_HEIGHT;
    if(ok && bgra) {
        image.format = PNG_FORMAT_BGRA;
        ok           = png_image_finish_read(&image, NULL, bgra, 0, NULL);
    }
    png_image_free(&image);
    fclose(file);
    return ok;
}

static void discover(theme_catalog_t * catalog, const char * root, unsigned source)
{
    DIR * dir = opendir(root);
    if(!dir) return;
    struct dirent * item;
    while((item = readdir(dir))) {
        if(item->d_name[0] == '.' || strpbrk(item->d_name, "\r\n")) continue;
        char config[PGS_PATH_MAX];
        struct stat st;
        int n = snprintf(config, sizeof(config), "%s/%s/config.json", root, item->d_name);
        if(n < 0 || n >= (int)sizeof(config) || fstatat(dirfd(dir), item->d_name, &st, AT_SYMLINK_NOFOLLOW) ||
           !S_ISDIR(st.st_mode) || lstat(config, &st) || !S_ISREG(st.st_mode))
            continue;

        if(catalog->count % 16 == 0) {
            theme_entry_t * list = realloc(catalog->items, (catalog->count + 16) * sizeof(*list));
            if(!list) break;
            catalog->items = list;
        }
        theme_entry_t * e = &catalog->items[catalog->count++];
        e->source         = source;
        display_name(e->name, item->d_name);
        strcpy(e->path, config);
        e->stamp    = revision(config);
        uint64_t id = mix(1, config, strlen(config));
        snprintf(e->cache, sizeof(e->cache), "previews/%016" PRIx64 "-%016" PRIx64 ".png", id, e->stamp);
        e->cached = theme_preview_read(e, NULL);
        if(!e->cached) catalog->missing++;
    }
    closedir(dir);
}

static int compare(const void * a, const void * b)
{
    const theme_entry_t *x = a, *y = b;
    if(x->source != y->source) return x->source < y->source ? -1 : 1;
    return strcmp(x->path, y->path);
}

void theme_catalog_read(theme_catalog_t * catalog)
{
    free(catalog->items);
    *catalog = (theme_catalog_t){0};
    char path[PGS_PATH_MAX];
    if(pgs_path_join(path, pgs_paths()->dir, "resources/themes")) discover(catalog, path, 0);
    if(pgs_path_join(path, pgs_paths()->data, "themes")) discover(catalog, path, 1);
    discover(catalog, "/userdata/themes", 2);
    if(catalog->count) qsort(catalog->items, catalog->count, sizeof(*catalog->items), compare);
    uint64_t tag = 0;
    for(unsigned i = 0; i < catalog->count; i++) {
        const char * key = catalog->items[i].cache;
        tag              = mix(tag, key, strlen(key));
    }
    snprintf(catalog->revision, sizeof(catalog->revision), "%016" PRIx64, tag);
}

/* Start a fresh copy of the executable, never fork into active LVGL or
 * FFmpeg state. An anonymous file disappears even if the menu kills us. */
bool theme_preview_start(theme_job_t * job, const theme_entry_t * e)
{
    if(job->pid) return false;
    FILE * file = tmpfile();
    if(!file) return false;
    posix_spawn_file_actions_t actions;
    pid_t child;
    char * argv[] = {"pgs_keyboard", "--theme-preview", (char *)e->path, NULL};
    int err       = posix_spawn_file_actions_init(&actions);
    if(!err) {
        err = posix_spawn_file_actions_adddup2(&actions, fileno(file), OUTPUT_FD);
        if(!err) err = posix_spawn(&child, "/proc/self/exe", &actions, NULL, argv, environ);
        posix_spawn_file_actions_destroy(&actions);
    }
    if(err) {
        fclose(file);
        return false;
    }
    *job = (theme_job_t){.pid = child, .file = file, .started = lv_tick_get()};
    return true;
}

void theme_preview_cancel(theme_job_t * job)
{
    if(job->pid > 0) {
        job->cancelled = true;
        kill(job->pid, SIGKILL);
    }
}

/* Keep only the last successfully published revision of this theme.
 * Never follow a substituted cache directory or touch imported files. */
static void retire_previous(const theme_entry_t * entry)
{
    char path[PGS_PATH_MAX];
    if(!pgs_path_join(path, pgs_paths()->data, "previews")) return;
    int fd = open(path, O_DIRECTORY | O_RDONLY | O_CLOEXEC | O_NOFOLLOW);
    if(fd < 0) return;
    DIR * dir = fdopendir(fd);
    if(!dir) {
        close(fd);
        return;
    }
    const char * name = strrchr(entry->cache, '/') + 1;
    struct dirent * item;
    while((item = readdir(dir))) {
        const char * other = item->d_name;
        if(!strncmp(name, other, 17) && strcmp(name, other) && strspn(other + 17, "0123456789abcdef") == 16 &&
           !strcmp(other + 33, ".png"))
            unlinkat(fd, other, 0);
    }
    closedir(dir);
}

static preview_result_t publish(FILE * file, const theme_entry_t * entry)
{
    struct stat st;
    if(fstat(fileno(file), &st) || st.st_size < 24 || st.st_size > MAX_PNG || revision(entry->path) != entry->stamp)
        return PREVIEW_FAILED;
    size_t size    = (size_t)st.st_size;
    uint8_t * data = malloc(size);
    if(!data) return PREVIEW_FAILED;
    preview_result_t result = PREVIEW_FAILED;
    if(pread(fileno(file), data, size, 0) == (ssize_t)size && !png_sig_cmp(data, 0, 8))
        result = pgs_write_data(entry->cache, data, size) ? PREVIEW_OK : PREVIEW_STORAGE;
    free(data);
    if(result == PREVIEW_OK) retire_previous(entry);
    return result;
}

preview_result_t theme_preview_poll(theme_job_t * job, const theme_entry_t * entry)
{
    if(job->pid <= 0) return PREVIEW_FAILED;
    int status;
    pid_t done = waitpid(job->pid, &status, WNOHANG);
    if(!done || (done < 0 && errno == EINTR)) {
        if(lv_tick_elaps(job->started) >= TIMEOUT_MS) kill(job->pid, SIGKILL);
        return PREVIEW_BUSY;
    }
    preview_result_t result = job->cancelled ? PREVIEW_CANCELLED : PREVIEW_FAILED;
    if(done > 0 && !job->cancelled && WIFEXITED(status) && !WEXITSTATUS(status)) result = publish(job->file, entry);
    fclose(job->file);
    *job = (theme_job_t){0};
    return result;
}

static void flush(lv_display_t * display, const lv_area_t * area, uint8_t * pixels)
{
    (void)area;
    (void)pixels;
    lv_display_flush_ready(display);
}

int theme_preview_render(const char * config)
{
    /* No startup, display hardware, settings client, audio or input. */
    if(prctl(PR_SET_PDEATHSIG, SIGKILL) || getppid() == 1) return 1;
    alarm(8);
    struct rlimit no_core = {0, 0};
    setrlimit(RLIMIT_CORE, &no_core);
    struct stat st;
    if(fstat(OUTPUT_FD, &st) || !S_ISREG(st.st_mode) || st.st_nlink) return 1;
    DIR * fds = opendir("/proc/self/fd");
    if(!fds) return 1;
    struct dirent * item;
    while((item = readdir(fds))) {
        int fd = atoi(item->d_name);
        if(fd > OUTPUT_FD && fd != dirfd(fds)) close(fd);
    }
    closedir(fds);
    FILE * file = fdopen(OUTPUT_FD, "wb");
    if(!file) return 1;
    enum { W = PREVIEW_WIDTH * 2, H = PREVIEW_HEIGHT * 2 };
    uint8_t * screen = calloc(W * H, 4);
    uint8_t * rgb    = malloc(PREVIEW_WIDTH * PREVIEW_HEIGHT * 3);
    if(!screen || !rgb) return 1;
    lv_init();
    lv_display_t * display = lv_display_create(W, H);
    lv_display_set_color_format(display, LV_COLOR_FORMAT_XRGB8888);
    lv_display_set_buffers(display, screen, NULL, W * H * 4, LV_DISPLAY_RENDER_MODE_FULL);
    lv_display_set_flush_cb(display, flush);
    lv_obj_set_style_bg_color(lv_screen_active(), lv_color_black(), 0);
    struct keyboard_params * params = keyboard_theme_load(config);
    if(!params) return 1;
    keyboard_theme_create(lv_screen_active(), params, true);
    const struct pgs_app_keyboard * w = &keyboard_inst;
    for(unsigned i = 0; i < params->images_count; i++)
        if(params->images[i].enable && (!w->images || !lv_image_get_src(w->images->images[i]))) return 1;
    for(unsigned i = 0; i < params->videos_count; i++)
        if(params->videos[i].enable && (!w->videos || !lv_image_get_src(w->videos->videos[i]))) return 1;
    for(unsigned i = 0; i < params->gifs_count; i++)
        if(params->gifs[i].enable && (!w->gifs || !lv_gif_is_loaded(w->gifs->gifs[i]))) return 1;
    /* Advance the initial layout and short keycap scroll without sleeping. */
    lv_timer_handler();
    for(unsigned i = 0; i < 5; ++i) {
        lv_tick_inc(60);
        lv_timer_handler();
    }
    lv_refr_now(display);
    for(unsigned y = 0; y < PREVIEW_HEIGHT; ++y)
        for(unsigned x = 0; x < PREVIEW_WIDTH; ++x)
            for(unsigned c = 0; c < 3; c++) {
                const uint8_t * p                    = screen + (y * W + x) * 8 + 2 - c;
                rgb[(y * PREVIEW_WIDTH + x) * 3 + c] = (p[0] + p[4] + p[4 * W] + p[4 * W + 4] + 2) / 4;
            }
    png_image image = {
        .version = PNG_IMAGE_VERSION, .width = PREVIEW_WIDTH, .height = PREVIEW_HEIGHT, .format = PNG_FORMAT_RGB};
    bool ok = png_image_write_to_stdio(&image, file, 0, rgb, 0, NULL);
    return fclose(file) || !ok;
}
