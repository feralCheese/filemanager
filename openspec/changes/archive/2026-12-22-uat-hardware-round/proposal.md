## Why
The first real-hardware run (A500 + TK68030, KS3.2) and two rounds of user acceptance testing in WinUAE showed several faults and gaps:
- A Guru 8700 0004 when the 68030 build was started from Workbench.
- A Computer card that took minutes to open, froze the mouse and reported a 1 GHz processor.
- Sizes shown only in kilobytes.
- Copy To and Move To with no way to choose a drawer.
- No About card, no delete from the tree, a confusing drag marker, and a pane that redrew several times.

Users also asked for Explorer behaviours the program lacked:
- rubber-band selection;
- a resizable layout with a movable divider;
- remembered folder views;
- horizontal scrolling;
- dragging between File Manager windows and to and from Workbench drawers;
- a wait pointer during long work.

## What Changes
- **Workbench start**: File Manager takes and replies to the Workbench start-up message. Start-up problems appear in a console window when there is no CLI.
- **Computer card**: it no longer measures processor speed, so it opens at once. Speed is dropped from the requirements.
- **Sizes**: shown as bytes, K, M or G.
- **Status area**: a separator line sits above the status lines.
- **Copy To / Move To**: these open a drawer picker. It has a column of volumes, a typed-path field, Parent, OK and Cancel.
- **About and Keys cards**: the Help menu opens an About card with name, version and build, and a Keys card.
- **Tree menu**: each tree node has a context menu. It offers Open, Cut, Copy, Paste, Copy To, Move To, Rename, Delete, New Drawer, CLI Here and Properties, as they apply.
- **Context menus**: they leave out commands that do not apply, and drop separators for empty groups. Right-Amiga shortcuts no longer open a context menu.
- **Rubber band**: dragging from empty pane space draws a rubber band. It scrolls the pane when the pointer passes its edge.
- **Drag marker**: dragged entries show a dotted outline, not a crossed box.
- **Drop rules**: dropping on a drawer, archive or tree node copies or moves into it. Dropping anywhere else does nothing.
- **Pane drawing**: the pane draws once, without clearing first. Details view scrolls sideways when its columns do not fit.
- **Tree**: rows have more space on tall screens, capped so large screens stay compact. The tree scrolls sideways.
- **Layout**: the window resizes responsively. The tree/pane divider can be dragged, and its position is remembered.
- **Folder memory**: view, sort, direction and grouping are remembered per folder, for the 20 most recent folders.
- **Between windows**: several File Manager windows can run at once, and entries can be dragged between them.
- **With Workbench**: entries can be dragged between File Manager and Workbench drawer windows in both directions. Workbench is told to update its drawers.
- **Open**: double-click opens drawers and archives in the pane. On Workbench 3.5+ files open through Workbench; otherwise the existing association rules apply. CLI Here starts NewShell on 2.0+.
- **Wait pointer**: it shows during long operations, redraws and card loading.
- **No system requesters**: optional libraries are opened without system requesters.
- **Smaller executables**: symbols are stripped, link-time optimisation runs as one partition, and shared text and division helpers are used. None of these costs speed.
- **Install**: an install script and a folder-style Workbench tool icon are provided for SYS:Tools.

## Capabilities
### New Capabilities
None.

### Modified Capabilities
- `filemanager-browsing`: status bar, browse pane views, treeview navigation and the Properties card change. Adds human-readable sizes, resizable layout, per-folder view memory, the wait pointer, and the About and Keys cards.
- `filemanager-operations`: core operations, selection model, menus and drag and drop change. Adds dragging between File Manager windows, dragging with Workbench, Workbench start, and no system requesters for optional libraries.
- `filemanager-providers`: runtime enhancement covers the Workbench features found on 2.0+ and 3.5+.

## Impact
- Code in `amiga/filemanager`:
  - New modules: `fm_str`, `fm_ipc`, `fm_wb`, `fm_version.h`.
  - Main changes: `main.c`, `fm_ui.c`, `fm_pane.c`, `fm_tree.c`, `fm_dialog.c`, `fm_hw.c`, `fm_size.c`, `fm_prefs.c`, `fm_sys.c`, `fm_shell.c`, `fm_assoc.c`, `fm_clip.c`.
- Tools: `tools/wbrun`, `tools/make-icon.py`, the `out/install-fm` script, and the `FM-A500-K32-030HD.uae` test configuration.
- The test harness stops only its own WinUAE instances.
- Prefs file gains `SPLIT=` and `FOLDER=` lines.
- Executable sizes: 68000 121,000 bytes, 68030 251,320 bytes, 68060 249,268 bytes.
