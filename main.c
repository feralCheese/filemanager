// filemanager skeleton: capability probe + fixed chip pools + one blank
// Intuition window to prove the KS1.3 / 512K baseline boots (tasks 1.1/1.2).
// Real UI lands in task 3.x.
#include "support/gcc8_c_support.h"
#include "fm_sys.h"
#include "fm_doslist.h"
#include "fm_selftest.h"
#include "fm_amigados.h"
#include "fm_zip.h"
#include "fm_lha.h"
#include "fm_inflate.h"
#include "fm_deflate.h"
#include "fm_ui.h"
#include "fm_pane.h"
#include "fm_tree.h"
#include "fm_prefs.h"
#include "fm_version.h"

// 1 = run the console self-tests (tasks 2.2/2.3) before opening the UI.
#ifndef FM_SELFTEST
#define FM_SELFTEST 0
#endif
// The program is silent on the CLI: it prints only when it cannot start.
// make DEFS=-DFM_REPORT (tools/make-adf.ps1 -Report) adds the test
// reports: the volume list at startup (task 2.1), and the pool layout and
// memory audit at exit (tasks 1.2/7.3), which t71/t73 screenshot.

#include <exec/execbase.h>
#include <exec/memory.h>
#include <exec/types.h>
#include <dos/dosextens.h>
#include <intuition/intuition.h>
#include <intuition/intuitionbase.h>
#include <proto/dos.h>
#include <proto/intuition.h>
#include <inline/exec.h>

// KPrintF (support/gcc8_c_support.c) needs the global SysBase symbol
struct ExecBase *SysBase;

// The autoinclude proto stubs (OpenWindow etc.) call through the *global*
// library pointers, so these must be defined at file scope and assigned
// from OpenLibrary's result (same pattern as DOSBase in fm_sys.c).
struct IntuitionBase *IntuitionBase;

#ifdef FM_TRAP_REPORT
// Debug aid (found the task 7.2 elf2hunk bug): build with
//   make DEFS=-DFM_TRAP_REPORT ...
// and a CPU exception in our task writes one line to DF0:crash.txt:
// exception number, PC, runtime address of fm_crash_report (minus its link
// address in out/.../filemanager.s = the load offset), a6 and the top of the
// user stack (the first long is usually a return address). Then it waits.
__attribute__((used)) ULONG fm_crash_trap, fm_crash_pc, fm_crash_a6;
__attribute__((used)) ULONG fm_crash_usp[5];
static void put_hex(char *o, ULONG v) {
	int i;
	for (i = 7; i >= 0; i--, v >>= 4)
		o[i] = "0123456789ABCDEF"[v & 15];
}
__attribute__((used, noinline)) void fm_crash_report(void) {
	static char msg[128];
	memset(msg, ' ', sizeof(msg));
	msg[0] = 0; msg[1] = 40; msg[2] = 20; // x (WORD), y (BYTE)
	memcpy(msg + 3, "TRAP", 4);
	put_hex(msg + 8, fm_crash_trap);
	memcpy(msg + 17, "PC", 2);
	put_hex(msg + 20, fm_crash_pc);
	memcpy(msg + 29, "REPORT", 6);
	put_hex(msg + 36, (ULONG)fm_crash_report);
	msg[44] = ' ';
	memcpy(msg + 45, "A6", 2);
	put_hex(msg + 48, fm_crash_a6);
	{
		int i, n = 56;
		for (i = 0; i < 5; i++, n += 9) {
			msg[n] = ' ';
			put_hex(msg + n + 1, fm_crash_usp[i]);
		}
		msg[n] = '\n';
		{ // to the boot floppy, readable from the host's ADF
			BPTR fh = DOSBase ? Open((CONST_STRPTR)"DF0:crash.txt",
						  MODE_NEWFILE) : 0;
			if (fh) {
				Write(fh, msg + 3, n - 2);
				Close(fh);
			}
		}
	}
	Wait(0);
}
void fm_trap_entry(void);
__asm__(
	"	.text\n"
	"	.even\n"
	"	.globl fm_trap_entry\n"
	"fm_trap_entry:\n"
	"	move.l (%sp)+,fm_crash_trap\n"
	"	move.l 2(%sp),fm_crash_pc\n"
	"	move.l %a6,fm_crash_a6\n"
	"	move.l %a0,-(%sp)\n"
	"	move.l %usp,%a0\n"
	"	move.l %a0,fm_crash_usp\n"
	"	move.l (%a0),fm_crash_usp+4\n"
	"	move.l 4(%a0),fm_crash_usp+8\n"
	"	move.l 8(%a0),fm_crash_usp+12\n"
	"	move.l 12(%a0),fm_crash_usp+16\n"
	"	move.l (%sp)+,%a0\n"
	"	move.l #fm_crash_report,2(%sp)\n"
	"	rte\n");
