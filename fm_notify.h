// fm_notify - follow changes other programs make to the drawer shown
// (change auto-refresh).
//
// dos.library V36+ file notification (StartNotify) for one location: the
// drawer the pane shows, or - inside an archive - the archive file. A
// burst of changes is gathered: fm_notify_due() turns 1 about half a
// second after the last change. On Kickstart 1.x, or a file system that
// cannot notify, nothing is watched and nothing changes.
#ifndef FM_NOTIFY_H
#define FM_NOTIFY_H

#include <exec/types.h>

int fm_notify_open(void);   // at startup; 0 = not available (fine)
void fm_notify_close(void); // at exit
ULONG fm_notify_sigmask(void); // add to the main loop's Wait

// Watch path ("" stops watching). The same location again keeps the
// request it has.
void fm_notify_watch(const char *path);

// Call after Wait(): handles the messages; 1 when changes have settled
// and the listing should be read again.
int fm_notify_due(void);

// Forget changes seen so far (the file manager's own operation just
// re-listed the drawer anyway).
void fm_notify_drop(void);

#endif
