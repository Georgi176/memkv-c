#ifndef MEMKV_H
#define MEMKV_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <time.h>

typedef struct KvEntry {
    char *key;
    char *value;
    time_t expires_at; /* 0 = no expiration */
    struct KvEntry *next;
} KvEntry;

typedef struct {
    KvEntry **buckets;
    size_t capacity;
    size_t count;
    uint64_t hits;
    uint64_t misses;
    uint64_t expired_evictions;
    char *aof_path;
} KvStore;

int kv_init(KvStore *store, size_t initial_capacity, const char *aof_path);
void kv_free(KvStore *store);

/* ttl_seconds == 0 means no expiration */
int kv_set(KvStore *store, const char *key, const char *value, long ttl_seconds);
const char *kv_get(KvStore *store, const char *key);
bool kv_del(KvStore *store, const char *key);
long kv_ttl(KvStore *store, const char *key); /* -2 missing, -1 no TTL, >=0 seconds left */
size_t kv_sweep_expired(KvStore *store);

/* Executes a single text protocol command and writes response into out_buf */
int kv_exec_command(KvStore *store, const char *line, char *out_buf, size_t out_size);

/* Runs multiplexed POSIX TCP server on host:port until SIGINT/SIGTERM */
int kv_serve_tcp(KvStore *store, const char *host, int port);

#endif /* MEMKV_H */
