#include <arpa/inet.h> /* for inet_ntoa() */
#include <netinet/in.h> /* for sockaddr_in */
#include <errno.h> 
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h> /* for socket(), bind(), listen(), accept() */
#include <unistd.h>  /* for close() */
#include "http_parser.h"
#include "router.h"

/*
signal handling logic:
crl+c sends SIGINT to the process which by default tells kernel to kill it, we override this using signaction() to replace this w my own function (handle_sigint).
In handle_sigint, we set a global variable g_running to 0, which is checked in the main loop. When g_running is set to 0, the main loop will break and the server will cleanly shut down by closing the server socket and exiting.

complete sequence is:
crtl+c, kernel sends SIGINT to process, which interrupts accept() syscall mid-block and causes it to return -1 with errno set to EINTR and runs handle_sigint() which sets g_running to 0, kernel returns control to main loop, which checks errno=EINTR and g_running and breaks out of the loop, then closes server socket and exits.
*/

/* set by SIGINT handler; volatile so compiler never caches it in a register ; sig_atomic_t is c standard type for atomic operations (CPU wont break up operations into multiple steps which could break) - int could work too but this is better*/
static volatile sig_atomic_t g_running = 1;

static void handle_sigint(int sig) { 
    /* sig is the signal number that was received, but we don't need it here, so we cast it to void to avoid unused parameter warnings. */
    (void)sig;
    g_running = 0;
}

#define PORT     8082
#define BACKLOG  10      /* max queued connections before accept() drains them */
#define BUF_SIZE 4096 /* size of buffer for reading from client */

static void handle_connection(int conn_fd) { /* conn_fd holds the connection file descriptor */
    char buf[BUF_SIZE]; /* buffer for reading data from client */
    ssize_t n = 0; /* signed integer type used for byte counts or object sizes that can also hold negative error values. */
    size_t total = 0;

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
        break;
    }

    if (n < 0) {
        perror("read");
    }
}

int main(void) {
    int server_fd;
    struct sockaddr_in addr; 
    /* struct sockaddr_in is the IPv4 socket address structure, containing the address family, port, IPv4 address, length, and padding bytes for use with internet-style socket APIs. */
    /* we r limiting ourselves to IPv4 for now*/
    /* AF_INET = IPv4, SOCK_STREAM = TCP */
    server_fd = socket(AF_INET, SOCK_STREAM, 0);
    if (server_fd < 0) {
        perror("socket");
        exit(EXIT_FAILURE);
    }

    /* without SO_REUSEADDR, restarting within ~1-4mins hits "address already in use" since OS keeps port in TIME_WAIT state to ensure that any delayed packets from the previous connection don't interfere with new connections. */
    int opt = 1;
    if (setsockopt(server_fd, SOL_SOCKET, SO_REUSEADDR, &opt, sizeof(opt)) < 0) { /* setsockopt() is used to set options on sockets. In this case, it sets the SO_REUSEADDR option */
        perror("setsockopt");
        exit(EXIT_FAILURE);
    }

    memset(&addr, 0, sizeof(addr));
    addr.sin_family      = AF_INET;
    addr.sin_addr.s_addr = INADDR_ANY;   /* bind to all interfaces */
    addr.sin_port        = htons(PORT);  /* host-to-network byte order since macos is little edian but network is big endian - i wonder why we have little and big endian? - TODO*/

    if (bind(server_fd, (struct sockaddr *)&addr, sizeof(addr)) < 0) { /*bind() is used to bind a socket to an address */
        perror("bind");
        exit(EXIT_FAILURE);
    }

    if (listen(server_fd, BACKLOG) < 0) { 
        /* listen() is used to mark the socket as a passive socket that will be used to accept incoming connection requests. After BACKLOG connections: starts rejecting new connection attempts. */
        /* listen() vs accept() : socket transitions from a "bound" state to a "listening" state VS moves pending connection from the queue to active connection*/
        /* kqueue is _ - TODO*/
        perror("listen");
        exit(EXIT_FAILURE);
    }

    struct sigaction sa = {0};
    sa.sa_handler = handle_sigint;
    sigaction(SIGINT, &sa, NULL);

    printf("Listening on port %d\n", PORT);

    /* single-connection loop for now — accept, echo, repeat */
    while (g_running) {
        struct sockaddr_in client_addr;
        socklen_t client_len = sizeof(client_addr);

        int conn_fd = accept(server_fd, (struct sockaddr *)&client_addr, &client_len);
        if (conn_fd < 0) {
            /* errno is a global int the kernel sets when a syscall fails to tell u why it failed. EINTR means interrupted by signal. we handle this to prevent perror from printing an error message */
            if (errno == EINTR) break; /* signal interrupted accept(), check g_running */
            
            perror("accept");
            continue;
        }

        printf("Connection from %s:%d\n",
               inet_ntoa(client_addr.sin_addr),
               ntohs(client_addr.sin_port));

        handle_connection(conn_fd);
        close(conn_fd);
        printf("Connection closed\n");
    }

    close(server_fd);
    return 0;
}

/* to quickly test it, we will use `nc` which is a raw tcp(and udp) protocol; it makes connection and pipes stdin to socket and socket response to stdout - deal w raw bytes only. ctrl+c stops it and is handled by our signal handler*/
