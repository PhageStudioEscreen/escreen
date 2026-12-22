#define _FILE_OFFSET_BITS 64
#include "storage.h"
#include "pgs_mount.h"
#include <fcntl.h>
#include <unistd.h>
#include "pgs_paths.h"

#include <errno.h>
#include <fts.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/statvfs.h>

storage_partition_t platform_capacity(uint64_t blocks, uint64_t free_blocks, uint64_t unit)
{
    if(!unit || free_blocks > blocks || blocks > UINT64_MAX / unit) return (storage_partition_t){0};
    uint64_t total = blocks * unit >> 20;
    if(!total || total > UINT32_MAX) return (storage_partition_t){0};
    uint64_t used = (blocks - free_blocks) * unit >> 20;
    return (storage_partition_t){.used_mib = used, .total_mib = total};
}

#if(!defined(PC_SIM) || !PC_SIM) && !defined(PGS_SETTING_TESTS_ONLY)
static storage_partition_t read_partition(const char * path, bool user)
{
    const int flags            = O_RDONLY | O_DIRECTORY | O_NOFOLLOW | O_CLOEXEC;
    storage_partition_t result = {0};
    int fd                     = open(path, flags);
    if(fd < 0) return result;
    uint64_t id = pgs_mount_id(fd);
    struct statvfs fs;
    if(id && (!user || pgs_userdata_mount(fd)) && !fstatvfs(fd, &fs)) {
        int fresh = open(path, flags);
        if(fresh >= 0) {
            if(id == pgs_mount_id(fresh) && (!user || pgs_userdata_mount(fresh)))
                result = platform_capacity(fs.f_blocks, fs.f_bfree, fs.f_frsize);
            close(fresh);
        }
    }
    close(fd);
    return result;
}
#endif

void platform_read_partitions(storage_partition_t partitions[PARTITION_COUNT])
{
#if(defined(PC_SIM) && PC_SIM) || defined(PGS_SETTING_TESTS_ONLY)
    partitions[PARTITION_SYSTEM] = (storage_partition_t){.used_mib = 438, .total_mib = 1434};
    partitions[PARTITION_USER]   = (storage_partition_t){.used_mib = 102, .total_mib = 2150};
#else
    partitions[PARTITION_SYSTEM] = read_partition("/", false);
    partitions[PARTITION_USER]   = read_partition("/userdata", true);
#endif
}

/* Count allocated blocks like du -skx. Do not follow links, cross mounts,
 * read file contents, or count a multiply linked file twice. */
typedef struct
{
    dev_t device;
    ino_t inode;
} file_id_t;

static bool usage(char ** roots, bool exclude_fonts, uint64_t * kib)
{
    FTS * tree = fts_open(roots, FTS_PHYSICAL | FTS_NOCHDIR | FTS_XDEV, NULL);
    if(!tree) return false;
    file_id_t * seen = NULL;
    size_t count     = 0;
    uint64_t blocks  = 0;
    bool ok          = false;
    for(;;) {
        errno      = 0;
        FTSENT * e = fts_read(tree);
        if(!e) {
            ok = !errno;
            break;
        }
        if(e->fts_info == FTS_D) continue; /* Account for directories on the way back up. */
        if(e->fts_info == FTS_DNR || e->fts_info == FTS_ERR || e->fts_info == FTS_NS || e->fts_info == FTS_DC) break;
        if(e->fts_level == 0 && e->fts_info != FTS_DP && e->fts_info != FTS_F) break;
        if(exclude_fonts && e->fts_level == 1 && !strncmp(e->fts_name, "OPPOSans-", 9) && strstr(e->fts_name, ".ttf"))
            continue;
        const struct stat * st = e->fts_statp;
        if(!S_ISDIR(st->st_mode) && st->st_nlink > 1) {
            size_t i = 0;
            while(i < count && (seen[i].inode != st->st_ino || seen[i].device != st->st_dev)) i++;
            if(i < count) continue;
            file_id_t * grown = realloc(seen, (count + 1) * sizeof(*seen));
            if(!grown) break;
            seen          = grown;
            seen[count++] = (file_id_t){st->st_dev, st->st_ino};
        }
        if(st->st_blocks < 0 || (uint64_t)st->st_blocks >= UINT64_MAX - blocks) break;
        blocks += (uint64_t)st->st_blocks;
    }
    free(seen);
    if(fts_close(tree) || !ok) return false;
    *kib = (blocks + 1) / 2;
    return true;
}

static bool package_usage(const app_record_t * app, pgs_app_paths_t * paths, uint64_t * kib)
{
    char * roots[] = {paths->dir, NULL};
    if(!app->source) return usage(roots, false, kib);

    /* PC source previews have no installed tree. Include just the package
     * inputs and the built binary if present, never a source or build tree. */
    char base[PGS_PATH_MAX], resources[PGS_PATH_MAX];
    char * files[] = {base, NULL, NULL};
    if(!pgs_path_join(base, paths->dir, "base") || !pgs_path_join(resources, paths->dir, "resources")) return false;
    int n = 1;
    struct stat st;
    if(!lstat(resources, &st))
        files[n++] = resources;
    else if(errno != ENOENT)
        return false;
    if(!usage(files, !strcmp(app->id, "menu"), kib)) return false;
    const char * bin = getenv("PGS_SIM_BIN_DIR");
    if(!bin || !*bin) return true;
    int len = snprintf(base, sizeof(base), "%s/pgs_%s", bin, app->id);
    if(len < 0 || (size_t)len >= sizeof(base)) return false;
    if(lstat(base, &st)) return errno == ENOENT;
    if(!S_ISREG(st.st_mode) || st.st_blocks < 0) return false;
    *kib += ((uint64_t)st.st_blocks + 1) / 2;
    return true;
}

/* Re-resolve on entry and again at commit. If a package was replaced while
 * its confirmation was open, never redirect that approval to a new path. */
static pgs_app_paths_t * resolve(const app_record_t * app)
{
    pgs_app_paths_t * paths = malloc(sizeof(*paths));
    if(!paths) return NULL;
    cJSON * info = pgs_load_manifest(paths, app->share, app->id);
    bool match   = info && !strcmp(paths->config, app->config_path);
    cJSON_Delete(info);
    if(match) return paths;
    free(paths);
    return NULL;
}

static void measure_data(app_record_t * app, pgs_app_paths_t * paths)
{
    app->data_kib         = 0;
    app->can_clear_config = false;
    if(!pgs_data_exists(paths->data)) {
        app->data_unknown = errno != ENOENT;
        return;
    }
    char * roots[]        = {paths->data, NULL};
    app->data_unknown     = !usage(roots, false, &app->data_kib);
    app->can_clear_config = pgs_can_clear_config(paths);
}

void platform_apps_measure(app_record_t * app)
{
    pgs_app_paths_t * paths = resolve(app);
    app->size_kib = app->data_kib = 0;
    app->size_unknown = app->data_unknown = true;
    app->can_clear_config                 = false;
    if(!paths) return;
    app->size_unknown = !package_usage(app, paths, &app->size_kib);
    measure_data(app, paths);
    free(paths);
}

bool platform_apps_clear_config(app_record_t * app)
{
    pgs_app_paths_t * paths = resolve(app);
    if(!paths) return false;
    bool ok = pgs_clear_config(paths);
    measure_data(app, paths);
    free(paths);
    return ok;
}
