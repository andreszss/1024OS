ISO_DIR = iso
KERNEL = 1024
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
CFLAGS = -m32 -ffreestanding -fno-pic -fno-stack-protector -Wall -Wextra -Isrc

EFI_CFLAGS = -m64 -ffreestanding -fno-builtin -fPIC -fshort-wchar -mno-red-zone \
             -mno-mmx -mno-sse -mno-sse2 -fno-stack-protector \
             -fno-asynchronous-unwind-tables -O2 -Wall -Wextra

SYS_SRCS = $(wildcard src/sys/*.c)
SYS_OBJS = $(SYS_SRCS:.c=.o)
OBJS = src/boot.o src/interrupts.o src/kernel.o $(SYS_OBJS)
EFI_OBJS = src/uefi/bootx64.o src/uefi/trampoline.o

ifeq ($(OS),Windows_NT)
define LINK_KERNEL
	ld -m i386pe -T src/linker.ld $(OBJS) -o temp.elf
	objcopy -O elf32-i386 temp.elf $(KERNEL)
	rm -f temp.elf
endef
else
define LINK_KERNEL
	ld -m elf_i386 --no-warn-rwx-segments -T src/linker.ld $(OBJS) -o $(KERNEL)
endef
endif

all: $(ISO)
	@echo "-> iso generada correctamente (BIOS + UEFI)"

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
	nasm -f elf32 src/boot.asm -o src/boot.o

src/interrupts.o: src/interrupts.asm
	nasm -f elf32 src/interrupts.asm -o src/interrupts.o

%.o: %.c
	$(CC) $(CFLAGS) -c $< -o $@

$(KERNEL): $(OBJS)
	$(call LINK_KERNEL)
	mkdir -p $(ISO_DIR)
	mv $(KERNEL) $(ISO_DIR)/
	rm -f src/*.o src/sys/*.o

src/uefi/bootx64.o: src/uefi/bootx64.c src/uefi/efi.h
	$(CC) $(EFI_CFLAGS) -c src/uefi/bootx64.c -o src/uefi/bootx64.o

src/uefi/trampoline.o: src/uefi/trampoline.asm
	nasm -f elf64 src/uefi/trampoline.asm -o src/uefi/trampoline.o

$(EFI_ELF): $(EFI_OBJS) src/uefi/efi.lds
	ld -m elf_x86_64 --no-warn-rwx-segments -T src/uefi/efi.lds -shared -Bsymbolic --no-dynamic-linker $(EFI_OBJS) -o $(EFI_ELF)

$(EFI_BIN): $(EFI_ELF) src/uefi/make_efi.py
	python3 src/uefi/make_efi.py $(EFI_ELF) $(EFI_BIN)

$(EFI_IMG): $(EFI_BIN) $(KERNEL) src/uefi/make_fat.py
	python3 src/uefi/make_fat.py $(EFI_BIN) $(ISO_DIR)/$(KERNEL) $(EFI_IMG)

$(ISO): $(KERNEL) $(EFI_IMG)
	rm -f $(ISO)
	xorriso -as mkisofs -o $(ISO) \
		-b isolinux.bin -c boot.cat -no-emul-boot -boot-load-size 4 -boot-info-table \
		-eltorito-alt-boot -e efi.img -no-emul-boot \
		$(ISO_DIR)

clean:
	rm -f src/*.o src/sys/*.o src/uefi/*.o $(EFI_ELF) $(EFI_BIN) $(EFI_IMG) temp.elf $(ISO) $(ISO_DIR)/$(KERNEL) test_host

test: tests/test_host.c src/sys/ramfs.c
	gcc -Wall -Wextra -Isrc tests/test_host.c -o test_host
	./test_host
	rm -f test_host

.PHONY: all run debug run-uefi debug-uefi clean test
