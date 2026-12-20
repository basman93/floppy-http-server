# Floppy HTTP server — C99, no external libraries.
# Linux: make            → release
#        make debug      → debug
#        make all        → both
# Windows (MinGW): mingw32-make
# Objects and binaries go to build/release or build/debug.

CC      ?= gcc
STD     := -std=c99 -Wall -Wextra
# strncasecmp and related declarations under a strict C99 dialect.
CPPFLAGS ?= -Isrc -Iinclude -D_DEFAULT_SOURCE
LDFLAGS ?=
LDLIBS  ?=

SRC     := src/main.c src/http.c src/tmr.c src/ini.c src/token.c src/sha256.c src/module.c
HDR     := src/floppy.h src/tmr.h src/http.h src/ini.h src/token.h src/sha256.h src/module.h include/floppy_module.h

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
  TARGET := $(BUILD)/floppy-http-server.exe
  LDLIBS += -lws2_32
  MOD_EXT := dll
  MOD_CFLAGS :=
else
  TARGET := $(BUILD)/floppy-http-server
  LDLIBS += -ldl
  MOD_EXT := mod
  MOD_CFLAGS := -fPIC
endif

.PHONY: all release debug test clean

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

# Tests stay in the repo and under build/test. They are not part of data/.
test: release
	mkdir -p build/test/src build/test/tests
	$(CC) $(CPPFLAGS) $(STD) -O0 -g -c -o build/test/src/tmr.o src/tmr.c
	$(CC) $(CPPFLAGS) $(STD) -O0 -g -c -o build/test/src/ini.o src/ini.c
	$(CC) $(CPPFLAGS) $(STD) -O0 -g -c -o build/test/src/token.o src/token.c
	$(CC) $(CPPFLAGS) $(STD) -O0 -g -c -o build/test/src/sha256.o src/sha256.c
	$(CC) $(CPPFLAGS) $(STD) -O0 -g -c -o build/test/src/module.o src/module.c
	$(CC) $(CPPFLAGS) $(STD) -O0 -g -c -o build/test/src/http.o src/http.c
	$(CC) $(CPPFLAGS) $(STD) -O0 -g -c -o build/test/tests/unit.o tests/unit.c
	$(CC) -Iinclude $(STD) $(MOD_CFLAGS) -shared -o build/test/echo.$(MOD_EXT) tests/echo_mod.c
	$(CC) $(STD) -O0 -g -o build/test/unit build/test/src/tmr.o build/test/src/ini.o build/test/src/token.o build/test/src/sha256.o build/test/src/module.o build/test/src/http.o build/test/tests/unit.o $(LDLIBS)
	./build/test/unit
	sh tests/smoke.sh ./build/release/floppy-http-server build/test/echo.$(MOD_EXT)
	rm -rf build/test

clean:
ifeq ($(OS),Windows_NT)
	if exist build rmdir /S /Q build
	-del /Q src\*.o floppy-http-server.exe floppy-http-server floppy_server.exe floppy_server 2>nul
else
	rm -rf build
	rm -f src/*.o floppy-http-server floppy_server
endif
