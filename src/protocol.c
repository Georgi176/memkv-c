#define _POSIX_C_SOURCE 200809L

#include "memkv.h"

#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static void str_upper(char *s)
{
    for (; *s != '\0'; s++) {
        *s = (char)toupper((unsigned char)*s);
    }
}

int kv_exec_command(KvStore *store, const char *line, char *out_buf, size_t out_size)
{
    if (!store || !line || !out_buf || out_size == 0) {
        return -1;
    }

    char buf[4096];
    snprintf(buf, sizeof(buf), "%s", line);
    size_t len = strlen(buf);
    while (len > 0 && (buf[len - 1] == '\n' || buf[len - 1] == '\r' || buf[len - 1] == ' ')) {
        buf[--len] = '\0';
    }
    if (len == 0) {
        snprintf(out_buf, out_size, "-ERR empty command\n");
        return 0;
    }

    char *p = buf;
    while (*p == ' ') {
        p++;
    }
    char *sp = strchr(p, ' ');
    char cmd[32];
    if (sp) {
        size_t clen = (size_t)(sp - p);
        if (clen >= sizeof(cmd)) {
            clen = sizeof(cmd) - 1;
        }
        memcpy(cmd, p, clen);
        cmd[clen] = '\0';
        p = sp + 1;
        while (*p == ' ') {
            p++;
        }
    } else {
        size_t clen = strlen(p);
        if (clen >= sizeof(cmd)) {
            clen = sizeof(cmd) - 1;
        }
        memcpy(cmd, p, clen);
        cmd[clen] = '\0';
        p += strlen(p);
    }
    str_upper(cmd);

    if (strcmp(cmd, "PING") == 0) {
        snprintf(out_buf, out_size, "+PONG\n");
        return 0;
    }

    if (strcmp(cmd, "QUIT") == 0) {
        snprintf(out_buf, out_size, "+BYE\n");
        return 1;
    }

    if (strcmp(cmd, "STATS") == 0) {
        kv_sweep_expired(store);
        snprintf(out_buf, out_size,
                 "+OK keys=%zu buckets=%zu hits=%llu misses=%llu expired=%llu\n",
                 store->count, store->capacity,
                 (unsigned long long)store->hits,
                 (unsigned long long)store->misses,
                 (unsigned long long)store->expired_evictions);
        return 0;
    }

    if (strcmp(cmd, "GET") == 0) {
        if (*p == '\0') {
            snprintf(out_buf, out_size, "-ERR usage: GET <key>\n");
            return 0;
        }
        const char *val = kv_get(store, p);
        if (!val) {
            snprintf(out_buf, out_size, "$-1\n");
        } else {
            snprintf(out_buf, out_size, "$%zu %s\n", strlen(val), val);
        }
        return 0;
    }

    if (strcmp(cmd, "DEL") == 0) {
        if (*p == '\0') {
            snprintf(out_buf, out_size, "-ERR usage: DEL <key>\n");
            return 0;
        }
        bool deleted = kv_del(store, p);
        snprintf(out_buf, out_size, ":%d\n", deleted ? 1 : 0);
        return 0;
    }

    if (strcmp(cmd, "TTL") == 0) {
        if (*p == '\0') {
            snprintf(out_buf, out_size, "-ERR usage: TTL <key>\n");
            return 0;
        }
        long ttl = kv_ttl(store, p);
        snprintf(out_buf, out_size, ":%ld\n", ttl);
        return 0;
    }

    if (strcmp(cmd, "SET") == 0) {
        char *sp_val = strchr(p, ' ');
        if (!sp_val) {
            snprintf(out_buf, out_size, "-ERR usage: SET <key> <value> [EX <seconds>]\n");
            return 0;
        }
        *sp_val = '\0';
        const char *key = p;
        char *val_start = sp_val + 1;
        while (*val_start == ' ') {
            val_start++;
        }
        if (*val_start == '\0') {
            snprintf(out_buf, out_size, "-ERR empty value\n");
            return 0;
        }

        long ttl_sec = 0;
        char *ex_pos = strstr(val_start, " EX ");
        if (ex_pos) {
            char *endptr = NULL;
            long parsed = strtol(ex_pos + 4, &endptr, 10);
            if (endptr != ex_pos + 4 && *endptr == '\0' && parsed > 0) {
                ttl_sec = parsed;
                *ex_pos = '\0';
            }
        }

        if (kv_set(store, key, val_start, ttl_sec) != 0) {
            snprintf(out_buf, out_size, "-ERR failed to store key\n");
        } else {
            snprintf(out_buf, out_size, "+OK\n");
        }
        return 0;
    }

    snprintf(out_buf, out_size, "-ERR unknown command '%s'\n", cmd);
    return 0;
}
