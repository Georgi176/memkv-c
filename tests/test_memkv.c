#define _POSIX_C_SOURCE 200809L

#include "memkv.h"

#include <assert.h>
#include <stdio.h>
#include <string.h>
#include <unistd.h>

static void test_set_get_del_and_rehash(void)
{
    KvStore s;
    assert(kv_init(&s, 16, NULL) == 0);

    for (int i = 0; i < 100; i++) {
        char k[32], v[32];
        snprintf(k, sizeof(k), "key:%d", i);
        snprintf(v, sizeof(v), "val_%d", i);
        assert(kv_set(&s, k, v, 0) == 0);
    }
    assert(s.count == 100);
    assert(s.capacity > 16); /* verify dynamic rehashing */

    const char *got = kv_get(&s, "key:42");
    assert(got != NULL && strcmp(got, "val_42") == 0);

    assert(kv_set(&s, "key:42", "updated", 0) == 0);
    got = kv_get(&s, "key:42");
    assert(got != NULL && strcmp(got, "updated") == 0);

    assert(kv_del(&s, "key:42") == true);
    assert(kv_get(&s, "key:42") == NULL);
    assert(s.count == 99);

    kv_free(&s);
}

static void test_ttl_expiration(void)
{
    KvStore s;
    assert(kv_init(&s, 16, NULL) == 0);

    assert(kv_set(&s, "perm", "forever", 0) == 0);
    assert(kv_ttl(&s, "perm") == -1);
    assert(kv_ttl(&s, "missing") == -2);

    assert(kv_set(&s, "temp", "short", 1) == 0);
    assert(kv_ttl(&s, "temp") >= 0);
    sleep(2);
    assert(kv_get(&s, "temp") == NULL);
    assert(kv_ttl(&s, "temp") == -2);

    kv_free(&s);
}

static void test_aof_persistence_and_protocol(void)
{
    const char *aof = "/tmp/test_memkv_aof.log";
    remove(aof);

    KvStore s1;
    assert(kv_init(&s1, 16, aof) == 0);
    char resp[256];

    assert(kv_exec_command(&s1, "PING", resp, sizeof(resp)) == 0);
    assert(strcmp(resp, "+PONG\n") == 0);

    assert(kv_exec_command(&s1, "SET token hello_world EX 120", resp, sizeof(resp)) == 0);
    assert(strcmp(resp, "+OK\n") == 0);

    assert(kv_exec_command(&s1, "SET gone_soon bye", resp, sizeof(resp)) == 0);
    assert(kv_exec_command(&s1, "DEL gone_soon", resp, sizeof(resp)) == 0);
    assert(strcmp(resp, ":1\n") == 0);
    kv_free(&s1);

    /* Replay AOF into fresh KvStore */
    KvStore s2;
    assert(kv_init(&s2, 16, aof) == 0);
    const char *v = kv_get(&s2, "token");
    assert(v != NULL && strcmp(v, "hello_world") == 0);
    assert(kv_get(&s2, "gone_soon") == NULL);
    assert(kv_ttl(&s2, "token") > 0);
    kv_free(&s2);

    remove(aof);
}

int main(void)
{
    test_set_get_del_and_rehash();
    test_ttl_expiration();
    test_aof_persistence_and_protocol();
    printf("All memkv-c tests passed!\n");
    return 0;
}
