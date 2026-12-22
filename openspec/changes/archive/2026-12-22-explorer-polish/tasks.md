## 1. Properties card

- [x] 1.1 Add `disk_size` to provider entries (AmigaDOS: header + data + extension blocks x 512; ZIP: compressed size) and verify `cls` reports 1024 bytes on disk and `deflate.zip` 31744 on stock KS1.3
- [x] 1.2 Add the step-wise drawer tally and the card window (lines, used-space bar, OK/Esc/Return/close) and verify a multi-select of ZipTest shows "10 files, 1 drawer" and updates while counting
- [x] 1.3 Add the Properties command (File menu, RAmiga+S, last context-menu item) with volume, drawer, file and multi-selection cards and verify with `tools/tests/t-props.ps1` (volume: Floppy disk, DF0:, capacity, used %, free, bar; ZipTest drawer: "11 files, 1 drawer"; `amiga.zip`: ZIP archive, opened by File Manager)

## 2. Unsorted by default

- [x] 2.1 Add the unsorted pane mode as the default plus the View > Unsorted item, and verify ZipTest lists in disk order with no header sort mark
- [x] 2.2 Verify on stock KS1.3: one Size header click sorts ascending ("Size^", drawers first), a second sorts descending ("Sizev") and ticks Sort by Size + Reverse Order, and View > Unsorted restores disk order

## 3. Grouped menus

- [x] 3.1 Split commands into File / Edit / View / Help with separator entries (classic line items on 1.3, GadTools bar labels on 2.0+) and verify the menu shots in `t-props.ps1` on KS1.3 and KS3.2 show separated groups
- [x] 3.2 Add separator rows to the context popup and verify on KS1.3 that the groups are separated and Up+Return on the last row opens Properties

## 4. Tree markers and icons

- [x] 4.1 Draw ">"/"v" markers and kind icons (computer, floppy, hard disk, RAM disk, drawer, archive) in tree rows and verify the `t-props.ps1` tree shot on KS1.3 and KS3.2

## 5. Silent console

- [x] 5.1 Compile the volume list and the pool/memory reports only with `FM_REPORT`, and add `make-adf.ps1 -Report`; verify a stock A500 boot + Quit leaves only the CLI prompt, and that the report build's exe contains the report text and the normal exe does not

## 6. Targets

- [x] 6.1 Rebuild all CPU targets (`make-adf.ps1 -Cpu all`) and verify `t-props.ps1` passes on `A1200-KS32.uae`, `FM-A500-030.uae` and `FM-A4000-060.uae`
