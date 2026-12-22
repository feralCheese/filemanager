# filemanager-browsing delta: disk changes

## ADDED Requirements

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
