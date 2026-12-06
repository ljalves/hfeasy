BOARD ?= lpb130

ifeq ($(BOARD),lpb130)
BOARD_DIR := boards/lpb130
else ifeq ($(BOARD),lpxx00)
BOARD_DIR := boards/lpxx00
else
$(error Unsupported BOARD '$(BOARD)'; choose lpb130 or lpxx00)
endif

.PHONY: all clean

all:
	$(MAKE) -C $(BOARD_DIR) all

clean:
	$(MAKE) -C $(BOARD_DIR) clean
