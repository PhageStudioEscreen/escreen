#include "backend/mock/usb.h"
#include "core/ipv4.h"
#include "pgs_paths.h"

#include <errno.h>
#include <fcntl.h>
#include <stdlib.h>
#include <string.h>
#include <sys/file.h>
#include <unistd.h>

/* Separate from config.json: resetting ordinary preferences keeps connections.
 * There is deliberately no trial file. A fresh process can only see a profile
 * published by an explicit Keep, never the provisional link or test result. */
#define USB_FILE "usb-sim.json"

typedef enum { EMPTY, VALID, DAMAGED, UNSUPPORTED, UNREADABLE } store_result_t;

static bool valid_profile(const usb_profile_t * p)
{
    int invalid;
    return (p->adb || p->mtp || p->share) && (p->network.mode == USB_RNDIS || p->network.mode == USB_ECM) &&
           !ipv4_validate_static(p->network.value, &invalid);
}

static store_result_t decode(const cJSON * root, usb_profile_t * out, uint32_t * revision)
{
    const cJSON * version = cJSON_GetObjectItemCaseSensitive(root, "schema_version");
    if(!cJSON_IsNumber(version)) return DAMAGED;
    if(version->valuedouble != 1) return UNSUPPORTED;
    const cJSON * rev     = cJSON_GetObjectItemCaseSensitive(root, "revision");
    const cJSON * enabled = cJSON_GetObjectItemCaseSensitive(root, "enabled");
    const cJSON * adb     = cJSON_GetObjectItemCaseSensitive(root, "adb");
    const cJSON * mtp     = cJSON_GetObjectItemCaseSensitive(root, "mtp");
    const cJSON * net     = cJSON_GetObjectItemCaseSensitive(root, "network");
    if(!cJSON_IsObject(root) || cJSON_GetArraySize(root) != 6 || !cJSON_IsNumber(rev) || rev->valuedouble < 1 ||
       rev->valuedouble > UINT32_MAX || rev->valuedouble != (uint32_t)rev->valuedouble || !cJSON_IsBool(enabled) ||
       !cJSON_IsBool(adb) || !cJSON_IsBool(mtp) || !cJSON_IsObject(net) || cJSON_GetArraySize(net) != 6)
        return DAMAGED;

    const cJSON * share = cJSON_GetObjectItemCaseSensitive(net, "enabled");
    const cJSON * mode  = cJSON_GetObjectItemCaseSensitive(net, "mode");
    if(!cJSON_IsBool(share) || !cJSON_IsString(mode)) return DAMAGED;
    usb_profile_t p = {.enabled = cJSON_IsTrue(enabled),
                       .adb     = cJSON_IsTrue(adb),
                       .mtp     = cJSON_IsTrue(mtp),
                       .share   = cJSON_IsTrue(share)};
    if(!strcmp(mode->valuestring, "ecm"))
        p.network.mode = USB_ECM;
    else if(strcmp(mode->valuestring, "rndis"))
        return DAMAGED;
    static const char * const keys[IP_FIELDS] = {"address", "gateway", "mask", "dns"};
    for(int i = 0; i < IP_FIELDS; i++) {
        const cJSON * value = cJSON_GetObjectItemCaseSensitive(net, keys[i]);
        if(!cJSON_IsString(value) || ipv4_set_field(p.network.value, i, value->valuestring)) return DAMAGED;
    }
    if(!valid_profile(&p)) return DAMAGED;
    *out      = p;
    *revision = (uint32_t)rev->valuedouble;
    return VALID;
}

static store_result_t read_store(usb_profile_t * profile, uint32_t * revision)
{
    char path[PGS_PATH_MAX];
    if(!pgs_data_file(path, USB_FILE)) return UNREADABLE;
    errno       = 0;
    char * text = pgs_read_data(USB_FILE);
    if(!text) return errno == ENOENT ? EMPTY : UNREADABLE;
    cJSON * root = strstr(text, "\\u0000") ? NULL : cJSON_ParseWithOpts(text, NULL, true);
    free(text);
    store_result_t result = decode(root, profile, revision);
    cJSON_Delete(root);
    return result;
}

const char * mock_usb_load(usb_profile_t * profile, uint32_t * revision)
{
    switch(read_store(profile, revision)) {
        case DAMAGED: return "USB 配置损坏，暂用默认值";
        case UNSUPPORTED: return "USB 配置版本不支持";
        case UNREADABLE: return "无法读取 USB 配置";
        default: return NULL;
    }
}

static const char * publish(const usb_profile_t * p, uint32_t * revision)
{
    usb_profile_t current;
    uint32_t latest      = 0;
    store_result_t state = read_store(&current, &latest);
    if(state == UNSUPPORTED) return "配置版本不支持，未覆盖";
    if(state == UNREADABLE) return "无法读取原配置，未保存";
    if(latest != *revision) return "配置已变化，请重启模拟器";
    if(latest == UINT32_MAX) return "配置版本已达上限，未保存";

    /* All four strings have passed the IPv4 parser. No free text is serialized. */
    char text[384];
    int size = snprintf(text, sizeof(text),
                        "{\"schema_version\":1,\"revision\":%u,\"enabled\":%s,\"adb\":%s,\"mtp\":%s,"
                        "\"network\":{\"enabled\":%s,\"mode\":\"%s\",\"address\":\"%s\",\"gateway\":\"%s\","
                        "\"mask\":\"%s\",\"dns\":\"%s\"}}\n",
                        latest + 1, p->enabled ? "true" : "false", p->adb ? "true" : "false", p->mtp ? "true" : "false",
                        p->share ? "true" : "false", p->network.mode == USB_ECM ? "ecm" : "rndis",
                        p->network.value[IP_ADDRESS], p->network.value[IP_ROUTER], p->network.value[IP_MASK],
                        p->network.value[IP_DNS]);
    if(size <= 0 || (size_t)size >= sizeof(text) || !pgs_write_data(USB_FILE, text, (size_t)size))
        return "保存失败，已恢复原配置";
    *revision = latest + 1;
    return NULL;
}

const char * mock_usb_save(const usb_profile_t * candidate, uint32_t * revision)
{
    if(!valid_profile(candidate)) return "USB 配置无效，未保存";
    /* Two simulator instances may point at the same private data directory.
     * Lock the directory rather than the profile inode replaced by rename. */
    int dir = open(pgs_paths()->data, O_RDONLY | O_CLOEXEC | O_DIRECTORY | O_NOFOLLOW);
    if(dir < 0) return "无法打开存储目录，未保存";
    const char * error = flock(dir, LOCK_EX | LOCK_NB) ? "存储忙，请稍后重试" : publish(candidate, revision);
    close(dir);
    return error;
}
