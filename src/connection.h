#ifndef CONNECTION_H
#define CONNECTION_H

/* registered with the event loop on the server fd; accepts and sets up new connections */
void conn_accept_cb(int fd, int events, void *udata);

#endif /* CONNECTION_H */
