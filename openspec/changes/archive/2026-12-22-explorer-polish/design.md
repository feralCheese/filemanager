## Context

The `amiga-file-manager` change delivered the file manager on the KS1.3 / 512K baseline: fixed memory pools, a provider layer (AmigaDOS, ZIP), classic menus on 1.3 and GadTools menus on 2.0+, and its own 16K stack. These requests came after trying it out. They must keep the same limits: no dynamic allocation in hot paths, streamed directory walks, one binary for all Kickstarts, and no libc.

## Goals / Non-Goals

**Goals:**
- Explorer-like details and presentation (Properties, grouped menus, tree arrows and icons) that work on a two-colour WB1.3 screen.
- Listings in filesystem order unless the user asks for a sort.
- A silent release build, with the development reports kept for the automated tests.

**Non-Goals:**
- Editing anything from the Properties card: protection bits stay in the Attributes dialog, and the default tool is not changed.
- Real colour icon imagery or reading `.info` images for the tree.
- Remembering the sort choice between runs.

## Decisions

### Properties card
**Window.**
- `fm_dialog` gains a card window: a title, up to 12 label/value lines in a 46-column layout, an optional used-space bar, and an OK button.
- Escape, Return, the close gadget and OK all close it.
- It reuses the dialog machinery: the parent window is re-activated on close, and memory is sampled when it opens.

**Fresh entry details.**
- The pane's cached entries carry no size on disk and no date.
- So the card re-reads the entry through its provider (`stat`) instead of growing every cache entry.

**Size on disk.**
- A new `fm_entry.disk_size` field holds it.
- AmigaDOS (OFS): one header block, plus the data blocks, plus one extension block per 72 data blocks, times 512 bytes.
- ZIP: the compressed size. Archive providers lack the native flag, so the card labels it "Packed size".

**Drawer counts.**
- A step-wise walk (`fm_tally_begin/step/end`) handles four entries per step, at most 6 levels deep. Archives count as files.
- The card polls its window between steps, so the counts update live and the user can close the card mid-walk.
- A walk cut short by depth or read errors is marked "(some unread)".

**File type.**
- Taken from:
  - the name (archive extensions from the provider registry, `.info`);
  - the icon (a project's default tool gives "Opens with");
  - the first 64 bytes: hunk header, IFF FORM type (ILBM, 8SVX, FTXT, ANIM, SMUS), PK\3\4, `-lh`, or printable text.
- The icon lookup suppresses requesters (`pr_WindowPtr = -1`), so a missing icon.library or disk never pops up a dialog.

**Volume details.** Volume details come from a new optional provider op, `volinfo`, which AmigaDOS implements with `Info()` on a static, longword-aligned InfoData.

### Unsorted default
- `FM_SORT_NONE` becomes the pane's default sort key, and `apply_sort` skips the sort for it.
- Going back to Unsorted from a sort re-reads the directory, because the original order is not kept. This saves a per-entry index in the 512K cache. Search-results mode keeps its current order instead.
- Drawers-first grouping is applied only while a sort is active.
- Header clicks set the same state the View menu shows, so the menu ticks always match.

### Grouped menus
- The command table gains separator entries (`FM_IS_SEP`), so the classic and GadTools menu builders share one source.
- KS1.3: a separator is a 5-pixel, non-highlighting menu item holding a one-pixel line image. Picking it is ignored.
- KS2.0+: GadTools `NM_BARLABEL`.
- The context popup takes NULL labels as separator rows, so rows can have different heights.
- A new Edit menu takes the clipboard, transfer and selection commands out of the File menu.

### Tree drawing
- Every row is drawn by hand: the background, then a two-pixel ">"/"v" marker in the indent column, then a 12-pixel line-art icon, then the label.
- The icons only need foreground and selection pens, so they work at depth 1. They use pen 3 where the screen has one.
- Hit testing is unchanged: the marker sits in the indent column the click code already treats as the expander.

### Silent console
- The volume list (task 2.1), the pool layout and the memory audit (tasks 1.2/7.3) are compiled only with `FM_REPORT`.
- `tools/make-adf.ps1 -Report` builds that variant into separate object folders and always relinks, because both variants share `out/`.
- Start-up failure messages stay in every build.

## Risks / Trade-offs

- Returning to Unsorted costs a directory re-read; on a floppy that takes seconds. This is accepted, because the alternative is a permanent per-entry cost in the cache.
- The drawer walk can be slow on large floppy trees. It is live and can be abandoned at any time, so the UI never blocks.
- **An unexplained crash.** One Guru 81000009 (FreeTwice) appeared on KS1.3 at the first Properties after a fresh boot. Five later fresh-boot runs did not reproduce it.
  - Ruled out: the misaligned-DOS-structure cause, and the fast-RAM stack cause seen in an earlier task.
  - It is tracked as a watch item and not a blocker.
- **Blank title on KS3.x.** On the KS3.x test screens the active title bar is solid black, which hides the card's title. This is a palette choice of those screens; KS1.3 shows the title.
