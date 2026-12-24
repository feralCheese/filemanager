// fm_dragimg - the picture that follows the pointer during a drag (change
// drag-feedback).
//
// One document (one entry) or a stack of three with the number of entries
// (several), and a "+" box when the drop would copy. A hardware sprite of
// its own, moved along with the pointer: the user's pointer itself is left
// alone. Sprite 1 is used - it shares the pointer's three colours, so the
// picture needs no palette change; when it is taken, there is no picture
// (the status line still says what a drop would do).
#ifndef FM_DRAGIMG_H
#define FM_DRAGIMG_H

#include <exec/types.h>
#include <intuition/intuition.h>

// Show (or update) the picture on w's screen next to the pointer. The
// sprite image is rebuilt only when count or copy change.
void fm_dragimg_show(struct Window *w, ULONG count, int copy);
// Follow the pointer (call on each MOUSEMOVE while shown).
void fm_dragimg_move(struct Window *w);
// Remove the picture and give the sprite back.
void fm_dragimg_hide(void);
// Release the image's chip memory (at exit).
void fm_dragimg_free(void);

#endif
