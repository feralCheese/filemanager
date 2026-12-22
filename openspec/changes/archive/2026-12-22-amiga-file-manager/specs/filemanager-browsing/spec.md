# filemanager-browsing

## Purpose

Defines how users navigate the Amiga filesystem in the file manager: the volume/directory treeview, browse pane views, sorting, status information, and streaming search.

## ADDED Requirements

### Requirement: Treeview navigation from computer root
The file manager SHALL present a directory treeview whose root node represents the computer, with child nodes for every mounted volume (enumerated from AmigaDOS device lists), and expandable child nodes for directories beneath each volume. Selecting a tree node SHALL make that directory the current directory shown in the browse pane.

#### Scenario: Volumes enumerated at startup
- **WHEN** the file manager starts on a system with DH0: and DF0: mounted
- **THEN** the treeview shows a computer root node with child nodes for both volumes

#### Scenario: Selecting a tree node navigates
- **WHEN** the user expands a volume node and clicks a directory node
- **THEN** the browse pane displays that directory's contents

#### Scenario: Refreshing a volume
- **WHEN** the user requests a refresh of an expanded node (via menu or context menu)
- **THEN** the node's children are re-read from the filesystem and the tree updated

### Requirement: Browse pane views
The browse pane SHALL support three display modes for the current directory: icon view (files and directories shown as icons with labels), plain list view (names only), and detail view (name plus size, date, and protection bits per entry). The display mode SHALL persist for the session and be switchable via the File/View menu.

#### Scenario: Switching to detail view
- **WHEN** the user selects the detail view mode
- **THEN** each entry in the pane shows its name, size, date, and protection bits

#### Scenario: Icon view on a system without rich icon resources
- **WHEN** the file manager runs on a stock A500 with only basic system icon resources
- **THEN** icons are displayed using the fallback icon set bundled or drawn by the program, without failing

### Requirement: Directory entry listing is streamed
The file manager SHALL list directory contents without requiring the entire directory listing to fit in memory at once; entries SHALL be read incrementally and displayed as they become available.

#### Scenario: Listing a large directory on 512K
- **WHEN** the user opens a directory containing more entries than available memory
- **THEN** the pane still displays entries progressively and remains usable

### Requirement: Sorting
The browse pane SHALL sort entries by name, size, date, or protection-bit-based type, in ascending or descending order, with directories grouped separately from files by default. Sort order SHALL be selectable from the menu and by activating a detail-view column header.

#### Scenario: Sort by size
- **WHEN** the user activates the size column in detail view
- **THEN** entries are reordered by file size and the column indicates sort direction

### Requirement: Status bar
The file manager SHALL show a status bar with the current path, the number of entries in the current directory, and the selected/free space information for the current volume when available.

#### Scenario: Status reflects selection
- **WHEN** the user selects an entry in the pane
- **THEN** the status bar shows that entry's size and protection bits in addition to the directory totals

### Requirement: Streaming file search
The file manager SHALL provide a find-files operation that walks the current directory (and optionally subdirectories) and streams matching results into the browse pane as they are found. The search SHALL be abortable by the user at any time without leaving the program in an inconsistent state.

#### Scenario: Search with subdirectory recursion
- **WHEN** the user starts a search for "readme*" with recursion enabled from DH0:
- **THEN** matches are displayed in the pane progressively as the walk discovers them

#### Scenario: Aborting a search
- **WHEN** the user aborts an in-progress search
- **THEN** the walk stops promptly, the pane shows results found so far, and the file manager returns to normal operation