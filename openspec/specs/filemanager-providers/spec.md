# filemanager-providers Specification

## Purpose
Defines the filesystem-provider abstraction that lets the UI treat AmigaDOS volumes and archive files uniformly, and the concrete behaviour of the AmigaDOS, ZIP and LHA providers.

## Requirements

### Requirement: Provider abstraction
The file manager SHALL expose all browsable storage through a common provider interface that presents entries as files and directories, supports incremental (streamed) listing, entry attributes, and read/write access to the extent the provider supports. The user interface MUST NOT contain provider-specific code paths for browsing or basic operations; provider behaviour differences SHALL be expressed only through the interface.

#### Scenario: ZIP archive appears as a directory
- **WHEN** the user expands a node for a ZIP file in the treeview or opens it from a pane
- **THEN** the archive's entries are listed as a directory-like location with streamed iteration

#### Scenario: Operations route through the active provider
- **WHEN** the user performs copy, move, delete, or attribute operations on a ZIP-provider entry
- **THEN** the operation is executed via the ZIP provider and AmigaDOS-specific assumptions do not apply

### Requirement: AmigaDOS provider volume enumeration
The AmigaDOS provider SHALL enumerate mounted volumes (devices) from the AmigaDOS device list and SHALL present each volume as a tree root with its files and directories below. It SHALL use only API available on Kickstart 1.3 so the program runs on a stock A500.

#### Scenario: Volume appears without restart
- **WHEN** a new volume is mounted while the file manager is running and the user refreshes the tree root
- **THEN** the new volume appears as a child of the computer root node

### Requirement: Native protection bits as primary attributes
The common entry attribute model SHALL carry the Amiga protection bits (read, write, execute, delete, pure, archive, hidden, script) plus size and date fields natively, without lossy translation. AmigaDOS entries SHALL map these bits one-to-one to the on-disk protection bits.

#### Scenario: Protection bits survive copy
- **WHEN** a file with bits r/w/e/p is copied to another AmigaDOS volume
- **THEN** the copy reports the same protection bits

### Requirement: ZIP provider operations
The ZIP provider SHALL be able to list a ZIP archive's entries incrementally, extract selected entries or the whole archive to a destination directory, create new ZIP archives from selected files, and test archive integrity. Extraction and creation SHALL stream data through bounded buffers suitable for a 512K machine and report progress.

#### Scenario: Extract selected entry
- **WHEN** the user chooses extract on one entry inside a ZIP archive
- **THEN** that single entry is written to the chosen destination directory with a progress dialog shown

#### Scenario: Create archive from selection
- **WHEN** the user selects several files and chooses "create ZIP"
- **THEN** a new ZIP file is created at the chosen destination containing all selected files

#### Scenario: Corrupt archive
- **WHEN** the user browses or extracts from a ZIP file that fails integrity checks
- **THEN** the program reports the error and remains usable

### Requirement: Runtime enhancement by system capability
The program SHALL detect at runtime the Kickstart version and available chip and fast memory. It SHALL function correctly on a WB1.3 stock A500 with 512K chip. It SHALL enable larger caches, richer presentation and Workbench integration only when newer systems and more memory are detected. Baseline behaviour MUST NOT depend on 2.x/3.x-only APIs.

Workbench integration by system:
- **2.0 and later**: dropping Workbench icons onto the window (AppWindow), and starting NewShell for CLI Here.
- **3.0 and later**: the system busy pointer.
- **3.5 and later (workbench.library V44)**: dropping onto Workbench drawer windows, and opening files through Workbench.

#### Scenario: Runs on stock A500
- **WHEN** the program runs under Kickstart 1.3 with 512K chip and no fast RAM
- **THEN** all core browsing and operations work with reduced caches

#### Scenario: Enhanced on a newer system
- **WHEN** the program runs on an Amiga with Kickstart 3.x and additional RAM
- **THEN** larger directory caches and enhanced icon display are used automatically

#### Scenario: Workbench features absent on 1.3
- **WHEN** the program runs under Kickstart 1.3
- **THEN** it runs without the Workbench drop features and without showing any error about them

### Requirement: LHA provider operations
The LHA provider SHALL be able to list an LHA archive's entries incrementally, extract selected entries or the whole archive to a destination directory, create NEW LHA archives from selected files, and test archive integrity. Extraction and creation SHALL stream data through bounded buffers suitable for a 512K machine and report progress. Archive bytes SHALL be read only through the location's owning provider's windowed open/seek/read, never through AmigaDOS directly.

