#include "event_loop.h"

#include <errno.h>
#include <stdio.h>
#include <string.h>
#include <sys/event.h>
#include <unistd.h>

#define MAX_FDS    1024 // maximum number of file descriptors we can track
#define MAX_EVENTS 64 // max number of events that the kernel will return from kevent() in one batch; we dont process in parrallel. 

typedef struct {
    el_cb_t cb;
    void   *udata;
    int     events; /* currently registered event mask */
} el_entry_t; 
/*
per fd record in the table[MAX_FDS]
tracks callback to invoke when this fd fires, the udata to pass to the callback and the bitmask(s) of events
*/

static int        kq      = -1; // the kqueue file descriptor
static int        running = 0; // event loop running flag; 1 running 0 signal to stop loop
static el_entry_t table[MAX_FDS]; //internal table of event loop mapping of el_entry_t structs indexed by fds


//initializes the event loop by creating a kqueue file descriptor and clearing the internal table.
int el_init(void) {
    kq = kqueue();
    if (kq < 0) { perror("kqueue"); return -1; }
    memset(table, 0, sizeof(table));
    return 0;
} 


int el_add(int fd, int events, el_cb_t cb, void *udata) { //called when we want to start watching a new fd for events. 
    if (fd < 0 || fd >= MAX_FDS) return -1;
    table[fd].cb     = cb;
    table[fd].udata  = udata;
    table[fd].events = events;

    struct kevent changes[2]; // we may have up to 2 events to register (read and write) for this fd
    int n = 0;
    /* udata points into the table so the event loop can find cb/udata on wakeup */
    if (events & EL_READ) 
        EV_SET(&changes[n++], fd, EVFILT_READ,  EV_ADD, 0, 0, &table[fd]); 
        /* EV_SET macro initializes a kevent structure with (fd), filter type, the action (EV_ADD to add the event), pointer to the user data (udata) */
    if (events & EL_WRITE)
        EV_SET(&changes[n++], fd, EVFILT_WRITE, EV_ADD, 0, 0, &table[fd]);
    return kevent(kq, changes, n, NULL, 0, NULL); 
    // registers events w kqueue ; takes the kqueue df, events to register, num events, and params for retrieving triggered events (NULL since we're not retrieving any events here)
}

/*
el_mod is called when we want to change what events we're watching for an existing fd.
compares the new events with the old events and constructs a list of changes to add or delete events as needed, then calls kevent() to apply those changes.
based on the 4 independent conditions we determine whether we need to add or delete read/write events and construct the changes array accordingly. 
if no change needed, we return 0 without calling kevent().
*/
int el_mod(int fd, int events) {
    if (fd < 0 || fd >= MAX_FDS) return -1;
    int old = table[fd].events;
    table[fd].events = events;

    struct kevent changes[4];
    int n = 0;
    if ((events & EL_READ)  && !(old & EL_READ)) // want it but dnt have it so add
        EV_SET(&changes[n++], fd, EVFILT_READ,  EV_ADD,    0, 0, &table[fd]);
    if ((events & EL_WRITE) && !(old & EL_WRITE)) // want it but dnt have it so add
        EV_SET(&changes[n++], fd, EVFILT_WRITE, EV_ADD,    0, 0, &table[fd]);
    if (!(events & EL_READ)  && (old & EL_READ)) // dont want it but have it so delete 
        EV_SET(&changes[n++], fd, EVFILT_READ,  EV_DELETE, 0, 0, NULL);
    if (!(events & EL_WRITE) && (old & EL_WRITE)) // dont want it but have it so delete
        EV_SET(&changes[n++], fd, EVFILT_WRITE, EV_DELETE, 0, 0, NULL);
    if (n == 0) return 0;
    return kevent(kq, changes, n, NULL, 0, NULL);
}
/*
for eg we have dealt w client req and have dispatch and response is in conn->wbuf 
and now we want to start watching for writability on the fd so we call el_mod(fd, EL_WRITE) to add the write event. 
once we have changed the filter, the event loop will wake up when the fd is writable and call the callback we 
registered for that fd with events set to EL_WRITE, allowing us to drain the response from conn->wbuf to the socket.
easy! we dont use el_del + el_add instead since we want to keep the same callback and udata, we just modify the events bitmask and 
call kevent() with the appropriate add/delete actions based on the diff between old and new events.
*/



int el_del(int fd) {
    if (fd < 0 || fd >= MAX_FDS) return -1;
    int old = table[fd].events;
    memset(&table[fd], 0, sizeof(table[fd]));

    struct kevent changes[2];
    int n = 0;
    if (old & EL_READ)  EV_SET(&changes[n++], fd, EVFILT_READ,  EV_DELETE, 0, 0, NULL);
    if (old & EL_WRITE) EV_SET(&changes[n++], fd, EVFILT_WRITE, EV_DELETE, 0, 0, NULL);
    if (n == 0) return 0;
    return kevent(kq, changes, n, NULL, 0, NULL);
}
/*
el_del is called when we want to stop watching an fd entirely, such as when a client connection is closed.
it checks which events we were previously watching for and constructs a list of delete actions for those events, then calls kevent() to apply those deletions. 
it also clears the entry in the internal table for that fd to remove the callback and user data references.
*/

void el_stop(void) {
    running = 0;
}
// will cause the while loop in el_run() to exit on the next iteration.


/*
el_run is the main loop of the event loop. continuously waits for events and calls the registered callback until el_stop()
*/
void el_run(void) {
    running = 1;
    struct kevent events[MAX_EVENTS];

    while (running) {
        int n = kevent(kq, NULL, 0, events, MAX_EVENTS, NULL);
        if (n < 0) {
            if (errno == EINTR) continue; /* signal interrupted; recheck running */
            perror("kevent");
            break;
        }
        for (int i = 0; i < n; i++) {
            el_entry_t *e = (el_entry_t *)events[i].udata;
            if (!e || !e->cb) continue; /* fd was closed mid-batch */
            int fd = (int)events[i].ident;
            int ev = (events[i].filter == EVFILT_READ) ? EL_READ : EL_WRITE;
            e->cb(fd, ev, e->udata);
        }
    }
    close(kq);
    kq = -1;
}

/*
EVFILT_READ and EVFILT_WRITE are the filter types for read and write events in kqueue. when we call kevent() to wait for events, it fills the events array with the triggered events, and we can check the filter field of each event to determine if it's a read or write event and set our own bitmask accordingly before calling the callback.
*/