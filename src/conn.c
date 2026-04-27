#include "conn.h"
#include <stdlib.h>

conn_t *conn_new(int fd) {
    conn_t *c = calloc(1, sizeof(conn_t));
    if (c) c->fd = fd;
    return c;
}

void conn_free(conn_t *conn) {
    free(conn);
}
