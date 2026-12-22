/* buddy_proto.c — see buddy_proto.h */
#include "buddy_proto.h"

#include <stdio.h>
#include <string.h>

#include "cJSON.h"

static void copy_str(char *dst, size_t cap, const char *src)
{
    snprintf(dst, cap, "%s", src ? src : "");
}

/* Copy a string field if present; leave the destination alone otherwise. */
static void set_str_if(char *dst, size_t cap, const cJSON *item)
{
    if (cJSON_IsString(item) && item->valuestring) {
        copy_str(dst, cap, item->valuestring);
    }
}

static int get_int(const cJSON *root, const char *key, int def)
{
    const cJSON *item = cJSON_GetObjectItemCaseSensitive(root, key);
    return cJSON_IsNumber(item) ? (int)item->valuedouble : def;
}

/* Serialize `root` as one compact line into `out`, with a trailing '\n'.
 * Consumes `root`. Returns bytes written, or 0 if it did not fit. */
static size_t emit(cJSON *root, char *out, size_t cap)
{
    size_t n = 0;
    char *txt = cJSON_PrintUnformatted(root);
    cJSON_Delete(root);
    if (txt) {
        size_t len = strlen(txt);
        if (len + 2 <= cap) {
            memcpy(out, txt, len);
            out[len] = '\n';
            out[len + 1] = '\0';
            n = len + 1;
        }
        cJSON_free(txt);
    }
    return n;
}

static size_t ack_ok(const char *cmd, char *out, size_t cap)
{
    cJSON *r = cJSON_CreateObject();
    cJSON_AddStringToObject(r, "ack", cmd);
    cJSON_AddBoolToObject(r, "ok", true);
    return emit(r, out, cap);
}

static size_t ack_error(const char *cmd, const char *err, char *out, size_t cap)
{
    cJSON *r = cJSON_CreateObject();
    cJSON_AddStringToObject(r, "ack", cmd);
    cJSON_AddBoolToObject(r, "ok", false);
    cJSON_AddStringToObject(r, "error", err);
    return emit(r, out, cap);
}

static size_t ack_status(const bp_t *s, uint32_t uptime_s, uint32_t free_heap,
                         char *out, size_t cap)
{
    cJSON *r = cJSON_CreateObject();
    cJSON_AddStringToObject(r, "ack", "status");
    cJSON_AddBoolToObject(r, "ok", true);
    cJSON *d = cJSON_AddObjectToObject(r, "data");
    cJSON_AddStringToObject(d, "name", s->name);
    cJSON_AddBoolToObject(d, "sec", false); /* pairing/encryption not enabled yet */
    cJSON *sys = cJSON_AddObjectToObject(d, "sys");
    cJSON_AddNumberToObject(sys, "up", (double)uptime_s);
    cJSON_AddNumberToObject(sys, "heap", (double)free_heap);
    return emit(r, out, cap);
}

static void apply_heartbeat(bp_t *s, const cJSON *root)
{
    s->has_heartbeat = true;
    s->heartbeat_count++;
    s->total = get_int(root, "total", 0);
    s->running = get_int(root, "running", 0);
    s->waiting = get_int(root, "waiting", 0);
    s->tokens_today = (long)get_int(root, "tokens_today", 0);
    set_str_if(s->msg, sizeof s->msg, cJSON_GetObjectItemCaseSensitive(root, "msg"));

    s->n_entries = 0;
    const cJSON *entries = cJSON_GetObjectItemCaseSensitive(root, "entries");
    if (cJSON_IsArray(entries)) {
        const cJSON *e = NULL;
        cJSON_ArrayForEach(e, entries) {
            if (s->n_entries >= BP_MAX_ENTRIES) break;
            if (cJSON_IsString(e) && e->valuestring) {
                copy_str(s->entries[s->n_entries], BP_TEXT, e->valuestring);
                s->n_entries++;
            }
        }
    }

    /* The prompt is present only while a decision is needed. Its absence clears it. */
    const cJSON *prompt = cJSON_GetObjectItemCaseSensitive(root, "prompt");
    if (cJSON_IsObject(prompt)) {
        s->has_prompt = true;
        set_str_if(s->prompt_id, sizeof s->prompt_id,
                   cJSON_GetObjectItemCaseSensitive(prompt, "id"));
        set_str_if(s->prompt_tool, sizeof s->prompt_tool,
                   cJSON_GetObjectItemCaseSensitive(prompt, "tool"));
        set_str_if(s->prompt_hint, sizeof s->prompt_hint,
                   cJSON_GetObjectItemCaseSensitive(prompt, "hint"));
    } else {
        s->has_prompt = false;
        s->prompt_id[0] = '\0';
        s->prompt_tool[0] = '\0';
        s->prompt_hint[0] = '\0';
    }
}

