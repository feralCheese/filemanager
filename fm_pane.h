// fm_pane - the browse pane (task 3.3): icon / list / detail views of the
// current directory, streamed from the provider.
//
// Entries are read a few at a time from the event loop (fm_pane_step), so
// the pane fills progressively and stays usable while a slow floppy is
// read. They land in a fixed cache from FM_POOL_ENTRIES; a directory larger
// than the cache is handled as a sliding window that is re-streamed from
// the provider when the view scrolls outside it, so directory size is never
// bounded by memory (spec: "Listing a large directory on 512K").
#pragma once

#include <exec/types.h>
#include <intuition/intuition.h>
#include "fm_provider.h"

enum fm_view { FM_VIEW_ICONS, FM_VIEW_LIST, FM_VIEW_DETAILS,
	       FM_VIEW_LARGE }; // Large Icons: change large-icons-view
// FM_SORT_NONE: disk order, as the provider streams it (the default; the
// user starts sorting from a column header or the View menu).
enum fm_sort { FM_SORT_NAME, FM_SORT_SIZE, FM_SORT_DATE, FM_SORT_TYPE,
	       FM_SORT_NONE };

// Sorting (task 5.1): key, descending, drawers grouped first. Applies to a
// listing held completely in the cache; a larger directory stays in disk
// order and fm_pane_sort_skipped() reports it. "Type" ranks by protection
// bits: drawers, scripts (s), pure programs (p), other files.
void fm_pane_set_sort(int key, int reverse, int dirs_first);
// Set view and sort quietly, for the listing fm_pane_open is about to
// show (a folder's remembered view).
void fm_pane_config(int view, int key, int reverse, int dirs_first);
int fm_pane_sort_skipped(void);
// Detail-view column header under (x, y): FM_SORT_* or -1.
int fm_pane_header_hit(WORD x, WORD y);

// Carve the entry cache. Call once after fm_pool_init(). Returns 1 on success.
int fm_pane_init(void);

// Attach to a window: the pane area plus room for its scroller at the right
// edge. Call after OpenWindow and on every resize.
void fm_pane_layout(struct Window *win, WORD x, WORD y, WORD w, WORD h,
		    WORD font_w, WORD row_h);
// Detach (removes the scroller gadget) before the window closes.
void fm_pane_detach(void);

// Start listing path ("" = the computer: mounted volumes).
void fm_pane_open(const char *path);
// Read the shown drawer again in place (change auto-refresh): the scroll
// position, the selection (by name, for entries still there) and the
// cursor are kept; the new listing paints over the old one. Returns 0
// when there is nothing to re-list (results, still loading, the root).
int fm_pane_relist(void);
// Large Icons (change large-icons-view): load one visible entry's icon and
// repaint it; returns 1 if it did (call while idle), 0 when every visible
// entry has its icon (or another view is shown). fm_pane_icons_pending()
// says whether a step would do anything, without loading.
int fm_pane_icon_step(void);
int fm_pane_icons_pending(void);
// Select the entry called name (only it) once the listing now streaming
// in is complete, and scroll to it (change address-toolbar).
void fm_pane_select_when_loaded(const char *name);
// Read the next few entries if a listing is in progress. Returns 1 while
// more remain (the caller should keep calling between input events).
int fm_pane_step(void);

void fm_pane_set_view(int view);
void fm_pane_draw(void);

// Input. Keys (while the pane has focus): arrows move the cursor and
// select that item, Ctrl+arrows move the cursor only, Shift+Up/Down page,
// Space toggles the cursor item. Clicks: plain selects one, Ctrl toggles,
// Shift selects a range from the last clicked item, empty space clears.
// Both return 1 when handled (selection or view may have changed).
int fm_pane_key(UWORD rawkey, UWORD qualifier);
int fm_pane_click(WORD x, WORD y, UWORD qualifier);
void fm_pane_set_focus(int on); // shows/hides the keyboard cursor

// Selection (bitmap over directory positions, up to 4096 entries).
void fm_pane_select_all(void);
void fm_pane_select_none(void);
ULONG fm_pane_selected_count(void);
ULONG fm_pane_selected_bytes(void);
// Fills e for a single selected entry; returns 0 unless exactly one.
int fm_pane_selected_entry(struct fm_entry *e);
// Iterate the selection in directory order: start with *index = 0; fills e
// (name, size, prot, type) and advances *index. Returns 0 at the end.
// Entries outside the cache window are re-streamed when needed.
int fm_pane_next_selected(ULONG *index, struct fm_entry *e);
// Same, from the end: start with *index = fm_pane_count(). Use this for
// operations that remove entries from the listed directory (delete, move).
int fm_pane_prev_selected(ULONG *index, struct fm_entry *e);
// Hit testing for the context menu: item index at a window position or
// -1, whether it is selected, and whether a position is in the pane.
LONG fm_pane_item_at(WORD x, WORD y);
// What a listed item is, from the listing (no disk access): 1 drawer (or
// volume), 2 a file some provider browses (an archive), 0 another file,
// -1 not in the cached part of the listing.
int fm_pane_item_kind(ULONG index);
int fm_pane_is_selected(ULONG index);
int fm_pane_in_area(WORD x, WORD y);
// Scroller events (GADGETDOWN/GADGETUP/MOUSEMOVE). Returns 1 if handled.
int fm_pane_gadget(ULONG idcmp_class, APTR address);

// Drag & drop (task 4.5). fm_pane_drag_start marks a selected item under
// (x, y) with an "X" and returns 1 when a drag may follow; fm_pane_drag_
// move/cancel repaint the marker (change-only, like every other repaint).
LONG fm_pane_drag_origin(void);
// Rubber band: band_start on empty space (returns 1 when it began; Ctrl
// or Shift keep the selection and add to it), band_move for each
// MOUSEMOVE while the button is held (1 = the selection changed),
// band_end on release. The band scrolls the listing when the pointer is
// held above or below the pane (fm_pane_band_tick).
int fm_pane_band_start(WORD x, WORD y, UWORD qualifier);
int fm_pane_band_move(WORD x, WORD y);
// Every INTUITICKS while the band is on: with the pointer above or below
// the pane, scroll a row and extend the band (1 = the selection changed).
int fm_pane_band_tick(void);
void fm_pane_band_end(void);
int fm_pane_drag_start(WORD x, WORD y);
int fm_pane_drag_move(WORD x, WORD y); // 1 when the X changed cell
void fm_pane_drag_cancel(void);
// While dragging near the pane's top/bottom edge, scroll one row and
// return 1 so the caller can redraw (the listing keeps streaming under
// the pointer). 0 when the pointer is away from the edges.
int fm_pane_drag_scroll(WORD y);

// Search results (task 5.2): begin turns the pane into a result list for a
// search rooted at root; add appends one match (returns 0 once the shown
// list is full - the caller keeps counting). Rows show the path relative
// to the root. Any fm_pane_open ends results mode.
void fm_pane_results_begin(const char *root);
int fm_pane_results_add(const char *reldir, const struct fm_entry *e);
int fm_pane_in_results(void);
// Full path of the item at index (search results included).
int fm_pane_item_path(ULONG index, char *out);

// Listing state for the status line.
ULONG fm_pane_count(void);  // entries counted so far
int fm_pane_loading(void);  // 1 while still streaming
int fm_pane_error(void);    // FM_ERR_* of the last listing, 0 if none
UWORD fm_pane_capacity(void); // cache size in entries
