# Design: Follow disks being inserted and removed

## Decisions

### D1: Intuition's disk events, not polling
IDCMP_DISKINSERTED/IDCMP_DISKREMOVED reach every window that asks (KS1.x
and up; Workbench uses the same input events). Polling the DOS list on a
timer all the time was rejected: wake-ups and work on a 7 MHz machine for
an event that is announced anyway.

### D2: Follow-up checks after each event
The DOS volume node for a new disk exists only once its filesystem has
read the disk, which can be after the event. fm_volwatch sends a
timer.device request (UNIT_VBLANK, a hand-built reply port as fm_clip
does - no CreateMsgPort on 1.3) and checks again every 0.5 s for 5 s after
the last event; its signal is part of the main loop's Wait, so this also
works with the window inactive (IntuiTicks would not). IDCMP_ACTIVEWINDOW
re-checks too, catching volumes mounted elsewhere meanwhile.

### D3: Merge only the root level
`fm_tree_refresh_volumes()` runs the existing `load_volumes()` merge
(mounted volumes = DOS list entries with a handler task) and reports what
appeared/vanished; no directory is re-read, so other expanded branches
and the pane's listing are untouched. The tree already moves its
selection to the parent when the selected branch is removed; that is the
signal to move the pane to the computer root (`navigate()`). Checks wait
while a drag, rubber band or divider move is in progress.

### D4: Walk the DOS list from its current head
DOS links a newly mounted volume in at the head of the device list and
unlinks (and may free) a removed one. `fm_doslist_find()` therefore reads
the head from DosInfo afresh, under Forbid, before every walk; it used to
cache the first node, which hid inserted disks and could walk freed memory
after an eject. With that, KS1.3's filesystem needs no help: it mounts an
inserted floppy by itself, so nothing is probed or read.

## Risks / Trade-offs

- [Event before mount] -> the follow-up checks; a filesystem that takes
  longer than 5 s to mount a disk shows up at the next event, window
  activation or Update.
- [Modal dialogs] the drawer picker keeps the volume column it read when
  it opened; the main window catches up when the dialog closes.

## Open Questions

None.
