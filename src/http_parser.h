#ifndef HTTP_PARSER_H
#define HTTP_PARSER_H

#include <stddef.h>

#define MAX_HEADERS     32 /* max number of headers we will parse */
#define MAX_METHOD_LEN  16 /* max length of HTTP method (e.g. "GET", "POST") */
#define MAX_PATH_LEN    2048 /* max length of request path (e.g. "/index.html") */
#define MAX_VERSION_LEN 16 /* max length of HTTP version (e.g. "HTTP/1.1") */
#define MAX_HEADER_NAME 256 /* max length of header name (e.g. "Host") */
#define MAX_HEADER_VAL  1024 /* max length of header value (e.g. "localhost:8080") */

typedef struct {
    char name[MAX_HEADER_NAME];
    char value[MAX_HEADER_VAL];
} http_header_t;

typedef struct {
    char          method[MAX_METHOD_LEN];
    char          path[MAX_PATH_LEN];
    char          version[MAX_VERSION_LEN];
    http_header_t headers[MAX_HEADERS];
    int           header_count;
    const char   *body;     /* points into the original buffer, not a copy */
    size_t        body_len;
} http_request_t; /* represents a parsed HTTP request */

typedef enum {
    PARSE_OK,
    PARSE_INCOMPLETE,      /* haven't received full headers yet */
    PARSE_BODY_INCOMPLETE, /* headers done but body hasn't fully arrived */
    PARSE_ERROR,
} parse_result_t;

/*
 * parse_request - parse a raw HTTP/1.1 request from buf.
 *
 * Does not copy the body — req->body points into buf.
 * Returns PARSE_INCOMPLETE if the header block (\r\n\r\n) hasn't arrived yet.
 */
parse_result_t parse_request(const char *buf, size_t len, http_request_t *req);

/*
 * get_header - look up a header value by name (case-insensitive).
 * Returns NULL if not found.
 */
const char *get_header(const http_request_t *req, const char *name);

#endif /* HTTP_PARSER_H */
