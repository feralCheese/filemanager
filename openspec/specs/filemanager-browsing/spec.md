# filemanager-browsing Specification

## Purpose
Defines how users navigate the Amiga filesystem in the file manager: the volume/directory treeview, browse pane views, sorting, status information, and streaming search.

## Requirements

### Requirement: Treeview navigation from computer root
The file manager SHALL present a directory treeview whose root node represents the computer. The root SHALL have child nodes for every mounted volume, enumerated from AmigaDOS device lists, and expandable child nodes for directories beneath each volume. Selecting a tree node SHALL make that directory the current directory shown in the browse pane.

On screens taller than 300 lines, tree rows SHALL have extra spacing, centred on the label. The spacing SHALL be capped at eight pixels so that large RTG screens stay compact. When labels are wider than the tree, the tree SHALL offer a horizontal scroller.

#### Scenario: Volumes enumerated at startup
- **WHEN** the file manager starts on a system with DH0: and DF0: mounted
- **THEN** the treeview shows a computer root node with child nodes for both volumes

#### Scenario: Selecting a tree node navigates
- **WHEN** the user expands a volume node and clicks a directory node
- **THEN** the browse pane displays that directory's contents

#### Scenario: Refreshing a volume
- **WHEN** the user requests a refresh of an expanded node (via menu or context menu)
- **THEN** the node's children are re-read from the filesystem and the tree updated

#### Scenario: Interlaced screen
- **WHEN** the file manager runs on a high-resolution interlaced PAL screen
- **THEN** tree rows are spaced further apart than on a 256-line screen, and the gap does not exceed eight pixels

#### Scenario: Deep tree wider than the panel
- **WHEN** expanded labels extend past the right edge of the tree
- **THEN** a horizontal scroller appears and scrolls the tree sideways

### Requirement: Browse pane views
The browse pane SHALL support three display modes for the current directory:
- icon view: files and directories shown as icons with labels;
- plain list view: names only;
- detail view: name plus size, date, and protection bits per entry.

The display mode SHALL be switchable via the View menu, and SHALL be remembered per folder as described in "Per-folder view memory".

The pane SHALL draw a listing once, repainting entries in place, without first clearing the whole pane. Detail view SHALL scroll sideways with a horizontal scroller when its columns are wider than the pane.

#### Scenario: Switching to detail view
- **WHEN** the user selects the detail view mode
- **THEN** each entry in the pane shows its name, size, date, and protection bits

#### Scenario: Icon view on a system without rich icon resources
- **WHEN** the file manager runs on a stock A500 with only basic system icon resources
- **THEN** icons are displayed using the fallback icon set bundled or drawn by the program, without failing

#### Scenario: Opening a folder draws once
- **WHEN** the user opens a folder
- **THEN** its entries are drawn once and the pane does not clear and redraw again

#### Scenario: Narrow window in detail view
- **WHEN** the window is too narrow for every detail column
- **THEN** a horizontal scroller appears beneath the pane and scrolls the columns and their header together

### Requirement: Directory entry listing is streamed
The file manager SHALL list directory contents without requiring the entire directory listing to fit in memory at once; entries SHALL be read incrementally and displayed as they become available.

#### Scenario: Listing a large directory on 512K
- **WHEN** the user opens a directory containing more entries than available memory
- **THEN** the pane still displays entries progressively and remains usable

### Requirement: Sorting
The browse pane SHALL show entries unsorted by default, in the order the provider returns them, and SHALL NOT reorder a listing until the user asks for a sort. The user SHALL be able to sort by name, size, date, or protection-bit-based type, in ascending or descending order. A sort SHALL start from the View menu or by activating a detail-view column header. While a sort is active, directories SHALL be grouped separately from files unless the user turns grouping off. The View menu SHALL offer an "Unsorted" choice that returns the listing to provider order. The menu SHALL always show the active sort, direction and grouping, including a sort started from a header.

#### Scenario: Listing is unsorted by default
- **WHEN** the user opens a directory without having chosen a sort
- **THEN** entries appear in the order the filesystem returns them and no column header shows a sort mark

#### Scenario: Sort by size
- **WHEN** the user activates the size column in detail view
- **THEN** entries are reordered by file size, smallest first, and the column indicates the sort direction

#### Scenario: Reversing a header sort
- **WHEN** the user activates the same column header again
- **THEN** the order reverses, the column mark shows the new direction, and the View menu shows that sort and the reverse order as checked

