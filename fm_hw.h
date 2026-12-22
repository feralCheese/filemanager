// fm_hw - what machine this is, for the Computer properties card: chipset,
// Kickstart, CPU / FPU / MMU, chip / slow / fast memory.
// Works on every Kickstart from 1.3 and every 680x0; the CPU-specific probes
// run in supervisor mode with illegal-instruction and F-line traps caught,
// so a missing unit reads as "none" instead of crashing.
#pragma once

#include <exec/types.h>

#define FM_HW_MMU_NONE  0 // no MMU on the CPU (68000-68020, EC models)
#define FM_HW_MMU_OFF   1 // present, translation off
#define FM_HW_MMU_ON    2 // present, translation enabled ("in use")

struct fm_hwinfo {
	char chipset[28];  // "OCS", "ECS", "ECS Agnus, OCS Denise", "AGA"
	UBYTE ntsc;        // 60 Hz system
	UWORD kick_ver, kick_rev; // exec version.revision
	ULONG cpu;         // 68000 / 68010 / 68020 / 68030 / 68040 / 68060
	UBYTE cpu_ec;      // 68060 without FPU (EC/LC060)
	ULONG fpu;         // 0 none, 68881, 68882, 68040, 68060 (built in)
	UBYTE mmu;         // FM_HW_MMU_*
	ULONG chip_kb, slow_kb, fast_kb; // memory fitted (not free)
};

// Fills h (a few microseconds of probes; no clock measurement).
void fm_hw_probe(struct fm_hwinfo *h);
