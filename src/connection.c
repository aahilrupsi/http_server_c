#include "connection.h"
#include "http_parser.h"
#include "router.h"

#include <stdio.h>
#include <string.h>
#include <unistd.h>

#define BUF_SIZE 4096 /* size of buffer for reading from client */

void handle_connection(int conn_fd) { /* conn_fd holds the connection file descriptor */
    int keep_alive = 1;

    while (keep_alive) {
        char buf[BUF_SIZE]; /* buffer for reading data from client */
        ssize_t n = 0; /* signed integer type used for byte counts or object sizes that can also hold negative error values. */
        size_t total = 0;
        keep_alive = 0; /* default: close after this request unless client requests otherwise */

        /* accumulate bytes until parse_request signals we have a complete request */
        while (total < BUF_SIZE - 1) {
            n = read(conn_fd, buf + total, BUF_SIZE - 1 - total); /* read BUF_SIZE - 1 - total bytes into buf starting at offset total from the conn_fd*/
            if (n <= 0) break;
            total += (size_t)n;

            http_request_t req;
            parse_result_t result = parse_request(buf, total, &req);
            if (result == PARSE_INCOMPLETE) continue; /* restart loop to read more data */

            if (result == PARSE_OK) {
                dispatch(&req, conn_fd);
                const char *conn_hdr = get_header(&req, "Connection");
                if (conn_hdr && strcmp(conn_hdr, "keep-alive") == 0) {
                    keep_alive = 1;
                }
            } else {
                const char *bad_req = "HTTP/1.1 400 Bad Request\r\nContent-Length: 11\r\nConnection: close\r\n\r\nBad Request";
                size_t len = strlen(bad_req);
                ssize_t sent = 0;
                /* write() may send fewer bytes than requested; loop until all sent */
                while ((size_t)sent < len) {
                    ssize_t w = write(conn_fd, bad_req + sent, len - (size_t)sent);
                    if (w < 0) { perror("write"); return; }
                    sent += w;
                }
            }
            break; /* request handled; outer loop checks keep_alive */
        }

        if (n < 0) {
            perror("read");
            return;
        }
    }
}
