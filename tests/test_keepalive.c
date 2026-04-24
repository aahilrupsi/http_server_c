#include "../src/connection.h"

#include <stdio.h>
#include <string.h>
#include <sys/socket.h>
#include <sys/wait.h>
#include <unistd.h>

/* ------------------------------------------------------------------ */
/* minimal test harness (mirrors test_parser.c)                        */
/* ------------------------------------------------------------------ */

static int g_failed = 0;
static int g_total  = 0;

#define ASSERT(cond, msg)                                              \
    do {                                                               \
        g_total++;                                                     \
        if (!(cond)) {                                                 \
            fprintf(stderr, "FAIL [%s:%d] %s\n", __FILE__, __LINE__, msg); \
            g_failed++;                                                \
        } else {                                                       \
            printf("PASS  %s\n", msg);                                 \
        }                                                              \
    } while (0)

/* ------------------------------------------------------------------ */
/* helpers                                                              */
/* ------------------------------------------------------------------ */

/*
 * Fork a child that calls handle_connection() on one end of a socketpair.
 * Returns the client-side fd; writes the child pid to *out_pid.
 *
 * socketpair() gives two connected fds over a Unix-domain socket — the
 * same read/write semantics as a real TCP connection but entirely in-kernel.
 */
static int spawn_handler(pid_t *out_pid) {
    int fds[2];
    socketpair(AF_UNIX, SOCK_STREAM, 0, fds);
    pid_t pid = fork();
    if (pid == 0) {
        close(fds[0]);
        handle_connection(fds[1]);
        close(fds[1]);
        _exit(0);
    }
    close(fds[1]);
    *out_pid = pid;
    return fds[0];
}

/* Read until we see the end-of-headers marker \r\n\r\n. For our tiny
   responses the body arrives in the same chunk, so this captures everything. */
static void read_response(int fd, char *buf, size_t len) {
    size_t total = 0;
    while (total < len - 1) {
        ssize_t n = read(fd, buf + total, len - 1 - total);
        if (n <= 0) break;
        total += (size_t)n;
        buf[total] = '\0';
        if (strstr(buf, "\r\n\r\n")) break;
    }
}

/* ------------------------------------------------------------------ */
/* tests                                                                */
/* ------------------------------------------------------------------ */

static void test_single_close(void) {
    pid_t pid;
    int fd = spawn_handler(&pid);

    const char *req =
        "GET /health HTTP/1.1\r\n"
        "Host: localhost\r\n"
        "Connection: close\r\n"
        "\r\n";
    write(fd, req, strlen(req));

    char resp[1024] = {0};
    read_response(fd, resp, sizeof(resp));
    ASSERT(strstr(resp, "200 OK") != NULL, "close: response is 200 OK");

    /* Server should close its end after responding to Connection: close.
       A subsequent read returns 0 (EOF). */
    char tmp[16];
    ssize_t n = read(fd, tmp, sizeof(tmp));
    ASSERT(n == 0, "close: server closes connection after responding");

    close(fd);
    waitpid(pid, NULL, 0);
}

static void test_keepalive_two_requests(void) {
    pid_t pid;
    int fd = spawn_handler(&pid);

    const char *req1 =
        "GET /health HTTP/1.1\r\n"
        "Host: localhost\r\n"
        "Connection: keep-alive\r\n"
        "\r\n";
    write(fd, req1, strlen(req1));

    char resp1[1024] = {0};
    read_response(fd, resp1, sizeof(resp1));
    ASSERT(strstr(resp1, "200 OK") != NULL, "keep-alive: first request gets 200 OK");

    /* Connection is still open — send a second request. */
    const char *req2 =
        "GET /health HTTP/1.1\r\n"
        "Host: localhost\r\n"
        "Connection: close\r\n"
        "\r\n";
    write(fd, req2, strlen(req2));

    char resp2[1024] = {0};
    read_response(fd, resp2, sizeof(resp2));
    ASSERT(strstr(resp2, "200 OK") != NULL, "keep-alive: second request gets 200 OK");

    close(fd);
    waitpid(pid, NULL, 0);
}

static void test_keepalive_404_then_200(void) {
    pid_t pid;
    int fd = spawn_handler(&pid);

    const char *req1 =
        "GET /missing HTTP/1.1\r\n"
        "Host: localhost\r\n"
        "Connection: keep-alive\r\n"
        "\r\n";
    write(fd, req1, strlen(req1));

    char resp1[1024] = {0};
    read_response(fd, resp1, sizeof(resp1));
    ASSERT(strstr(resp1, "404") != NULL, "keep-alive: unknown route returns 404");

    const char *req2 =
        "GET /health HTTP/1.1\r\n"
        "Host: localhost\r\n"
        "Connection: close\r\n"
        "\r\n";
    write(fd, req2, strlen(req2));

    char resp2[1024] = {0};
    read_response(fd, resp2, sizeof(resp2));
    ASSERT(strstr(resp2, "200 OK") != NULL, "keep-alive: valid route after 404 gets 200 OK");

    close(fd);
    waitpid(pid, NULL, 0);
}

static void test_keepalive_405(void) {
    pid_t pid;
    int fd = spawn_handler(&pid);

    const char *req =
        "POST /health HTTP/1.1\r\n"
        "Host: localhost\r\n"
        "Connection: close\r\n"
        "\r\n";
    write(fd, req, strlen(req));

    char resp[1024] = {0};
    read_response(fd, resp, sizeof(resp));
    ASSERT(strstr(resp, "405") != NULL, "wrong method returns 405");

    close(fd);
    waitpid(pid, NULL, 0);
}

/* ------------------------------------------------------------------ */

int main(void) {
    test_single_close();
    test_keepalive_two_requests();
    test_keepalive_404_then_200();
    test_keepalive_405();

    printf("\n%d/%d tests passed\n", g_total - g_failed, g_total);
    return g_failed > 0 ? 1 : 0;
}
