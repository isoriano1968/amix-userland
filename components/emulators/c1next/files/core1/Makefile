# c1next: Previous (the NeXT emulator) on the Z3660's ARM core 1, bare metal.
#
#   make BMNEXT=<bmnext tree> TARGET=core1 Z3660=<firmware> Z3660_CORE1=<harness>
#        -> OUT/z3660ARM_Core_next.bin
#
# Previous (SVN r1858) and the port layer that runs it without an OS come
# from BMNeXT (jhonnaker1/bmnext, third_party/previous and src/port), as BMNeXT
# builds them for its Pi kernels (src/port/previous.mk); only the host is
# ours: c1host.c is BMNeXT's src/host.h on core 1, c1platform.c its
# platform.c without the Pi's menu, web UI and network, c1file.c the disk
# images (in memory, or blocks through c1bk.h from the SD card), and
# core1_main.c the harness every core 1 program has (amix-gate
# firmware/core1), cut from uae4arm's.
CROSS_COMPILE ?= arm-none-eabi-
CC      := $(CROSS_COMPILE)gcc
CXX     := $(CROSS_COMPILE)g++
AR      := $(CROSS_COMPILE)ar
OBJCOPY := $(CROSS_COMPILE)objcopy
SIZE    := $(CROSS_COMPILE)size
HOSTCC  ?= cc

BMNEXT  ?= $(error BMNEXT= the BMNeXT tree, patched)
TARGET  ?= core1
HERE    := $(abspath $(dir $(lastword $(MAKEFILE_LIST))))
OUT     ?= $(CURDIR)/build/$(TARGET)
PREVIOUS := $(BMNEXT)/third_party/previous/src
PORT    := $(BMNEXT)/src/port
GEN     := $(OUT)/gen

include $(PORT)/previous.mk

# zlib for ARM from library/zlib's pristine archive (as uae4arm)
ZLIB_TGZ ?= $(abspath $(HERE)/../../../../library/zlib/zlib-1.3.1.tar.gz)
ZLIB    := $(OUT)/zlib-1.3.1


# as every core 1 program: Cortex-A9, ARM state, NEON, hard float; no
# SDIV/UDIV on the A9
CPU     := -mcpu=cortex-a9 -marm -mfpu=neon -mfloat-abi=hard
OPT     ?= -O3 -fomit-frame-pointer
Z3660_CORE1 ?= $(error Z3660_CORE1= amix-gate usr/src/firmware/core1)
Z3660   ?= $(error Z3660= the Z3660 firmware tree)
HB      := $(abspath $(Z3660_CORE1))/cores/h264bench
BSP     := $(Z3660)/z3660-firmware/Z-TURN/vitis_ide/design_1_wrapper/ps7_cortexa9_1/standalone_ps7_cortexa9_1/bsp/ps7_cortexa9_1
LDFLAGS := $(CPU) -T $(HB)/lscript.ld -specs=$(HB)/Xilinx.spec -L$(BSP)/lib \
           -Wl,--gc-sections,-build-id=none,--no-enum-size-warning,-Map=$(OUT)/next.map,--defsym=_HEAP_SIZE=0x06000000

# BMNeXT's Pi build is newlib too (circle-newlib): the same config.h, the
# same compat headers; ours come first (compat/: what the Xilinx BSP's newlib
# lacks beside Circle's)
INCS    := -I$(HERE)/compat -I$(HERE) -I$(PORT) -I$(PORT)/compat -I$(PORT)/compat/pi \
           $(addprefix -I$(PREVIOUS)/,$(PREVIOUS_INCLUDE_DIRS)) -I$(PREVIOUS) -I$(GEN) -I$(ZLIB)
BASE    := $(CPU) $(OPT) -ffunction-sections -fdata-sections -fno-short-enums -MMD -MP -DAMIX_C1 \
           -DBMNEXT_VERSION=\"c1next\" -DBMNEXT_GIT=\"$(BMNEXT_COMMIT)\" -DPREVIOUS_SVN=\"1858\"
PREFIX  := -include $(HERE)/compat/c1_prefix.h -include $(PORT)/compat/previous_prefix.h
PFLAGS  := $(BASE) $(PREVIOUS_CFLAGS) $(INCS) $(PREFIX)
PXXFLAGS := $(BASE) $(PREVIOUS_CXXFLAGS) $(INCS) $(PREFIX)
OURFLAGS := $(BASE) -DBMNEXT_HOST_H=\"$(BMNEXT)/src/host.h\" -I$(BSP)/include -I$(HB) -std=gnu11 -Wall -Wno-unused-function $(INCS) $(PREFIX)

# BMNeXT's port files that need no Pi: the main loop, Previous's host
# functions, the screen, sound, keyboard, events, the NeXTdimension's
# screen, and no network (nonet.c); stat() of a volume's root and SD:/
# paths (fswrap.c); scandir() and the rest newlib lacks (c1_posix.c, from posix_extra.c)
PORT_C  := $(PREVIOUS_PORT_SRCS) nonet.c fswrap.c
PORT_CXX := $(PREVIOUS_PORT_CXX_SRCS)
OURS    := c1_posix.c c1host.c c1platform.c c1file.c c1_syscalls.c core1_main.c

