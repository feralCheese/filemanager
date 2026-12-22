# filemanager-providers delta: -lh2- and -lh3-

## MODIFIED Requirements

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
