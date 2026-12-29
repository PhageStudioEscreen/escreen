#include "backend/device/wlan_station.h"
#include "core/ipv4.h"

#include <openssl/evp.h>
#include <stdarg.h>
#include <stdio.h>
#include <string.h>

enum { REPLY_SIZE = 4096 };
static const char changed[]   = "无线状态已变化，请重新选择";
static const char failed[]    = "无线操作失败，请刷新后重试";
static const char uncertain[] = "操作结果待确认，请刷新核对";
static const char cancelled[] = "操作已取消";

static bool command(wlan_station_t * s, const char * format, ...) G_GNUC_PRINTF(2, 3);
static bool command(wlan_station_t * s, const char * format, ...)
{
    char cmd[256];
    g_autofree char * reply = g_malloc(REPLY_SIZE);
    va_list args;
    va_start(args, format);
    int n = vsnprintf(cmd, sizeof(cmd), format, args);
    va_end(args);
    bool ok = n > 0 && (size_t)n < sizeof(cmd) && s->request(s->context, cmd, reply) > 0 && !strcmp(reply, "OK\n");
    OPENSSL_cleanse(cmd, sizeof(cmd));
    return ok;
}

static int decimal(const char * value)
{
    if(!value || !g_ascii_isdigit(*value)) return -1;
    char * end;
    gint64 id = g_ascii_strtoll(value, &end, 10);
    return (*end && strcmp(end, "\n")) || id > G_MAXINT ? -1 : (int)id;
}

bool wlan_can_join(const wlan_ap_t * ap)
{
    return ap->length && (ap->security == AP_OPEN || ap->security == AP_WPA2 || ap->security == AP_MIXED);
}

const wlan_profile_t * wlan_profile_find(const wlan_profiles_t * profiles, const wlan_ap_t * ap)
{
    for(int i = 0; i < profiles->count; i++)
        if(wlan_same(&profiles->entries[i].ap, ap)) return &profiles->entries[i];
    return NULL;
}

/* id_str binds non-secret options to the daemon's own network block. Don't
 * claim ownership of unrelated profiles or read back any PSK. */
static bool parse_tag(wlan_profile_t * profile, const char * ssid, char * reply)
{
    g_strchomp(reply);
    size_t len = strlen(reply);
    if(len < 2 || *reply != '"' || reply[len - 1] != '"') return false;
    reply[len - 1]  = 0;
    g_auto(GStrv) v = g_strsplit(reply + 1, ":", -1);
    unsigned fields = g_strv_length(v);
    if((fields != 3 && fields != 7) || strcmp(v[0], "pgs1") || (strcmp(v[2], "0") && strcmp(v[2], "1"))) return false;
    const char * security = !strcmp(v[1], "open")    ? "[ESS]"
                            : !strcmp(v[1], "psk")   ? "WPA2-PSK"
                            : !strcmp(v[1], "mixed") ? "WPA2-PSK+SAE"
                                                     : NULL;
    if(!security || !wlan_parse_ap(&profile->ap, ssid, security, 0, 0)) return false;
    profile->automatic = *v[2] == '1';
    profile->ip.manual = fields == 7;
    if(profile->ip.manual) {
        for(int i = 0; i < IP_FIELDS; i++)
            if(ipv4_set_field(profile->ip.value, i, v[i + 3])) return false;
        int invalid;
        if(ipv4_validate_static(profile->ip.value, &invalid)) return false;
    }
    return true;
}