#### Scenario: Extract selected entry
- **WHEN** the user chooses extract on one entry inside an LHA archive
- **THEN** that single entry is written to the chosen destination directory with a progress dialog shown

#### Scenario: Browse archive as a directory
- **WHEN** the user opens "DF0:Games.lha" from a pane or expands its tree node
- **THEN** the pane lists the archive's entries as a directory-like location, streamed one entry at a time

#### Scenario: Create archive from selection
- **WHEN** the user selects several files and chooses the LHA create command
- **THEN** a new LHA file is created at the chosen destination containing all selected files, packed with `-lh5-` (empty files stored, drawers as `-lhd-` entries) in level-1 headers that carry the AmigaDOS protection bits, readable by other LHA tools

#### Scenario: Corrupt archive
- **WHEN** the user browses or extracts from an LHA file whose headers or data fail integrity checks
- **THEN** the program reports the error and remains usable

### Requirement: LHA format coverage on read
The LHA provider SHALL list archives with header levels 0, 1, 2 and 3, and SHALL extract and integrity-check entries of every LHA compression method: stored (`-lh0-`), LZSS with adaptive Huffman coding (`-lh1-`, `-lh2-`), LZSS with static Huffman blocks (`-lh3-`), LZHUF (`-lh4-`, `-lh5-`, `-lh6-`, `-lh7-`, `-lhx-`), and LArc's `-lzs-`, `-lz5-` and stored `-lz4-`. Each entry's data SHALL be checked against the CRC-16 and size its header records. Entries stored with another archiver's method (PMarc's `-pm?-`, LHark's incompatible `-lh7-`), entries spanning volumes, and entries larger than 4 GB SHALL be listed but SHALL be refused with a clear not-supported error when extracted or tested. Damaged headers or data SHALL be reported as a damaged archive.

#### Scenario: Reading a method-specific archive
- **WHEN** the user browses or extracts one archive per compression method
- **THEN** each lists correctly and extracts to byte-identical output as verified against reference implementations

#### Scenario: Experimental LHA 2.x methods read
- **WHEN** the user extracts or tests an entry stored with `-lh2-` or `-lh3-`
- **THEN** the entry extracts intact, matching the CRC-16 in its header

#### Scenario: Unsupported method refused
- **WHEN** the user extracts or tests an entry stored with PMarc's `-pm2-`
- **THEN** the program reports that it is not supported and remains usable

#### Scenario: Damaged data detected
- **WHEN** the user extracts or tests an entry whose packed data was damaged
- **THEN** the program reports a damaged archive, leaves no partial file behind, and remains usable

#### Scenario: Multi-volume entry refused
- **WHEN** the user extracts an entry of a multi-volume LHA archive that continues in the next part
- **THEN** the program reports that it is not supported and remains usable

#### Scenario: Paths stay inside the destination
- **WHEN** an archive entry's path is absolute or contains ".." components
- **THEN** the entry is listed and extracted below the archive root, never outside the chosen destination

### Requirement: LHA file name extensions
The LHA provider SHALL claim files with the `.lha` and `.lzh` extensions as browsable archives; the two extensions denote the same format and SHALL be treated identically for browsing, extraction, integrity and file operations. When creating an archive, the provider SHALL propose only the `.lha` extension.

#### Scenario: LZH file browses like LHA
- **WHEN** the user double-clicks a ".lzh" file
- **THEN** the pane shows its contents as a folder, exactly as for a ".lha" file

#### Scenario: Creating proposes .lha
- **WHEN** the user chooses the LHA create command
- **THEN** the name prompt defaults to a ".lha" name and never proposes ".lzh"

### Requirement: LHA attributes
The LHA provider SHALL present entry protection bits, sizes, and dates from the archive's AmigaDOS metadata, mapping Amiga protection bits one-to-one onto the common model. Entries SHALL report both their packed size and their unpacked size. The attribute editor SHALL offer only the subset of bits an entry actually stores.

#### Scenario: Protection bits shown for an archived entry
- **WHEN** the user opens the attribute dialog on an entry stored in an LHA archive with AmigaDOS metadata
- **THEN** the bits the entry stores are shown against the common protection-bit vocabulary

#### Scenario: Packed size in the card
- **WHEN** the user opens Properties on an entry inside an LHA archive
- **THEN** the card shows the compressed size in place of size on disk
