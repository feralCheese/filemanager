# filemanager-browsing delta: properties for LHA/LZH

## MODIFIED Requirements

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