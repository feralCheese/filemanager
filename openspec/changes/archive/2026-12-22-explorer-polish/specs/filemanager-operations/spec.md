## MODIFIED Requirements

### Requirement: Menu bar, shortcuts, and context menu
The file manager SHALL provide a menu bar of File, Edit, View and Help menus with commands for the operations above. Menu items that require a selection or a target SHALL be disabled when inapplicable. All operation commands SHALL have keyboard shortcuts. Right-clicking an entry or pane area SHALL open a context menu with the applicable operations, ending with Properties. Related commands SHALL be grouped, with a separator line between groups, in every menu and in the context menu; separators SHALL NOT be selectable. On WB1.3-era systems the menus MUST use the legacy menu structures available on that Kickstart.

#### Scenario: Context menu on selected file
- **WHEN** the user right-clicks a selected file
- **THEN** a context menu offers copy, move, rename, delete, attributes and properties, with separator lines between groups of related commands

#### Scenario: Disabled menu without selection
- **WHEN** nothing is selected and the user opens the File menu
- **THEN** selection-dependent items such as Delete and Attributes are shown disabled

#### Scenario: Grouped menus on Kickstart 1.3
- **WHEN** the user opens the File menu on a Kickstart 1.3 system
- **THEN** the commands appear in groups separated by lines, and releasing the button over a separator runs no command

## ADDED Requirements

### Requirement: Silent console
When started from a CLI, the file manager SHALL print nothing to the console during a normal start, session and quit. It SHALL print a single line only when it cannot start, such as for missing memory, a missing library, a window that cannot open, or an unsuitable CPU. Diagnostic reports, such as volume lists and memory usage, MUST be available only in a separate test build.

#### Scenario: Open and close from the CLI
- **WHEN** the user runs the file manager from a CLI and quits it
- **THEN** the CLI shows only its prompt, with no output from the program

#### Scenario: Not enough memory
- **WHEN** the file manager cannot allocate its fixed buffers at startup
- **THEN** it prints one line explaining that it lacks memory and exits
