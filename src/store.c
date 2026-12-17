#define _POSIX_C_SOURCE 200809L

#include "memkv.h"

#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static uint64_t fnv1a_hash(const char *s)
{
    uint64_t h = 14695981039346656037ULL;
    for (const unsigned char *p = (const unsigned char *)s; *p != '\0'; p++) {
        h ^= (uint64_t)(*p);
        h *= 1099511628211ULL;
    }
    return h;
}

static char *dup_str(const char *s)
{
    size_t len = strlen(s);
    char *copy = malloc(len + 1);
    if (copy) {
        memcpy(copy, s, len + 1);
    }
    return copy;
}

static void free_entry(KvEntry *e)
{
    if (!e) {
        return;
    }
    free(e->key);
    free(e->value);
    free(e);
}

static int kv_rehash(KvStore *store, size_t new_cap)
{
    KvEntry **new_buckets = calloc(new_cap, sizeof(KvEntry *));
    if (!new_buckets) {
        return -1;
    }

    for (size_t i = 0; i < store->capacity; i++) {
        KvEntry *cur = store->buckets[i];
        while (cur) {
            KvEntry *next = cur->next;
            size_t idx = (size_t)(fnv1a_hash(cur->key) % new_cap);
            cur->next = new_buckets[idx];
            new_buckets[idx] = cur;
            cur = next;
        }
    }

    free(store->buckets);
    store->buckets = new_buckets;
    store->capacity = new_cap;
    return 0;
}

static void aof_append(const KvStore *store, const char *cmd, const char *key,
                       const char *value, time_t expires_at)
{
    if (!store || !store->aof_path) {
        return;
    }
    FILE *fp = fopen(store->aof_path, "a");
    if (!fp) {
        return;
    }
    if (strcmp(cmd, "SET") == 0) {
        fprintf(fp, "SET %s %ld %s\n", key, (long)expires_at, value ? value : "");
    } else if (strcmp(cmd, "DEL") == 0) {
        fprintf(fp, "DEL %s\n", key);
    }
    fclose(fp);
}

static int kv_set_internal(KvStore *store, const char *key, const char *value,
                           time_t expires_at, bool log_aof)
{
    if (!store || !key || !value || *key == '\0') {
        return -1;
    }

    if ((store->count + 1) * 4 >= store->capacity * 3) {
        if (kv_rehash(store, store->capacity * 2) != 0) {
            return -1;
        }
    }

    size_t idx = (size_t)(fnv1a_hash(key) % store->capacity);
    for (KvEntry *cur = store->buckets[idx]; cur != NULL; cur = cur->next) {
        if (strcmp(cur->key, key) == 0) {
            char *new_val = dup_str(value);
            if (!new_val) {
                return -1;
            }
            free(cur->value);
            cur->value = new_val;
            cur->expires_at = expires_at;
            if (log_aof) {
                aof_append(store, "SET", key, value, expires_at);
            }
            return 0;
        }
    }

    KvEntry *entry = malloc(sizeof(KvEntry));
    if (!entry) {
        return -1;
    }
    entry->key = dup_str(key);
    entry->value = dup_str(value);
    if (!entry->key || !entry->value) {
        free_entry(entry);
        return -1;
    }
    entry->expires_at = expires_at;
    entry->next = store->buckets[idx];
    store->buckets[idx] = entry;
    store->count++;

    if (log_aof) {
        aof_append(store, "SET", key, value, expires_at);
    }
    return 0;
}

static bool kv_del_internal(KvStore *store, const char *key, bool log_aof)
{
    if (!store || !key) {
        return false;
    }

    size_t idx = (size_t)(fnv1a_hash(key) % store->capacity);
    KvEntry *prev = NULL;
    KvEntry *cur = store->buckets[idx];

    while (cur) {
        if (strcmp(cur->key, key) == 0) {
            if (prev) {
                prev->next = cur->next;
            } else {
                store->buckets[idx] = cur->next;
            }
            free_entry(cur);
            store->count--;
            if (log_aof) {
                aof_append(store, "DEL", key, NULL, 0);
            }
            return true;
        }
        prev = cur;
        cur = cur->next;
    }
    return false;
}