bool wlan_profiles_read(wlan_station_t * s, wlan_profiles_t * profiles)
{
    *profiles               = (wlan_profiles_t){.current = -1};
    g_autofree char * reply = g_malloc(REPLY_SIZE);
    if(s->request(s->context, "LIST_NETWORKS", reply) <= 0 ||
       !g_str_has_prefix(reply, "network id / ssid / bssid / flags"))
        return false;
    g_auto(GStrv) rows = g_strsplit(reply, "\n", -1);
    for(int i = 1; rows[i] && rows[i][0]; i++) {
        if(profiles->count == WIFI_CAPACITY) return false;
        g_auto(GStrv) cols = g_strsplit(rows[i], "\t", -1);
        if(g_strv_length(cols) != 4) return false;
        wlan_profile_t * p = &profiles->entries[profiles->count];
        p->id              = decimal(cols[0]);
        if(p->id < 0) return false;
        char cmd[64];
        snprintf(cmd, sizeof(cmd), "GET_NETWORK %d id_str", p->id);
        if(s->request(s->context, cmd, reply) <= 0 || !parse_tag(p, cols[1], reply) ||
           wlan_profile_find(profiles, &p->ap))
            return false;
        snprintf(cmd, sizeof(cmd), "GET_NETWORK %d key_mgmt", p->id);
        if(s->request(s->context, cmd, reply) <= 0 ||
           strcmp(g_strchomp(reply), p->ap.security == AP_OPEN ? "NONE" : "WPA-PSK"))
            return false;
        if(strstr(cols[3], "[CURRENT]")) profiles->current = p->id;
        profiles->count++;
    }
    return true;
}

static bool tag(wlan_station_t * s, const wlan_profile_t * p)
{
    const char * security = p->ap.security == AP_OPEN ? "open" : p->ap.security == AP_MIXED ? "mixed" : "psk";
    if(!p->ip.manual) return command(s, "SET_NETWORK %d id_str \"pgs1:%s:%d\"", p->id, security, p->automatic);
    return command(s, "SET_NETWORK %d id_str \"pgs1:%s:%d:%s:%s:%s:%s\"", p->id, security, p->automatic,
                   p->ip.value[IP_ADDRESS], p->ip.value[IP_ROUTER], p->ip.value[IP_MASK], p->ip.value[IP_DNS]);
}

static void hex(char * dst, const uint8_t * data, size_t count)
{
    static const char digits[] = "0123456789abcdef";
    for(size_t i = 0; i < count; i++) {
        *dst++ = digits[data[i] >> 4];
        *dst++ = digits[data[i] & 15];
    }
    *dst = 0;
}

static bool prepare(wlan_station_t * s, wlan_profile_t * p, char * password)
{
    char ssid[65];
    hex(ssid, p->ap.raw, p->ap.length);
    if(!command(s, "SET_NETWORK %d ssid %s", p->id, ssid) || !tag(s, p)) return false;
    if(p->ap.security == AP_OPEN) return command(s, "SET_NETWORK %d key_mgmt NONE", p->id);
    /* Submit only a derived PSK over the private control socket. Neither the
     * passphrase nor key material is ever a child argument or log message. */
    uint8_t key[32] = {0};
    char encoded[65];
    bool ok = PKCS5_PBKDF2_HMAC_SHA1(password, strlen(password), p->ap.raw, p->ap.length, 4096, sizeof(key), key) == 1;
    OPENSSL_cleanse(password, 64);
    hex(encoded, key, sizeof(key));
    OPENSSL_cleanse(key, sizeof(key));
    ok = ok && command(s, "SET_NETWORK %d key_mgmt WPA-PSK", p->id) && command(s, "SET_NETWORK %d proto RSN", p->id) &&
         command(s, "SET_NETWORK %d psk %s", p->id, encoded);
    OPENSSL_cleanse(encoded, sizeof(encoded));
    return ok;
}

static bool automatic(wlan_station_t * s, const wlan_profile_t * p)
{
    return command(s, "SET_NETWORK %d disabled %d", p->id, !p->automatic);
}

/* SELECT_NETWORK disables all other profiles. Restore their original
 * policy before any SAVE_CONFIG, and also on cancellation. */
static bool restore_flags(wlan_station_t * s, const wlan_profiles_t * all, int except)
{
    bool ok = true;
    for(int i = 0; i < all->count; i++) {
        const wlan_profile_t * p = &all->entries[i];
        if(p->id != except && !automatic(s, p)) ok = false;
    }
    return ok;
}

