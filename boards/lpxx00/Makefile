# silence WINE debug output and unimplemented function warnings
export WINEDEBUG ?= err-environ,fixme-all
WINE ?= wine
KEIL_ARMCC_BIN ?= C:/Keil_v5/ARM/ARMCC/Bin

BUILD_DIR := ../../build/lpxx00
OBJ_DIR := ../../build/obj_lpxx00
SDK_DIR := ../../sdk/1.52
WIN_BUILD_DIR := ..\..\build\lpxx00
WIN_OBJ_DIR := ..\..\build\obj_lpxx00
WIN_SDK_DIR := ..\..\sdk\1.52
WIN_SRC_DIR := ..\..\src

SOURCES := $(basename $(notdir $(wildcard ../../src/*.c)))
OBJECTS := $(addprefix $(OBJ_DIR)/,$(addsuffix .o,$(SOURCES)))
LOCAL_HEADERS := $(wildcard ../../src/*.h) \
	$(shell find $(SDK_DIR)/include -type f -name '*.h')
ARMCC_COMMON := -c --cpu Cortex-M3 --li -g -O2 --apcs=interwork \
	--split_sections --enum_is_int --signed_chars --asm --interleave \
	--asm_dir "$(WIN_OBJ_DIR)\\" -I $(WIN_SDK_DIR)\include \
	--diag_suppress=494 --c99

export CPU_TYPE := ARMCM3
export CPU_VENDOR := ARM
export UV2_TARGET := LPXX00
export CPU_CLOCK := 0x00B71B00

.PHONY: all LPXX00 clean

all: LPXX00

LPXX00: $(BUILD_DIR)/HFEASY_UPGRADE.bin

$(BUILD_DIR) $(OBJ_DIR):
	mkdir -p "$@"

$(OBJ_DIR)/%.__i: Makefile ../../src/%.c | $(OBJ_DIR)
	@printf '%s\n' \
		'$(ARMCC_COMMON)' \
		'-IC:\Keil_v5\ARM\PACK\ARM\CMSIS\5.4.0\CMSIS\Core\Include' \
		'-IC:\Keil_v5\ARM\PACK\ARM\CMSIS\5.4.0\Device\ARM\ARMCM3\Include' \
		'-D__UVISION_VERSION="527" -D_RTE_ -DARMCM3 -D__KEIL_MDK__ -D__LPXX00__' \
		'-o $(WIN_OBJ_DIR)\$*.o --list_dir "$(WIN_OBJ_DIR)\\" --list --depend $(WIN_OBJ_DIR)\$*.d "$(WIN_SRC_DIR)\$*.c"' \
		> "$@"

$(OBJ_DIR)/%.o: $(OBJ_DIR)/%.__i ../../src/%.c $(LOCAL_HEADERS)
	@printf '[CC] %s\n' '$*.c'
	@$(WINE) "$(KEIL_ARMCC_BIN)/ArmCC.exe" --Via "$(WIN_OBJ_DIR)\$*.__i"

$(OBJ_DIR)/HFEASY.lnp: Makefile | $(OBJ_DIR)
	@{ \
		printf '%s\n' '--cpu Cortex-M3'; \
		for source in $(SOURCES); do \
			printf '"%s\\%s.o"\n' '$(WIN_OBJ_DIR)' "$$source"; \
		done; \
		printf '%s\n' \
			'"$(WIN_SDK_DIR)\libs\LPB100Kernel.lib"' \
			'--strict --scatter "LPBS2W.sct"' \
			'--keep *.o(.mach*.init) --keep *.o(.shell*.cmd) --keep *.o(.sched.stub*) --keep *.o(.driver*.isr) --summary_stderr --info summarysizes --map --load_addr_map_info --xref --callgraph --symbols' \
			'--info sizes --info totals --info unused --info veneers' \
			'--list "$(WIN_OBJ_DIR)\HFEASY.map" -o $(WIN_OBJ_DIR)\HFEASY.axf'; \
	} > "$@"

$(OBJ_DIR)/HFEASY.axf: $(OBJECTS) $(OBJ_DIR)/HFEASY.lnp \
		$(SDK_DIR)/libs/LPB100Kernel.lib LPBS2W.sct
	@printf '[LD] %s\n' 'HFEASY.axf'
	@$(WINE) "$(KEIL_ARMCC_BIN)/ArmLink.exe" --Via "$(WIN_OBJ_DIR)\HFEASY.lnp"

$(BUILD_DIR)/HFEASY.bin: $(OBJ_DIR)/HFEASY.axf | $(BUILD_DIR)
	$(WINE) "$(KEIL_ARMCC_BIN)/fromelf.exe" --bin \
		--output "$(WIN_BUILD_DIR)\HFEASY.bin" "$(WIN_OBJ_DIR)\HFEASY.axf"

$(BUILD_DIR)/HFEASY_UPGRADE.bin: $(BUILD_DIR)/HFEASY.bin ../common/tools/gen_upgrade_bin.exe
	$(WINE) ../common/tools/gen_upgrade_bin.exe \
		"$(BUILD_DIR)/HFEASY.bin" "$(BUILD_DIR)/HFEASY_UPGRADE.bin"

clean:
	rm -rf "$(BUILD_DIR)" "$(OBJ_DIR)"
