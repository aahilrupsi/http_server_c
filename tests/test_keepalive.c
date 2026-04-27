#include <arpa/inet.h>
#include <fcntl.h>
#include <netinet/in.h>
#include <signal.h>
#include <stdio.h>
#include <string.h>
#include <sys/socket.h>
#include <sys/wait.h>
#include <unistd.h>

/* ------------------------------------------------------------------ */
/* minimal test harness                                                 */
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

/* returns server pid, or -1 if the server failed to start */
static pid_t start_server(void) {
    pid_t pid = fork();
    if (pid == 0) {
        int devnull = open("/dev/null", O_WRONLY);
        dup2(devnull, STDOUT_FILENO);
        dup2(devnull, STDERR_FILENO);
        close(devnull);
        execl("./server", "server", NULL);
        _exit(1);
    }
    usleep(100000); /* 100ms: enough for the server to bind and enter el_run() */
    int status;
    if (waitpid(pid, &status, WNOHANG) != 0) {
        return -1; /* server already exited — port in use or exec failed */
    }
    return pid;
}

/* retry connect() for up to 500ms to give the server time to start */
static int connect_to_server(void) {
    int fd = socket(AF_INET, SOCK_STREAM, 0);
    struct sockaddr_in addr = {0};
    addr.sin_family = AF_INET;
    addr.sin_port   = htons(8082);
    inet_pton(AF_INET, "127.0.0.1", &addr.sin_addr);

    for (int i = 0; i < 50; i++) {
        if (connect(fd, (struct sockaddr *)&addr, sizeof(addr)) == 0) return fd;
        usleep(10000); /* 10ms */
    }
    close(fd);
    return -1;
}

/* read until end-of-headers marker; for our small responses the body arrives in the same chunk */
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

static void test_health(void) {
    int fd = connect_to_server();
    const char *req =
        "GET /health HTTP/1.1\r\n"
        "Host: localhost\r\n"
        "Connection: close\r\n"
        "\r\n";
    write(fd, req, strlen(req));
    char resp[1024] = {0};
    read_response(fd, resp, sizeof(resp));
    ASSERT(strstr(resp, "200 OK")    != NULL, "GET /health: 200 OK");
    ASSERT(strstr(resp, "close")     != NULL, "GET /health: Connection: close echoed");
    close(fd);
}

static void test_not_found(void) {
    int fd = connect_to_server();
    const char *req =
        "GET /missing HTTP/1.1\r\n"
        "Host: localhost\r\n"
        "Connection: close\r\n"
        "\r\n";
    write(fd, req, strlen(req));
    char resp[1024] = {0};
    read_response(fd, resp, sizeof(resp));
    ASSERT(strstr(resp, "404") != NULL, "GET /missing: 404 Not Found");
    close(fd);
}

static void test_method_not_allowed(void) {
    int fd = connect_to_server();
    const char *req =
        "POST /health HTTP/1.1\r\n"
        "Host: localhost\r\n"
        "Connection: close\r\n"
        "\r\n";
    write(fd, req, strlen(req));
    char resp[1024] = {0};
    read_response(fd, resp, sizeof(resp));
    ASSERT(strstr(resp, "405") != NULL, "POST /health: 405 Method Not Allowed");
    close(fd);
}

static void test_keepalive(void) {
    int fd = connect_to_server();

    const char *req1 =
        "GET /health HTTP/1.1\r\n"
        "Host: localhost\r\n"
        "Connection: keep-alive\r\n"
        "\r\n";
    write(fd, req1, strlen(req1));
    char resp1[1024] = {0};
    read_response(fd, resp1, sizeof(resp1));
    ASSERT(strstr(resp1, "200 OK")     != NULL, "keep-alive: first request 200 OK");
    ASSERT(strstr(resp1, "keep-alive") != NULL, "keep-alive: response echoes keep-alive");

    /* connection is still open — send a second request */
    const char *req2 =
        "GET /health HTTP/1.1\r\n"
        "Host: localhost\r\n"
        "Connection: close\r\n"
        "\r\n";
    write(fd, req2, strlen(req2));
    char resp2[1024] = {0};
    read_response(fd, resp2, sizeof(resp2));
    ASSERT(strstr(resp2, "200 OK") != NULL, "keep-alive: second request 200 OK");

    close(fd);
}

/* ------------------------------------------------------------------ */

int main(void) {
    pid_t server = start_server();
    if (server < 0) {
        fprintf(stderr, "FAIL: server failed to start (port 8082 in use?)\n");
        return 1;
    }

    test_health();
    test_not_found();
    test_method_not_allowed();
    test_keepalive();

    kill(server, SIGINT);
    waitpid(server, NULL, 0);

    printf("\n%d/%d tests passed\n", g_total - g_failed, g_total);
    return g_failed > 0 ? 1 : 0;
}
