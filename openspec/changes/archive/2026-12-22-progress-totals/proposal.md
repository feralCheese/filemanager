# Proposal: Correct progress totals for drawers

## Why

UAT on the user's A500/030 (2026-12-22): packing a selection with drawers
into an LHA archive showed "17 of 11 items, 31M of 4.5M" - and copies did
the same. The progress totals were the selection itself (a drawer = one
item of 0 bytes) while fm_ops counts every file and drawer it processes
and every byte it copies. Moves counted a cross-volume item twice (copy,
then delete) and a same-volume drawer once (one rename).

## What Changes

- Copy, move, delete, paste and archive creation count what they will
  process before they start: every file and drawer below the selection
  and the bytes of its files. The progress dialog shows "Counting: N
  items, X" meanwhile and can be cancelled.
- The counts then run against those totals and finish at exactly them:
  after each selected entry the counters are set to its share (a renamed
  drawer completes at once); the delete half of a cross-volume move no
  longer counts its items a second time.

## Capabilities

### Modified Capabilities

- `filemanager-operations`: "Progress dialogs for batch operations" -
  overall progress counts the contents of drawers.

## Impact

`fm_progress.c/h` (counting display, totals), `fm_ops.c/h` (`no_items`
during a move's delete half), `fm_ui.c` (counting pass with `fm_tally`,
per-entry snapping in run_batch, run_delete, cmd_paste). No format or
preference changes.
