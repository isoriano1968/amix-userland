# nextbench: Previous's 68030/68040 CPU core with a 68k CoreMark payload.
#
#   make SRC=<Previous tree> PAYLOAD=<payload.bin> TARGET=pc     -> OUT/nbhost (the PC, native)
#   make ... TARGET=host                                          -> OUT/nbhost.elf (ARM, qemu-arm,
#                                                                    semihosting)
#   make ... TARGET=core1 Z3660=<firmware> Z3660_CORE1=<harness>  -> OUT/z3660ARM_Core_nextbench.bin
#
# The CPU core is Previous's src/cpu (gencpu's cpuemu_31 = 68040 MMU,
# cpuemu_32 = 68030 MMU, as Previous generates and uses them), softfloat and
# m68000.c, untouched; nb_core.c stands in for the rest of Previous.
SRC     ?= $(error SRC= the Previous tree)
PAYLOAD ?= $(error PAYLOAD= the 68k payload.bin)
TARGET  ?= pc
HERE    := $(abspath $(dir $(lastword $(MAKEFILE_LIST))))
OUT     ?= $(CURDIR)/build/$(TARGET)
P       := $(SRC)/src
GEN     := $(OUT)/gen
HOSTCC  ?= cc

ifeq ($(TARGET),pc)
CC      := $(HOSTCC)
CPU     :=
else
CROSS_COMPILE ?= arm-none-eabi-
CC      := $(CROSS_COMPILE)gcc
OBJCOPY := $(CROSS_COMPILE)objcopy
SIZE    := $(CROSS_COMPILE)size
# as every core 1 program: Cortex-A9, ARM state, NEON, hard float
CPU     := -mcpu=cortex-a9 -marm -mfpu=neon -mfloat-abi=hard
# int32_t as int (newlib says long; Previous's softfloat mixes the two), as
# the GL cores and uae4arm do; newlib has no <dirent.h>: compat/
NEWLIB  := -U__INT32_TYPE__ -D__INT32_TYPE__=int -U__UINT32_TYPE__ -D__UINT32_TYPE__="unsigned int" \
           -U__INT_LEAST32_TYPE__ -D__INT_LEAST32_TYPE__=int -U__UINT_LEAST32_TYPE__ \
           -D__UINT_LEAST32_TYPE__="unsigned int" -I$(HERE)/compat
endif

# Previous builds its CPU core -O3 in release (CMAKE_BUILD_TYPE Release),
# with -fwrapv for the generated and the WinUAE files
OPT     ?= -O3 -fomit-frame-pointer
INC     := -I$(GEN) -I$(HERE) -I$(P)/cpu -I$(P) -I$(P)/includes -I$(P)/debug -I$(P)/dsp -I$(P)/dimension -I$(P)/softfloat
CFLAGS  := $(CPU) $(OPT) $(NEWLIB) -fwrapv -ffunction-sections -fdata-sections -fno-short-enums -MMD -MP $(INC) $(EXTRA)

CPUSRC  := cpu/newcpu.c cpu/newcpu_common.c cpu/readcpu.c cpu/cpummu.c cpu/cpummu030.c cpu/fpp.c \
           cpu/fpp_softfloat.c cpu/machdep/m68k.c cpu/custom.c cpu/events.c cpu/hatari-glue.c cpu/writelog.c \
           softfloat/softfloat.c softfloat/softfloat_decimal.c softfloat/softfloat_fpsp.c m68000.c
GENSRC  := cpudefs.c cpustbl.c cpuemu_31.c cpuemu_32.c
OBJ     := $(patsubst %.c,$(OUT)/prev/%.o,$(CPUSRC)) $(patsubst %.c,$(OUT)/gen/%.o,$(GENSRC)) \
           $(OUT)/nb/nb_core.o $(OUT)/nb/payload.o

