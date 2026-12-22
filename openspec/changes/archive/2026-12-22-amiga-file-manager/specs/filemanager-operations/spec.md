# filemanager-operations

## Purpose

Defines the file and directory operations the file manager performs (copy, move, rename, delete, create, attribute changes), their user-interface affordances (menus, shortcuts, context menus, selection, clipboard, drag & drop), and progress reporting for batch operations.

## ADDED Requirements

### Requirement: Core file operations
The file manager SHALL support copy, move, rename, delete, and create-directory operations on one or more selected entries, targeting the currently displayed directory (create) or a user-chosen destination (copy/move). Operations MUST operate on any provider location the user can browse, not only physical AmigaDOS volumes.

#### Scenario: Copy files to another directory
- **WHEN** the user selects several files and confirms a copy to a chosen destination directory
- **THEN** copies are created at the destination with original protection bits preserved, and the originals are unchanged

#### Scenario: Move across volumes
- **WHEN** the user moves a file from DF0: to DH0:
- **THEN** the file is copied to DH0: and the DF0: copy is removed, subject to protection-bit constraints

#### Scenario: Delete respects protection bits
- **WHEN** the user deletes an entry whose delete (d) protection bit is unset
- **THEN** the program reports the protection conflict instead of silently failing

### Requirement: Attribute editing
The file manager SHALL allow viewing and editing of Amiga protection bits (read, write, execute, delete, pure, archive, hidden, script) on selected entries, and SHALL set and clear individual bits. The attribute model MUST round-trip bits losslessly for AmigaDOS entries.

#### Scenario: Setting the hidden bit
- **WHEN** the user sets the hidden (h) bit on a selected file
- **THEN** the file's protection bits are updated and the change is visible after refresh

#### Scenario: Non-AmigaDOS provider attributes
- **WHEN** the attribute dialog is opened on a ZIP-provider entry
- **THEN** only the attribute subset the provider supports is shown, and unsupported bits are not offered

### Requirement: Progress dialogs for batch operations
Copy, move, delete, create, and archive operations that may take measurable time SHALL display a progress dialog showing the operation, current item, and overall progress, and SHALL be cancellable by the user. On cancellation, already-completed items SHALL remain in their final state and partially-transferred files SHALL be cleaned up.

#### Scenario: Cancelling a multi-file copy
- **WHEN** the user cancels a copy of ten files after three complete
- **THEN** the three completed copies remain, the partial fourth file is removed, and the program returns to normal operation

### Requirement: Selection model
The browse pane SHALL support single selection and multi-selection by holding the control key while clicking entries, and SHALL provide select-all and clear-selection commands.

#### Scenario: Ctrl-click multi-select
- **WHEN** the user ctrl-clicks three entries in turn
- **THEN** all three are selected and operations apply to all three

### Requirement: Clipboard integration
The file manager SHALL support cut, copy, and paste of entries via the Amiga clipboard, using a clipboard format that preserves enough information (source path and provider, entry attributes) to perform paste correctly within the program.

#### Scenario: Copy and paste between directories
- **WHEN** the user copies an entry in one directory and pastes into another
- **THEN** a copy of the entry appears in the destination with attributes preserved

### Requirement: Menu bar, shortcuts, and context menu
The file manager SHALL provide a File menu with commands for the operations above; menu items that require a selection or a target SHALL be disabled when inapplicable. All menu commands SHALL have keyboard shortcuts, and right-clicking an entry or pane area SHALL open a context menu with the applicable operations. On WB1.3-era systems the menus MUST use the legacy menu structures available on that Kickstart.

#### Scenario: Context menu on selected file
- **WHEN** the user right-clicks a selected file
- **THEN** a context menu offers copy, move, rename, delete, and attributes

#### Scenario: Disabled menu without selection
- **WHEN** nothing is selected and the user opens the File menu
- **THEN** selection-dependent items such as Delete and Attributes are shown disabled

### Requirement: Drag and drop
The file manager SHALL support drag & drop of entries between the pane and other locations within the program, using a select-source then choose-destination flow for cross-directory moves when no drop-target location is visible. Drag operations SHALL respect provider write capabilities.

#### Scenario: Drag copy to tree node
- **WHEN** the user drags selected entries onto a directory node in the treeview
- **THEN** copies are created in that directory with a progress dialog shown