#endif

// The program runs on its own stack (task 7.3): the memory audit measured
// the CLI's default 4000 bytes as fully used on KS1.3 - Intuition, layers
// and graphics run on the caller's stack, plus dialogs over the event loop
// and recursive copies - so depending on the user's "Stack" setting meant
// overflowing it. KS1.3 has no StackSwap() (2.0+), so this does what 1.3-era
// startup code did: under Forbid(), point tc_SPLower/tc_SPUpper at the new
// stack and switch SP, run, switch back. Allocated once at startup (D5).
// Entry point: the first code in the executable (the only code in section
// .text.unlikely, which the linker places first). 68000 instructions only.
// An accelerated build (task 7.2: CPU=68030 / 68060) is compiled with 68020+
// instructions everywhere else - even the C startup and main() may use
// them - so it checks exec's AttnFlags here, before any compiled code runs,
// and refuses a plain 68000 with one line on the CLI and return code 20
// instead of crashing ("Software error - task held"). Then it continues in
// crt_start (support/gcc8_c_support.c), which returns main()'s result.
#if defined(__mc68020__) || defined(__mc68030__) || defined(__mc68040__) \
	|| defined(__mc68060__)
__asm__(
	"	.pushsection .text.unlikely,\"ax\",@progbits\n"
	"	.even\n"
	"	.globl _start\n"
	"_start:\n"
	"	move.l 4.w,%a0\n"
	"	btst #1,297(%a0)\n"                /* AttnFlags low byte: AFB_68020 */
	"	jeq 1f\n"
	"	jmp crt_start\n"
	"1:	movem.l %d2-%d5/%a2/%a6,-(%sp)\n"
	"	move.l %a0,%a6\n"
	/* Started from Workbench (pr_CLI == 0): take the WBStartup message
	   now and reply to it last, or Workbench waits for it forever. */
	"	sub.l %a1,%a1\n"
	"	jsr -294(%a6)\n"                    /* FindTask(NULL) */
	"	move.l %d0,%a2\n"
	"	moveq #0,%d4\n"                      /* WBStartup message */
	"	tst.l 172(%a2)\n"                    /* pr_CLI */
	"	jne 4f\n"
	"	lea 92(%a2),%a0\n"                   /* pr_MsgPort */
	"	jsr -384(%a6)\n"                    /* WaitPort */
	"	lea 92(%a2),%a0\n"
	"	jsr -372(%a6)\n"                    /* GetMsg */
	"	move.l %d0,%d4\n"
	"4:	lea fm_cpu_dos(%pc),%a1\n"
	"	moveq #0,%d0\n"
	"	jsr -552(%a6)\n"                    /* OpenLibrary("dos.library", 0) */
	"	tst.l %d0\n"
	"	jeq 3f\n"
	"	move.l %d0,%a6\n"
	"	tst.l %d4\n"
	"	jne 5f\n"
	"	jsr -60(%a6)\n"                     /* Output() */
	"	move.l %d0,%d1\n"
	"	jeq 2f\n"
	"	lea fm_cpu_msg(%pc),%a0\n"
	"	move.l %a0,%d2\n"
	"	moveq #fm_cpu_msg_end-fm_cpu_msg,%d3\n"
	"	jsr -48(%a6)\n"                     /* Write(Output(), msg, len) */
	"	jra 2f\n"
	/* From Workbench there is no CLI: show the line in a console window
	   for five seconds. */
	"5:	lea fm_cpu_con(%pc),%a0\n"
	"	move.l %a0,%d1\n"
	"	move.l #1005,%d2\n"                  /* MODE_OLDFILE */
	"	jsr -30(%a6)\n"                     /* Open */
	"	move.l %d0,%d5\n"
	"	jeq 2f\n"
	"	move.l %d5,%d1\n"
	"	lea fm_cpu_msg(%pc),%a0\n"
	"	move.l %a0,%d2\n"
	"	moveq #fm_cpu_msg_end-fm_cpu_msg,%d3\n"
	"	jsr -48(%a6)\n"                     /* Write */
	"	move.l #250,%d1\n"
	"	jsr -198(%a6)\n"                    /* Delay(5 s) */
	"	move.l %d5,%d1\n"
	"	jsr -36(%a6)\n"                     /* Close */
	"2:	move.l %a6,%a1\n"
	"	move.l 4.w,%a6\n"
	"	jsr -414(%a6)\n"                    /* CloseLibrary(dos) */
	"3:	move.l 4.w,%a6\n"
	"	tst.l %d4\n"
	"	jeq 6f\n"
	"	jsr -132(%a6)\n"                    /* Forbid: reply, then exit */
	"	move.l %d4,%a1\n"
	"	jsr -378(%a6)\n"                    /* ReplyMsg */
	"6:	movem.l (%sp)+,%d2-%d5/%a2/%a6\n"
	"	moveq #20,%d0\n"
	"	rts\n"
	"fm_cpu_dos:\n"
	"	.asciz \"dos.library\"\n"
	"fm_cpu_con:\n"
	"	.asciz \"CON:20/30/600/40/File Manager\"\n"
	"fm_cpu_msg:\n"
	"	.ascii \"filemanager: this build needs a 68020 or better;"
	" use filemanager.exe (the 68000 build).\\n\"\n"
	"fm_cpu_msg_end:\n"
	"	.even\n"
	"	.popsection\n");
