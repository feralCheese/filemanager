# Design: Correct progress totals for drawers

## Decisions

### D1: Count first, with the walker the Properties card uses
`fm_tally` already walks a drawer step by step (depth 6, archives as
files). Before a batch, the UI walks each source entry with it and keeps
each entry's share (items, bytes) in a small array (fm_mem_alloc, freed at
the end); the dialog shows "Counting: N items, X" after every step and
polls Cancel. Alternative: show the selection's numbers only - rejected:
the user reads the counts as the operation's size. Alternative: count
lazily as the copy goes - rejected: no total to measure against.

### D2: Snap to the expected running total after each source entry
fm_ops counts per file and drawer, but some paths do not: a same-volume
move is one rename; icons travelling along (Workbench drops) add items;
skipped entries (paste of something that exists) do nothing. After each
source entry the counters are set to the sum of the shares so far, so the
display always ends at the totals and never passes them. Deletes and
moves walk the pane selection backwards: the share is looked up in
counting (forward) order.

### D3: A move's delete half counts nothing
`struct fm_progress` gains `no_items`; fm_op_move sets it around the
fm_op_delete that removes the originals after a cross-volume copy.

## Risks / Trade-offs

- [Counting costs a directory walk] -> on a floppy a few seconds for a
  large tree, shown and cancellable; file data is not read.

## Open Questions

None.
