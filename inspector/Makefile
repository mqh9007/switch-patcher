# Standalone offline NRO. Only the public CA is needed for overlay identification.
TARGET := OpenPak-SD-Inspector
SOURCES := main.c scan.c ../source/system.c ../source/installtrust.c
HEADERS := scan.h $(wildcard ../source/*.h)
FLAGS := -I../source -DOPENPAK_INSPECTOR -Wall -Wextra -O2 -ffunction-sections -fdata-sections
ifeq ($(MAKECMDGOALS),test)
test: $(SOURCES) $(HEADERS)
	@mkdir -p build
	cc $(FLAGS) -DOPENPAK_HOST_TEST $(SOURCES) -Wl,--gc-sections -lcrypto -o build/inspect
	cd .. && python3 inspector/test.py
else
APP_TITLE := OpenPak SD Inspector (Beta)
APP_AUTHOR := OpenPak
APP_VERSION := 0.1.0
APP_ICON := ../icon.jpg
include $(DEVKITPRO)/libnx/switch_rules
.DEFAULT_GOAL := all
all: $(TARGET).nro
$(TARGET).nro: $(TARGET).elf $(TARGET).nacp $(APP_ICON) build/romfs/ca.der
	elf2nro $< $@ --icon=$(APP_ICON) --nacp=$(TARGET).nacp --romfsdir=build/romfs
build/romfs/ca.der: ../romfs/ca.pem
	mkdir -p build/romfs
	openssl x509 -in $< -outform DER -out $@
$(TARGET).elf: $(SOURCES) $(HEADERS) Makefile
	$(CC) $(FLAGS) -D__SWITCH__ -march=armv8-a+crc+crypto -mtune=cortex-a57 -mtp=soft -fPIE \
	    -I$(LIBNX)/include -L$(LIBNX)/lib -specs=$(LIBNX)/switch.specs \
	    $(SOURCES) -Wl,--gc-sections -lnx -lm -o $@
endif
.PHONY: all test
