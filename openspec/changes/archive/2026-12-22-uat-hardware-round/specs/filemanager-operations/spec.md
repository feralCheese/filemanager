## MODIFIED Requirements

### Requirement: Core file operations
The file manager SHALL support copy, move, rename, delete, open and create-directory operations on one or more selected entries.
- Create SHALL target the currently displayed directory.
- Copy To and Move To SHALL open a drawer picker. The picker SHALL have:
  - a column of mounted volumes;
  - a list of drawers in the current location, with a scroller;
  - a text field where a path can be typed;
  - Parent, OK and Cancel buttons.

  Cancel SHALL back out with nothing changed.
- Delete SHALL work on both files and drawers, from the menu bar and from the pane and tree context menus.

Operations MUST work on any provider location the user can browse, not only physical AmigaDOS volumes.

Opening an entry, by double-click, Return or the Open command:
- A drawer or volume SHALL be shown in the pane.
- A ZIP or LHA archive SHALL be browsed in the pane as a folder.
- On Workbench 3.5 and later, other files SHALL be opened through Workbench, so that their icons' default tool and tool types apply.
- Otherwise, the file association rules apply.

CLI Here SHALL start a shell in the current drawer, using NewShell on 2.0 and later.

#### Scenario: Copy files to another directory
- **WHEN** the user selects several files and confirms a copy to a chosen destination directory
- **THEN** copies are created at the destination with original protection bits preserved, and the originals are unchanged

#### Scenario: Move across volumes
- **WHEN** the user moves a file from DF0: to DH0:
- **THEN** the file is copied to DH0: and the DF0: copy is removed, subject to protection-bit constraints

#### Scenario: Delete respects protection bits
- **WHEN** the user deletes an entry whose delete (d) protection bit is unset
- **THEN** the program reports the protection conflict instead of silently failing

#### Scenario: Picking a destination on another volume
- **WHEN** the user chooses Copy To, clicks a volume in the picker's volume column, opens a drawer and presses OK
- **THEN** the selection is copied into that drawer

#### Scenario: Typed destination
- **WHEN** the user types "RAM:T" into the picker's path field and presses Return
- **THEN** the picker shows RAM:T, and OK copies into it

#### Scenario: Backing out of the picker
- **WHEN** the user presses Cancel in the picker
- **THEN** the picker closes and no files are copied or moved

#### Scenario: Double-clicking an archive
- **WHEN** the user double-clicks a ZIP file in the pane
- **THEN** the pane shows the archive's contents as a folder

#### Scenario: Deleting a drawer from the tree
- **WHEN** the user right-clicks a drawer node in the tree and chooses Delete, then confirms
- **THEN** the drawer and its contents are deleted and the node is removed from the tree

### Requirement: Selection model
The browse pane SHALL support:
- single selection;
- multi-selection by holding the control key while clicking entries;
- select-all and clear-selection commands.

Pressing the button over empty pane space and dragging SHALL draw a rubber band. Entries the band touches SHALL be selected, added to the selection when control is held. When the pointer moves past the top or bottom of the pane during a band drag, the pane SHALL scroll and the band SHALL extend.

#### Scenario: Ctrl-click multi-select
- **WHEN** the user ctrl-clicks three entries in turn
- **THEN** all three are selected and operations apply to all three

#### Scenario: Rubber-band selection
- **WHEN** the user drags from empty space across four entries
- **THEN** a rectangle follows the pointer and the four entries are selected when the button is released

#### Scenario: Rubber band past the edge
- **WHEN** the user drags a rubber band below the bottom of the pane in a long listing
- **THEN** the pane scrolls down while the pointer stays there, and entries brought into the band are selected

### Requirement: Menu bar, shortcuts, and context menu
The file manager SHALL provide a menu bar of File, Edit, View and Help menus with commands for the operations above.
- Menu-bar items that require a selection or a target SHALL be disabled when inapplicable.
- All operation commands SHALL have keyboard shortcuts.
- Related commands SHALL be grouped, with separator lines between groups. Separators SHALL NOT be selectable.
- On WB1.3-era systems, the menus MUST use the legacy menu structures available on that Kickstart.

Pane context menu:
- Right-clicking an entry or pane area SHALL open a context menu with the applicable operations, including Open, Cut, Copy, Paste, Copy To, Move To, Rename, Delete and Attributes.
- It SHALL end with Properties.

Tree context menu:
- Right-clicking a tree node SHALL open a context menu for that node, offering the applicable commands among Open, Cut, Copy, Paste, Copy To, Move To, Rename, Delete, New Drawer, CLI Here and Properties.

Both context menus:
- They SHALL leave out commands that do not apply, rather than show them disabled.
- They SHALL show no separator next to a group with no commands.
- A Right-Amiga keyboard shortcut SHALL run its command and SHALL NOT open a context menu, wherever the pointer is.

#### Scenario: Context menu on selected file
- **WHEN** the user right-clicks a selected file
- **THEN** a context menu offers cut, copy, copy to, move to, rename, delete, attributes and properties, with separator lines between groups of related commands

