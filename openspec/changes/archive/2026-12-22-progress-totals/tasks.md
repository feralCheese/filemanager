# Tasks: Correct progress totals for drawers

## 1. Implementation

- [x] 1.1 `fm_progress_counting`/`fm_progress_totals` (fm_progress), `no_items` in `struct fm_progress` used by fm_op_move's delete half (fm_ops), counting pass and per-entry snapping in run_batch (copy, move, create archive), run_delete and cmd_paste (fm_ui). Verify: all CPU builds clean.

## 2. Verification (stock A500, KS1.3, 512K)

- [x] 2.1 Copy of two drawers (C, LhaTest) into a new drawer: "Counting: 8 items, 16K" -> "2 of 19 items, 1.9K of 72K" ... "11 of 19 items, 49K of 72K", "Copied 2 of 2" (19 items and 73256 bytes are right).
- [x] 2.2 Same-volume move of that drawer (20 items): counting reaches "20 items, 72K", one rename, "Moved 1 of 1".
- [x] 2.3 Cross-volume move Workbench1.3:Prefs -> FILEMANAGER:S and back: "0 of 9 items, 61 bytes of 58K" ... "9 of 9 items, 58K of 58K" both ways, never above the totals; the disk's free space restored.
- [x] 2.4 Delete of the 20-item drawer: "Counting ..." -> "0 of 20 items" ... "17 of 20 items", "Deleted 1 of 1", free space back to 547K.
