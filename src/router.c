#include "router.h"

#include <stdio.h>
#include <string.h>

/* write response headers + body into conn->wbuf; the event loop drains it to the socket */
static void send_response(conn_t *conn, const char *status, const char *body) {
    size_t body_len = strlen(body); 
    const char *conn_hdr = conn->keep_alive ? "keep-alive" : "close"; // if client keep alive then we oblige else close
    int n = snprintf(conn->wbuf + conn->wbuf_len, WBUF_SIZE - conn->wbuf_len, 
        "HTTP/1.1 %s\r\nContent-Length: %zu\r\nConnection: %s\r\n\r\n",
        status, body_len, conn_hdr); // write the status line, content length header, and connection header into the write buffer. 
    if (n <= 0 || (size_t)n >= WBUF_SIZE - conn->wbuf_len) return;
    conn->wbuf_len += (size_t)n;
    if (body_len > 0 && body_len <= WBUF_SIZE - conn->wbuf_len) { 
        memcpy(conn->wbuf + conn->wbuf_len, body, body_len); // copy the response body into the write buffer 
        conn->wbuf_len += body_len;
    }
}

/* --- handlers --- */

static void handle_health(const http_request_t *req, conn_t *conn) {
    (void)req;
    send_response(conn, "200 OK", "OK");
}

/* --- route table --- */

typedef struct {
    const char *method;
    const char *path;
    handler_fn  handler;
} route_t;

static const route_t routes[] = {
    { "GET", "/health", handle_health },
};

#define NROUTES (sizeof(routes) / sizeof(routes[0]))

void dispatch(const http_request_t *req, conn_t *conn) {
    int path_matched = 0;

    for (size_t i = 0; i < NROUTES; i++) {
        if (strcmp(routes[i].path, req->path) != 0) continue;
        path_matched = 1;
        if (strcmp(routes[i].method, req->method) == 0) {
            routes[i].handler(req, conn);
            return;
        }
    }

    if (path_matched) {
        send_response(conn, "405 Method Not Allowed", "Method Not Allowed");
    } else {
        send_response(conn, "404 Not Found", "Not Found");
    }
}
