#define _GNU_SOURCE
#define _FILE_OFFSET_BITS 64
#include "pgs_mount.h"

#include <fcntl.h>
#include <limits.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/sysmacros.h>
#include <unistd.h>

uint64_t pgs_mount_id(int fd)
{
    struct statx st = {0};
    if(!statx(fd, "", AT_EMPTY_PATH, STATX_MNT_ID, &st) && (st.stx_mask & STATX_MNT_ID) && st.stx_mnt_id)
        return st.stx_mnt_id;
    /* Older statx implementations may omit this field. Never accept a
     * missing mount identifier as evidence that two paths share a mount. */
    char path[64], line[128];
    snprintf(path, sizeof(path), "/proc/self/fdinfo/%d", fd);
    FILE * f = fopen(path, "r");
    if(!f) return 0;
    unsigned long long id = 0;
    while(fgets(line, sizeof(line), f))
        if(sscanf(line, "mnt_id: %llu", &id) == 1) break;
    fclose(f);
    return id;
}

bool pgs_mount_matches(FILE * mounts, uint64_t id, unsigned major_no, unsigned minor_no)
{
    if(!mounts || !id) return false;
    char * line = NULL;
    size_t n    = 0;
    bool match  = false;
    while(getline(&line, &n, mounts) > 0) {
        unsigned long long current;
        unsigned maj, min;
        int offset = 0;
        if(sscanf(line, "%llu %*u %u:%u %n", &current, &maj, &min, &offset) == 3 && current == id) {
            match = maj == major_no && min == minor_no && offset && !strncmp(line + offset, "/ /userdata ", 12) &&
                    strstr(line, " - ext4 ");
            break;
        }
    }
    free(line);
    return match;
}

static bool disk(dev_t dev, char parent[PATH_MAX], bool user)
{
    char path[96];
    snprintf(path, sizeof(path), "/sys/dev/block/%u:%u", major(dev), minor(dev));
    if(!realpath(path, parent)) return false;
    char * slash = strrchr(parent, '/');
    if(!slash || !slash[1]) return false;
    *slash = 0;
    strcat(path, "/uevent");
    FILE * file = fopen(path, "r");
    if(!file) return false;
    bool partition = false, label = !user;
    char line[256];
    while(fgets(line, sizeof(line), file)) {
        if(!strcmp(line, "DEVTYPE=partition\n")) partition = true;
        if(!strcmp(line, "PARTNAME=userdata\n")) label = true;
    }
    fclose(file);
    return partition && label;
}

bool pgs_userdata_mount(int fd)
{
    struct stat root, data;
    if(stat("/", &root) || fstat(fd, &data) || !S_ISDIR(data.st_mode) || root.st_dev == data.st_dev) return false;
    FILE * mounts = fopen("/proc/self/mountinfo", "r");
    if(!mounts) return false;
    bool ok = pgs_mount_matches(mounts, pgs_mount_id(fd), major(data.st_dev), minor(data.st_dev));
    fclose(mounts);
    char *system_disk = malloc(PATH_MAX), *user_disk = malloc(PATH_MAX);
    ok = ok && system_disk && user_disk && disk(root.st_dev, system_disk, false) &&
         disk(data.st_dev, user_disk, true) && !strcmp(system_disk, user_disk);
    free(system_disk);
    free(user_disk);
    return ok;
}