OBJ     := $(addprefix $(OUT)/previous/,$(PREVIOUS_CORE_SRCS:.c=.o)) \
           $(addprefix $(OUT)/previous/,$(PREVIOUS_CXX_SRCS:.cpp=.o)) \
           $(addprefix $(OUT)/previous/cpu/,$(PREVIOUS_CPU_SRCS:.c=.o)) \
           $(addprefix $(OUT)/gen/,$(PREVIOUS_CPUGEN_SRCS:.c=.o) $(PREVIOUS_CPUDEFS_SRC:.c=.o)) \
           $(addprefix $(OUT)/previous/softfloat/,$(PREVIOUS_SOFTFLOAT_SRCS:.c=.o)) \
           $(addprefix $(OUT)/previous/dsp/,$(PREVIOUS_DSP_SRCS:.c=.o)) \
           $(addprefix $(OUT)/previous/debug/,$(PREVIOUS_DEBUG_SRCS:.c=.o)) \
           $(addprefix $(OUT)/port/,$(PORT_C:.c=.o) $(PORT_CXX:.cpp=.o)) \
           $(addprefix $(OUT)/c1/,$(OURS:.c=.o))

# fswrap.c's: stat() of "SD:/" and paths on a volume left as they are;
# c1file.c's: the disk images
WRAPS   := stat File_MakeAbsoluteName File_Open File_Close File_Read File_Write File_Length File_Exists
comma   := ,
LDWRAP  := $(addprefix -Wl$(comma)--wrap=,$(WRAPS))

all: $(OUT)/z3660ARM_Core_next.bin

# --- zlib ---
$(ZLIB)/zlib.h: $(ZLIB_TGZ)
	@mkdir -p $(OUT)
	tar xzf $< -C $(OUT)
	touch $@
ZSRC    := $(ZLIB_SRCS:.c=)
$(OUT)/libz.a: $(ZLIB)/zlib.h
	cd $(ZLIB) && for f in $(ZSRC); do $(CC) $(CPU) -O2 -ffunction-sections -fdata-sections \
	    $(ZLIB_CFLAGS) -c $$f.c -o $$f.o || exit 1; done
	$(AR) rcs $@ $(patsubst %,$(ZLIB)/%.o,$(ZSRC))
$(OBJ): $(ZLIB)/zlib.h | $(GEN)/cpustbl.c

# --- the CPU core's generated sources, as Previous's build makes them ---
$(GEN)/build68k: $(PREVIOUS)/cpu/build68k.c $(PREVIOUS)/cpu/writelog.c
	@mkdir -p $(GEN)
	$(HOSTCC) -I$(PREVIOUS)/cpu -I$(PREVIOUS)/includes -I$(PORT) -o $@ $^
$(GEN)/cpudefs.c: $(GEN)/build68k $(PREVIOUS)/cpu/table68k
	$(GEN)/build68k < $(PREVIOUS)/cpu/table68k > $@
$(GEN)/gencpu: $(GEN)/cpudefs.c $(PREVIOUS)/cpu/gencpu.c $(PREVIOUS)/cpu/readcpu.c
	$(HOSTCC) -I$(PREVIOUS)/cpu -I$(PREVIOUS)/includes -I$(PORT) -o $@ $^
$(GEN)/cpustbl.c: $(GEN)/gencpu
	cd $(GEN) && ./gencpu > /dev/null
$(addprefix $(GEN)/,$(filter-out cpustbl.c,$(PREVIOUS_CPUGEN_SRCS))) $(GEN)/cputbl.h: $(GEN)/cpustbl.c

# --- compiling ---
$(OUT)/gen/%.o: $(GEN)/%.c
	$(CC) $(PFLAGS) -c $< -o $@
$(OUT)/previous/%.o: $(PREVIOUS)/%.c
	@mkdir -p $(dir $@)
	$(CC) $(PFLAGS) -c $< -o $@
$(OUT)/previous/%.o: $(PREVIOUS)/%.cpp
	@mkdir -p $(dir $@)
	$(CXX) $(PXXFLAGS) -c $< -o $@
$(OUT)/port/%.o: $(PORT)/%.c
	@mkdir -p $(dir $@)
	$(CC) $(PFLAGS) -std=gnu11 -c $< -o $@
$(OUT)/port/%.o: $(PORT)/%.cpp
	@mkdir -p $(dir $@)
	$(CXX) $(PXXFLAGS) -c $< -o $@
$(OUT)/c1/%.o: $(HERE)/%.c
	@mkdir -p $(dir $@)
	$(CC) $(OURFLAGS) -c $< -o $@

# --- linking ---
$(OUT)/xil-crt0.o: $(BSP)/libsrc/standalone_v9_0/src/xil-crt0.S
	@mkdir -p $(dir $@)
	$(CC) $(CPU) -I$(BSP)/include -c $< -o $@
$(OUT)/next.elf: $(OBJ) $(OUT)/xil-crt0.o $(OUT)/libz.a
	$(CXX) $(LDFLAGS) $(LDWRAP) $(OBJ) $(OUT)/xil-crt0.o $(OUT)/libz.a \
	    -Wl,--start-group,-lxil,-lstdc++,-lgcc,-lm,-lc,--end-group -o $@
	$(SIZE) $@
$(OUT)/z3660ARM_Core_next.bin: $(OUT)/next.elf
	$(OBJCOPY) -O binary -j .benchid -j .text -j .init -j .fini -j .rodata -j .data \
	    -j .mmu_tbl -j '.ARM.extab*' -j .ARM.exidx -j .init_array -j .fini_array $< $@
	ls -l $@

-include $(OBJ:.o=.d)

.PHONY: all
