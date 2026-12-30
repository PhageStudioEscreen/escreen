#include "proxy.h"
#include <string.h>

#define FILE_NAME "proxy.json"

void proxy_changed(GDBusConnection * bus, const char * epoch, guint revision)
{
    g_dbus_connection_emit_signal(bus, NULL, PROXY_PATH, PROXY_IFACE, "Changed", g_variant_new("(su)", epoch, revision),
                                  NULL);
}

static const char * load(const store_t * s, pgs_proxy_snapshot_t * out)
{
    if(s->dir < 0 || store_reload_needed(s)) return "StorageError";
    g_autofree char * text = NULL;
    file_status_t status   = store_read_file(s->dir, FILE_NAME, &text);
    if(status == MISSING) return NULL;
    if(status != VALID) return "StorageError";
    cJSON * root = config_json(text);
    if(!root) return "StorageError";
    const cJSON * host    = cJSON_GetObjectItemCaseSensitive(root, "host");
    const cJSON * enabled = cJSON_GetObjectItemCaseSensitive(root, "enabled");
    uint32_t version, port, type;
    const char * error = "StorageError";
    if(!config_number(cJSON_GetObjectItemCaseSensitive(root, "schema_version"), &version) || version != 1 ||
       cJSON_GetArraySize(root) != 6)
        error = "UnsupportedSchema";
    else if(cJSON_IsBool(enabled) && cJSON_IsString(host) &&
            config_number(cJSON_GetObjectItemCaseSensitive(root, "revision"), &out->revision) && out->revision &&
            config_number(cJSON_GetObjectItemCaseSensitive(root, "type"), &type) &&
            config_number(cJSON_GetObjectItemCaseSensitive(root, "port"), &port) &&
            proxy_decode(&out->config, cJSON_IsTrue(enabled), type, host->valuestring, port))
        error = NULL;
    cJSON_Delete(root);
    return error;
}

static const char * save(store_t * s, pgs_proxy_snapshot_t * base, const char * epoch, GVariant * args)
{
    guint type, revision, port;
    gboolean enabled;
    const char *expected, *host;
    g_variant_get(args, "(&subu&su)", &expected, &revision, &enabled, &type, &host, &port);
    if(strcmp(expected, epoch) || revision != base->revision) return "Conflict";
    if(s->readonly || revision == UINT32_MAX) return "ReadOnly";
    pgs_proxy_config_t c;
    if(!proxy_decode(&c, enabled, type, host, port)) return "InvalidChange";
    const pgs_proxy_config_t * old = &base->config;
    if(!enabled) {
        c         = *old;
        c.enabled = false;
    }
    if(c.enabled == old->enabled && c.type == old->type && c.port == old->port && !strcmp(c.host, old->host))
        return NULL;

    /* host is restricted to DNS labels/IPv4. No credentials, URLs or escapes. */
    g_autofree char * text =
        g_strdup_printf("{\"schema_version\":1,\"revision\":%u,\"enabled\":%s,"
                        "\"type\":%u,\"host\":\"%s\",\"port\":%u}\n",
                        revision + 1, c.enabled ? "true" : "false", (unsigned)c.type, c.host, c.port);
    const char * error = store_replace_file(s, FILE_NAME, text);
    if(error) return error;
    if(load(s, base) || base->revision != revision + 1) return "CommitUncertain";
    return NULL;
}

const char * proxy_handle(store_t * s, const char * epoch, bool write, GDBusMethodInvocation * call)
{
    const char * method = g_dbus_method_invocation_get_method_name(call);
    GVariant * args     = g_dbus_method_invocation_get_parameters(call);
    if(!write && strcmp(method, "GetProxy")) return "AccessDenied";
    if(!strcmp(method, "TestProxy")) {
        guint type, port;
        const char * host;
        g_variant_get(args, "(u&su)", &type, &host, &port);
        pgs_proxy_config_t draft;
        if(!proxy_decode(&draft, true, type, host, port)) return "InvalidChange";
        return proxy_test(call, &draft);
    }
    pgs_proxy_snapshot_t current = {0};
    const char * error           = load(s, &current);
    if(error) return error;
    if(!strcmp(method, "SetProxy")) {
        guint before = current.revision;
        error        = save(s, &current, epoch, args);
        if(current.revision != before || (error && !strcmp(error, "CommitUncertain")))
            proxy_changed(g_dbus_method_invocation_get_connection(call), epoch, current.revision);
        if(error) return error;
    }
    const pgs_proxy_config_t * c = &current.config;
    g_dbus_method_invocation_return_value(call, g_variant_new(PROXY_REPLY, epoch, current.revision, c->enabled,
                                                              (unsigned)c->type, c->host, c->port,
                                                              write && !s->readonly && current.revision != UINT32_MAX));
    return NULL;
}