#### Scenario: Returning to unsorted
- **WHEN** the user chooses View > Unsorted while a sort is active
- **THEN** the listing returns to filesystem order and the header loses its sort mark

### Requirement: Status bar
The file manager SHALL show a status bar with:
- the current path;
- the number of entries in the current directory;
- the selected and free space for the current volume, when available.

A horizontal separator line SHALL divide the status lines from the tree and pane above them. Sizes SHALL use the human-readable form.

#### Scenario: Status reflects selection
- **WHEN** the user selects an entry in the pane
- **THEN** the status bar shows that entry's size and protection bits in addition to the directory totals

#### Scenario: Separator above the status lines
- **WHEN** the main window is drawn
- **THEN** a line runs across the window between the work area and the status lines

### Requirement: Streaming file search
The file manager SHALL provide a find-files operation that walks the current directory (and optionally subdirectories) and streams matching results into the browse pane as they are found. The search SHALL be abortable by the user at any time without leaving the program in an inconsistent state.

#### Scenario: Search with subdirectory recursion
- **WHEN** the user starts a search for "readme*" with recursion enabled from DH0:
- **THEN** matches are displayed in the pane progressively as the walk discovers them

#### Scenario: Aborting a search
- **WHEN** the user aborts an in-progress search
- **THEN** the walk stops promptly, the pane shows results found so far, and the file manager returns to normal operation

### Requirement: Tree node markers and icons
Each treeview node SHALL show a drawn marker before its label. The marker SHALL be ">" when the node can be expanded and "v" when it is expanded. It SHALL be absent when the node is known to have no children. Each node SHALL also show a small icon for its kind: computer root, floppy volume, hard-disk volume, RAM disk, drawer, or archive. Clicking the marker area SHALL expand or collapse the node as before. The markers and icons MUST render on a two-colour WB1.3 screen.

#### Scenario: Collapsed and expanded volume
- **WHEN** the user expands a floppy volume node
- **THEN** its marker changes from ">" to "v", its children appear with their own markers, and the volume shows a floppy icon

#### Scenario: Archive node
- **WHEN** a directory containing a ZIP archive is expanded in the tree
- **THEN** the archive's node shows the archive icon

### Requirement: Properties card
The file manager SHALL provide a Properties command from the File menu, its keyboard shortcut, and the pane and tree context menus. It SHALL open a card describing the selected entry or entries. With nothing selected it SHALL describe the location shown in the pane. The card SHALL close with its OK button, Return, Escape, or its close gadget.

- **Computer card** SHALL show:
  - the computer name;
  - the chipset and video standard;
  - the Kickstart and exec versions;
  - the CPU, FPU and MMU;
  - chip, slow and fast memory.

  It SHALL NOT show the processor speed. It SHALL open without a noticeable delay and without blocking the mouse.
- **Volume card** SHALL show:
  - the volume name and its kind (floppy, hard disk or RAM disk);
  - the device and capacity;
  - used space with a percentage, and free space;
  - a filled bar of used space.
- **Drawer card** SHALL show:
  - its location;
  - total size and size on disk;
  - modification date and protection bits;
  - the number of files and drawers beneath it.

  The counts are updated while they are being gathered. The card marks them incomplete when they could not all be read.
- **File card** SHALL show:
  - its type and what opens it;
  - location, size and size on disk;
  - modification date and protection bits.

  The type comes from the name, the file's icon, or its first bytes: program, archive, picture, sound, text, script, icon or data. For an entry inside an archive, the card SHALL show the packed size in place of size on disk. An archive file's type SHALL be named after the format some provider opens it as, not after one specific provider: ZIP files show "ZIP archive", LHA and LZH files show "LHA archive".
- **Several entries selected**: the card SHALL show combined counts and sizes.

#### Scenario: Computer properties
- **WHEN** the user opens Properties on the computer root on an A500 with a 68030 accelerator
- **THEN** the card appears at once showing chipset, Kickstart, CPU, FPU, MMU and memory, and no speed figure

#### Scenario: Volume properties
- **WHEN** the user opens Properties with a floppy volume shown and nothing selected
- **THEN** the card shows "Floppy disk", the device, capacity, used space with percentage, free space and a used-space bar

#### Scenario: Drawer properties
- **WHEN** the user opens Properties on a drawer holding 11 files and 1 drawer
- **THEN** the card shows the drawer's total size, size on disk and "11 files, 1 drawer"

