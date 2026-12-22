| wbrun - test aid: start a program the way a Workbench double-click does
| (workbench.library 44+ OpenWorkbenchObjectA), from a CLI or Execute
| Command, so tests can launch the file manager "from Workbench" without
| clicking icons. OS 3.2 has no WBRun command.  Usage: wbrun <path>
| Built by build.ps1 into wbrun (copied to out\ so the test config's PC0:
| sees it). Position-independent 68000 code: no relocations needed.
	.text
	.even
	.globl _start
_start:
	movem.l %d2/%a2/%a6,-(%sp)
	move.l %a0,%a2              | argument line, ends in '\n'
1:	move.b (%a0)+,%d1           | NUL-terminate at the first control char
	cmp.b #32,%d1
	jcc 1b
	clr.b -1(%a0)
	moveq #20,%d2               | return code: failed
	move.l 4.w,%a6
	lea wbname(%pc),%a1
	moveq #44,%d0
	jsr -552(%a6)               | OpenLibrary("workbench.library", 44)
	tst.l %d0
	jeq 9f
	move.l %d0,%a6
	move.l %a2,%a0
	sub.l %a1,%a1
	jsr -96(%a6)                | OpenWorkbenchObjectA(name, NULL)
	tst.l %d0
	jeq 2f
	moveq #0,%d2
2:	move.l %a6,%a1
	move.l 4.w,%a6
	jsr -414(%a6)               | CloseLibrary
9:	move.l %d2,%d0
	movem.l (%sp)+,%d2/%a2/%a6
	rts
wbname:	.asciz "workbench.library"
	.even