#else
__asm__(
	"	.pushsection .text.unlikely,\"ax\",@progbits\n"
	"	.even\n"
	"	.globl _start\n"
	"_start:\n"
	"	jmp crt_start\n"
	"	.popsection\n");
#endif

#define FM_STACK_SIZE 16384
static int fm_main(void);
int fm_stack_call(int (*fn)(void), void *lower, void *upper);
__asm__(
	"	.text\n"
	"	.even\n"
	"	.globl fm_stack_call\n"
	"fm_stack_call:\n"
	"	movem.l %d2-%d7/%a2-%a6,-(%sp)\n"   /* 11 regs = 44 bytes */
	"	move.l 48(%sp),%a2\n"               /* fn */
	"	move.l 52(%sp),%d2\n"               /* lower */
	"	move.l 56(%sp),%d3\n"               /* upper */
	"	move.l 4.w,%a6\n"
	"	sub.l %a1,%a1\n"
	"	jsr -294(%a6)\n"                    /* FindTask(NULL) */
	"	move.l %d0,%a3\n"
	"	jsr -132(%a6)\n"                    /* Forbid() */
	"	move.l 58(%a3),%d4\n"               /* old tc_SPLower */
	"	move.l 62(%a3),%d5\n"               /* old tc_SPUpper */
	"	move.l %d2,58(%a3)\n"
	"	move.l %d3,62(%a3)\n"
	"	move.l %sp,%d6\n"
	"	move.l %d3,%sp\n"
	"	jsr -138(%a6)\n"                    /* Permit() */
	"	jsr (%a2)\n"                        /* fn() */
	"	move.l %d0,%d7\n"
	"	move.l 4.w,%a6\n"
	"	jsr -132(%a6)\n"                    /* Forbid() */
	"	move.l %d6,%sp\n"
	"	move.l %d4,58(%a3)\n"
	"	move.l %d5,62(%a3)\n"
	"	jsr -138(%a6)\n"                    /* Permit() */
	"	move.l %d7,%d0\n"
	"	movem.l (%sp)+,%d2-%d7/%a2-%a6\n"
	"	rts\n");

static int fm_main_stack(void);

int main(void) {
	int rc;
	struct Process *pr;
	struct Message *wbmsg = 0;

	SysBase = *((struct ExecBase**)4UL);
	// Started from Workbench: the WBStartup message waits on the process
	// port. It must be taken before any DOS call - dos.library sends its
	// packets through that port, and finding a foreign message there is
	// Guru 87000004 (AN_AsyncPkt, seen on real hardware) - and replied to
	// at exit, under Forbid() so Workbench unloads us only once we are done.
	pr = (struct Process *)FindTask(0);
	if (pr->pr_Task.tc_Node.ln_Type == NT_PROCESS && !pr->pr_CLI) {
		WaitPort(&pr->pr_MsgPort);
		wbmsg = GetMsg(&pr->pr_MsgPort);
	}
	rc = fm_main_stack();
	if (wbmsg) {
		Forbid();
		ReplyMsg(wbmsg);
	}
	return rc;
}