#### Scenario: Archive file properties
- **WHEN** the user opens Properties on a ZIP file
- **THEN** the card shows type "ZIP archive", that the file manager opens it, and its size on disk

#### Scenario: LHA file properties
- **WHEN** the user opens Properties on a ".lha" or ".lzh" file
- **THEN** the card shows type "LHA archive" and that the file manager opens it

#### Scenario: Multiple selection
- **WHEN** the user opens Properties with several entries selected
- **THEN** one card shows the combined number of files and drawers and their combined size

### Requirement: Human-readable sizes
Wherever the file manager shows a size, it SHALL choose a unit from the size:
- below 1K: whole bytes;
- otherwise K, M or G, whichever keeps the number below 1024.

Values below 10 in their unit SHALL show one decimal place.

#### Scenario: Large file
- **WHEN** a file of 3,500,000 bytes is shown in detail view
- **THEN** its size reads "3.3M"

#### Scenario: Small file
- **WHEN** a file of 512 bytes is shown
- **THEN** its size reads "512"

### Requirement: Resizable layout and divider
The main window SHALL be resizable. The tree, pane, scrollers and status lines SHALL be laid out again in proportion when its size changes.

The user SHALL be able to drag the divider between tree and pane to change their widths. The divider position SHALL be kept in the prefs file and restored at the next start.

#### Scenario: Dragging the divider
- **WHEN** the user drags the divider to the right and releases it
- **THEN** the tree widens, the pane narrows, and both redraw at their new widths

#### Scenario: Divider remembered
- **WHEN** the user quits after moving the divider and starts the file manager again
- **THEN** the divider is where the user left it

### Requirement: Per-folder view memory
The file manager SHALL remember, per folder, the view mode, sort key, sort direction and directory grouping the user last chose. It SHALL keep the 20 most recently changed folders in the prefs file.

Opening a remembered folder SHALL restore its view and sort. Other folders SHALL use the defaults.

#### Scenario: Remembered detail view
- **WHEN** the user switches Work: to detail view sorted by name, quits, restarts and opens Work:
- **THEN** Work: is shown in detail view sorted by name

### Requirement: Wait pointer
While the file manager performs work that blocks input, the window SHALL show the system busy pointer. Such work includes:
- reading a directory;
- a redraw;
- a file operation;
- gathering a card's contents.

The normal pointer SHALL return when the work ends.
- On Kickstart 3.0 and later, the system busy pointer SHALL be used.
- On earlier systems, a drawn wait pointer SHALL be used.

#### Scenario: Listing a slow floppy
- **WHEN** the user opens a folder on a floppy under Kickstart 1.3
- **THEN** the pointer shows the wait pointer until the listing is complete, then returns to normal

### Requirement: About and Keys cards
The Help menu SHALL offer:
- **About**: a card showing the program name, version and date, build (CPU variant) and minimum system.
- **Keys**: a card listing the keyboard controls.

The executable SHALL carry an AmigaDOS `$VER:` string, so the Version command reports the same version as the About card.

#### Scenario: About card
- **WHEN** the user chooses Help > About
- **THEN** a card shows "File Manager", its version and date, and its build

#### Scenario: Version command
- **WHEN** the user runs `Version FileManager` in a shell
- **THEN** it reports the same version and date as the About card

### Requirement: Disk insertion and removal
The file manager SHALL follow disks being inserted and removed while it runs: the treeview's volume nodes SHALL be updated without a user command - a volume that becomes mounted SHALL appear, a volume that is no longer mounted SHALL disappear together with its expanded branch - and other nodes SHALL keep their state. Detecting the change SHALL NOT read any disk. When the location shown in the browse pane is on a volume that went away, the pane SHALL move to the computer root without asking for the missing disk. The status line SHALL name the volume that was inserted or removed.

#### Scenario: Disk ejected
- **WHEN** the user ejects the floppy whose contents the pane shows
- **THEN** its volume disappears from the tree, the pane shows the computer root, no "insert volume" requester appears, and the status line says the disk was removed

#### Scenario: Disk inserted
- **WHEN** the user inserts a floppy
- **THEN** its volume appears in the tree within a few seconds of the system mounting it, and the status line names it

#### Scenario: Other volumes unaffected
- **WHEN** a disk is inserted or removed in one drive while a drawer of another volume is expanded in the tree
- **THEN** that expanded branch and the pane's listing of the other volume stay as they were
