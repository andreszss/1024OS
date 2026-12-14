ISO_DIR = iso
KERNEL = 1024
ISO = 1024OS.iso
QEMU = qemu-system-x86_64
QEMU_MEMORY = 16M
QEMU_SERIAL = stdio

CC = gcc
CFLAGS = -m32 -ffreestanding -fno-pic -fno-stack-protector -Wall -Wextra -Isrc

SYS_SRCS = $(wildcard src/sys/*.c)
SYS_OBJS = $(SYS_SRCS:.c=.o)
OBJS = src/boot.o src/interrupts.o src/kernel.o $(SYS_OBJS)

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
	@echo "-> iso generada correctamente"

run: $(ISO)
	$(QEMU) -m $(QEMU_MEMORY) -cdrom $(ISO) -boot d -serial $(QEMU_SERIAL) -monitor none

debug: $(ISO)
	$(QEMU) -m $(QEMU_MEMORY) -cdrom $(ISO) -boot d -serial $(QEMU_SERIAL) -monitor none -S -s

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

$(ISO): $(KERNEL)
	rm -f $(ISO)
	xorriso -as mkisofs -o $(ISO) -b isolinux.bin -c boot.cat -no-emul-boot -boot-load-size 4 -boot-info-table $(ISO_DIR)

clean:
	rm -f src/*.o src/sys/*.o temp.elf $(ISO) $(ISO_DIR)/$(KERNEL) test_host

test: tests/test_host.c src/sys/ramfs.c
	gcc -Wall -Wextra -Isrc tests/test_host.c -o test_host
	./test_host
	rm -f test_host

.PHONY: all run debug clean test
