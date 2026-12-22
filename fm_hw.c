// fm_hw - machine details for the Computer properties card. See fm_hw.h.
//
// Chipset: Agnus/Alice id from VPOSR, Denise/Lisa id from DENISEID (an OCS
// Denise has no id register: the read returns whatever is on the bus, so
// the id must read the same 16 times in a row to count).
//
// CPU: exec's AttnFlags, refined in supervisor mode - Kickstart 1.3 knows
// no 68030 (it reports a 68020), so a 68020 is tested for the 68030's
// "freeze data cache" CACR bit, which a 68020 does not have. The 68060's
// PCR register tells a full 68060 from an EC/LC060.
// FPU: AttnFlags; a 68881 and a 68882 differ in their FSAVE idle frame size.
// MMU: the translation-control register's enable bit (68030: PMOVE TC;
// 68040/68060: MOVEC TC). A CPU without an MMU traps on that instruction:
// the probe catches illegal-instruction and F-line exceptions and reports
// "none" instead.
//
// No clock speed: measuring it needs timed loops with task switching off,
// which froze the machine for seconds under fast emulation (dropped at
// the user's request).
#include "support/gcc8_c_support.h"
#include "fm_hw.h"

#include <exec/types.h>
#include <exec/execbase.h>
#include <exec/memory.h>
#include <inline/exec.h>

extern struct ExecBase *SysBase;

#ifndef AFF_68060
#define AFF_68060 (1 << 7)
#endif
#ifndef AFF_FPU40
#define AFF_FPU40 (1 << 6)
#endif

// ---- supervisor probes -----------------------------------------------------
// fm_hw_super runs through exec's Supervisor() and ends with RTE. It reads
// the operation from fm_hw_op and leaves the result in fm_hw_val, and 1 in
// fm_hw_trapped when the instruction was refused (illegal / F-line). Every
// probed instruction is 4 bytes long, which the trap handler skips.
// MOVEC/PMOVE/FSAVE are written as raw words so the 68000 build assembles
// them; they only ever run on a CPU that has them (or traps cleanly).
#define OP_CACR030 1 // 68020: CACR bit 9 sticks only on a 68030
#define OP_TC030   2 // 68030: PMOVE TC (traps on an EC030)
#define OP_TC040   3 // 68040/68060: MOVEC TC
#define OP_PCR060  4 // 68060: MOVEC PCR
#define OP_FPUSIZE 5 // 68881/68882: FNOP, FSAVE, idle frame size byte
#define OP_FNOP    6 // any FPU: FNOP (traps when there is none)
extern ULONG fm_hw_op, fm_hw_val, fm_hw_trapped;
void fm_hw_super(void);
__asm__(
	"	.pushsection .bss\n"
	"	.even\n"
	"	.globl fm_hw_op\n"
	"	.globl fm_hw_val\n"
	"	.globl fm_hw_trapped\n"
	"fm_hw_op:	.skip 4\n"
	"fm_hw_val:	.skip 4\n"
	"fm_hw_trapped:	.skip 4\n"
	"	.popsection\n"
	"	.pushsection .text\n"
	"	.even\n"
	"	.globl fm_hw_super\n"
	"fm_hw_super:\n"
	"	movem.l %d2/%a2-%a3,-(%sp)\n"
	"	.word 0x4E7A,0x8801\n"           /* movec vbr,a0 */
	"	move.l 0x10(%a0),%a2\n"           /* illegal instruction vector */
	"	move.l 0x2C(%a0),%a3\n"           /* F-line vector */
	"	lea fm_hw_trap(%pc),%a1\n"
	"	move.l %a1,0x10(%a0)\n"
	"	move.l %a1,0x2C(%a0)\n"
	"	moveq #0,%d0\n"
	"	moveq #0,%d1\n"
	"	move.l fm_hw_op,%d2\n"
	"	cmp.l #1,%d2\n"
	"	jne 2f\n"
	"	.word 0x4E7A,0x2002\n"           /* movec cacr,d2 */
	"	move.l %d2,%d0\n"
	"	bset #9,%d0\n"
	"	.word 0x4E7B,0x0002\n"           /* movec d0,cacr */
	"	.word 0x4E7A,0x0002\n"           /* movec cacr,d0 */
	"	.word 0x4E7B,0x2002\n"           /* movec d2,cacr */
	"	jra 9f\n"
	"2:	cmp.l #2,%d2\n"
	"	jne 3f\n"
	"	clr.l -(%sp)\n"
	"	.word 0xF017,0x4200\n"           /* pmove tc,(sp) */
	"	move.l (%sp)+,%d0\n"
	"	jra 9f\n"
	"3:	cmp.l #3,%d2\n"
	"	jne 4f\n"
	"	.word 0x4E7A,0x0003\n"           /* movec tc,d0 */
	"	jra 9f\n"
	"4:	cmp.l #4,%d2\n"
	"	jne 5f\n"
	"	.word 0x4E7A,0x0808\n"           /* movec pcr,d0 */
	"	jra 9f\n"
	"5:	cmp.l #5,%d2\n"
	"	jne 6f\n"
	"	.word 0xF280,0x0000\n"           /* fnop: the FPU is now idle */
	"	lea -64(%sp),%sp\n"
	"	move.l %sp,%a1\n"
	"	.word 0xF311\n"                  /* fsave (a1) */
	"	move.b 1(%a1),%d0\n"              /* frame size: $18 68881, $38 68882 */
	"	.word 0xF351\n"                  /* frestore (a1) */
	"	lea 64(%sp),%sp\n"
	"	jra 9f\n"
	"6:	cmp.l #6,%d2\n"
	"	jne 9f\n"
	"	.word 0xF280,0x0000\n"           /* fnop */
	"9:	move.l %d0,fm_hw_val\n"
	"	move.l %d1,fm_hw_trapped\n"
	"	move.l %a2,0x10(%a0)\n"
	"	move.l %a3,0x2C(%a0)\n"
	"	movem.l (%sp)+,%d2/%a2-%a3\n"
	"	rte\n"
	"fm_hw_trap:\n"                       /* format 0 frame: SR, PC */
	"	addq.l #4,2(%sp)\n"
	"	moveq #1,%d1\n"
	"	rte\n"
	"	.popsection\n");

