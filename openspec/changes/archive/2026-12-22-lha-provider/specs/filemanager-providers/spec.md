# filemanager-providers delta: LHA provider

## ADDED Requirements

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
The LHA provider SHALL list archives with header levels 0, 1, 2 and 3, and SHALL extract and integrity-check entries of every LHA compression method in use: stored (`-lh0-`), LZSS with adaptive Huffman coding (`-lh1-`), LZHUF (`-lh4-`, `-lh5-`, `-lh6-`, `-lh7-`, `-lhx-`), and LArc's `-lzs-`, `-lz5-` and stored `-lz4-`. Each entry's data SHALL be checked against the CRC-16 and size its header records. Entries stored with any other method (the experimental `-lh2-`/`-lh3-`, PMarc's `-pm?-`, LHark's incompatible `-lh7-`), entries spanning volumes, and entries larger than 4 GB SHALL be listed but SHALL be refused with a clear not-supported error when extracted or tested. Damaged headers or data SHALL be reported as a damaged archive.

#### Scenario: Reading a method-specific archive
- **WHEN** the user browses or extracts one archive per compression method
- **THEN** each lists correctly and extracts to byte-identical output as verified against reference implementations

#### Scenario: Unsupported method refused
- **WHEN** the user extracts or tests an entry stored with `-lh2-` or `-lh3-`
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

## REMOVED Requirements

### Requirement: LHA provider contract
**Reason**: The contract existed so an LHA provider could be added later without interface changes. The LHA provider now exists and fulfils the contract; keeping an out-of-scope reservation for it is obsolete. The interface-neutrality guarantee itself is preserved by the "Provider abstraction" requirement, which this change verifies still holds.
**Migration**: No consumer changes. The interface is extended only by registering `fm_lha_ops`; the UI and existing providers are unchanged, which is the contract's original intent realised.