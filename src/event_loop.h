#ifndef EVENT_LOOP_H
#define EVENT_LOOP_H

#define EL_READ  0x1 // bitmask to indicate that the file descriptor is ready for reading.
#define EL_WRITE 0x2 // bitmask to indicate that the file descriptor is ready for writing.

/* callback invoked when fd is ready; events is EL_READ or EL_WRITE */
typedef void (*el_cb_t)(int fd, int events, void *udata);
// el_cb_t is a function pointer type that defines the signature of the callback function that will be invoked when a file descriptor is 
// ready for reading or writing. The callback function takes three parameters: the file descriptor (fd), an integer representing the events (events), 
// and a void arbitrary pointer to user data (udata).

int  el_init(void);
int  el_add(int fd, int events, el_cb_t cb, void *udata);
int  el_mod(int fd, int events); /* change watched events; keeps existing cb/udata */
int  el_del(int fd);
void el_run(void);
void el_stop(void);

/*
How it's used:
  When you call el_add(fd, EL_READ, my_callback, conn) (see event_loop.h:11), you're saying "when fd is readable, call my_callback(fd, EL_READ, conn)." The void *udata is the mechanism for passing your conn_t* through the event loop without the loop needing to know what it is — that's the classic C way of doing what generics do in other languages.
*/

#endif /* EVENT_LOOP_H */
