## Why

Trying out the finished file manager showed gaps against what Windows Explorer users expect. There is no way to see an item's details: type, size on disk, what is inside a drawer, or how full a drive is. Listings are re-sorted even when the user never asked. The menus are long, ungrouped lists. The treeview's "+" markers look basic next to Explorer's arrows and icons. The program also prints development reports on the CLI every time it starts and quits.

## What Changes

- **Properties card**: File menu "Properties..." (and the last context-menu item) opens a card for the selection or the shown location:
  - a volume shows its type, device, capacity, used and free space with a fill bar;
  - a drawer shows its size, size on disk, and a live count of the files and drawers beneath it;
  - a file shows its type, what opens it, location, size and size on disk (an archive member shows its packed size);
  - several items show combined totals.
- **Unsorted by default** (**BREAKING** for the old default of sorting by name with drawers first): listings appear in the order the filesystem returns them. Sorting starts only when the user picks a sort in the View menu or clicks a detail-view column header. A new "Unsorted" View item returns to filesystem order.
- **Grouped menus**: the menu bar becomes File / Edit / View / Help. Related commands are grouped with separator lines in the menus and in the context menu, as in a Windows context menu.
- **Explorer-style tree**: each node shows a drawn ">" (can expand) or "v" (expanded) marker and a small icon for its kind: computer, floppy, hard disk, RAM disk, drawer or archive.
- **Silent CLI**: a normal build prints nothing on start or quit, except a message when it cannot start. The volume list and memory reports stay available in a separate test build.

## Capabilities

### New Capabilities

(none)

### Modified Capabilities
- `filemanager-browsing`:
  - sorting is unsorted by default and started on demand;
  - tree nodes show expand markers and kind icons;
  - a Properties card reports item, drawer and volume details.
- `filemanager-operations`:
  - menus are grouped (File/Edit/View/Help) with separators in menus and the context menu;
  - the context menu gains Properties;
  - the program is silent on the CLI.

Both capabilities are introduced by the unarchived change `amiga-file-manager`. This change MUST be archived after it.

## Impact

- `amiga/filemanager`:
  - `fm_ui.c`: command table, menus, Properties, sort state;
  - `fm_dialog.c/.h`: popup separators, the card window;
  - `fm_tree.c`: node drawing;
  - `fm_pane.c/.h`: the unsorted mode;
  - `fm_ops.c/.h`: the drawer tally;
  - `fm_assoc.c/.h`: default-tool lookup;
  - `fm_provider.h`, `fm_amigados.c`, `fm_zip.c`: size on disk;
  - `main.c`: report gating.
- Build tooling:
  - `tools/make-adf.ps1 -Report` makes the test build with reports;
  - `tools/tests/t-props.ps1` is a new automated check.
- No new libraries. Everything stays within the KS1.3 / 512K baseline. KS2.0+ uses standard GadTools menu separators.