static void aof_replay(KvStore *store)
{
    if (!store || !store->aof_path) {
        return;
    }
    FILE *fp = fopen(store->aof_path, "r");
    if (!fp) {
        return;
    }

    char line[4096];
    time_t now = time(NULL);
    while (fgets(line, sizeof(line), fp)) {
        size_t len = strlen(line);
        while (len > 0 && (line[len - 1] == '\n' || line[len - 1] == '\r')) {
            line[--len] = '\0';
        }
        if (strncmp(line, "SET ", 4) == 0) {
            char *p = line + 4;
            char *sp1 = strchr(p, ' ');
            if (!sp1) {
                continue;
            }
            *sp1 = '\0';
            char *exp_str = sp1 + 1;
            char *sp2 = strchr(exp_str, ' ');
            if (!sp2) {
                continue;
            }
            *sp2 = '\0';
            long exp_ts = strtol(exp_str, NULL, 10);
            if (exp_ts > 0 && (time_t)exp_ts <= now) {
                continue;
            }
            kv_set_internal(store, p, sp2 + 1, (time_t)exp_ts, false);
        } else if (strncmp(line, "DEL ", 4) == 0) {
            kv_del_internal(store, line + 4, false);
        }
    }
    fclose(fp);
}

int kv_init(KvStore *store, size_t initial_capacity, const char *aof_path)
{
    if (!store) {
        return -1;
    }
    size_t cap = (initial_capacity >= 16) ? initial_capacity : 64;
    memset(store, 0, sizeof(*store));
    store->buckets = calloc(cap, sizeof(KvEntry *));
    if (!store->buckets) {
        return -1;
    }
    store->capacity = cap;
    if (aof_path && *aof_path != '\0') {
        store->aof_path = dup_str(aof_path);
        if (!store->aof_path) {
            free(store->buckets);
            store->buckets = NULL;
            return -1;
        }
        aof_replay(store);
    }
    return 0;
}

void kv_free(KvStore *store)
{
    if (!store) {
        return;
    }
    for (size_t i = 0; i < store->capacity; i++) {
        KvEntry *cur = store->buckets[i];
        while (cur) {
            KvEntry *next = cur->next;
            free_entry(cur);
            cur = next;
        }
    }
    free(store->buckets);
    free(store->aof_path);
    memset(store, 0, sizeof(*store));
}

int kv_set(KvStore *store, const char *key, const char *value, long ttl_seconds)
{
    if (ttl_seconds < 0) {
        return -1;
    }
    time_t exp_at = (ttl_seconds > 0) ? (time(NULL) + (time_t)ttl_seconds) : 0;
    return kv_set_internal(store, key, value, exp_at, true);
}

const char *kv_get(KvStore *store, const char *key)
{
    if (!store || !key) {
        return NULL;
    }
    size_t idx = (size_t)(fnv1a_hash(key) % store->capacity);
    KvEntry *prev = NULL;
    KvEntry *cur = store->buckets[idx];
    time_t now = time(NULL);

    while (cur) {
        if (strcmp(cur->key, key) == 0) {
            if (cur->expires_at > 0 && cur->expires_at <= now) {
                if (prev) {
                    prev->next = cur->next;
                } else {
                    store->buckets[idx] = cur->next;
                }
                free_entry(cur);
                store->count--;
                store->expired_evictions++;
                store->misses++;
                return NULL;
            }
            store->hits++;
            return cur->value;
        }
        prev = cur;
        cur = cur->next;
    }

    store->misses++;
    return NULL;
}

bool kv_del(KvStore *store, const char *key)
{
    return kv_del_internal(store, key, true);
}

long kv_ttl(KvStore *store, const char *key)
{
    if (!store || !key) {
        return -2;
    }
    size_t idx = (size_t)(fnv1a_hash(key) % store->capacity);
    const KvEntry *cur = store->buckets[idx];
    time_t now = time(NULL);

    while (cur) {
        if (strcmp(cur->key, key) == 0) {
            if (cur->expires_at == 0) {
                return -1;
            }
            if (cur->expires_at <= now) {
                kv_del_internal(store, key, false);
                store->expired_evictions++;
                return -2;
            }
            return (long)(cur->expires_at - now);
        }
        cur = cur->next;
    }
    return -2;
}

size_t kv_sweep_expired(KvStore *store)
{
    if (!store) {
        return 0;
    }
    size_t removed = 0;
    time_t now = time(NULL);

    for (size_t i = 0; i < store->capacity; i++) {
        KvEntry *prev = NULL;
        KvEntry *cur = store->buckets[i];
        while (cur) {
            if (cur->expires_at > 0 && cur->expires_at <= now) {
                KvEntry *dead = cur;
                cur = cur->next;
                if (prev) {
                    prev->next = cur;
                } else {
                    store->buckets[i] = cur;
                }
                free_entry(dead);
                store->count--;
                store->expired_evictions++;
                removed++;
            } else {
                prev = cur;
                cur = cur->next;
            }
        }
    }
    return removed;
}
