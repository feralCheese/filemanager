# Proposal: Follow disks being inserted and removed

## Why

The tree lists the mounted volumes when the file manager starts and when
the user asks for Update. A floppy inserted or ejected afterwards is not
reflected: an ejected disk stays in the tree (selecting it then asks for
the missing disk), a newly inserted one is missing until Update. The Amiga
reports these changes to every window that asks for them
(IDCMP_DISKINSERTED / IDCMP_DISKREMOVED, all Kickstarts), so the file
manager can follow them like Workbench does.

## What Changes

- The main window receives disk insertion/removal events and merges the
  volume list into the tree's root level: new volumes appear, removed ones
  disappear (with their expanded branch), others are untouched. Reading
  the DOS volume list touches no disk.
- Because a new volume enters the DOS list only after its filesystem has
  read the disk, the volumes are checked again every half second for a
  few seconds after each event (timer.device), also while the window is
  inactive; returning to the window also re-checks.
- If the pane shows a location on a disk that went away, it moves to the
  computer root, so nothing asks for the missing disk. The status line
  says "Disk inserted: NAME:" / "Disk removed: NAME:".

## Capabilities

### New Capabilities

(none)

### Modified Capabilities

- `filemanager-browsing`: new requirement "Disk insertion and removal".

## Impact

New `fm_volwatch.c/h` (timer.device follow-up checks); `fm_tree.c/h`
(`fm_tree_refresh_volumes`); `fm_ui.c` (IDCMP flags, `volume_check`).
Test harness: `tools/uae-input.ps1` gains WinUAE's disk shortcuts
(`Eject-Floppy`, `Insert-Floppy`).