#### Scenario: Unavailable commands omitted
- **WHEN** the user right-clicks empty pane space with nothing on the clipboard
- **THEN** the context menu shows no Paste, no file commands and no separator for the missing groups

#### Scenario: Tree node menu
- **WHEN** the user right-clicks a drawer node in the tree
- **THEN** a menu offers that drawer's commands, including New Drawer, Delete, CLI Here and Properties

#### Scenario: Shortcut over the pane
- **WHEN** the user presses Right-Amiga+C with the pointer over the pane
- **THEN** the selection is copied and no context menu appears

#### Scenario: Disabled menu without selection
- **WHEN** nothing is selected and the user opens the File menu
- **THEN** selection-dependent items such as Delete and Attributes are shown disabled

#### Scenario: Grouped menus on Kickstart 1.3
- **WHEN** the user opens the File menu on a Kickstart 1.3 system
- **THEN** the commands appear in groups separated by lines, and releasing the button over a separator runs no command

### Requirement: Drag and drop
The file manager SHALL support dragging selected entries from the pane.
- While dragging, the entries SHALL be shown by a dotted outline following the pointer.
- Dropping onto a tree node, or onto a drawer, volume or archive entry in the pane that is not itself being dragged, SHALL transfer the entries into it.
- Dropping anywhere else in the window, including onto empty pane space or onto the dragged entries, SHALL do nothing.
- Drag operations SHALL respect provider write capabilities.
- When no drop target is visible, the user SHALL use Copy To or Move To.

Whether a drop copies or moves:
- Shift held: move.
- Control held: copy.
- Otherwise: move within the same volume, and copy between volumes.

#### Scenario: Drag copy to tree node
- **WHEN** the user drags selected entries from RAM: onto a directory node of DH0: in the treeview
- **THEN** copies are created in that directory with a progress dialog shown

#### Scenario: Drag within one volume
- **WHEN** the user drags a file onto a drawer on the same volume
- **THEN** the file is moved into the drawer

#### Scenario: Drop on empty space
- **WHEN** the user drags a file and releases it over empty pane space
- **THEN** nothing is copied or moved and no dialog opens

## ADDED Requirements

### Requirement: Drag and drop between File Manager windows
Several File Manager windows SHALL be able to run at once. Entries dragged from one window SHALL be droppable on another. A drop on another window's pane SHALL go to its shown folder, or to the drawer under the pointer. A drop on another window's tree SHALL go to the node under the pointer. The copy-or-move rules of "Drag and drop" SHALL apply.

The receiving window SHALL perform the transfer and show its progress. Both windows SHALL refresh their listings afterwards.

#### Scenario: Copy between instances
- **WHEN** the user drags a file from one File Manager window into another showing a folder on a different volume
- **THEN** the file is copied there, and both windows show the result

### Requirement: Drag and drop with Workbench
On Kickstart 2.0 and later, Workbench icons dropped onto the File Manager window SHALL be copied or moved into the drop target, using the copy-or-move rules of "Drag and drop".

On Workbench 3.5 and later, entries dragged from File Manager onto an open Workbench drawer window SHALL be copied or moved into that drawer. Each entry's `.info` file SHALL travel with it.

After a transfer involving Workbench, File Manager SHALL tell Workbench to update the affected drawers, so icons appear or disappear without a manual refresh.

#### Scenario: From Workbench to File Manager
- **WHEN** the user drags a file icon from the RAM Disk window onto a File Manager folder on another volume
- **THEN** the file is copied into the folder and File Manager lists it

#### Scenario: From File Manager to Workbench
- **WHEN** the user drags a file from File Manager onto the open RAM Disk window, on the same volume
- **THEN** the file and its icon are moved into RAM: and its icon appears in the RAM Disk window

### Requirement: Workbench start
The file manager SHALL start correctly from its Workbench icon as well as from a CLI. It SHALL take the Workbench start-up message and reply to it when it exits.

When started from Workbench, a message it would print to a CLI SHALL appear in a console window instead. Such messages include an unsuitable CPU or missing memory.

#### Scenario: Start from the icon
- **WHEN** the user double-clicks the File Manager icon in SYS:Tools on a 68030 system
- **THEN** the window opens, and quitting returns to Workbench with no Guru or software error

#### Scenario: Wrong CPU from Workbench
- **WHEN** the user starts the 68030 build from Workbench on a 68000
- **THEN** a console window explains that a 68020 or better is needed, and the program exits cleanly

### Requirement: No system requesters for optional libraries
The file manager SHALL open optional libraries and devices without the system showing a requester when they are missing:
- workbench.library;
- icon.library;
- clipboard.device.

Features that need a missing library SHALL be unavailable without any error.

#### Scenario: Floppy boot without workbench.library
- **WHEN** the program runs from a boot floppy whose LIBS: lacks icon.library and workbench.library
- **THEN** no "Please insert volume" or library requester appears, and browsing works