static bool matches(char ** lines, const wlan_profile_t * p)
{
    int id           = -1;
    const char *ssid = NULL, *state = NULL;
    for(int i = 0; lines[i]; i++) {
        if(g_str_has_prefix(lines[i], "id=")) id = decimal(lines[i] + 3);
        if(g_str_has_prefix(lines[i], "ssid=")) ssid = lines[i] + 5;
        if(g_str_has_prefix(lines[i], "wpa_state=")) state = lines[i] + 10;
    }
    wlan_ap_t current;
    return id == p->id && state && !strcmp(state, "COMPLETED") && wlan_parse_ap(&current, ssid, NULL, 0, 0) &&
           current.length == p->ap.length && !memcmp(current.raw, p->ap.raw, current.length);
}

static bool still_associated(wlan_station_t * s, const wlan_profile_t * p)
{
    g_autofree char * reply = g_malloc(REPLY_SIZE);
    if(s->request(s->context, "STATUS", reply) <= 0) return false;
    g_auto(GStrv) lines = g_strsplit(reply, "\n", -1);
    return matches(lines, p);
}

static const char * associate(wlan_station_t * s, const wlan_profile_t * p)
{
    g_atomic_int_set(s->step, STEP_ASSOCIATE);
    if(!command(s, "SELECT_NETWORK %d", p->id)) return failed;
    gint64 deadline         = g_get_monotonic_time() + 15 * G_USEC_PER_SEC;
    g_autofree char * reply = g_malloc(REPLY_SIZE);
    while(g_get_monotonic_time() < deadline) {
        if(g_atomic_int_get(s->cancel)) return cancelled;
        if(s->request(s->context, "STATUS", reply) <= 0) return uncertain;
        g_auto(GStrv) lines = g_strsplit(reply, "\n", -1);
        const char * state  = NULL;
        for(int i = 0; lines[i]; i++)
            if(g_str_has_prefix(lines[i], "wpa_state=")) state = lines[i] + 10;
        if(!state) return uncertain;
        if(!strcmp(state, "COMPLETED") && matches(lines, p)) return NULL;
        if(!strcmp(state, "4WAY_HANDSHAKE") || !strcmp(state, "GROUP_HANDSHAKE") || !strcmp(state, "AUTHENTICATING"))
            g_atomic_int_set(s->step, STEP_AUTH);
        if(s->request(s->context, "LIST_NETWORKS", reply) <= 0) return uncertain;
        g_auto(GStrv) rows = g_strsplit(reply, "\n", -1);
        for(int i = 1; rows[i]; i++) {
            g_auto(GStrv) cols = g_strsplit(rows[i], "\t", -1);
            if(g_strv_length(cols) == 4 && decimal(cols[0]) == p->id && strstr(cols[3], "[TEMP-DISABLED]")) {
                s->retry_password = p->ap.security != AP_OPEN;
                return "认证失败，请检查网络和密码";
            }
        }
        g_usleep(180000);
    }
    return "连接超时，请检查信号或密码";
}

