GCC_PATH=/opt/gcc-arm-none-eabi-7-2018-q2-update

CROSS_COMPILE ?= $(GCC_PATH)/bin/arm-none-eabi-
CROSS ?= $(CROSS_COMPILE)

CC       = $(CROSS)gcc
LD       = $(CROSS)gcc
AS       = $(CROSS)as
AR       = $(CROSS)ar
NM       = $(CROSS)nm
OBJCOPY  = $(CROSS)objcopy
STRIP    = $(CROSS)strip
OBJDUMP  = $(CROSS)objdump

AROPTS = rcf

REPO_ROOT := $(abspath ../..)
SDK_PATH := $(REPO_ROOT)/sdk/4.13
LINKERSCRIPT := $(SDK_PATH)/libs/LPBX3.ld
APPDIR := $(REPO_ROOT)/src
BUILD_DIR := $(REPO_ROOT)/build/lpb130
OBJ_DIR := $(REPO_ROOT)/build/obj_lpb130
PROJECT_NAME := HFEASY

DBGFLAGS := -g
OPTFLAGS := -Os -fomit-frame-pointer
INCLUDE := -I$(SDK_PATH)/include -I$(SDK_PATH)/include/hsf \
	-I$(SDK_PATH)/include/hal/api -I$(SDK_PATH)/include/hal/targets/cmsis \
	-I$(SDK_PATH)/include/rtos/rtx/TARGET_CORTEX_M \
	-I$(SDK_PATH)/include/lwip-wifi/arch -I$(SDK_PATH)/include/lwip-sys
TOOLS_CFLAGS := -I$(SDK_PATH)/include

CPPFLAGS += $(INCLUDE) $(OPTFLAGS) $(DBGFLAGS)
ARCH_FLAGS := -mcpu=cortex-m4 -mthumb -mfpu=fpv4-sp-d16 -mfloat-abi=softfp
CFLAGS += $(CPPFLAGS) $(ARCH_FLAGS) -Werror=implicit-function-declaration \
	-Werror=maybe-uninitialized -std=gnu11 -Wvla -c -Wall -Wextra \
	-Wno-unused-parameter -Wno-missing-field-initializers -fmessage-length=0 \
	-fno-exceptions -fno-builtin -ffunction-sections -fdata-sections \
	-funsigned-char -MMD -fno-delete-null-pointer-checks \
	-D__LPT230__ -DHF_OTA_SUPPORT -DTOOLCHAIN_GCC_ARM \
	-DLWIP_TIMEVAL_PRIVATE=0 -include $(SDK_PATH)/include/mbed_config.h

LDFLAGS += -Wl,--gc-sections -Wl,--wrap,main -Wl,--wrap,_malloc_r \
	-Wl,--wrap,_free_r -Wl,--wrap,_realloc_r -Wl,--wrap,_calloc_r \
	-mcpu=cortex-m4 -mthumb -mfpu=fpv4-sp-d16 -mfloat-abi=softfp \
	-Wl,-L $(SDK_PATH)/libs -lLPBX3Kernel -L $(SDK_PATH)/../Cyassl \
	-lLPBx30SSL -lstdc++ -lsupc++ -lm -lc -lgcc -lnosys \
	-T $(LINKERSCRIPT) -Wl,-Map,$(OBJ_DIR)/$(PROJECT_NAME).map

COMMON_TOOLS := ../common/tools
IMGPKT := tools/imgpkt

# LPB130 startup code comes from the SDK; src/startup.c is the LPXX00 ARMCC startup.
USERAPP_SRC := $(filter-out startup.c,$(notdir $(wildcard $(APPDIR)/*.c)))
USERAPP_OBJS := $(addprefix $(OBJ_DIR)/,$(USERAPP_SRC:.c=.o))
USERAPP_LIB := $(OBJ_DIR)/userapps.a

APPCFLAGS := -DSUPPORT_UART_THROUGH -D__LPXX30__
ifeq ($(BUZZER_SONGS),1)
APPCFLAGS += -DHFEASY_BUZZER_SONGS
endif

.PHONY: all clean firmware asm print

all: firmware

firmware: $(BUILD_DIR)/$(PROJECT_NAME)_UPGRADE.bin

$(BUILD_DIR) $(OBJ_DIR):
	mkdir -p "$@"

$(USERAPP_LIB): $(USERAPP_OBJS)
	$(AR) $(AROPTS) $@ $^

$(OBJ_DIR)/%.o: $(APPDIR)/%.c | $(OBJ_DIR)
	$(CC) $(CFLAGS) $(APPCFLAGS) -c $< -o $@

-include $(USERAPP_OBJS:.o=.d)

$(OBJ_DIR)/$(PROJECT_NAME).elf: $(USERAPP_LIB) $(LINKERSCRIPT)
	$(CC) $(LDFLAGS) $< -L $(SDK_PATH)/libs -lLPBX3Kernel -o $@

$(BUILD_DIR)/$(PROJECT_NAME).bin: $(OBJ_DIR)/$(PROJECT_NAME).elf | $(BUILD_DIR)
	$(OBJCOPY) -O binary $< $@
	$(OBJDUMP) -h $< > $(OBJ_DIR)/dump.log
	@echo "BUILD COMPLETE :: LPB130 serial upload binary: $@"

$(OBJ_DIR)/$(PROJECT_NAME).bin: $(BUILD_DIR)/$(PROJECT_NAME).bin | $(OBJ_DIR)
	cp $< $@

$(BUILD_DIR)/$(PROJECT_NAME)_UPGRADE.bin: $(OBJ_DIR)/$(PROJECT_NAME).bin \
		$(COMMON_TOOLS)/gen_upgrade_bin $(IMGPKT)
	$(COMMON_TOOLS)/gen_upgrade_bin $< $@ $(IMGPKT)
	@echo "BUILD COMPLETE :: LPB130 web upload binary: $@"

clean:
	rm -rf "$(BUILD_DIR)" "$(OBJ_DIR)"

asm: $(OBJ_DIR)/$(PROJECT_NAME).elf
	$(OBJDUMP) -D -S $< > $(OBJ_DIR)/$(PROJECT_NAME).asm

print:
	@echo "BOARD=lpb130"
	@echo "BUILD_DIR=$(BUILD_DIR)"
	@echo "OBJ_DIR=$(OBJ_DIR)"
