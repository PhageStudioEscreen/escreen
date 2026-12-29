#include "tones.h"
#include "pgs_paths.h"
#include <dbus/dbus.h>
#include <dirent.h>
#include <fcntl.h>
#include <math.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

static tone_t tones[TONE_LIMIT];
static int count;

static int directory(bool custom)
{
    char path[PGS_PATH_MAX];
    const pgs_app_paths_t * paths = pgs_paths();
    if(!pgs_path_join(path, custom ? paths->data : paths->dir, custom ? "ringtones" : "resources/ringtones")) return -1;
    return open(path, O_DIRECTORY | O_NOFOLLOW | O_CLOEXEC | O_RDONLY);
}

static unsigned le16(const uint8_t * p)
{
    return p[0] | (unsigned)p[1] << 8;
}

static uint32_t le32(const uint8_t * p)
{
    return le16(p) | (uint32_t)le16(p + 2) << 16;
}

/* Skip optional RIFF chunks and their alignment bytes. Read only bounded PCM. */
static bool parse(FILE * fp, tone_t * tone, long length)
{
    uint8_t b[16];
    if(length < 44 || length > 3 * 1024 * 1024 || fread(b, 1, 12, fp) != 12 || memcmp(b, "RIFF", 4) ||
       memcmp(b + 8, "WAVE", 4) || le32(b + 4) != (uint32_t)length - 8)
        return false;

    for(int i = 0; i < 64 && fread(b, 1, 8, fp) == 8; i++) {
        long pos      = ftell(fp);
        uint32_t size = le32(b + 4);
        if(pos < 0 || pos > length || size > (uint32_t)(length - pos)) return false;
        if(!memcmp(b, "fmt ", 4)) {
            if(size < 16 || fread(b, 1, 16, fp) != 16 || le16(b) != 1 || le16(b + 14) != 16) return false;
            tone->channels = le16(b + 2);
            tone->rate     = le32(b + 4);
            if((tone->channels != 1 && tone->channels != 2) || le16(b + 12) != 2 * tone->channels ||
               tone->rate < 8000 || tone->rate > 48000)
                return false;
        } else if(!memcmp(b, "data", 4)) {
            if(!tone->channels || size % (tone->channels * 2)) return false;
            tone->frames = size / (tone->channels * 2);
            if(tone->frames < TONE_BARS || tone->frames > tone->rate * 12) return false;
            tone->duration_ms = (tone->frames * 1000 + tone->rate - 1) / tone->rate;
            return true;
        }
        if(fseek(fp, pos + size + (size & 1), SEEK_SET)) return false;
    }
    return false;
}

static FILE * open_wave(int dir, tone_t * tone)
{
    if(strchr(tone->file, '/')) return NULL;
    int fd = openat(dir, tone->file, O_RDONLY | O_NOFOLLOW | O_NONBLOCK | O_CLOEXEC);
    if(fd < 0) return NULL;
    struct stat st;
    FILE * fp = fdopen(fd, "rb");
    if(!fp) {
        close(fd);
        return NULL;
    }
    if(fstat(fd, &st) || !S_ISREG(st.st_mode) || !parse(fp, tone, st.st_size)) {
        fclose(fp);
        return NULL;
    }
    return fp;
}

FILE * tone_open(const tone_t * tone)
{
    int dir = directory(tone->custom);
    if(dir < 0) return NULL;
    tone_t actual = {0};
    strcpy(actual.file, tone->file);
    FILE * fp = open_wave(dir, &actual);
    close(dir);
    if(fp && (actual.rate != tone->rate || actual.channels != tone->channels || actual.frames != tone->frames)) {
        fclose(fp);
        return NULL;
    }
    return fp;
}

static bool waveform(FILE * fp, tone_t * tone)
{
    enum { BLOCK_SAMPLES = 96 };
    int16_t block[BLOCK_SAMPLES];
    int peak[TONE_BARS] = {0};
    int max             = 0;
    unsigned read       = 0;
    for(int i = 0; i < TONE_BARS; i++) {
        unsigned end = tone->frames * (i + 1) / TONE_BARS * tone->channels;
        while(read < end) {
            unsigned n = end - read;
            if(n > BLOCK_SAMPLES) n = BLOCK_SAMPLES;
            if(fread(block, sizeof(*block), n, fp) != n) return false;
            for(unsigned j = 0; j < n; j++) {
                int sample = abs(block[j]);
                if(sample > peak[i]) peak[i] = sample;
            }
            read += n;
        }
        if(peak[i] > max) max = peak[i];
    }
    if(!max) return false;
    for(int i = 0; i < TONE_BARS; i++) tone->bars[i] = (uint8_t)(28 * sqrtf((float)peak[i] / max));
    return true;
}

static int compare(const void * a, const void * b)
{
    return strcmp(((const tone_t *)a)->file, ((const tone_t *)b)->file);
}

static void scan(bool custom)
{
    int fd = directory(custom);
    if(fd < 0) return;
    DIR * dir = fdopendir(fd);
    if(!dir) {
        close(fd);
        return;
    }
    struct dirent * entry;
    while((entry = readdir(dir))) {
        const char * file = entry->d_name;
        size_t len        = strlen(file);
        if(len <= 4 || len >= sizeof(tones[0].file) || file[0] == '.' || strcasecmp(file + len - 4, ".wav") ||
           strpbrk(file, "\n\r\t") || !dbus_validate_utf8(file, NULL))
            continue;
        int i = 0;
        while(i < count && strcmp(tones[i].file, file)) i++;
        if(i == TONE_LIMIT) continue;
        tone_t tone = {.custom = custom};
        strcpy(tone.file, file);
        FILE * fp = open_wave(fd, &tone);
        if(!fp) continue;
        bool valid = waveform(fp, &tone);
        fclose(fp);
        if(!valid) continue;
        /* Optional NN- ordering prefix is not part of the displayed name. */
        int skip = len > 7 && strspn(file, "0123456789") == 2 && file[2] == '-' ? 3 : 0;
        memcpy(tone.title, file + skip, len - 4 - skip);
        tones[i] = tone;
        if(i == count) count++;
    }
    closedir(dir);
}

void tones_scan(void)
{
    count = 0;
    scan(false);
    scan(true); /* Valid user files override a bundled file of the same name. */
    qsort(tones, count, sizeof(*tones), compare);
}

int tones_count(void)
{
    return count;
}

const tone_t * tone_at(int index)
{
    return index >= 0 && index < count ? &tones[index] : NULL;
}

int tone_index(const char * file)
{
    for(int i = 0; i < count; i++)
        if(!strcmp(tones[i].file, file)) return i;
    return 0;
}
