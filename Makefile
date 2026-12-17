BOARD ?= lpb130

ifeq ($(BOARD),lpb130)
BOARD_DIR := boards/lpb130
else ifeq ($(BOARD),lpxx00)
BOARD_DIR := boards/lpxx00
else
$(error Unsupported BOARD '$(BOARD)'; choose lpb130 (HF-LPB130) or lpxx00 (HF-LPB100))
endif

.PHONY: all clean help

all:
	$(MAKE) -C $(BOARD_DIR) all

clean:
	$(MAKE) -C $(BOARD_DIR) clean

help:
	@echo "Usage (from the repository root):"
	@echo "  make                      same as BOARD=lpb130 make (HF-LPB130 only)"
	@echo "  BOARD=lpb130 make         build for HF-LPB130"
	@echo "  BOARD=lpxx00 make         build for HF-LPB100 / LPT100F"
	@echo "  BOARD=<board> make clean  remove that board's build output"
	@echo "Output: build/<board>/HFEASY.bin (serial) and HFEASY_UPGRADE.bin (web)"
