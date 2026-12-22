# Amiga File Manager - build file per amiga/README-targets.md conventions.
# CPU/FPU selectable from the command line or VS Code tasks:
#   make program=out/filemanager                  (stock A500, default)
#   make CPU=68030 OBJDIR=obj/030 program=out/030/filemanager   (A500 + 030)
#   make CPU=68060 OBJDIR=obj/060 program=out/060/filemanager   (060 / Vampire)
# The program has no floating point, so FPUFLAGS stays empty (README's
# -m68040 for 030 FPU code would retarget the integer code to the 040).
# Each CPU needs its own OBJDIR (and existing output directories):
# tools/make-adf.ps1 -Cpu 68030|68060 does all of that.

ifdef OS
	WINDOWS = 1
	SHELL = cmd.exe
endif

subdirs := $(wildcard */)
VPATH = $(subdirs)
c_sources := $(wildcard *.c) $(wildcard $(addsuffix *.c,$(subdirs)))
OBJDIR ?= obj
c_objects := $(addprefix $(OBJDIR)/,$(patsubst %.c,%.o,$(notdir $(c_sources))))
s_sources := support/gcc8_a_support.s
s_objects := $(addprefix $(OBJDIR)/,$(patsubst %.s,%.o,$(notdir $(s_sources))))
objects := $(c_objects) $(s_objects)

ifdef WINDOWS
	SDKDIR = $(abspath $(dir $(shell where m68k-amiga-elf-gcc))..\m68k-amiga-elf\sys-include)
else
	SDKDIR = $(abspath $(dir $(shell which m68k-amiga-elf-gcc))../m68k-amiga-elf/sys-include)
endif

CPU       ?= 68000
FPUFLAGS  ?=
# Stock 68000 / 512K A500: optimize for size (the whole program must fit in
# ~150-200K; -Ofast's inlining doubled the executable). Accelerated targets
# have memory to spare, so they keep -Ofast. Override with OPT=...
ifeq ($(CPU),68000)
OPT       ?= -Os
else
OPT       ?= -Ofast
# 68020+: no tail calls between functions. With -ffunction-sections they are
# "bra.l" with R_68K_PC32 relocations, which reach elf2hunk alongside a
# spurious R_68K_32 at the same offset; elf2hunk then relocates the branch
# displacement and the program jumps into garbage (task 7.2). The 68000
# has no bra.l, so its build never had them. tools/make-adf.ps1 refuses
# any executable whose code still carries R_68K_PC32 relocations.
OPT      += -fno-optimize-sibling-calls
endif

CCFLAGS   = -g -MP -MMD -m$(CPU) $(FPUFLAGS) $(OPT) -nostdlib -Wextra -Wno-unused-function -Wno-volatile-register-var -fomit-frame-pointer -fno-tree-loop-distribution -flto -fwhole-program -fno-exceptions -ffunction-sections -fdata-sections
# Extra defines, e.g. make DEFS=-DFM_TRAP_REPORT (debug aids).
CCFLAGS  += $(DEFS)
# One LTO partition: the whole program optimised as a unit (fewer
# promoted statics, a little smaller code). Single-threaded link.
CCFLAGS  += -flto-partition=one
ASFLAGS   = -mcpu=$(CPU) -g --register-prefix-optional -I$(SDKDIR)
LDFLAGS   = -Wl,--emit-relocs,--gc-sections,-Ttext=0,-Map=$(program).map

program = out/filemanager
OUT = $(program)
CC = m68k-amiga-elf-gcc
AS = m68k-amiga-elf-as

all: $(OUT).exe

# -s: no HUNK_SYMBOL (20K of names only a debugger reads; the ELF keeps
# them for debugging).
$(OUT).exe: $(OUT).elf
	$(info Elf2Hunk $(program).exe)
	@elf2hunk $(OUT).elf $(OUT).exe -s

$(OUT).elf: $(objects)
	$(info Linking $(program).elf)
	@$(CC) $(CCFLAGS) $(LDFLAGS) $(objects) -o $@
	@m68k-amiga-elf-objdump --disassemble --no-show-raw-ins --visualize-jumps -S $@ >$(OUT).s

clean:
	$(info Cleaning...)
ifdef WINDOWS
	@del /q obj\* out\*
else
	@$(RM) obj/* out/*
endif

-include $(objects:.o=.d)

$(c_objects) : $(OBJDIR)/%.o : %.c
	$(info Compiling $<)
	@$(CC) $(CCFLAGS) -c -o $@ $(CURDIR)/$<

$(s_objects): $(OBJDIR)/%.o : %.s
	$(info Assembling $<)
	@$(AS) $(ASFLAGS) --MD $(@D)/$*.d -o $@ $(CURDIR)/$<