static const char * join(wlan_station_t * s, const wlan_profiles_t * all, wlan_command_t * c,
                         const wlan_profile_t * old)
{
    if(!wlan_can_join(&c->target)) return "暂不支持此安全类型";
    if(!old && c->target.security == AP_OPEN && c->password[0]) return changed;
    bool fresh       = !old || c->password[0];
    wlan_profile_t p = old ? *old : (wlan_profile_t){.ap = c->target, .automatic = true};
    if(fresh) {
        if(all->count >= WIFI_CAPACITY) return "已保存网络过多，请先忽略不用的网络";
        if(p.ap.security != AP_OPEN && (strlen(c->password) < 8 || strlen(c->password) > 63)) return "密码长度无效";
        g_autofree char * reply = g_malloc(REPLY_SIZE);
        if(s->request(s->context, "ADD_NETWORK", reply) <= 0 || (p.id = decimal(reply)) < 0) return uncertain;
        if(!prepare(s, &p, c->password)) {
            command(s, "REMOVE_NETWORK %d", p.id);
            return failed;
        }
    }
    const char * error   = associate(s, &p);
    bool changed_address = !error && !g_atomic_int_get(s->cancel);
    if(changed_address) {
        g_atomic_int_set(s->step, STEP_IP);
        error = s->configure(s->context, &p.ip);
        if(!error && !still_associated(s, &p)) {
            s->clear(s->context);
            error = changed;
        }
    } else if(!error)
        error = cancelled;
    if(error) {
        bool ok = command(s, "DISCONNECT");
        if(fresh && !command(s, "REMOVE_NETWORK %d", p.id)) ok = false;
        if(all->current >= 0) {
            const wlan_profile_t * prev = NULL;
            for(int i = 0; i < all->count; i++)
                if(all->entries[i].id == all->current) prev = &all->entries[i];
            if(!prev)
                ok = false;
            else {
                /* Restore the previous association even after the user cancelled
                 * the new request. Its DHCP client may still be running. */
                gint restoring          = 0;
                wlan_station_t recovery = *s;
                recovery.cancel         = &restoring;
                if(associate(&recovery, prev))
                    ok = false;
                else if(changed_address) {
                    g_atomic_int_set(s->cancel, 0);
                    if(s->configure(s->context, &prev->ip)) ok = false;
                }
            }
        }
        if(!restore_flags(s, all, -1)) ok = false;
        return ok ? error : "连接失败，原网络状态请重新核对";
    }
    bool ok = restore_flags(s, all, old ? old->id : -1) && automatic(s, &p);
    if(old && fresh && ok) ok = command(s, "REMOVE_NETWORK %d", old->id);
    if(!ok || (fresh && !command(s, "SAVE_CONFIG"))) return "已连接，但网络未保存";
    g_atomic_int_set(s->step, STEP_CHECK);
    s->ping = s->test(s->context);
    return NULL;
}

const char * wlan_execute(wlan_station_t * s, const wlan_profiles_t * profiles, wlan_command_t * c)
{
    const wlan_profile_t * old = wlan_profile_find(profiles, &c->target);
    if((old ? old->id : -1) != c->profile) return changed;
    bool active = old && old->id == profiles->current;
    if(g_atomic_int_get(s->cancel)) return cancelled;
    if(c->op == WIFI_JOINING) return join(s, profiles, c, old);
    if(!old) return changed;
    if(c->op == WIFI_LEAVING || c->op == WIFI_FORGETTING) {
        if(c->op == WIFI_LEAVING && !active) return changed;
        if(active && (!command(s, "DISCONNECT") || !s->clear(s->context))) return uncertain;
        if(c->op == WIFI_LEAVING) return NULL;
        if(!command(s, "REMOVE_NETWORK %d", old->id)) return uncertain;
        return command(s, "SAVE_CONFIG") ? NULL : "忽略未保存，重启后可能恢复";
    }
    if(c->op == WIFI_TEST && active) {
        s->ping = s->test(s->context);
        return NULL;
    }
    wlan_profile_t next = *old;
    if(c->op == WIFI_SET_AUTO) {
        next.automatic = c->value;
        if(!automatic(s, &next)) return failed;
    } else if(c->op == WIFI_SET_IP && active) {
        int field;
        if(c->ip.manual && ipv4_validate_static(c->ip.value, &field)) return "静态 IP 配置无效";
        next.ip            = c->ip;
        const char * error = s->configure(s->context, &next.ip);
        if(error) {
            if(s->configure(s->context, &old->ip)) return "地址恢复失败，请重新检查";
            return error;
        }
    } else
        return changed;
    if((c->op != WIFI_SET_IP || still_associated(s, old)) && tag(s, &next) && command(s, "SAVE_CONFIG")) {
        if(c->op == WIFI_SET_IP) s->ping = s->test(s->context);
        return NULL;
    }
    bool restored = tag(s, old) && automatic(s, old);
    if(c->op == WIFI_SET_IP && s->configure(s->context, &old->ip)) restored = false;
    return restored ? "配置未保存，请重新检查" : "恢复失败，请核对网络状态";
}
