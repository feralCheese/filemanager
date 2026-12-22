# Tasks: Follow disks being inserted and removed

## 1. Implementation

- [x] 1.1 `fm_tree_refresh_volumes()` (root-level merge reporting added/removed names and a moved selection).
- [x] 1.2 `fm_volwatch.c/h`: timer.device follow-up checks after disk events.
- [x] 1.3 `fm_ui.c`: IDCMP_DISKINSERTED/DISKREMOVED/ACTIVEWINDOW, `volume_check()` (tree redraw, status line, pane to the computer root when its volume went away; deferred during drags).
- [x] 1.4 Harness: `Eject-Floppy`/`Insert-Floppy` in tools/uae-input.ps1 (WinUAE's Shift+End+Fn / End+Fn).
- [x] 1.5 `fm_doslist.c`: re-read the DOS list head from DosInfo before every walk instead of caching the first node (a mounted volume is linked in at the head, so a cached head hid new volumes and, after an eject, could start the walk at the freed old node).

## 2. Verification

- [x] 2.1 KS1.3 stock A500: eject DF1 while the pane shows it -> tree drops Workbench1.3:, pane goes to the computer root, "Disk removed: Workbench1.3:", no requester.
- [x] 2.2 KS1.3: insert DF1 -> "Disk inserted: Workbench1.3:" and the volume back in the tree within ~2 s, no disk access needed (the earlier failure was the cached list head, 1.5); two eject/insert cycles in a row.
- [x] 2.3 KS3.2 (A1200-KS32): two eject/insert cycles, no requester.
- [x] 2.4 030 build (FM-A500-030, KS1.3) and 060 build (FM-A4000-060, KS3.1): eject/insert OK. KS1.3 with FILEMANAGER: expanded in the tree and FILEMANAGER:LhaTest in the pane: both stay as they were while DF1 is ejected and reinserted.
