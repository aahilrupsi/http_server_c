#ifndef CONN_H
#define CONN_H

#include <stddef.h>

#define RBUF_SIZE 4096
#define WBUF_SIZE 8192

/* conn_t is a structure representing a single client connection, containing all the necessary state for handling HTTP requests and responses. 
per-connection state; heap-allocated so it persists across event loop wakeups */
typedef struct {
    int    fd;
    int    keep_alive;
    char   rbuf[RBUF_SIZE]; /* accumulates incoming bytes until request is complete */
    size_t rbuf_len;
    char   wbuf[WBUF_SIZE]; /* response bytes waiting to be drained to the socket */
    size_t wbuf_len;
    size_t wbuf_off;        /* how far into wbuf we have sent so far */
} conn_t;

conn_t *conn_new(int fd);
void    conn_free(conn_t *conn);

#endif /* CONN_H */