ifeq ($(TARGET),core1)
Z3660_CORE1 ?= $(HOME)/Sources/usr-amix/amix-gate/usr/src/firmware/core1
Z3660   ?= $(error Z3660= the Z3660 firmware tree)
HB      := $(abspath $(Z3660_CORE1))/cores/h264bench
BSP     := $(Z3660)/z3660-firmware/Z-TURN/vitis_ide/design_1_wrapper/ps7_cortexa9_1/standalone_ps7_cortexa9_1/bsp/ps7_cortexa9_1
CFLAGS  += -I$(BSP)/include -I$(HB)
LDFLAGS := $(CPU) -T $(HB)/lscript.ld -specs=$(HB)/Xilinx.spec -L$(BSP)/lib \
           -Wl,--gc-sections,-build-id=none,--no-enum-size-warning,-Map=$(OUT)/nextbench.map
OBJ     += $(OUT)/nb/core1_main.o $(OUT)/xil-crt0.o
all: $(OUT)/z3660ARM_Core_nextbench.bin
else ifeq ($(TARGET),host)
LDFLAGS := $(CPU) --specs=rdimon.specs -Wl,--gc-sections,--no-enum-size-warning
OBJ     += $(OUT)/nb/host_main.o
all: $(OUT)/nbhost.elf
else
LDFLAGS :=
OBJ     += $(OUT)/nb/host_main.o
all: $(OUT)/nbhost
endif

# gencpu's sources, made on the PC as Previous's CMakeLists does
$(GEN)/cpudefs.c: $(P)/cpu/table68k $(P)/cpu/build68k.c
	@mkdir -p $(GEN)
	cp $(HERE)/config.h $(GEN)/config.h
	$(HOSTCC) -I$(GEN) -I$(P)/cpu $(P)/cpu/build68k.c $(P)/cpu/writelog.c -o $(GEN)/build68k
	$(GEN)/build68k < $(P)/cpu/table68k > $@
$(GEN)/cpustbl.c: $(GEN)/cpudefs.c $(P)/cpu/gencpu.c $(P)/cpu/readcpu.c
	$(HOSTCC) -I$(GEN) -I$(P)/cpu $(GEN)/cpudefs.c $(P)/cpu/gencpu.c $(P)/cpu/readcpu.c -o $(GEN)/gencpu
	cd $(GEN) && ./gencpu
$(GEN)/cpuemu_31.c $(GEN)/cpuemu_32.c: $(GEN)/cpustbl.c
$(OBJ): | $(GEN)/cpustbl.c

$(OUT)/prev/%.o: $(P)/%.c
	@mkdir -p $(dir $@)
	$(CC) $(CFLAGS) -w -c $< -o $@
$(OUT)/gen/%.o: $(GEN)/%.c
	$(CC) $(CFLAGS) -w -c $< -o $@
$(OUT)/nb/%.o: $(HERE)/%.c
	@mkdir -p $(dir $@)
	$(CC) $(CFLAGS) -Wall -Wno-unused-function -c $< -o $@
$(OUT)/nb/payload.o: $(HERE)/payload.S $(PAYLOAD)
	@mkdir -p $(dir $@)
	$(CC) $(CPU) -DPAYLOAD='"$(PAYLOAD)"' -c $< -o $@

$(OUT)/nbhost: $(OBJ)
	$(CC) $(LDFLAGS) $^ -lm -o $@
$(OUT)/nbhost.elf: $(OBJ)
	$(CC) $(LDFLAGS) $^ -lm -o $@
	$(SIZE) $@

$(OUT)/xil-crt0.o: $(BSP)/libsrc/standalone_v9_0/src/xil-crt0.S
	@mkdir -p $(dir $@)
	$(CC) $(CPU) -I$(BSP)/include -c $< -o $@
$(OUT)/nextbench.elf: $(OBJ)
	$(CC) $(LDFLAGS) $^ -Wl,--start-group,-lxil,-lgcc,-lm,-lc,--end-group -o $@
	$(SIZE) $@
$(OUT)/z3660ARM_Core_nextbench.bin: $(OUT)/nextbench.elf
	$(OBJCOPY) -O binary -j .benchid -j .text -j .init -j .fini -j .rodata -j .data \
	    -j .mmu_tbl -j '.ARM.extab*' -j .ARM.exidx -j .init_array -j .fini_array $< $@
	ls -l $@

-include $(OBJ:.o=.d)

.PHONY: all
