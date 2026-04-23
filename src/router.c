#include "router.h"

#include <stdio.h>
#include <string.h>
#include <unistd.h>

/* Write entire buffer, retrying on short writes. */
static int write_all(int fd, const char *buf, size_t len) {
    size_t sent = 0;
    while (sent < len) {
        ssize_t w = write(fd, buf + sent, len - sent);
        if (w < 0) { perror("write"); return -1; }
        sent += (size_t)w;
    }
    return 0;
}

/* Send a minimal HTTP/1.1 response with a plain-text body. */
static void send_response(int conn_fd, const char *status, const char *body) {
    char header[256];
    size_t body_len = strlen(body);
    int n = snprintf(header, sizeof(header),
        "HTTP/1.1 %s\r\nContent-Length: %zu\r\nConnection: close\r\n\r\n",
        status, body_len);
    write_all(conn_fd, header, (size_t)n);
    write_all(conn_fd, body, body_len);
}

/* ------------------------------------------------------------------ */
/* Handlers                                                             */
/* ------------------------------------------------------------------ */

static void handle_health(const http_request_t *req, int conn_fd) {
    (void)req;
    send_response(conn_fd, "200 OK", "OK");
}

/* ------------------------------------------------------------------ */
/* Route table                                                          */
/* ------------------------------------------------------------------ */

typedef struct {
    const char *method;
    const char *path;
    handler_fn  handler;
} route_t;

static const route_t routes[] = {
    { "GET", "/health", handle_health },
};

#define NROUTES (sizeof(routes) / sizeof(routes[0]))

void dispatch(const http_request_t *req, int conn_fd) {
    int path_matched = 0;

    for (size_t i = 0; i < NROUTES; i++) {
        if (strcmp(routes[i].path, req->path) != 0) continue;
        path_matched = 1;
        if (strcmp(routes[i].method, req->method) == 0) {
            routes[i].handler(req, conn_fd);
            return;
        }
    }

    if (path_matched) {
        send_response(conn_fd, "405 Method Not Allowed", "Method Not Allowed");
    } else {
        send_response(conn_fd, "404 Not Found", "Not Found");
    }
}