// Runs one probe with interrupts off. Returns 1 and the value, or 0 when
// the CPU refused the instruction.
static int probe(ULONG op, ULONG *val) {
	fm_hw_op = op;
	fm_hw_val = 0;
	fm_hw_trapped = 0;
	Disable();
	Supervisor((ULONG (*)())fm_hw_super);
	Enable();
	*val = fm_hw_val;
	return !fm_hw_trapped;
}

// ---- chipset -----------------------------------------------------------------

static void chipset(struct fm_hwinfo *h) {
	UWORD agnus = (UWORD)((*(volatile UWORD *)0xDFF004 >> 8) & 0x7F);
	UWORD d0 = *(volatile UWORD *)0xDFF07C & 0xFF, d;
	int i, same = 1, alice = 0, ecs_agnus = 0, lisa = 0, ecs_denise = 0;
	const char *s;

	for (i = 0; i < 16; i++) {
		d = *(volatile UWORD *)0xDFF07C & 0xFF;
		if (d != d0)
			same = 0;
	}
	if (same) {
		lisa = d0 == 0xF8;
		ecs_denise = d0 == 0xFC;
	}
	if (agnus & 0x20) { // 8372 ECS Agnus ($20/$30), 8374 Alice ($22,$23/...)
		if (agnus & 0x02)
			alice = 1;
		else
			ecs_agnus = 1;
	}
	if (alice || lisa)
		s = "AGA";
	else if (ecs_agnus && ecs_denise)
		s = "ECS";
	else if (ecs_agnus)
		s = "ECS Agnus, OCS Denise";
	else if (ecs_denise)
		s = "OCS Agnus, ECS Denise";
	else
		s = "OCS";
	for (i = 0; s[i] && i < (int)sizeof(h->chipset) - 1; i++)
		h->chipset[i] = s[i];
	h->chipset[i] = 0;
}