/* Handle one complete line. Returns reply bytes written to `out`. */
static size_t handle_line(bp_t *s, const char *line,
                          uint32_t uptime_s, uint32_t free_heap,
                          char *out, size_t cap)
{
    size_t n = 0;
    cJSON *root = cJSON_Parse(line);
    if (!root) {
        return 0;
    }

    const cJSON *cmd = cJSON_GetObjectItemCaseSensitive(root, "cmd");
    const cJSON *time = cJSON_GetObjectItemCaseSensitive(root, "time");

    if (cJSON_IsString(cmd) && cmd->valuestring) {
        const char *c = cmd->valuestring;
        if (strcmp(c, "status") == 0) {
            n = ack_status(s, uptime_s, free_heap, out, cap);
        } else if (strcmp(c, "name") == 0) {
            set_str_if(s->name, sizeof s->name,
                       cJSON_GetObjectItemCaseSensitive(root, "name"));
            n = ack_ok(c, out, cap);
        } else if (strcmp(c, "owner") == 0) {
            set_str_if(s->owner, sizeof s->owner,
                       cJSON_GetObjectItemCaseSensitive(root, "name"));
            n = ack_ok(c, out, cap);
        } else if (strcmp(c, "unpair") == 0) {
            /* No bonds are stored yet, so there is nothing to erase. */
            n = ack_ok(c, out, cap);
        } else if (strncmp(c, "char_", 5) == 0) {
            /* Folder push is not accepted. The protocol says to stay silent
             * so the desktop times out and reports it. */
        } else {
            n = ack_error(c, "unsupported", out, cap);
        }
    } else if (cJSON_IsArray(time) && cJSON_GetArraySize(time) >= 2) {
        const cJSON *epoch = cJSON_GetArrayItem(time, 0);
        const cJSON *offset = cJSON_GetArrayItem(time, 1);
        if (cJSON_IsNumber(epoch) && cJSON_IsNumber(offset)) {
            s->has_time = true;
            s->epoch = (long)epoch->valuedouble;
            s->tz_offset = (int)offset->valuedouble;
        }
    } else if (cJSON_HasObjectItem(root, "total")) {
        apply_heartbeat(s, root);
    }
    /* Anything else (for example {"evt":"turn"}) is ignored. */

    cJSON_Delete(root);
    return n;
}

void bp_init(bp_t *s, const char *device_name)
{
    memset(s, 0, sizeof *s);
    copy_str(s->name, sizeof s->name, device_name);
}

size_t bp_rx(bp_t *s, const uint8_t *data, size_t len,
             uint32_t uptime_s, uint32_t free_heap,
             char *out, size_t out_cap)
{
    size_t used = 0;
    for (size_t i = 0; i < len; i++) {
        char ch = (char)data[i];
        if (ch != '\n') {
            if (s->line_len < BP_MAX_LINE - 1) {
                s->line[s->line_len++] = ch;
            } else {
                s->line_overflow = true;
            }
            continue;
        }
        if (!s->line_overflow && s->line_len > 0) {
            s->line[s->line_len] = '\0';
            used += handle_line(s, s->line, uptime_s, free_heap,
                                out + used, out_cap - used);
        }
        s->line_len = 0;
        s->line_overflow = false;
    }
    return used;
}

size_t bp_permission_reply(const char *id, bool approve, char *out, size_t out_cap)
{
    int n = snprintf(out, out_cap,
                     "{\"cmd\":\"permission\",\"id\":\"%s\",\"decision\":\"%s\"}\n",
                     id, approve ? "once" : "deny");
    return (n > 0 && (size_t)n < out_cap) ? (size_t)n : 0;
}
