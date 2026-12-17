#define _POSIX_C_SOURCE 200809L

#include "memkv.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static void print_usage(const char *prog)
{
    printf("memkv-c - In-Memory Key-Value Store & TCP Server in C11\n\n");
    printf("Usage:\n");
    printf("  %s serve [--port N] [--aof file]   Start multiplexed TCP server (default: 6379)\n", prog);
    printf("  %s repl  [--aof file]              Start interactive local REPL\n", prog);
    printf("  %s demo                            Run quick built-in feature demo\n", prog);
}

static void run_demo(void)
{
    KvStore store;
    if (kv_init(&store, 16, NULL) != 0) {
        fprintf(stderr, "Failed to init store\n");
        return;
    }

    const char *cmds[] = {
        "PING",
        "SET user:1 Georgiy",
        "SET session:abc active EX 60",
        "GET user:1",
        "TTL session:abc",
        "STATS",
        "DEL user:1",
        "GET user:1",
        "STATS",
    };

    char resp[512];
    for (size_t i = 0; i < sizeof(cmds) / sizeof(cmds[0]); i++) {
        kv_exec_command(&store, cmds[i], resp, sizeof(resp));
        printf("> %s\n%s", cmds[i], resp);
    }
    kv_free(&store);
}

int main(int argc, char **argv)
{
    if (argc < 2 || strcmp(argv[1], "--help") == 0 || strcmp(argv[1], "-h") == 0) {
        print_usage(argv[0]);
        return 0;
    }

    if (strcmp(argv[1], "demo") == 0) {
        run_demo();
        return 0;
    }

    int port = 6379;
    const char *aof = NULL;
    for (int i = 2; i < argc; i++) {
        if (strcmp(argv[i], "--port") == 0 && i + 1 < argc) {
            port = (int)strtol(argv[++i], NULL, 10);
        } else if (strcmp(argv[i], "--aof") == 0 && i + 1 < argc) {
            aof = argv[++i];
        }
    }

    KvStore store;
    if (kv_init(&store, 64, aof) != 0) {
        fprintf(stderr, "Failed to initialize KvStore\n");
        return 1;
    }

    int rc = 0;
    if (strcmp(argv[1], "serve") == 0) {
        rc = kv_serve_tcp(&store, "0.0.0.0", port);
    } else if (strcmp(argv[1], "repl") == 0) {
        char line[4096];
        char resp[4200];
        printf("memkv-c REPL (type QUIT to exit)\n");
        while (fgets(line, sizeof(line), stdin)) {
            int cmd_rc = kv_exec_command(&store, line, resp, sizeof(resp));
            printf("%s", resp);
            if (cmd_rc == 1) {
                break;
            }
        }
    } else {
        print_usage(argv[0]);
        rc = 1;
    }

    kv_free(&store);
    return rc;
}