// ---- memory ------------------------------------------------------------------

static void memory(struct fm_hwinfo *h) {
	struct MemHeader *mh;
	ULONG lower, size;

	h->chip_kb = h->slow_kb = h->fast_kb = 0;
	Forbid();
	for (mh = (struct MemHeader *)SysBase->MemList.lh_Head;
	     mh->mh_Node.ln_Succ; mh = (struct MemHeader *)mh->mh_Node.ln_Succ) {
		lower = (ULONG)mh->mh_Lower;
		// The header and exec's own data sit at the start of a region:
		// round up to the 64K the hardware comes in.
		size = ((ULONG)mh->mh_Upper - lower + 0xFFFF) & ~0xFFFFUL;
		if (mh->mh_Attributes & MEMF_CHIP)
			h->chip_kb += size >> 10;
		else if (lower >= 0xC00000 && lower < 0xDC0000) // trapdoor "slow"
			h->slow_kb += size >> 10;
		else
			h->fast_kb += size >> 10;
	}
	Permit();
}

// ---- CPU, FPU, MMU -----------------------------------------------------------

void fm_hw_probe(struct fm_hwinfo *h) {
	UWORD af = SysBase->AttnFlags;
	ULONG v, pcr = 0;

	chipset(h);
	h->ntsc = SysBase->VBlankFrequency == 60;
	h->kick_ver = SysBase->LibNode.lib_Version;
	h->kick_rev = SysBase->LibNode.lib_Revision;
	memory(h);

	h->cpu_ec = 0;
	h->fpu = 0;
	h->mmu = FM_HW_MMU_NONE;
	if (af & AFF_68060)
		h->cpu = 68060;
	else if (af & AFF_68040)
		h->cpu = 68040;
	else if (af & AFF_68030)
		h->cpu = 68030;
	else if (af & AFF_68020)
		h->cpu = (probe(OP_CACR030, &v) && (v & (1UL << 9))) ? 68030 : 68020;
	else if (af & AFF_68010)
		h->cpu = 68010;
	else
		h->cpu = 68000;

	// Without 68060.library, exec reports a 68060 as a 68040: only a 68060
	// has the PCR register (a 68040 traps on it).
	if (h->cpu >= 68040 && probe(OP_PCR060, &pcr))
		h->cpu = 68060;

	switch (h->cpu) {
	case 68060:
		// PCR id $0430: full 68060; $0431: EC/LC060 (no FPU). Whether the
		// FPU works (not disabled through PCR) shows by running one.
		if ((pcr >> 16) == 0x0431)
			h->cpu_ec = 1;
		else if (probe(OP_FNOP, &v))
			h->fpu = 68060;
		if (probe(OP_TC040, &v))
			h->mmu = (v & 0x8000) ? FM_HW_MMU_ON : FM_HW_MMU_OFF;
		break;
	case 68040:
		// The flags come from 68040.library; without it, try the FPU
		// (an LC/EC040 has none and traps).
		if ((af & (AFF_FPU40 | AFF_68881 | AFF_68882)) || probe(OP_FNOP, &v))
			h->fpu = 68040;
		if (probe(OP_TC040, &v))
			h->mmu = (v & 0x8000) ? FM_HW_MMU_ON : FM_HW_MMU_OFF;
		break;
	case 68030:
		if (probe(OP_TC030, &v))
			h->mmu = (v & 0x80000000UL) ? FM_HW_MMU_ON : FM_HW_MMU_OFF;
		// the FPU of a 68020 and a 68030 is external: as below
		__attribute__((fallthrough));
	case 68020:
		if ((af & (AFF_68881 | AFF_68882)) || probe(OP_FNOP, &v)) {
			if (probe(OP_FPUSIZE, &v) && (v == 0x18 || v == 0x38))
				h->fpu = v == 0x38 ? 68882 : 68881;
			else
				h->fpu = (af & AFF_68882) ? 68882 : 68881;
		}
		break;
	}

}
