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

SYS_SRCS = $(wildcard src/sys/*.c)
SYS_OBJS = $(SYS_SRCS:.c=.o)
OBJS = src/boot.o src/interrupts.o src/kernel.o $(SYS_OBJS)
EFI_OBJS = src/uefi/bootx64.o src/uefi/trampoline.o

ifeq ($(OS),Windows_NT)
ASM_FORMAT = win32
CC = i686-w64-mingw32-gcc
CFLAGS += -mno-stack-arg-probe
EFI_CC = /mingw64/bin/x86_64-w64-mingw32-gcc
EFI_LD = /mingw64/bin/x86_64-w64-mingw32-ld
EFI_ASM_FORMAT = win64
define LINK_KERNEL
	ld -m i386pe --image-base 0x100000 -T src/linker.ld $(OBJS) -o temp.elf
	objcopy --change-section-vma .text=0x100000 --change-section-lma .text=0x100000 \
		-O elf32-i386 temp.elf $(KERNEL_IMAGE)
	rm -f temp.elf
endef
EFI_DEPS = $(EFI_IMG)
ISO_DEPS = $(KERNEL_IMAGE) $(EFI_DEPS)
ISO_BOOT_ARGS = -b isolinux.bin -c boot.cat -no-emul-boot -boot-load-size 4 -boot-info-table \
	-eltorito-alt-boot -e efi.img -no-emul-boot
else
ASM_FORMAT = elf32
EFI_CC = $(CC)
EFI_LD = ld
EFI_ASM_FORMAT = elf64
define LINK_KERNEL
	ld -m elf_i386 --no-warn-rwx-segments -T src/linker.ld $(OBJS) -o $(KERNEL_IMAGE)
endef
EFI_DEPS = $(EFI_IMG)
ISO_DEPS = $(KERNEL_IMAGE) $(EFI_IMG)
ISO_BOOT_ARGS = -b isolinux.bin -c boot.cat -no-emul-boot -boot-load-size 4 -boot-info-table \
	-eltorito-alt-boot -e efi.img -no-emul-boot
endif

all: $(ISO)
ifeq ($(OS),Windows_NT)
	@echo "-> iso generada correctamente (BIOS + UEFI)"
else
	@echo "-> iso generada correctamente (BIOS + UEFI)"
endif

run: $(ISO)
	$(QEMU) -m $(QEMU_MEMORY) -cdrom $(ISO) -boot d -serial $(QEMU_SERIAL) -monitor none

debug: $(ISO)
	$(QEMU) -m $(QEMU_MEMORY) -cdrom $(ISO) -boot d -serial $(QEMU_SERIAL) -monitor none -S -s

run-uefi: $(ISO)
	@test -n "$(OVMF_CODE)" || (echo "Error: no se encontro OVMF_CODE. Define OVMF_CODE=/ruta/a/OVMF_CODE.fd"; exit 1)
	$(QEMU) -m $(QEMU_UEFI_MEMORY) -drive if=pflash,format=raw,readonly=on,file=$(OVMF_CODE) \
		-cdrom $(ISO) -boot d -serial $(QEMU_SERIAL) -monitor none

debug-uefi: $(ISO)
	@test -n "$(OVMF_CODE)" || (echo "Error: no se encontro OVMF_CODE. Define OVMF_CODE=/ruta/a/OVMF_CODE.fd"; exit 1)
	$(QEMU) -m $(QEMU_UEFI_MEMORY) -drive if=pflash,format=raw,readonly=on,file=$(OVMF_CODE) \
		-cdrom $(ISO) -boot d -serial $(QEMU_SERIAL) -monitor none -S -s

src/boot.o: src/boot.asm
	nasm -DWIN32=$(if $(filter win32,$(ASM_FORMAT)),1,0) -f $(ASM_FORMAT) src/boot.asm -o src/boot.o

src/interrupts.o: src/interrupts.asm
	nasm -DWIN32=$(if $(filter win32,$(ASM_FORMAT)),1,0) -f $(ASM_FORMAT) src/interrupts.asm -o src/interrupts.o

%.o: %.c
	$(CC) $(CFLAGS) -c $< -o $@

$(KERNEL_IMAGE): $(OBJS) src/linker.ld
	mkdir -p $(ISO_DIR)
	$(call LINK_KERNEL)
	rm -f src/*.o src/sys/*.o

ifeq ($(OS),Windows_NT)
src/uefi/bootx64.o: src/uefi/bootx64.c src/uefi/efi.h
	$(EFI_CC) -m64 -ffreestanding -fno-builtin -fshort-wchar -mno-red-zone \
		-mno-mmx -mno-sse -mno-sse2 -fno-stack-protector \
		-fno-asynchronous-unwind-tables -O2 -Wall -Wextra -c $< -o $@

src/uefi/trampoline.o: src/uefi/trampoline.asm
	nasm -f $(EFI_ASM_FORMAT) $< -o $@

$(EFI_BIN): $(EFI_OBJS)
	$(EFI_LD) -mi386pep --subsystem 10 --entry efi_main --image-base 0x100000 \
		--enable-reloc-section --dynamicbase $(EFI_OBJS) -o $@
else
src/uefi/bootx64.o: src/uefi/bootx64.c src/uefi/efi.h
	$(EFI_CC) $(EFI_CFLAGS) -c $< -o $@

src/uefi/trampoline.o: src/uefi/trampoline.asm
	nasm -f $(EFI_ASM_FORMAT) $< -o $@

$(EFI_ELF): $(EFI_OBJS) src/uefi/efi.lds
	$(EFI_LD) -m elf_x86_64 --no-warn-rwx-segments -T src/uefi/efi.lds -shared \
		-Bsymbolic --no-dynamic-linker $(EFI_OBJS) -o $(EFI_ELF)

$(EFI_BIN): $(EFI_ELF) src/uefi/make_efi.py
	python3 src/uefi/make_efi.py $(EFI_ELF) $(EFI_BIN)
endif

$(EFI_IMG): $(EFI_BIN) $(KERNEL_IMAGE) src/uefi/make_fat.py
	python3 src/uefi/make_fat.py $(EFI_BIN) $(KERNEL_IMAGE) $(EFI_IMG)

$(ISO): $(ISO_DEPS)
	rm -f $(ISO)
	xorriso -as mkisofs -o $(ISO) $(ISO_BOOT_ARGS) $(ISO_DIR)

clean:
	rm -f src/*.o src/sys/*.o src/uefi/*.o $(EFI_ELF) $(EFI_BIN) $(EFI_IMG) temp.elf $(ISO) $(KERNEL_IMAGE) test_host

test: tests/test_host.c src/sys/ramfs.c
	gcc -Wall -Wextra -Isrc tests/test_host.c -o test_host
	./test_host
	rm -f test_host

.PHONY: all run debug run-uefi debug-uefi clean test
