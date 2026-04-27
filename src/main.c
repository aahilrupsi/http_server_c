#include <arpa/inet.h> /* for inet_ntoa() */
#include <netinet/in.h> /* for sockaddr_in */
#include <errno.h>
#include <fcntl.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h> /* for socket(), bind(), listen(), accept() */
#include <unistd.h>  /* for close() */
#include "connection.h"
#include "event_loop.h"

static void handle_sigint(int sig) {
    (void)sig;
    el_stop();
}

#define PORT     8082
#define BACKLOG  10      /* max queued connections before accept() drains them */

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

    /* set non-blocking so accept() returns EAGAIN when no connection is waiting */
    int flags = fcntl(server_fd, F_GETFL, 0);
    fcntl(server_fd, F_SETFL, flags | O_NONBLOCK);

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
        perror("listen");
        exit(EXIT_FAILURE);
    }

    struct sigaction sa = {0};
    sa.sa_handler = handle_sigint;
    sigaction(SIGINT, &sa, NULL);

    if (el_init() < 0) exit(EXIT_FAILURE);
    el_add(server_fd, EL_READ, conn_accept_cb, NULL);

    printf("Listening on port %d\n", PORT);
    el_run();

    close(server_fd);
    return 0;
}

/* to quickly test it, we will use `nc` which is a raw tcp(and udp) protocol; it makes connection and pipes stdin to socket and socket response to stdout - deal w raw bytes only. ctrl+c stops it and is handled by our signal handler*/
