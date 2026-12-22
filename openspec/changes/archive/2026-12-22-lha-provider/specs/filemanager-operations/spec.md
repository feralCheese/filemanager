# filemanager-operations delta: per-format archive creation

## ADDED Requirements

### Requirement: Create Archive per format
The File menu, and the archive commands reachable from it, SHALL offer one create-archive command per registered provider that creates archives, named after the format (for example "Create ZIP..." and "Create LHA..."). Each command SHALL ask for an archive name defaulting to a name with that format's extension, refuse to overwrite an existing file, and create the archive from the current selection through the matching provider. Commands SHALL be derived from the registered providers; the menu layer SHALL NOT contain format-specific knowledge tying a command to one provider implementation.

#### Scenario: Create ZIP from selection
- **WHEN** the user selects several files and chooses "Create ZIP..."
- **THEN** a name prompt offers an ".zip" default and a new ZIP archive of the selection is created through the ZIP provider

#### Scenario: Create LHA from selection
- **WHEN** the user selects several files and chooses "Create LHA..."
- **THEN** a name prompt offers an ".lha" default and a new LHA archive of the selection is created through the LHA provider

#### Scenario: Existing name refused
- **WHEN** the user chooses a create command with a name whose file already exists
- **THEN** the program reports the conflict and changes nothing

#### Scenario: No archive providers registered
- **WHEN** no registered provider creates archives
- **THEN** no create-archive commands appear in the menus