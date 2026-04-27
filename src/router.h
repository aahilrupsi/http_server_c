#ifndef ROUTER_H
#define ROUTER_H

#include "conn.h"
#include "http_parser.h"

typedef void (*handler_fn)(const http_request_t *req, conn_t *conn);
/* function pointer type that defines the signature of the handler functions for specific routes. 
Each handler function takes a pointer to an http_request_t struct representing the parsed HTTP request and a pointer to a conn_t struct 
representing the client connection, allowing the handler to read request details and write responses. */

void dispatch(const http_request_t *req, conn_t *conn);
/*
dispatch is the main routing function that takes a parsed HTTP request and a client connection, 
checks the request's method and path against a predefined route table, and invokes the appropriate handler function if a match is found. 
If no matching route is found, it sends a 404 Not Found response; if the path matches but the method does not, it sends a 405 Method Not Allowed response.
*/

#endif /* ROUTER_H */
