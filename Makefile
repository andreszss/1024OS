ISO_DIR = iso
KERNEL = 1024
KERNEL_IMAGE = $(ISO_DIR)/$(KERNEL)
ISO = 1024OS.iso
EFI_IMG = $(ISO_DIR)/efi.img
EFI_BIN = src/uefi/BOOTX64.EFI
EFI_ELF = src/uefi/bootx64.elf
QEMU = qemu-system-x86_64
QEMU_MEMORY = 16M
QEMU_UEFI_MEMORY ?= 64M
QEMU_SERIAL = stdio
OVMF_CODE ?= $(firstword $(wildcard /usr/share/qemu/edk2-x86_64-code.fd /usr/share/edk2/OvmfX64/OVMF_CODE.fd /usr/share/OVMF/OVMF_CODE.fd /usr/share/OVMF/OVMF_CODE_4M.fd))

CC = gcc
CFLAGS = -m32 -ffreestanding -fno-builtin -fno-pic -fno-stack-protector -Wall -Wextra -Isrc

EFI_CFLAGS = -m64 -ffreestanding -fno-builtin -fPIC -fshort-wchar -mno-red-zone \
             -mno-mmx -mno-sse -mno-sse2 -fno-stack-protector \
             -fno-asynchronous-unwind-tables -O2 -Wall -Wextra

