CC = gcc
HOSTCC ?= cc
LD = ld
OBJCOPY = objcopy
QEMU ?= qemu-system-i386
RAM ?= 16
MODE ?= graphics
BUILD = build/$(MODE)
IMAGE = $(BUILD)/astra.img
DISK ?= astra-$(MODE).img
PROGRAMS = sh tools edit files top paint selftest net
CFLAGS = -std=gnu11 -m32 -march=i686 -O2 -Wall -Wextra -Werror \
         -ffreestanding -fno-pie -fno-stack-protector -fno-asynchronous-unwind-tables \
         -mno-sse -mno-mmx -msoft-float -mpreferred-stack-boundary=2 \
         -ffunction-sections -fdata-sections -Iinclude -Iuser -MMD -MP
HOSTFLAGS = -std=gnu11 -O2 -Iinclude -Wall -Wextra -Werror -fno-builtin -DBUILDER
LDFLAGS = -m elf_i386 --gc-sections
KERNEL = $(addprefix $(BUILD)/kernel/,start.o arch.o console.o disk.o fs.o vm.o task.o net.o)
LIB = $(BUILD)/lib/common.o
ULIB = $(BUILD)/user/start.o $(BUILD)/user/lib.o $(LIB)
BINS = $(addprefix $(BUILD)/bin/,$(PROGRAMS))
VM = $(QEMU) -machine pc -cpu pentium3 -m $(RAM) -nic none -vga std \
     -drive file=$(DISK),format=raw,if=ide,index=0 -boot c -monitor none -serial stdio
ifeq ($(MODE),text)
VIDEO = -DTEXT_ONLY
endif

.PHONY: all run headless clean volume
all: $(IMAGE)
volume: $(IMAGE)
	@if test -e "$(DISK)"; then echo "Reusing $(DISK). Set DISK=another.img for a fresh build."; \
	else cp "$(IMAGE)" "$(DISK)"; fi
run: volume
	$(VM)
headless: volume
	$(VM) -display none

$(BUILD)/%.o: %.c
	@mkdir -p $(@D)
	$(CC) $(CFLAGS) -c $< -o $@
$(BUILD)/%.o: %.S
	@mkdir -p $(@D)
	$(CC) $(CFLAGS) -c $< -o $@

$(BUILD)/kernel.elf: $(KERNEL) $(LIB) kernel/kernel.ld
	$(LD) $(LDFLAGS) -T kernel/kernel.ld -o $@ $(KERNEL) $(LIB)
$(BUILD)/kernel.bin: $(BUILD)/kernel.elf
	$(OBJCOPY) -O binary $< $@
	test $$(wc -c < $@) -le 393216
$(BUILD)/boot/stage.o: boot/stage.S $(BUILD)/kernel.bin
	@mkdir -p $(@D)
	$(CC) -m32 $(VIDEO) -DKERNEL_SECTORS=$$((($$(wc -c < $(BUILD)/kernel.bin)+511)/512)) -c $< -o $@
$(BUILD)/sector.bin: $(BUILD)/boot/sector.o
	$(LD) -m elf_i386 -Ttext 0x7c00 --oformat binary -o $@ $<
	test $$(wc -c < $@) -eq 512
$(BUILD)/stage.bin: $(BUILD)/boot/stage.o
	$(LD) -m elf_i386 -Ttext 0x7e00 --oformat binary -o $@ $<
	test $$(wc -c < $@) -le 2048

$(BUILD)/bin/%: $(BUILD)/user/%.o $(ULIB) user/user.ld
	@mkdir -p $(@D)
	$(LD) $(LDFLAGS) -s -T user/user.ld -o $@ $< $(ULIB)

$(BUILD)/mkimage: tools/mkimage.c kernel/fs.c lib/common.c include/abi.h include/fs.h
	@mkdir -p $(@D)
	$(HOSTCC) $(HOSTFLAGS) -o $@ $(filter %.c,$^)

$(IMAGE): $(BUILD)/sector.bin $(BUILD)/stage.bin $(BUILD)/kernel.bin $(BUILD)/mkimage $(BINS) Makefile
	$(BUILD)/mkimage $@.tmp $(wordlist 1,3,$^) $(BINS)
	mv $@.tmp $@

clean:
	rm -rf build

.SECONDARY:
-include $(wildcard $(BUILD)/*/*.d)

.PHONY: test test-fs test-guest
test: test-fs
	$(MAKE) test-guest MODE=graphics RAM=16
	$(MAKE) test-guest MODE=text RAM=8
	$(MAKE) test-lan MODE=graphics
	$(MAKE) test-input MODE=graphics

build/test-fs: tests/fs.c kernel/fs.c lib/common.c include/fs.h include/abi.h
	@mkdir -p build
	$(HOSTCC) $(HOSTFLAGS) -o $@ $(filter %.c,$^)
test-fs: build/test-fs
	./build/test-fs

build/test-guest: tests/guest.c
	@mkdir -p build
	$(HOSTCC) -std=c11 -O2 -Wall -Wextra -Werror $< -o $@
test-guest: $(IMAGE) build/test-guest
	cp $(IMAGE) $(BUILD)/test.img
	./build/test-guest $(QEMU) $(BUILD)/test.img $(RAM) $(if $(VIDEO),"VGA text","800x600")

.PHONY: test-lan
build/test-lan: tests/lan.c
	@mkdir -p build
	$(HOSTCC) -std=c11 -O2 -Wall -Wextra -Werror $< -o $@
test-lan: $(IMAGE) build/test-lan
	./build/test-lan $(QEMU) $(IMAGE)

.PHONY: test-input bundle
test-input: $(IMAGE)
	cp $(IMAGE) $(BUILD)/keyboard.img
	@{ sleep 1; echo "sendkey f4"; sleep 0.4; echo "sendkey x"; \
	   sleep 0.2; echo "sendkey ctrl-s"; sleep 0.4; echo quit; } | \
	   $(QEMU) -display none -monitor stdio -serial none -m 16 -nic none -vga std \
	   -drive file=$(BUILD)/keyboard.img,format=raw,if=ide >/dev/null
	@grep -aFq 'xMy notes' $(BUILD)/keyboard.img
	@echo "PASS  PS/2 workspace switch, typing and save without a UART"

BUNDLE_FILES = astra.img Start-Astra.cmd Start-Astra-WSL.cmd start-astra.sh START-HERE.txt

bundle:
	$(MAKE) all MODE=graphics
	mkdir -p build/bundle dist
	cp build/graphics/astra.img build/bundle/
	sed 's/\r*$$/\r/' Start-Astra.cmd > build/bundle/Start-Astra.cmd
	sed 's/\r*$$/\r/' Start-Astra-WSL.cmd > build/bundle/Start-Astra-WSL.cmd
	cp start-astra.sh tools/START-HERE.txt build/bundle/
	cd build/bundle && TZ=UTC touch -t 198001010000 $(BUNDLE_FILES) && \
	    TZ=UTC zip -q -X -9 ../Astra-x86.zip $(BUNDLE_FILES)
	mv build/Astra-x86.zip dist/
