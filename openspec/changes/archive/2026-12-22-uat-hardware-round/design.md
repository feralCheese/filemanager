## Context
This change records work done after `explorer-polish`. The work was driven by the user's real hardware (A500 + TK68030 42 MHz, KS3.2) and by acceptance testing in WinUAE with KS3.2 on a hard-disk image. It was regression-tested on a stock A500 with KS1.3.

## Decisions

### Workbench start-up
`main()` waits for the WBStartup message when `pr_CLI` is zero. It replies under `Forbid()` at exit.

The 020+ CPU refusal stub does the same, opening a `CON:` window to explain the refusal. The Guru 8700 0004 was an unreplied start-up message.

### No processor speed measurement
Clock measurement used timer.device, a vertical-blank server and spin loops. It was slow on fast processors, froze input and was unreliable under emulation.

All of it is removed. The Computer card shows only facts read at once: chipset, Kickstart, CPU/FPU/MMU and memory.

### Text builder
Card and status text use one current buffer:
- `fm_bat` starts the buffer;
- `fm_bs` and `fm_bn` append text and numbers;
- `fm_bsave` and `fm_brestore` keep nested users safe.

This replaces chained append calls that passed buffer, length and limit each time. It is the largest single saving in code size.

### Flash-free pane drawing
The window uses SMART_REFRESH. `fm_pane_draw` repaints cells in place and clears only gaps and unused space. Operations no longer call a full redraw after they finish.

### Drop handling
A drop uses `layers.library WhichLayer` to find the window under the pointer:
- **Another File Manager window**: its public port, `FileManager.<n>`, is sent the paths, and the receiver frees the message. No reply is needed, so a sender that quits early leaves nothing pending.
- **A Workbench drawer window**: the window is matched by title against `WBCTRLA_GetOpenDrawerList` (V44).
- **Our own tree or pane**: the drop goes to the drawer, archive or tree node under the pointer.

Drops onto File Manager from Workbench arrive as AppWindow messages.

Copy or move:
- Shift forces a move.
- Ctrl forces a copy.
- Otherwise the same volume (`SameLock`) means move, and different volumes mean copy. This matches Workbench and Explorer.

After a transfer, File Manager calls `UpdateWorkbench` for each affected drawer so icons appear or vanish.

### Context menu events
Intuition sends `MENUVERIFY` for Right-Amiga shortcuts as well as for the menu button. The context menu opens only when the right button qualifier is set or no Right-Amiga key is held.

### Quiet library opens
Optional libraries are opened with `pr_WindowPtr = -1`, so a missing library never raises a system requester:
- workbench.library;
- icon.library;
- clipboard.device.

### Busy pointer
- On V39+, `SetWindowPointerA` with `WA_BusyPointer` and a pointer delay.
- Earlier, a small chip-RAM sprite set with `SetPointer`.

### Size pass
These save space at no speed cost:
- stripping symbols (`elf2hunk -s`);
- `-flto-partition=one`;
- `fm_divw` (`divs.w`) for screen geometry;
- shared `fm_text`, `fm_lower` and `fm_name_cmp`.

These were left for a later decision because they trade speed for size:
- `-Os` for the 020+ builds;
- an a4 base register;
- RELOC32SHORT.
