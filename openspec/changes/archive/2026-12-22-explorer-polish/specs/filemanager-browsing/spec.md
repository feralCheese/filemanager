## MODIFIED Requirements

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

## ADDED Requirements

### Requirement: Tree node markers and icons
Each treeview node SHALL show a drawn marker before its label. The marker SHALL be ">" when the node can be expanded and "v" when it is expanded. It SHALL be absent when the node is known to have no children. Each node SHALL also show a small icon for its kind: computer root, floppy volume, hard-disk volume, RAM disk, drawer, or archive. Clicking the marker area SHALL expand or collapse the node as before. The markers and icons MUST render on a two-colour WB1.3 screen.

#### Scenario: Collapsed and expanded volume
- **WHEN** the user expands a floppy volume node
- **THEN** its marker changes from ">" to "v", its children appear with their own markers, and the volume shows a floppy icon

#### Scenario: Archive node
- **WHEN** a directory containing a ZIP archive is expanded in the tree
- **THEN** the archive's node shows the archive icon

### Requirement: Properties card
The file manager SHALL provide a Properties command, from the File menu, its keyboard shortcut and the context menu. It SHALL open a card describing the selected entry or entries. With nothing selected it SHALL describe the location shown in the pane. The card SHALL close with its OK button, Return, Escape, or its close gadget.
- A volume card SHALL show the volume name, its kind (floppy, hard disk or RAM disk), device, capacity, used space with a percentage, free space, and a filled bar of used space.
- A drawer card SHALL show its location, total size, size on disk, modification date, protection bits, and the number of files and drawers beneath it. The counts are updated while they are being gathered, and the card marks them incomplete when they could not all be read.
- A file card SHALL show its type, what opens it, location, size, size on disk, modification date and protection bits.
  - The type comes from the name, its icon, or the file's first bytes: program, archive, picture, sound, text, script, icon or data.
  - For an entry inside an archive, the card SHALL show the packed size in place of size on disk.
- With several entries selected, the card SHALL show combined counts and sizes.

#### Scenario: Volume properties
- **WHEN** the user opens Properties with a floppy volume shown and nothing selected
- **THEN** the card shows "Floppy disk", the device, capacity, used space with percentage, free space and a used-space bar

#### Scenario: Drawer properties
- **WHEN** the user opens Properties on a drawer holding 11 files and 1 drawer
- **THEN** the card shows the drawer's total size, size on disk and "11 files, 1 drawer"

#### Scenario: Archive file properties
- **WHEN** the user opens Properties on a ZIP file
- **THEN** the card shows type "ZIP archive", that the file manager opens it, and its size on disk

#### Scenario: Multiple selection
- **WHEN** the user opens Properties with several entries selected
- **THEN** one card shows the combined number of files and drawers and their combined size
