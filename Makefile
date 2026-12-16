# X16 Logo — build for the Commander X16 (llvm-mos) and for the host (native cc).
#
#   make              build both targets
#   make x16          build/x16/LOGO.PRG + LOGO.BNK (banked code), SELFTEST.PRG
#   make host         build/host/logo  (./logo --selftest for the smoke test)
#   make test         host build + tests/
#   make gc-stress    tests/ with a GC before every allocation (audits; ~2 min;
#                     gc.lg's "nodes > 30000" fails on the smaller heap)
#   make run          launch LOGO.PRG in x16emu
#   make emu-test     run SELFTEST.PRG in x16emu unattended
#   make emu-logo-test  run tests/*.lg in x16emu and compare with the host results
#   make size         section sizes of the X16 build
#   make ucb-compare  compare tests/*.lg with UCBLogo (docs/UCBLOGO.md)
#
# On the X16, LOGO.PRG and LOGO.BNK must be in the same directory.
# Per-machine paths (LLVM_MOS, X16EMU) belong in config.local.mk (git-ignored);
# see config.local.mk.example.

-include config.local.mk

LLVM_MOS ?= $(HOME)/opt/llvm-mos
X16EMU   ?= x16emu
UCBLOGO  ?= ucblogo
HOST_CC  ?= cc

X16_CC   := $(LLVM_MOS)/bin/mos-cx16-clang
OBJCOPY  := $(LLVM_MOS)/bin/llvm-objcopy
OBJDUMP  := $(LLVM_MOS)/bin/llvm-objdump

BUILD     := build
X16_DIR   ?= $(BUILD)/x16
X16_EXTRA ?=
X16_PRG   := $(X16_DIR)/LOGO.PRG
X16_BNK   := $(X16_DIR)/LOGO.BNK
X16_TEST  := $(BUILD)/x16/SELFTEST.PRG
X16_LD    := src/hal/x16/logo.ld
X16_BANKS := 1 2 3 4 5 6 7 8 9 10 11 12 13 14 15 16 17  # banks linked from the ELF
# LOGO.BNK holds banks 1-17 in order; bank 5 (BANK_SPRITES) is the turtle
# images (assets/sprites/TURTLES.BIN, included by x16/motion.s) and then the
# motion task's code. CODE_BANKS in src/core/bank.h counts them all.
X16_BNK_IMAGES = $(foreach b,1 2 3 4 5 6 7 8 9 10 11 12 13 14 15 16 17,$(X16_DIR)/bank$(b).bin)
HOST_BIN  := $(BUILD)/host/logo

