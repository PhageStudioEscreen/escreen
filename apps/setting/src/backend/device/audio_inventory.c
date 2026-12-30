#include "backend/audio_inventory.h"

#include <dirent.h>
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>

static int compare_pcm(const void * left, const void * right)
{
    const audio_pcm_t *a = left, *b = right;
    int order = strcmp(a->card, b->card);
    if(order) return order;
    if(a->device != b->device) return a->device - b->device;
    return a->capture - b->capture;
}

/* Only inspect class metadata and node types. Opening even an idle capture
 * stream here would conflict with applications and violate user privacy. */
void audio_read_inventory(audio_inventory_t * out, const char * root)
{
    *out = (audio_inventory_t){.status = AUDIO_UNREADABLE};
    char path[512];
    if(strlen(root) > sizeof(path) - 96) return;
    snprintf(path, sizeof(path), "%s/sys/class/sound", root);
    DIR * dir = opendir(path);
    if(!dir) return;
    out->status = AUDIO_READY;
    for(;;) {
        errno                 = 0;
        struct dirent * entry = readdir(dir);
        if(!entry) {
            if(errno) out->partial = true;
            break;
        }
        unsigned index, device;
        char kind, extra;
        if(sscanf(entry->d_name, "pcmC%3uD%3u%c%c", &index, &device, &kind, &extra) != 3 ||
           (kind != 'p' && kind != 'c') || index > 255 || device > 255)
            continue;
        snprintf(path, sizeof(path), "%s/dev/snd/pcmC%uD%u%c", root, index, device, kind);
        struct stat st;
        if(stat(path, &st) || !S_ISCHR(st.st_mode)) {
            out->partial = true;
            continue;
        }
        snprintf(path, sizeof(path), "%s/sys/class/sound/card%u/id", root, index);
        FILE * f        = fopen(path, "r");
        audio_pcm_t pcm = {.index = index, .device = device, .capture = kind == 'c'};
        bool valid      = f && fgets(pcm.card, sizeof(pcm.card), f) && strchr(pcm.card, '\n');
        if(f) fclose(f);
        pcm.card[strcspn(pcm.card, "\n")] = 0;
        if(!valid || !pcm.card[0] ||
           strspn(pcm.card, "abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789_-") != strlen(pcm.card) ||
           out->count == AUDIO_PCM_LIMIT) {
            out->partial = true;
            continue;
        }
        if(!strcmp(pcm.card, "Loopback")) continue;
        pcm.node_time = (uint64_t)st.st_ctim.tv_sec * 1000000000u + st.st_ctim.tv_nsec;
        snprintf(path, sizeof(path), "%s/sys/class/sound/pcmC%uD%u%c", root, index, device, kind);
        if(!stat(path, &st)) pcm.instance = st.st_ino;
        out->items[out->count++] = pcm;
    }
    closedir(dir);
    qsort(out->items, out->count, sizeof(out->items[0]), compare_pcm);
    if(!out->count && out->partial) out->status = AUDIO_UNREADABLE;
}
