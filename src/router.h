#ifndef ROUTER_H
#define ROUTER_H

#include "http_parser.h"

/* Handler signature: receives the parsed request and the open connection fd. */
typedef void (*handler_fn)(const http_request_t *req, int conn_fd);

/* Dispatch req to the matching route, or send 404/405 if none match. */
void dispatch(const http_request_t *req, int conn_fd);

#endif /* ROUTER_H */
