#include "support/gcc8_c_support.h"
#include "fm_sys.h"

#include <exec/execbase.h>
#include <exec/memory.h>
#include <dos/dosextens.h>
#include <proto/dos.h>
#include <inline/exec.h>

extern struct ExecBase *SysBase;

// dos.library base, opened by main so proto stubs below resolve.
struct DosLibrary *DOSBase;

static struct fm_sysinfo sysinfo;

static struct {
	APTR base;
	ULONG total;
	ULONG used;
} pools[FM_POOL_COUNT];

// Base pool sizes. The whole program must fit the ~150-200K that remains
// after Workbench on a stock 512K A500, so the baseline is deliberately
// modest; the enhanced path scales the caches when a newer system with
// more chip is detected (design D1/D5). Exact tuning happens in task 7.3.
static const ULONG base_pool_sizes[FM_POOL_COUNT] = {
	8 * 1024,  // FM_POOL_ENTRIES
	4 * 1024,  // FM_POOL_TREE
	8 * 1024,  // FM_POOL_SCRATCH
	// Archive codecs, never scaled: inflate's 32K window (the format's
	// maximum distance) + 512-byte input buffer (fm_inflate.c), and
	// deflate's 8K window + 4K hash heads + 4.1K block output
	// (fm_deflate.c). Both carved once; they may run at the same time
	// (copying from one archive into a new one).
	49 * 1024,       // FM_POOL_ARCHIVE
};

static const char *const pool_names[FM_POOL_COUNT] = {
	"entries", "tree", "scratch", "archive",
};

void fm_sys_probe(void) {
	memset(&sysinfo, 0, sizeof(sysinfo));

	// Kickstart era from exec's version: 33/34 = 1.2/1.3, 36/37 = 2.x,
	// 39+ = 3.x (40 = 3.1, 47 = 3.2). (KickTagPtr, used before, is NULL on
	// most 2.x/3.x machines too.) The API baseline is "1.3 or older".
	{
		UWORD ev = SysBase->LibNode.lib_Version;
		sysinfo.kickstart = ev >= 39 ? 3 : ev >= 36 ? 2 : 1;
	}

	// intuition.library is opened by the UI layer after this probe; its
	// version is the reliable WB-era signal (v36=WB2.0, v39=WB3.0).
	// Fallback: dos.library tracks the same eras. Filled by fm_sys_set_libver.
	sysinfo.intuition_major = 0;

	// No MEMF_TOTAL here: that flag only exists from Kick 2.0 up and KS1.3
	// returns garbage for unrecognised bits. Free-available is the number
	// that matters for pool sizing anyway (task 7.3 will refine).
	// MEMF_PUBLIC is KS1.3's "chip or fast" mask; use it so the numbers
	// are meaningful on both 1.3 (no MEMF_TOTAL) and 2.x+.
	sysinfo.chip_avail = AvailMem(MEMF_CHIP | MEMF_PUBLIC);
	sysinfo.fast_avail = AvailMem(MEMF_FAST | MEMF_PUBLIC);

	// bigmem: memory to spare for bigger caches (any Kickstart).
	// enhanced: richer presentation needs a newer system as well.
	// Baseline behaviour (KS1.3, 512K) must never depend on either.
	sysinfo.bigmem =
		sysinfo.chip_avail + sysinfo.fast_avail >= 1024UL * 1024;
	sysinfo.enhanced = sysinfo.bigmem && sysinfo.kickstart >= 2;
}

void fm_sys_note_intuition(UWORD major) {
	sysinfo.intuition_major = (UBYTE)major;
	if (major >= 39 && sysinfo.kickstart < 3)
		sysinfo.kickstart = 3; // WB3.0+ ships intuition v39+
	sysinfo.enhanced = sysinfo.bigmem && sysinfo.kickstart >= 2;
}

const struct fm_sysinfo *fm_sys_info(void) {
	return &sysinfo;
}

int fm_pool_init(void) {
	const struct fm_sysinfo *si = fm_sys_info();
	int ok = 1;

	for (int i = 0; i < FM_POOL_COUNT; i++) {
		ULONG size = base_pool_sizes[i];
		// Scale caches on enhanced systems; keep the baseline identical.
		if (si->bigmem && i != FM_POOL_SCRATCH && i != FM_POOL_ARCHIVE)
			size *= 4;

		// Any memory (fast first): keeps chip free for graphics.
		pools[i].base = AllocMem(size, MEMF_PUBLIC | MEMF_CLEAR);
		pools[i].total = pools[i].base ? size : 0;
		pools[i].used = 0;
		if (!pools[i].base && i != FM_POOL_ARCHIVE)
			ok = 0;
	}
	return ok;
}

