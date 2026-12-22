# filemanager-providers

## Purpose

Defines the filesystem-provider abstraction that lets the UI treat AmigaDOS volumes and archive files uniformly, and the concrete behaviour of the AmigaDOS and ZIP providers available in the first release, including the contract a future LHA provider must satisfy.

## ADDED Requirements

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

### Requirement: LHA provider contract
The architecture SHALL admit a future LHA provider by satisfying the same provider interface, without requiring changes to the UI or the AmigaDOS/ZIP providers. LHA work is explicitly out of scope for this change; this requirement exists so the provider interface does not bake in ZIP-only or AmigaDOS-only assumptions.

#### Scenario: Interface stays provider-neutral
- **WHEN** reviewing the provider interface for ZIP-specific or AmigaDOS-specific members
- **THEN** no such members are required for the interface to function, so an LHA provider can be added later

### Requirement: Runtime enhancement by system capability
The program SHALL detect at runtime the Kickstart version and available chip/fast memory, and SHALL function correctly on a WB1.3 stock A500 with 512K chip while enabling larger caches and richer presentation only when newer systems and more memory are detected. Baseline behaviour MUST NOT depend on 2.x/3.x-only APIs.

#### Scenario: Runs on stock A500
- **WHEN** the program runs under Kickstart 1.3 with 512K chip and no fast RAM
- **THEN** all core browsing and operations work with reduced caches

#### Scenario: Enhanced on a newer system
- **WHEN** the program runs on an Amiga with Kickstart 3.x and additional RAM
- **THEN** larger directory caches and enhanced icon display are used automatically