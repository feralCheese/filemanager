// fm_progress - progress dialog for batch operations (task 4.1).
//
// A small window on the Workbench screen showing the operation, the item
// being processed, a bar for that item, "N of M items" and an overall bar,
// with a Cancel gadget (Esc also cancels). It plugs into the fm_progress
// update hook of fm_ops, so every operation gets it the same way:
//
//     struct fm_progress pr;
//     fm_progress_begin(&pr, win, "Copying", items, bytes);
//     ... fm_op_copy(src, dst, &pr) for each item ...
//     fm_progress_end(&pr);
//
// Cancelling makes the hook return nonzero; fm_ops then stops, removes the
// partially written file and keeps the completed ones (spec).
#pragma once

#include "fm_ops.h"

struct Window;

// Clear *pr, open the dialog and attach it as pr's update hook. items and
// bytes are the caller's totals (0 = unknown); the overall bar uses bytes
// when known, otherwise items. If the window cannot be opened the
// operation still runs, just without a dialog. Returns 1 if it opened.
// parent gets the keyboard back when the dialog closes (may be 0).
int fm_progress_begin(struct fm_progress *pr, struct Window *parent,
		      const char *title,
		      ULONG items_total, ULONG bytes_total);

// Counting phase, before the operation starts: show "Counting: N items,
// X" (bytes 0 = not shown). Returns 1 if the user cancelled.
int fm_progress_counting(struct fm_progress *pr, ULONG items, ULONG bytes);

// The totals, once counted: every file and drawer the operation will
// process (fm_ops counts each as one item) and the bytes of its files.
void fm_progress_totals(struct fm_progress *pr, ULONG items, ULONG bytes);

// Close the dialog (safe to call when begin failed).
void fm_progress_end(struct fm_progress *pr);

// 1 if the user pressed Cancel/Esc during the last operation.
int fm_progress_cancelled(void);
