# Floppy HTTP server — C99, no external libraries.
# Linux: make            → release
#        make debug      → debug
#        make all        → both
# Windows (MinGW): mingw32-make
# Objects and binaries go to build/release or build/debug.

CC      ?= gcc
STD     := -std=c99 -Wall -Wextra
# strncasecmp and related declarations under a strict C99 dialect.
CPPFLAGS ?= -Isrc -D_DEFAULT_SOURCE
LDFLAGS ?=
LDLIBS  ?=

SRC     := src/main.c src/http.c src/tmr.c src/ini.c src/token.c src/sha256.c
HDR     := src/floppy.h src/tmr.h src/http.h src/ini.h src/token.h src/sha256.h

MODE    ?= release

ifeq ($(MODE),debug)
  BUILD := build/debug
  CFLAGS_MODE := -O0 -g
  LDFLAGS_MODE :=
else
  BUILD := build/release
  CFLAGS_MODE := -Os -DNDEBUG -ffunction-sections -fdata-sections \
                 -fno-asynchronous-unwind-tables -fno-unwind-tables
  LDFLAGS_MODE := -Wl,--gc-sections -s
endif

CFLAGS  ?= $(STD) $(CFLAGS_MODE)

OBJ     := $(SRC:src/%.c=$(BUILD)/%.o)

ifeq ($(OS),Windows_NT)
  TARGET := $(BUILD)/floppy_server.exe
  LDLIBS += -lws2_32
else
  TARGET := $(BUILD)/floppy_server
endif

.PHONY: all release debug clean

all: release debug

release:
	$(MAKE) MODE=release build_mode

debug:
	$(MAKE) MODE=debug build_mode

.PHONY: build_mode
build_mode: $(TARGET)

$(BUILD):
ifeq ($(OS),Windows_NT)
	if not exist build mkdir build
	if not exist $(BUILD) mkdir $(BUILD)
else
	mkdir -p $(BUILD)
endif

$(TARGET): $(OBJ)
	$(CC) $(CFLAGS) $(LDFLAGS) $(LDFLAGS_MODE) -o $@ $(OBJ) $(LDLIBS)

$(BUILD)/%.o: src/%.c $(HDR) | $(BUILD)
	$(CC) $(CPPFLAGS) $(CFLAGS) -c -o $@ $<

clean:
ifeq ($(OS),Windows_NT)
	if exist build rmdir /S /Q build
	-del /Q src\*.o floppy_server.exe floppy_server 2>nul
else
	rm -rf build
	rm -f src/*.o floppy_server
endif
