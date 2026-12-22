// fm_sys - runtime capability detection and fixed chip-memory pools.
// Design D1 (1.3 baseline + runtime enhancement) and D5 (fixed pools,
// stream everything) from openspec/changes/archive/2026-12-22-amiga-file-manager/design.md.
#pragma once

#include <exec/types.h>

struct DosLibrary; // dos.library base (defined in fm_sys.c, matches proto/dos.h)

// Result of the startup capability probe.
struct fm_sysinfo {
	UWORD	kickstart;      // 1, 2 or 3: classified Kickstart era
	UBYTE	intuition_major;  // intuition.library lib_Version (33/34=1.x, 36=2.x, 39+=3.x)
	UBYTE	enhanced;        // 1 = Kickstart 2.0+ AND bigmem: richer presentation (icons)
	UBYTE	bigmem;          // 1 = >= 1 MB free (chip + fast): pools/caches x4
	ULONG	chip_avail;       // AvailMem(MEMF_CHIP|MEMF_TOTAL) at startup, bytes
	ULONG	fast_avail;       // AvailMem(MEMF_FAST|MEMF_TOTAL) at startup, bytes
};

// Probe SysBase/KickTagPtr and library versions once, before opening windows.
void fm_sys_probe(void);
const struct fm_sysinfo *fm_sys_info(void);

// Called by the UI layer once intuition.library is open, to feed its version
// back into the classification (WB era is most reliably read from libraries).
void fm_sys_note_intuition(UWORD major);

// Fixed pools. Allocated once at startup, carved with a bump pointer; no
// AllocMem is allowed in hot paths afterwards (design D5). Nothing in them
// is read by the custom chips (entry cache, tree, buffers, codecs), so they
// come from any memory: fast RAM where there is some, chip on a stock A500.
enum fm_pool {
	FM_POOL_ENTRIES,  // directory entry cache (streamed listings)
	FM_POOL_TREE,     // treeview nodes
	FM_POOL_SCRATCH,  // general UI / operation scratch
	FM_POOL_ARCHIVE,  // archive codecs: 32K inflate window + tables
	FM_POOL_COUNT
};

// Allocate the pools sized for the detected system. Returns 1 on success.
// FM_POOL_ARCHIVE is optional: without it the program still runs and
// compressed archive entries report FM_ERR_NOMEM.
int fm_pool_init(void);

// Give every pool back (at exit, or after fm_pool_init failed).
void fm_pool_free(void);

// Carve `size` bytes from pool `id`. Returns NULL when exhausted.
void *fm_pool_alloc(int id, ULONG size);

// Memory for one operation (allocated when it starts, freed when it ends;
// e.g. an LHA entry's decoder). Any memory type. NULL when there is none.
// Not for hot paths: once per opened entry / write session is the rule.
void *fm_mem_alloc(ULONG size);
void fm_mem_free(void *p, ULONG size);

const char *fm_pool_name(int id);
ULONG fm_pool_total(int id);
ULONG fm_pool_used(int id);

// KPrintF a table of pool base/total/used for verification (task 1.2).
void fm_pool_report(void);

// Same report to the shell console (Write(Output())), so pool layout is
// measurable on real hardware and standalone WinUAE where KPrintF is
// debugger-only. Requires DOSBase to be open. No-op without a console.
void fm_pool_report_console(void);

extern struct DosLibrary *DOSBase;
// --- Memory audit (task 7.3), reported at exit by fm_sys_report_usage().
// Sample free chip RAM (total and largest block) into low-water marks; cheap
// (an AvailMem walk), called from the event loop, progress updates and
// when dialogs open.
void fm_sys_sample(void);
// Paint the unused part of the CLI stack at startup (call early in main),
// so fm_sys_report_usage() can tell how deep the stack ever went.
void fm_sys_stack_paint(void);
// The program's own stack (main.c): painted whole, so the report gives the
// exact peak.
void fm_sys_stack_own(void *lower, ULONG size);
// Console report: chip at start / low-water / largest block, stack peak,
// and the cache sizes the caller measured (entries, tree nodes).
void fm_sys_report_usage(ULONG pane_entries, ULONG tree_nodes);

// Debug log (KPrintF: the WinUAE debugger log, else the serial port via
// RawPutChar, which busy-waits per character with interrupts off). Only in
// builds made with DEFS=-DFM_KPRINTF: a release build must not write to the
// serial port (task 7.3 found it stalling the exit on KS1.3 + 68020 + fast
// RAM in WinUAE; on real hardware it costs time and sends junk to whatever
// is plugged in).
#ifdef FM_KPRINTF
#define FM_LOG(...) KPrintF(__VA_ARGS__)
#else
#define FM_LOG(...) ((void)0)
#endif

// One line to the CLI that started us (no-op without dos/console).
void fm_sys_say(const char *line);

// Current date and time into e's year..minute fields (the system clock;
// used for entries an archive provider creates).
struct fm_entry;
void fm_sys_now(struct fm_entry *e);

// No "Please insert volume ..." requesters between these two: opening a
// disk-based library or device (icon.library, workbench.library,
// clipboard.device) that is not there just fails. fm_sys_loud(old) puts
// the previous setting back.
APTR fm_sys_quiet(void);
void fm_sys_loud(APTR old);