COMMON_SRC := $(wildcard src/*.c src/core/*.c src/prims/*.c src/services/*.c src/hal/*.c)
X16_SRC    := $(COMMON_SRC) $(wildcard src/core/*.s src/hal/x16/*.c src/hal/x16/*.s)
HOST_SRC   := $(COMMON_SRC) $(wildcard src/hal/host/*.c)
ALL_DEPS   := $(shell find src -type f) tools/pack_banks.py tools/check_banks.py Makefile \
              assets/sprites/TURTLES.BIN
LIB_LG     := $(wildcard lib/LOGOLIB/*.LG)
LIB_INDEX  := lib/LOGOLIB/INDEX.TXT   # LIBRARY's list (tools/make_lib_index.py)
LIB_FILES  := $(LIB_LG) $(LIB_INDEX)
# library files only the tests use (tests/autoload.lg)
TEST_LIB_FILES := $(wildcard tests/LOGOLIB/*.LG)

WARN        := -Wall -Wextra
X16_CFLAGS  := -std=c23 $(WARN) -Isrc -DHAL_X16 -Oz -flto $(X16_EXTRA)
X16_LDFLAGS :=
# -ffp-contract=off: no fused multiply-add, so floats round as on the X16
HOST_CFLAGS := -std=c2x $(WARN) -Isrc -DHAL_HOST -O1 -g -ffp-contract=off \
               -fsanitize=address,undefined -fno-omit-frame-pointer

# a target whose recipe fails (a size or bank check) is deleted, so a
# later make never uses a program that failed its checks
.DELETE_ON_ERROR:

.PHONY: all x16 host test gc-stress run cart run-cart emu-test emu-cart-test emu-logo-test size clean ucb-compare

all: x16 host

x16: $(X16_PRG) $(X16_BNK) $(X16_TEST)
host: $(HOST_BIN)

# One link produces the resident PRG and the banked sections; the banks
# are cut out of the ELF and packed into LOGO.BNK.
$(X16_PRG): $(ALL_DEPS) $(LIB_FILES)
	@mkdir -p $(X16_DIR)
	$(X16_CC) $(X16_CFLAGS) $(X16_LDFLAGS) -T $(X16_LD) -o $@ $(X16_SRC)
	@# the linker's .elf side file has been seen to read back as all zeros
	@# later on macOS's exFAT driver; keep a plain copy for the tools
	@cp $@.elf $(X16_DIR)/LOGO.elf
	@$(OBJCOPY) -O binary --only-section=.bankpin $(X16_DIR)/LOGO.elf $(X16_DIR)/bankpin.bin
	@for b in $(X16_BANKS); do \
		$(OBJCOPY) -O binary --only-section=.bank$$b $(X16_DIR)/LOGO.elf $(X16_DIR)/bank$$b.bin; done
	@printf 'LOGO.PRG: %s bytes (low RAM limit 38655)\n' "$$(wc -c < $@ | tr -d ' ')"
	@python3 tools/pack_banks.py $(X16_BNK) $(X16_DIR)/BANKS $(X16_DIR)/bankpin.bin $(X16_BNK_IMAGES)
	@# the Logo library goes next to LOGO.PRG (LOGOLIB/NAME.LG)
	@mkdir -p $(X16_DIR)/LOGOLIB
	@$(if $(LIB_FILES),cp $(LIB_FILES) $(X16_DIR)/LOGOLIB/)
	@python3 tools/check_banks.py $(OBJDUMP) $(X16_DIR)/LOGO.elf

$(X16_BNK): $(X16_PRG)

$(X16_TEST): $(ALL_DEPS)
	@mkdir -p $(dir $@)
	$(X16_CC) $(X16_CFLAGS) $(X16_LDFLAGS) -DLOGO_SELFTEST -o $@ src/main.c src/selftest.c \
		src/hal/con.c $(wildcard src/hal/x16/*.c src/hal/x16/*.s)

$(HOST_BIN): $(ALL_DEPS)
	@mkdir -p $(dir $@)
	$(HOST_CC) $(HOST_CFLAGS) -o $@ $(HOST_SRC)

# the library's index: rebuilt when a library file changes (committed,
# since the host build reads lib/ directly)
$(LIB_INDEX): $(LIB_LG) tools/make_lib_index.py
	@python3 tools/make_lib_index.py lib/LOGOLIB > $@

# also checks the X16's own float helpers (src/hal/x16/float.c) against
# the host's floats
test: $(HOST_BIN) $(LIB_INDEX)
	@tools/run_tests.sh $(HOST_BIN)
	@$(HOST_CC) -O2 -o $(BUILD)/host/test_float tools/test_float.c && $(BUILD)/host/test_float

# LOGO_GC_STRESS (src/core/heap.c): a handle held across an allocation
# without PROTECT shows up as a wrong result or a "freed node" abort.
gc-stress: $(HOST_BIN) $(LIB_INDEX)
	@LOGO_GC_STRESS=1 LOGO_BANKS=36 tools/run_tests.sh $(HOST_BIN)

# extra emulator options, e.g. make run RUN_FLAGS="-joy1 -joy2" (game
# controllers as joysticks 1 and 2). For a Switch controller, also set
# SDL_GAMECONTROLLER_USE_BUTTON_LABELS=0 (README, Running in the emulator).
RUN_FLAGS ?=
run: $(X16_PRG) $(X16_BNK)
	"$(X16EMU)" -fsroot $(X16_DIR) -prg $(X16_PRG) -run -scale 2 $(RUN_FLAGS)

# The cartridge (Step 8e; README "Running from a cartridge"): LOGO.PRG,
# LOGO.BNK and the library in cartridge ROM from bank 32, as LOGO.CRT
# (x16emu -cart) and LOGO.BIN (raw: x16emu -cartbin, or to program a
# real cartridge). src/hal/x16/cart/ has the boot code (bank 32).
X16_CART_BOOT := $(X16_DIR)/CARTBOOT.BIN
cart: $(X16_DIR)/LOGO.CRT
$(X16_DIR)/LOGO.CRT: $(X16_PRG) $(X16_BNK) $(LIB_FILES) src/hal/x16/cart/boot.s \
                     src/hal/x16/cart/cart.ld tools/make_cart.py
	$(X16_CC) -nostdlib -nostartfiles -Wl,-e,0 -T src/hal/x16/cart/cart.ld \
		-o $(X16_CART_BOOT) src/hal/x16/cart/boot.s
	@python3 tools/make_cart.py $(LLVM_MOS)/bin/llvm-nm $(X16_DIR)/LOGO.elf $(X16_CART_BOOT) $(X16_PRG) $(X16_DIR)/BANKS/B00 $(X16_BNK) \
		$(X16_DIR)/LOGO.BIN $@ $(LIB_FILES) $(CART_EXTRA_LIB)

# run the cartridge with no files: a folder of its own as the SD card
run-cart: $(X16_DIR)/LOGO.CRT
	@mkdir -p $(BUILD)/cartfs
	"$(X16EMU)" -fsroot $(BUILD)/cartfs -cart $(X16_DIR)/LOGO.CRT -scale 2 $(RUN_FLAGS)

emu-test: $(X16_TEST)
	@X16EMU="$(X16EMU)" tools/emu_smoke.sh $(X16_TEST)

# Golden tests on the emulator use a separate build that reads TEST.LG
emu-logo-test:
	@$(MAKE) --no-print-directory X16_DIR=$(BUILD)/x16test X16_EXTRA=-DLOGO_TEST_FILE \
		$(BUILD)/x16test/LOGO.PRG
	@mkdir -p $(BUILD)/x16test/LOGOLIB && cp $(LIB_FILES) $(TEST_LIB_FILES) $(BUILD)/x16test/LOGOLIB/
	@X16EMU="$(X16EMU)" tools/emu_logo_test.sh $(BUILD)/x16test

# The same tests on the cartridge build, with an SD card holding only
# TEST.LG (and what the tests write): the library comes from the
# cartridge. TESTS="tests/x.lg ..." picks some. Not dir.lg, which lists
# the SD card's LOGOLIB folder (FILES doesn't list the cartridge).
CART_TESTS := $(filter-out tests/dir.lg,$(wildcard tests/*.lg))
emu-cart-test:
	@rm -f $(BUILD)/x16test/LOGO.CRT
	@$(MAKE) --no-print-directory X16_DIR=$(BUILD)/x16test X16_EXTRA=-DLOGO_TEST_FILE \
		CART_EXTRA_LIB="$(TEST_LIB_FILES)" $(BUILD)/x16test/LOGO.CRT
	@rm -rf $(BUILD)/x16cartfs && mkdir -p $(BUILD)/x16cartfs
	@X16EMU="$(X16EMU)" EMU_CART=$(BUILD)/x16test/LOGO.CRT EMU_FSROOT=$(BUILD)/x16cartfs \
		TESTS="$${TESTS:-$(CART_TESTS)}" tools/emu_logo_test.sh $(BUILD)/x16test

ucb-compare: $(HOST_BIN)
	@UCBLOGO="$(UCBLOGO)" tools/ucb_compare.sh $(HOST_BIN)

size: $(X16_PRG)
	$(LLVM_MOS)/bin/llvm-size -A $(X16_DIR)/LOGO.elf

clean:
	rm -rf $(BUILD)
