#define _POSIX_C_SOURCE 200809L

#include "memkv.h"

#include <arpa/inet.h>
#include <errno.h>
#include <netinet/in.h>
#include <poll.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <unistd.h>

#define MAX_CLIENTS 128

static volatile sig_atomic_t g_running = 1;

static void handle_sig(int sig)
{
    (void)sig;
    g_running = 0;
}

typedef struct {
    int fd;
    char buf[4096];
    size_t len;
} ClientState;

static int write_all(int fd, const char *buf, size_t len)
{
    size_t written = 0;
    while (written < len) {
        ssize_t n = write(fd, buf + written, len - written);
        if (n < 0) {
            if (errno == EINTR) {
                continue;
            }
            return -1;
        }
        if (n == 0) {
            break;
        }
        written += (size_t)n;
    }
    return 0;
}

static void close_client(struct pollfd *pfd, ClientState *cs)
{
    if (pfd->fd >= 0) {
        close(pfd->fd);
        pfd->fd = -1;
    }
    cs->fd = -1;
    cs->len = 0;
}

int kv_serve_tcp(KvStore *store, const char *host, int port)
{
    if (!store || port <= 0 || port > 65535) {
        return -1;
    }

    signal(SIGINT, handle_sig);
    signal(SIGTERM, handle_sig);
    signal(SIGPIPE, SIG_IGN);

    int listen_fd = socket(AF_INET, SOCK_STREAM, 0);
    if (listen_fd < 0) {
        perror("socket");
        return -1;
    }

    int opt = 1;
    setsockopt(listen_fd, SOL_SOCKET, SO_REUSEADDR, &opt, sizeof(opt));

    struct sockaddr_in addr;
    memset(&addr, 0, sizeof(addr));
    addr.sin_family = AF_INET;
    addr.sin_port = htons((uint16_t)port);
    if (!host || strcmp(host, "0.0.0.0") == 0) {
        addr.sin_addr.s_addr = INADDR_ANY;
    } else if (inet_pton(AF_INET, host, &addr.sin_addr) != 1) {
        fprintf(stderr, "Invalid bind address: %s\n", host);
        close(listen_fd);
        return -1;
    }

    if (bind(listen_fd, (struct sockaddr *)&addr, sizeof(addr)) != 0) {
        perror("bind");
        close(listen_fd);
        return -1;
    }

    if (listen(listen_fd, 64) != 0) {
        perror("listen");
        close(listen_fd);
        return -1;
    }

    struct pollfd pfds[MAX_CLIENTS + 1];
    ClientState clients[MAX_CLIENTS];
    for (int i = 0; i < MAX_CLIENTS + 1; i++) {
        pfds[i].fd = -1;
        pfds[i].events = POLLIN;
        pfds[i].revents = 0;
    }
    for (int i = 0; i < MAX_CLIENTS; i++) {
        clients[i].fd = -1;
        clients[i].len = 0;
    }

    pfds[0].fd = listen_fd;
    pfds[0].events = POLLIN;

    printf("memkv-c listening on %s:%d (poll multiplexed)\n", host ? host : "0.0.0.0", port);
    fflush(stdout);

    while (g_running) {
        int ready = poll(pfds, MAX_CLIENTS + 1, 1000);
        if (ready < 0) {
            if (errno == EINTR) {
                continue;
            }
            break;
        }

        kv_sweep_expired(store);

        if (pfds[0].revents & POLLIN) {
            int cfd = accept(listen_fd, NULL, NULL);
            if (cfd >= 0) {
                int slot = -1;
                for (int i = 0; i < MAX_CLIENTS; i++) {
                    if (clients[i].fd < 0) {
                        slot = i;
                        break;
                    }
                }
                if (slot >= 0) {
                    clients[slot].fd = cfd;
                    clients[slot].len = 0;
                    pfds[slot + 1].fd = cfd;
                    pfds[slot + 1].events = POLLIN;
                } else {
                    const char *busy = "-ERR max clients reached\n";
                    (void)write_all(cfd, busy, strlen(busy));
                    close(cfd);
                }
            }
        }

        for (int i = 0; i < MAX_CLIENTS; i++) {
            if (clients[i].fd < 0 || !(pfds[i + 1].revents & (POLLIN | POLLHUP | POLLERR))) {
                continue;
            }
            ssize_t n = read(clients[i].fd, clients[i].buf + clients[i].len,
                             sizeof(clients[i].buf) - 1 - clients[i].len);
            if (n <= 0) {
                close_client(&pfds[i + 1], &clients[i]);
                continue;
            }
            clients[i].len += (size_t)n;
            clients[i].buf[clients[i].len] = '\0';

            char *line_start = clients[i].buf;
            char *nl;
            bool should_close = false;
            while ((nl = strchr(line_start, '\n')) != NULL) {
                *nl = '\0';
                char resp[4200];
                int rc = kv_exec_command(store, line_start, resp, sizeof(resp));
                if (write_all(clients[i].fd, resp, strlen(resp)) != 0) {
                    should_close = true;
                    break;
                }
                line_start = nl + 1;
                if (rc == 1) {
                    should_close = true;
                    break;
                }
            }

            if (should_close) {
                close_client(&pfds[i + 1], &clients[i]);
                continue;
            }

            size_t remaining = strlen(line_start);
            if (remaining > 0 && line_start != clients[i].buf) {
                memmove(clients[i].buf, line_start, remaining);
            }
            clients[i].len = remaining;
            if (clients[i].len >= sizeof(clients[i].buf) - 1) {
                const char *err = "-ERR line too long\n";
                (void)write_all(clients[i].fd, err, strlen(err));
                close_client(&pfds[i + 1], &clients[i]);
            }
        }
    }

    for (int i = 0; i < MAX_CLIENTS; i++) {
        if (clients[i].fd >= 0) {
            close(clients[i].fd);
        }
    }
    close(listen_fd);
    return 0;
}