static int fm_main_stack(void) {
	UBYTE *stack;
	int rc;

#ifdef FM_NO_OWN_STACK // diagnostics: run on the CLI's stack
	stack = 0;
#else
	// Chip memory on Kickstart 1.x: with the stack in fast RAM, KS1.3
	// corrupted memory (Guru 81000009 at exit) on an A500 + 68020 + fast
	// RAM (task 7.3). 2.0+ is fine with any memory.
	stack = AllocMem(FM_STACK_SIZE,
			 SysBase->LibNode.lib_Version < 36 ? MEMF_CHIP
							     : MEMF_PUBLIC);
#endif
	if (!stack) { // run on the CLI's stack, measured as before
		fm_sys_stack_paint();
		return fm_main();
	}
	fm_sys_stack_own(stack, FM_STACK_SIZE); // paints it for the audit
	rc = fm_stack_call(fm_main, stack, stack + FM_STACK_SIZE);
	FreeMem(stack, FM_STACK_SIZE);
	return rc;
}

static int fm_main(void) {
#ifdef FM_TRAP_REPORT
	FindTask(0)->tc_TrapCode = (APTR)fm_trap_entry;
#endif

	// Task 1.2: detect system capability and bring up the fixed pools before
	// anything else allocates.
	fm_sys_probe();
	const struct fm_sysinfo *si = fm_sys_info();
	FM_LOG("filemanager: kickstart era %d, chip=%luK fast=%luK enhanced=%d\n",
		si->kickstart, si->chip_avail / 1024, si->fast_avail / 1024,
		si->enhanced);

	// dos.library: the AmigaDOS provider, and start-up failure messages.
	DOSBase = (struct DosLibrary *)OpenLibrary((CONST_STRPTR)"dos.library", 0);

	// (An accelerated build's CPU check is in _start, above: it has to run
	// before any 68020 code.)

	if (!fm_pool_init()) {
		fm_pool_free();
		fm_sys_say("filemanager: not enough memory for its buffers\n");
		if (DOSBase)
			CloseLibrary((struct Library *)DOSBase);
		return 1;
	}
	fm_pool_report();

	// Providers: AmigaDOS is the default for every path (task 2.3).
	fm_provider_register(&fm_amigados_ops);
	// ZIP archives browse as locations "<file>.zip/..." (task 6.1).
	fm_provider_register(&fm_zip_ops);
	// LHA/LZH archives browse as "<file>.lha/..." (change lha-provider).
	// Registration order is the order of the File menu's create commands:
	// "Create ZIP...", "Create LHA...".
	fm_provider_register(&fm_lha_ops);
	fm_inflate_init(); // window from FM_POOL_ARCHIVE (task 6.2)
	fm_deflate_init(); // 8K window + tables, same pool (task 6.3)
	fm_prefs_load();   // the computer's name (FileManager.prefs)

#ifdef FM_REPORT
	// Task 2.1: the mounted volumes from the AmigaDOS device list, as the
	// tree shows them under the computer root.
	fm_doslist_report_console();
	fm_doslist_report_drives();
#endif
#if FM_SELFTEST
	// Provider self-tests printed to the CLI (need RAM:, see fm_selftest.c):
	// task 2.2 streamed listing, task 2.3 file operations.
	fm_selftest_task22();
	fm_selftest_task23();
	fm_selftest_lha_route();
	fm_selftest_lz5();
#endif

	IntuitionBase = (struct IntuitionBase *)
		OpenLibrary((CONST_STRPTR)"intuition.library", 0);
	if (!IntuitionBase) {
		fm_sys_say("filemanager: intuition.library unavailable\n");
		fm_pool_free();
		if (DOSBase)
			CloseLibrary((struct Library *)DOSBase);
		return 1;
	}
	struct Library *ilib = (struct Library *)IntuitionBase;
	fm_sys_note_intuition(ilib->lib_Version);

	// Task 3.1: main window, menus and shortcut dispatch until Quit.
	if (fm_ui_run() != 0)
		fm_sys_say("filemanager: the main window could not be opened\n");

	CloseLibrary((struct Library *)IntuitionBase);
	fm_pool_report();
#ifdef FM_REPORT
	fm_pool_report_console();
	fm_sys_report_usage(fm_pane_capacity(), fm_tree_nodes_max());
#endif
	fm_pool_free();
	FM_LOG("filemanager: exited cleanly\n");
	if (DOSBase)
		CloseLibrary((struct Library *)DOSBase);
	return 0;
}