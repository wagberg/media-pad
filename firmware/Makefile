# ===================================================================================
# Project:  MacroPad Mini for CH551, CH552, CH554
# Author:   Stefan Wagner
# Year:     2023
# URL:      https://github.com/wagiminator
# ===================================================================================         
# Type "make help" in the command line.
# ===================================================================================

# Input and Output File Names
SKETCH     = media_pad.c
TARGET     = media_pad
INCLUDE    = include

# Microcontroller Settings
FREQ_SYS   = 16000000
XRAM_SIZE  = 0x0300
XRAM_LOC   = 0x0100
CODE_SIZE  = 0x3800

# Toolchain
CC         = sdcc
OBJCOPY    = objcopy
PACK_HEX   = packihx
WCHISP    ?= python3 tools/chprog.py

# Compiler Flags
CFLAGS  = -mmcs51 --model-small --no-xinit-opt
CFLAGS += --xram-size $(XRAM_SIZE) --xram-loc $(XRAM_LOC) --code-size $(CODE_SIZE)
CFLAGS += -I$(INCLUDE) -DFREQ_SYS=$(FREQ_SYS) $(EXTRA_CFLAGS)
CFILES  = $(SKETCH) $(wildcard $(INCLUDE)/*.c)
RFILES  = $(CFILES:.c=.rel)
CLEAN   = rm -f *.ihx *.lk *.map *.mem *.lst *.rel *.rst *.sym *.asm *.adb

# Symbolic Targets
help:
	@echo "Use the following commands:"
	@echo "make all     compile, build and keep all files"
	@echo "make hex     compile and build $(TARGET).hex"
	@echo "make bin     compile and build $(TARGET).bin"
	@echo "make flash   compile, build and upload $(TARGET).bin to device"
	@echo "make clean   remove all build files"
	@echo "make publish build and copy $(TARGET).bin to the web flasher (../docs/firmware)"
	@echo "make debug   build media_pad_debug.bin, which logs the host's USB requests"

%.rel : %.c
	@echo "Compiling $< ..."
	@$(CC) -c $(CFLAGS) $<

$(TARGET).ihx: $(RFILES)
	@echo "Building $(TARGET).ihx ..."
	@$(CC) $(notdir $(RFILES)) $(CFLAGS) -o $(TARGET).ihx

$(TARGET).hex: $(TARGET).ihx
	@echo "Building $(TARGET).hex ..."
	@$(PACK_HEX) $(TARGET).ihx > $(TARGET).hex

$(TARGET).bin: $(TARGET).ihx
	@echo "Building $(TARGET).bin ..."
	@$(OBJCOPY) -I ihex -O binary $(TARGET).ihx $(TARGET).bin
	
flash: $(TARGET).bin size
	@echo "Uploading to CH55x ..."
	@$(WCHISP) $(TARGET).bin

all: $(TARGET).bin $(TARGET).hex size

hex: $(TARGET).hex size

bin: $(TARGET).bin size

bin-hex: $(TARGET).bin $(TARGET).hex size

install: flash

# Debug build with the USB request log (see media_pad.c). Built from clean and
# cleaned after, so its objects never mix with a normal build.
debug:
	@$(MAKE) --no-print-directory clean
	@$(MAKE) --no-print-directory bin TARGET=$(TARGET)_debug EXTRA_CFLAGS=-DDEBUG_LOG
	@$(MAKE) --no-print-directory removetemp

# Copy the build to the web page's flasher and point its manifest at it.
FW_VERSION = $(shell awk '$$2 == "FW_VERSION" {print $$3}' $(SKETCH))
publish:
	@$(MAKE) --no-print-directory clean
	@$(MAKE) --no-print-directory bin
	@cp $(TARGET).bin ../docs/firmware/$(TARGET)-$(FW_VERSION).bin
	@printf '{\n  "version": %s,\n  "file": "%s"\n}\n' $(FW_VERSION) $(TARGET)-$(FW_VERSION).bin > ../docs/firmware/manifest.json
	@echo "Published firmware $(FW_VERSION) to ../docs/firmware/"

size:
	@echo "------------------"
	@echo "FLASH: $(shell awk '$$1 == "ROM/EPROM/FLASH"      {print $$4}' $(TARGET).mem) bytes"
	@echo "IRAM:  $(shell awk '$$1 == "Stack"           {print 248-$$10}' $(TARGET).mem) bytes"
	@echo "XRAM:  $(shell awk '$$1 == "EXTERNAL" {print $(XRAM_LOC)+$$5}' $(TARGET).mem) bytes"
	@echo "------------------"

removetemp:
	@echo "Removing temporary files ..."
	@$(CLEAN)

clean:
	@echo "Cleaning all up ..."
	@$(CLEAN)
	@rm -f $(TARGET).hex $(TARGET).bin
