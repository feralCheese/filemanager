# filemanager-operations delta: progress totals

## MODIFIED Requirements

### Requirement: Progress dialogs for batch operations
Copy, move, delete, create, and archive operations that may take measurable time SHALL display a progress dialog showing the operation, current item, and overall progress, and SHALL be cancellable by the user. On cancellation, already-completed items SHALL remain in their final state and partially-transferred files SHALL be cleaned up. The overall progress SHALL count every file and drawer the operation processes, including the contents of selected drawers, and the bytes of their files: totals SHALL be counted before the operation starts (the dialog shows the count growing and can be cancelled), and the progress SHALL never exceed them.

#### Scenario: Cancelling a multi-file copy
- **WHEN** the user cancels a copy of ten files after three complete
- **THEN** the three completed copies remain, the partial fourth file is removed, and the program returns to normal operation

#### Scenario: Copying drawers
- **WHEN** the user copies two drawers holding 17 files and drawers with 72K of data
- **THEN** the dialog first counts, then shows progress against 19 items and 72K, ending at 19 of 19

#### Scenario: Moving a drawer to another volume
- **WHEN** the user moves a drawer of 9 items to another volume
- **THEN** the progress ends at 9 of 9 items: removing the originals does not count them again