KERNEL_SRCS = $(wildcard src/kernel/*.c src/arch/*.c src/drivers/*.c \
              src/exec/*.c src/fs/*.c src/lib/*.c src/mm/*.c src/shell/*.c)
KERNEL_OBJS = $(KERNEL_SRCS:.c=.o)
ASM_OBJS = src/arch/asm/boot.o src/arch/asm/interrupts.o
OBJS = $(ASM_OBJS) $(KERNEL_OBJS)
EFI_OBJS = src/uefi/bootx64.o src/uefi/trampoline.o

KERNEL_SYMS = .kernel.syms
BIN_PROGS = $(ISO_DIR)/bin/hello $(ISO_DIR)/bin/whoami $(ISO_DIR)/bin/credits \
            $(ISO_DIR)/bin/arch $(ISO_DIR)/bin/id $(ISO_DIR)/bin/tetris \
            $(ISO_DIR)/bin/desktop
BIN_LDS ?= src/bin/bin.lds
BIN_BASE ?= 0x300000

ifeq ($(OS),Windows_NT)
ASM_FORMAT = win32
CC = i686-w64-mingw32-gcc
CFLAGS += -mno-stack-arg-probe
define LINK_KERNEL
	ld -m i386pe --image-base 0x100000 -T src/kernel/linker.ld $(OBJS) -o temp.elf
	objcopy --change-section-vma .text=0x100000 --change-section-lma .text=0x100000 \
		-O elf32-i386 temp.elf $(KERNEL_IMAGE)
	rm -f temp.elf
endef
else
ASM_FORMAT = elf32
define LINK_KERNEL
	ld -m elf_i386 --no-warn-rwx-segments -T src/kernel/linker.ld $(OBJS) -o $(KERNEL_IMAGE)
endef
endif

EFI_CC ?= $(CC)
EFI_LD ?= ld
EFI_ASM_FORMAT = elf64

# UEFI needs a compiler/linker capable of producing x86_64 ELF output.
EFI_OK := $(shell \
	tmp=.efi-check.$$$$; \
	printf 'void _start(void) {}\n' > $$tmp.c 2>/dev/null && \
	$(EFI_CC) -m64 -ffreestanding -fno-builtin -fno-pic -fno-stack-protector \
		-c $$tmp.c -o $$tmp.o >/dev/null 2>&1 && \
	$(EFI_LD) -m elf_x86_64 --no-warn-rwx-segments -Ttext=0x1000 \
		$$tmp.o -o $$tmp.elf >/dev/null 2>&1 && \
	printf 'section .text\nglobal _start\n_start: ret\n' > $$tmp.asm 2>/dev/null && \
	nasm -f elf64 $$tmp.asm -o $$tmp.asm.o >/dev/null 2>&1; \
	rc=$$?; rm -f $$tmp.c $$tmp.o $$tmp.elf $$tmp.asm $$tmp.asm.o; \
	[ $$rc -eq 0 ] && echo 1 || echo 0)

ifeq ($(EFI_OK),1)
ISO_DEPS = $(KERNEL_IMAGE) $(EFI_IMG)
ISO_DESC = BIOS + UEFI
ISO_BOOT_ARGS = -b boot.bin -c boot.cat -no-emul-boot -boot-load-size 4 \
	-eltorito-alt-boot -e efi.img -no-emul-boot
else
$(info note: x86_64 ELF UEFI toolchain not available, building BIOS-only ISO)
ISO_DEPS = $(KERNEL_IMAGE)
ISO_DESC = BIOS
ISO_BOOT_ARGS = -b boot.bin -c boot.cat -no-emul-boot -boot-load-size 4
endif

all: $(ISO)
	@echo "-> iso generated successfully ($(ISO_DESC))"

run: $(ISO)
	$(QEMU) -m $(QEMU_MEMORY) -cdrom $(ISO) -boot d -serial $(QEMU_SERIAL) -monitor none

debug: $(ISO)
	$(QEMU) -m $(QEMU_MEMORY) -cdrom $(ISO) -boot d -serial $(QEMU_SERIAL) -monitor none -S -s

ifneq ($(OS),Windows_NT)
run-uefi: $(ISO)
	@test -n "$(OVMF_CODE)" || (echo "Error: OVMF_CODE not found. Set OVMF_CODE=/path/to/OVMF_CODE.fd"; exit 1)
	$(QEMU) -m $(QEMU_UEFI_MEMORY) -drive if=pflash,format=raw,readonly=on,file=$(OVMF_CODE) \
		-cdrom $(ISO) -boot d -serial $(QEMU_SERIAL) -monitor none

debug-uefi: $(ISO)
	@test -n "$(OVMF_CODE)" || (echo "Error: OVMF_CODE not found. Set OVMF_CODE=/path/to/OVMF_CODE.fd"; exit 1)
	$(QEMU) -m $(QEMU_UEFI_MEMORY) -drive if=pflash,format=raw,readonly=on,file=$(OVMF_CODE) \
		-cdrom $(ISO) -boot d -serial $(QEMU_SERIAL) -monitor none -S -s
endif

src/arch/asm/boot.o: src/arch/asm/boot.asm
	nasm -DWIN32=$(if $(filter win32,$(ASM_FORMAT)),1,0) -f $(ASM_FORMAT) $< -o $@

src/arch/asm/interrupts.o: src/arch/asm/interrupts.asm
	nasm -DWIN32=$(if $(filter win32,$(ASM_FORMAT)),1,0) -f $(ASM_FORMAT) $< -o $@

%.o: %.c
	$(CC) $(CFLAGS) -c $< -o $@

$(KERNEL_IMAGE): $(OBJS) src/kernel/linker.ld
	mkdir -p $(ISO_DIR)
	$(call LINK_KERNEL)
	rm -f $(OBJS)

src/uefi/bootx64.o: src/uefi/bootx64.c src/uefi/efi.h
	$(EFI_CC) $(EFI_CFLAGS) -c $< -o $@

src/uefi/trampoline.o: src/uefi/trampoline.asm
	nasm -f $(EFI_ASM_FORMAT) $< -o $@

$(EFI_ELF): $(EFI_OBJS) src/uefi/efi.lds
	$(EFI_LD) -m elf_x86_64 --no-warn-rwx-segments -T src/uefi/efi.lds -shared \
		-Bsymbolic --no-dynamic-linker $(EFI_OBJS) -o $(EFI_ELF)

$(EFI_BIN): $(EFI_ELF) src/uefi/make_efi.py
	python3 src/uefi/make_efi.py $(EFI_ELF) $(EFI_BIN)

$(EFI_IMG): $(EFI_BIN) $(KERNEL_IMAGE) src/uefi/make_fat.py
	python3 src/uefi/make_fat.py $(EFI_BIN) $(KERNEL_IMAGE) $(EFI_IMG)

$(KERNEL_SYMS): $(KERNEL_IMAGE)
	nm -g --defined-only $(KERNEL_IMAGE) | awk '$$2 ~ /^[TtDdBbRrCc]$$/ && $$3 != "_start" {print "--defsym " $$3 "=0x" $$1}' > $@

$(ISO_DIR)/bin/desktop: BIN_LDS = src/bin/desktop.lds
$(ISO_DIR)/bin/desktop: BIN_BASE = 0x320000
$(ISO_DIR)/bin/desktop: src/drivers/desktop_gfx.h src/lib/png.h src/fs/vfs.h src/mm/heap.h

ifeq ($(OS),Windows_NT)
$(ISO_DIR)/bin/%: src/bin/%.c src/bin/bin.lds src/bin/desktop.lds src/bin/syscall.h $(KERNEL_SYMS)
	mkdir -p $(ISO_DIR)/bin
	$(CC) $(CFLAGS) -c $< -o $(ISO_DIR)/bin/$*.o
	ld -m i386pe --image-base $(BIN_BASE) -e __start -T $(BIN_LDS) @$(KERNEL_SYMS) $(ISO_DIR)/bin/$*.o -o $(ISO_DIR)/bin/$*.exe
	objcopy --change-section-vma .text=$(BIN_BASE) --change-section-lma .text=$(BIN_BASE) -O elf32-i386 $(ISO_DIR)/bin/$*.exe $@
	rm -f $(ISO_DIR)/bin/$*.o $(ISO_DIR)/bin/$*.exe
else
$(ISO_DIR)/bin/%: src/bin/%.c src/bin/bin.lds src/bin/desktop.lds src/bin/syscall.h $(KERNEL_SYMS)
	mkdir -p $(ISO_DIR)/bin
	$(CC) $(CFLAGS) -nostdlib -no-pie -Wl,--no-warn-rwx-segments -Wl,-T,$(BIN_LDS) -Wl,@$(KERNEL_SYMS) $< -o $@
endif

$(ISO_DIR)/boot.bin: src/bios/boot_bios.asm
	mkdir -p $(ISO_DIR)
	nasm -f bin $< -o $@

$(ISO): $(ISO_DEPS) $(ISO_DIR)/boot.bin $(BIN_PROGS)
	rm -f $(ISO)
	xorriso -as mkisofs -o $(ISO) $(ISO_BOOT_ARGS) $(ISO_DIR)

clean:
	rm -f $(OBJS) src/uefi/*.o $(EFI_ELF) $(EFI_BIN) $(EFI_IMG) temp.elf $(ISO) $(KERNEL_IMAGE) $(BIN_PROGS) $(ISO_DIR)/boot.bin $(ISO_DIR)/boot-test.bin test_host $(KERNEL_SYMS)

test: tests/test_host.c src/fs/ramfs.c src/lib/variables.c src/lib/png.c \
	src/drivers/desktop_gfx.c src/drivers/desktop_gfx.h src/drivers/fb.h src/drivers/vga.h \
	test-bios-boot
	gcc -Wall -Wextra -fno-builtin -Isrc tests/test_host.c -o test_host
	./test_host
	rm -f test_host

test-bios-boot: src/bios/boot_bios.asm
	mkdir -p $(ISO_DIR)
	nasm -f bin $< -o $(ISO_DIR)/boot-test.bin
	test "$$(wc -c < $(ISO_DIR)/boot-test.bin)" -eq 2048
	rm -f $(ISO_DIR)/boot-test.bin

.PHONY: all run debug clean test test-bios-boot
ifneq ($(OS),Windows_NT)
.PHONY: run-uefi debug-uefi
endif
