#include "connection.h"
#include "conn.h"
#include "event_loop.h"
#include "http_parser.h"
#include "router.h"

#include <arpa/inet.h>
#include <errno.h>
#include <fcntl.h>
#include <netinet/in.h>
#include <stdio.h>
#include <string.h>
#include <unistd.h>

// forward declaration of the cb that will handle I/O for a client connection
static void conn_io_cb(int fd, int events, void *udata); 

/*
    helper function to close a client connection, removing it from the event loop
*/
static void conn_close(conn_t *conn) {
    el_del(conn->fd); // stop watching this fd
    close(conn->fd); // close socket ; release os resources
    conn_free(conn); // free heap 
}

/*
    callback function for handling incoming connections on the server socket
*/
void conn_accept_cb(int server_fd, int events, void *udata) {
    /* we don't care about events or udata here since we know this callback is only registered 
    for the server fd and doesn't need extra data
    */
    (void)events; 
    (void)udata; 

    struct sockaddr_in client_addr; 
    /* struct sockaddr_in is the IPv4 socket address structure, containing the address family, port, IPv4 address, length, and padding bytes for use with internet-style socket APIs. */
    socklen_t len = sizeof(client_addr); 
    int conn_fd = accept(server_fd, (struct sockaddr *)&client_addr, &len); //turns incoming tcp connection into a socket fd we can read/write to and fills in client ip and port info.
    if (conn_fd < 0) {
        if (errno != EAGAIN && errno != EWOULDBLOCK) perror("accept"); // there errno(s) are when a non blocking syscall cant complete immediately (but isnt an error). for read this could mean the client has sent all data and there is no more to read. for write it could mean send buffer is full and instead of blocking sleep, it returns this so we stop draining wbuf and return to event loop. both codes are the same for accept() on POSIX.
        return;
    }

    int flags = fcntl(conn_fd, F_GETFL, 0); // get current flags for the new connection socket
    fcntl(conn_fd, F_SETFL, flags | O_NONBLOCK); // set to non-blocking mode
    conn_t *conn = conn_new(conn_fd); // heap allocates conn_t which stores state for this fd, icluding the read/write buffers (rbuf, wbuf) and how much of them is filled and keep-alive. we will pass this conn_t* as udata to the event loop so we can access it in the callback when this fd is ready for I/O.
    if (!conn) { close(conn_fd); return; }

    el_add(conn_fd, EL_READ, conn_io_cb, conn); // register this fd with the event loop to watch for readability, and specify conn_io_cb as the callback to invoke when it's ready, passing our conn_t* as udata so we can access it in the callback.

    printf("Connection from %s:%d\n",
           inet_ntoa(client_addr.sin_addr),
           ntohs(client_addr.sin_port));
}

/*
handles both read and write events. fd readable: reads incoming data into rbuf, tries to parse HTTP request, on success: dispatches to the router. if there's a response to send, it switches to watching for writability. when the fd is writable, it drains the write buffer to the socket until it's all sent, then either goes back to reading for the next request (if keep-alive) or closes the connection.
*/
static void conn_io_cb(int fd, int events, void *udata) {
    conn_t *conn = (conn_t *)udata;

    // READ
    // if fd is ready for reading, we read from it and try to parse an HTTP request. if we get a complete request, we dispatch it to the router which will fill wbuf with the response and set wbuf_len. then we switch to watching for writability so we can send the response back to the client. 
    if (events & EL_READ) { 
        ssize_t n = read(fd, conn->rbuf + conn->rbuf_len,
                         RBUF_SIZE - conn->rbuf_len - 1); //reads in rbuf starting from the end of current data (so we skip what's already in wbuf), leaving space for null terminator. returns number of bytes read or -1 on error.

        
        // if n == 0 client closed connection if n < 0 is error and errno is either one of these non blocking syscalls we just return. else, actual error and we close connection.                 
        if (n <= 0) {
            if (n < 0 && (errno == EAGAIN || errno == EWOULDBLOCK)) return;
            printf("read error or client closed connection: %d\n", errno);
            conn_close(conn);
            return;
        }
        conn->rbuf_len += (size_t)n; // advance pointer to end of our buffer (where next data will be read)

        http_request_t req;
        parse_result_t result = parse_request(conn->rbuf, conn->rbuf_len, &req); // try and parse request we have j read into rbuf, if parsing fails we handle it below otherwise if it's incomplete we return for now and wait for more data

        if (result == PARSE_INCOMPLETE || result == PARSE_BODY_INCOMPLETE) return; // incomplete request, go back to event loop and wait for more data

        if (result == PARSE_OK) {
            const char *conn_hdr = get_header(&req, "Connection"); // keep alive header?
            conn->keep_alive = (conn_hdr && strcmp(conn_hdr, "keep-alive") == 0) ? 1 : 0;
            dispatch(&req, conn); // handoff to router so handler function can we called and will write response into wbuf and advances wbuf_len.
        } else { // parsing failed (bad request). write 400 and close connection (we set keep_alive to 0 so the outer logic will close after draining)
            conn->keep_alive = 0;
            const char *bad = "HTTP/1.1 400 Bad Request\r\nContent-Length: 11\r\nConnection: close\r\n\r\nBad Request";
            size_t blen = strlen(bad);
            if (blen <= WBUF_SIZE) {
                memcpy(conn->wbuf, bad, blen);
                conn->wbuf_len = blen;
            }
        }

        // if wbuflen>0 then we have data to send back and so we switch to writing. the event loop will call conn_io_cb again when fd is writable. otherwise if !keep_alive (sent 400, or client sent connection close) we close connection.
        if (conn->wbuf_len > 0) {
            el_mod(fd, EL_WRITE); /* switch event from EL_READ to EL_WRITE */
        } else if (!conn->keep_alive) {
            conn_close(conn);
        }
    }

    // WRITE
    // if fd is ready for writing, we write from wbuf to the socket until it's all sent, then either go back to reading for the next request (if keep-alive) or close the connection.

    if (events & EL_WRITE) {
        while (conn->wbuf_off < conn->wbuf_len) { // loop until write buffer is empty
            ssize_t w = write(fd, conn->wbuf + conn->wbuf_off,
                              conn->wbuf_len - conn->wbuf_off); // try to send remaining data in wbuf to the socket
            if (w < 0) { // if write failed
                if (errno == EAGAIN || errno == EWOULDBLOCK) return; // non blocking syscall cant complete immediately (but isnt an error).
                conn_close(conn); // actual error and we close connection
                return;
            }
            conn->wbuf_off += (size_t)w; // advance pointer to end of our buffer (where next data will be read)
        }

        // if all data sent, reset wbuf indices to 0 so next read starts from beginning of rbuf (we reuse the same buffer for the next request) and then switch to reading. 
        conn->wbuf_len = 0;
        conn->wbuf_off = 0;

        
        if (conn->keep_alive) {
            conn->rbuf_len = 0; /* reset read buffer for next request */
            el_mod(fd, EL_READ);
        } else {
            conn_close(conn);
        }
    }
}