void fm_pool_free(void) {
	for (int i = 0; i < FM_POOL_COUNT; i++) {
		if (pools[i].base)
			FreeMem(pools[i].base, pools[i].total);
		pools[i].base = 0;
		pools[i].total = pools[i].used = 0;
	}
}

void *fm_pool_alloc(int id, ULONG size) {
	if (id < 0 || id >= FM_POOL_COUNT)
		return NULL;
	// Align to longword.
	ULONG need = (size + 3) & ~3UL;
	if (!pools[id].base || pools[id].used + need > pools[id].total)
		return NULL;
	void *p = (UBYTE *)pools[id].base + pools[id].used;
	pools[id].used += need;
	return p;
}

// Per-operation buffers (an LHA entry's decoder, an LHA write session):
// held only while that operation runs, so they are not pool memory.
void *fm_mem_alloc(ULONG size) {
	return AllocMem(size, MEMF_PUBLIC);
}

void fm_mem_free(void *p, ULONG size) {
	if (p)
		FreeMem(p, size);
}

const char *fm_pool_name(int id) {
	return (id >= 0 && id < FM_POOL_COUNT) ? pool_names[id] : "?";
}

ULONG fm_pool_total(int id) {
	return (id >= 0 && id < FM_POOL_COUNT) ? pools[id].total : 0;
}

ULONG fm_pool_used(int id) {
	return (id >= 0 && id < FM_POOL_COUNT) ? pools[id].used : 0;
}

void fm_pool_report(void) {
	FM_LOG("fm pools:\n");
	ULONG total = 0;
	for (int i = 0; i < FM_POOL_COUNT; i++) {
		FM_LOG("  %-8s base=%08lx total=%6lu used=%6lu%s\n",
			pool_names[i], (ULONG)pools[i].base,
			pools[i].total, pools[i].used,
			pools[i].base ? "" : "  ALLOC FAILED");
		total += pools[i].total;
	}
	FM_LOG("  pool total: %lu bytes\n", total);
}

// --- console variant (no stdio available; hand-rolled formatter) ---------

static char report_buf[768];
static char *report_p;
static char *const report_end = report_buf + sizeof(report_buf) - 1;

static void report_str(const char *s) {
	while (*s && report_p < report_end)
		*report_p++ = *s++;
}

static void report_ulong(ULONG v) {
	char tmp[12];
	int n = 0;
	if (v == 0)
		tmp[n++] = '0';
	while (v && n < (int)sizeof(tmp)) {
		tmp[n++] = '0' + (v % 10);
		v /= 10;
	}
	while (n > 0 && report_p < report_end)
		*report_p++ = tmp[--n];
}

void fm_pool_report_console(void) {
	if (!DOSBase)
		return;
	BPTR con = Output();
	if (!con)
		return; // not started from a shell/console

	report_p = report_buf;
	const struct fm_sysinfo *si = fm_sys_info();
	report_str("filemanager pools:\n");
	ULONG total = 0;
	for (int i = 0; i < FM_POOL_COUNT; i++) {
		report_str("  ");
		report_str(pool_names[i]);
		for (int pad = strlen(pool_names[i]); pad < 8 && report_p < report_end; pad++)
			*report_p++ = ' ';
		report_str("total=");
		report_ulong(pools[i].total);
		report_str(" used=");
		report_ulong(pools[i].used);
		if (!pools[i].base)
			report_str(" ALLOC FAILED");
		else
			report_str(TypeOfMem(pools[i].base) & MEMF_CHIP ? " chip"
									   : " fast");
		if (report_p < report_end)
			*report_p++ = '\n';
		total += pools[i].total;
	}
	report_str("  total=");
	report_ulong(total);
	report_str("  chip=");
	report_ulong(si->chip_avail / 1024);
	report_str("K fast=");
	report_ulong(si->fast_avail / 1024);
	report_str("K kick=");
	report_ulong(si->kickstart);
	report_str(" big=");
	report_ulong(si->bigmem);
	report_str(" enh=");
	report_ulong(si->enhanced);
	if (report_p < report_end)
		*report_p++ = '\n';

	Write(con, report_buf, (LONG)(report_p - report_buf));
}
// ---- memory audit (task 7.3) ------------------------------------------------

static ULONG chip_low = 0xFFFFFFFFUL, chip_big_low = 0xFFFFFFFFUL;

