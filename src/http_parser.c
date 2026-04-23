#include "http_parser.h"

#include <ctype.h>
#include <stdlib.h>
#include <string.h>

/*
sample HTTP request we want to parse:

  GET /index.html HTTP/1.1\r\n
  Host: localhost:8082\r\n
  User-Agent: curl/7.88.1\r\n
  Accept: __\r\n 
  \r\n

*/

/* case-insensitive strncmp (string comparison) */
/* part of posix but we need our own implementation for portability to, for eg, windows */
static int strncasecmp_portable(const char *a, const char *b, size_t n) {
    for (size_t i = 0; i < n; i++) {
        int diff = tolower((unsigned char)a[i]) - tolower((unsigned char)b[i]);
        if (diff != 0 || a[i] == '\0') return diff;
    }
    return 0;
}

/*
 * find_crlf - find the next \r\n in buf[0..len).
 * Returns pointer to the \r, or NULL if not found.
 */
static const char *find_crlf(const char *buf, size_t len) {
    for (size_t i = 0; i + 1 < len; i++) {
        if (buf[i] == '\r' && buf[i + 1] == '\n') return buf + i;
    }
    return NULL;
}

/*
 * parse_request - parse a raw HTTP/1.1 request from buf. first looks for the end of the headers by searching for the sequence \r\n\r\n. 
 * If it doesn't find this sequence, it returns PARSE_INCOMPLETE, indicating that the full request hasn't been received yet. 
 * If it does find the end of the headers, it proceeds to parse the request line (method, path, version) and then iterates 
 * through the headers until it reaches the end of the header block. Finally, it checks for a Content-Length header to determine 
 * if there is a body and how long it is, and sets req->body to point to the start of the body in the original buffer.
*/

parse_result_t parse_request(const char *buf, size_t len, http_request_t *req) {
    memset(req, 0, sizeof(*req));

    /*
    buf is the raw HTTP request data that we want to parse, and len is the length of this data.
    */

    /* locate end of headers — must see \r\n\r\n before parsing anything */
    const char *header_end = NULL;
    for (size_t i = 0; i + 3 < len; i++) {
        if (buf[i] == '\r' && buf[i+1] == '\n' &&
            buf[i+2] == '\r' && buf[i+3] == '\n') {
            header_end = buf + i;
            break;
        }
    }
    if (!header_end) return PARSE_INCOMPLETE;

    /* --- request line --- */
    const char *line_end = find_crlf(buf, len);
    if (!line_end) return PARSE_ERROR;

    /* method: everything up to first space */
    const char *p = buf;
    const char *space = memchr(p, ' ', line_end - p); 
    /* 
    memchr() is used to find the first occurrence of a character (in this case, a space) in a block of memory. 
    It returns a pointer to the first occurrence of the character, or NULL if the character is not found within the specified length. 
    */
    if (!space) return PARSE_ERROR;

    size_t method_len = space - p;
    if (method_len >= MAX_METHOD_LEN) return PARSE_ERROR;
    memcpy(req->method, p, method_len);
    req->method[method_len] = '\0';

    /* path: between first and second space */
    p = space + 1;
    space = memchr(p, ' ', line_end - p);
    if (!space) return PARSE_ERROR;

    size_t path_len = space - p;
    if (path_len >= MAX_PATH_LEN) return PARSE_ERROR;
    memcpy(req->path, p, path_len);
    req->path[path_len] = '\0';

    /* version: between second space and \r\n */
    p = space + 1;
    size_t version_len = line_end - p;
    if (version_len >= MAX_VERSION_LEN) return PARSE_ERROR;
    memcpy(req->version, p, version_len);
    req->version[version_len] = '\0';

    /* --- headers --- */
    p = line_end + 2; /* skip past the request line's \r\n */

    while (p < header_end && req->header_count < MAX_HEADERS) {
        const char *hdr_end = find_crlf(p, header_end + 2 - p); /* search from p and search `header_end+2-p` bytes - we add 2 to account for the \r\n terminating the last header line */
        if (!hdr_end) break;

        /* name: up to the colon */
        const char *colon = memchr(p, ':', hdr_end - p);
        if (!colon) return PARSE_ERROR;

        size_t name_len = colon - p;
        if (name_len >= MAX_HEADER_NAME) return PARSE_ERROR;

        http_header_t *h = &req->headers[req->header_count++]; 
        /*
        POST-increment current header count, then get pointer to the header struct where we will store the name and value of this header, and then store it. 
        */
        memcpy(h->name, p, name_len);
        h->name[name_len] = '\0';

        /* value: skip leading whitespace after the colon */
        p = colon + 1;
        while (p < hdr_end && *p == ' ') p++;

        size_t val_len = hdr_end - p;
        if (val_len >= MAX_HEADER_VAL) return PARSE_ERROR;
        memcpy(h->value, p, val_len);
        h->value[val_len] = '\0';

        p = hdr_end + 2; /* skip past this header's \r\n */
    }

    /* --- body --- */
    /* body starts immediately after the blank line (\r\n\r\n) */
    const char *body_start = header_end + 4;
    const char *buf_end    = buf + len; /* get one byte past the end of the buffer , marks the end of the buffer */

    const char *content_length_str = get_header(req, "Content-Length");
    if (content_length_str) {
        size_t expected = (size_t)atol(content_length_str); // what sender promised
        size_t available = buf_end - body_start; // how much body data we have in buffer
        req->body_len = available < expected ? available : expected; // use the smaller of the two to avoid reading past the buffer
    } else {
        req->body_len = 0;
    }

    req->body = req->body_len > 0 ? body_start : NULL; // if body_len is 0, set body to NULL to indicate no body

    return PARSE_OK;
}

/*
look up header case-insensitively and return pointer to value, or NULL if not found. 
also check that the header name in the request is the same length as the name we're looking for 
to avoid partial matches (e.g. "Host" and "Host-Extra"). 
*/
const char *get_header(const http_request_t *req, const char *name) {
    size_t name_len = strlen(name);
    for (int i = 0; i < req->header_count; i++) {
        if (strncasecmp_portable(req->headers[i].name, name, name_len) == 0 &&
            req->headers[i].name[name_len] == '\0') {
            return req->headers[i].value;
        }
    }
    return NULL;
}