void fm_sys_sample(void) {
	ULONG c = AvailMem(MEMF_CHIP);
	ULONG b = AvailMem(MEMF_CHIP | MEMF_LARGEST);
	if (c < chip_low)
		chip_low = c;
	if (b < chip_big_low)
		chip_big_low = b;
}

#define STACK_PAINT 0xA5
// Bytes above main's frame assumed in use at startup (startup code, main's
// own frame) and never painted; the report adds them to the peak.
#define STACK_ABOVE 512
static UBYTE *paint_lo, *paint_top;
static ULONG stack_size;

void fm_sys_stack_paint(void) {
	struct Process *pr = (struct Process *)FindTask(0);
	struct CommandLineInterface *cli;
	volatile UBYTE here = 0; // its address: about the current SP
	UBYTE *sp = (UBYTE *)&here, *lo, *p;

	if (pr->pr_Task.tc_Node.ln_Type != NT_PROCESS || !pr->pr_CLI)
		return; // only measured when started from a CLI
	cli = (struct CommandLineInterface *)BADDR(pr->pr_CLI);
	stack_size = (ULONG)cli->cli_DefaultStack * 4;
	if (stack_size <= STACK_ABOVE + 256)
		return;
	lo = sp - (stack_size - STACK_ABOVE);
	// Where the task's bounds describe this stack (2.0+ RunCommand),
	// never paint below them.
	if ((UBYTE *)pr->pr_Task.tc_SPLower < sp
	    && sp < (UBYTE *)pr->pr_Task.tc_SPUpper
	    && lo < (UBYTE *)pr->pr_Task.tc_SPLower + 16)
		lo = (UBYTE *)pr->pr_Task.tc_SPLower + 16;
	paint_top = sp - 64; // leave this function's own frame alone
	for (p = lo; p < paint_top; p++)
		*p = STACK_PAINT;
	paint_lo = lo;
}

static int own_stack; // paint covers a whole stack of our own

void fm_sys_stack_own(void *lower, ULONG size) {
	UBYTE *p;
	paint_lo = (UBYTE *)lower;
	paint_top = paint_lo + size;
	stack_size = size;
	own_stack = 1;
	for (p = paint_lo; p < paint_top; p++)
		*p = STACK_PAINT;
}

void fm_sys_report_usage(ULONG pane_entries, ULONG tree_nodes) {
	if (!DOSBase)
		return;
	BPTR con = Output();
	if (!con)
		return;
	report_p = report_buf;
	fm_sys_sample();
	report_str("memory audit: chip free at start ");
	report_ulong(sysinfo.chip_avail / 1024);
	report_str("K, low-water ");
	report_ulong(chip_low / 1024);
	report_str("K, largest block low ");
	report_ulong(chip_big_low / 1024);
	report_str("K\n");
	if (paint_lo) {
		UBYTE *p = paint_lo;
		while (p < paint_top && *p == STACK_PAINT)
			p++;
		report_str(own_stack ? "  stack peak " : "  stack peak ~");
		report_ulong(own_stack ? (ULONG)(paint_top - p)
				       : (ULONG)(paint_top + 64 - p) + STACK_ABOVE);
		report_str(" of ");
		report_ulong(stack_size);
		report_str(p == paint_lo ? " bytes (paint all used!)\n"
					 : " bytes\n");
	}
	report_str("  caches: pane ");
	report_ulong(pane_entries);
	report_str(" entries, tree ");
	report_ulong(tree_nodes);
	report_str(" nodes\n");
	Write(con, report_buf, (LONG)(report_p - report_buf));
}

void fm_sys_say(const char *line) {
	BPTR o;
	if (!DOSBase)
		return;
	if ((o = Output())) {
		Write(o, (APTR)line, (LONG)strlen(line));
		return;
	}
	// Started from Workbench: no CLI to print on, so a console window
	// shows the line for five seconds.
	if ((o = Open((CONST_STRPTR)"CON:20/30/600/40/File Manager",
		      MODE_NEWFILE))) {
		Write(o, (APTR)line, (LONG)strlen(line));
		Delay(250);
		Close(o);
	}
}

APTR fm_sys_quiet(void) {
	struct Process *me = (struct Process *)FindTask(0);
	APTR old = me->pr_WindowPtr;
	me->pr_WindowPtr = (APTR)-1;
	return old;
}

void fm_sys_loud(APTR old) {
	((struct Process *)FindTask(0))->pr_WindowPtr = old;
}
