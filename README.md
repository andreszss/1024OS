# 1024OS
~ A simple system made in C and Assembly. ~

---

# What is 1024OS?
1024OS is a lightweight "unix-like" operating system made in C and Assembly, using the 1024 kernel.
This project is an experiment in operating system development from scratch, optimized to run on real hardware and emulators.

---

# Features
- **No installation required** → It is a LiveCD that currently does not need installation.
- **Compatible with old PCs** → Tested on a PC with 4MB of RAM.
- **Custom bootloaders (BIOS + UEFI)** → Custom loaders without relying on Syslinux/ISOLINUX.
- **Made in C** → Its main code is written in C, which gives the kernel its speed.
- **Lightweight** → The current kernel weighs 115kb
- **Experimental desktop** → A CPU-rendered desktop with selectable PNG wallpapers and scaled framebuffer/VGA output.

---

# Requirements
- **CPU:** Intel 80386 (i386)
- **RAM:** 4MB (minimum)
- At least a **5MB CD** (we have not tested using the system with a USB drive or floppy disk.)
- **Firmware:** Legacy BIOS and UEFI x86_64 (hybrid ISO)
- **Monitor:** VGA-compatible

---

# Dependencies
## **Linux:**
 - nasm
 - gcc
 - binutils
 - xorriso
 - make
## **Windows:**
 - mingw-w64-i686-toolchain
 - nasm
 - xorriso
 - make
 - python3

---

# How to get the dependencies
## **Linux:**
 - **Base Debian (Ubuntu, Linux Mint, etc):**
  ```shell
  # apt update
  # apt install build-essential nasm xorriso
  ```

  - **Base RHEL (Fedora, Rocky Linux, etc):**
  ```shell
  # dnf install @development-tools nasm xorriso
  ```

  - **Base Arch (Manjaro, CachyOS, etc):**
  ```shell
  # pacman -S base-devel nasm xorriso
  ```

  - **Gentoo:**
  ```shell
  # emerge --ask dev-lang/nasm dev-util/make sys-devel/gcc sys-devel/binutils dev-libs/xorriso
  ```

  - **Alpine: **
  ```shell
  # apk add build-base nasm xorriso
  ```

## **Windows:**
 1) Download [MSYS2](https://msys2.org)

 2) Open the MSYS2 terminal

 3) Update the packages:
 ```shell
 $ pacman -Syu
 ```

 4) Install the dependencies:
 ```shell
 $ pacman -S mingw-w64-i686-toolchain nasm make xorriso
 ```

On Linux, `make` generates a hybrid BIOS + UEFI ISO (`1024OS.iso`) when an x86_64 ELF toolchain is available. If it is not available (including the default native Windows toolchain), `make` automatically falls back to a BIOS-only ISO; use WSL/Linux or override `EFI_CC` and `EFI_LD` to build the hybrid image.
UEFI selects the largest usable GOP mode up to 1920x1080 (preferring Full HD). The custom El Torito BIOS loader queries VBE modes and selects a validated linear truecolor mode, falling back through common resolutions if Full HD is unavailable; otherwise it leaves text mode intact for the desktop's safe VGA mode 13h fallback. To choose a mode, interrupt either boot countdown with any key, type `resolution`, choose 640x480, 800x600, 1024x768, 1280x720, 1920x1080, or automatic selection, then type `boot`. The desktop Control Panel's **Resolution → Reboot** button restarts the OS so you can select a mode at the next boot. The desktop uses its own CPU-only graphics backend, leaving the console renderer unchanged.

The desktop renders into a small logical backbuffer and flushes only changed regions to the physical framebuffer. This reduces repeated framebuffer writes during window movement and UI updates, while retaining software rendering and VGA fallback.

The desktop shell accepts `wallpaper /media/cdrom/IMAGE.PNG` to load a PNG from the boot CD, and `wallpaper off` to restore the built-in background. RAMFS paths such as `/root/IMAGE.PNG` are also accepted. Wallpaper decoding is dependency-free and bounded to 16 MiB PNG files and 1920x1080 images; it supports non-interlaced, 8-bit truecolor RGB and RGBA PNGs. Other PNG formats are rejected without replacing the current wallpaper.

Run `diagnostics` in the shell for CPU, usable/free RAM, display/framebuffer format, ATA status, and ISO9660 status. The desktop File Manager browses `/root`, `/media/cdrom`, and `/mnt/disk`; select an entry and press Enter (or click it again) to open directories or preview small text files. PNG files can be selected as wallpaper. The current custom disk filesystem is list-only in the file manager. FAT16/FAT32, NTFS, and MP3/MP4/OGG/WAV playback are not implemented yet; they are outside this first diagnostics/file-manager phase.

---

# Building
 1) Clone the repository:
 ```shell
 $ git clone https://github.com/andrszss/1024OS.git
 $ cd 1024OS
 ```
 2) Build:
 ```shell
 $ make
 ```

## Development builds on GitHub Actions
Every `push` and pull request builds the ISO on GitHub Actions and saves it as a downloadable artifact for 30 days. It is a development build for testing changes; it may have bugs and is not a stable version or a release.

To download it, open the run in the repository's **Actions** tab and download **1024OS-development-ISO** from the artifacts section.

# Testing with QEMU
Install QEMU on your system. Then you can build and run without rebooting the machine:

```shell
$ make run
```

To start with UEFI (OVMF):

```shell
$ make run-uefi
```

You can specify another firmware path with `OVMF_CODE=/path/to/OVMF_CODE.fd make run-uefi` or adjust the memory with `QEMU_UEFI_MEMORY=128M`.

To start QEMU paused and listening for GDB connections:

```shell
$ make debug
$ make debug-uefi
```

---

# Building (manually)
 1) Clone the repository:
```shell
$ git clone https://github.com/andreszss/1024OS.git
$ cd 1024OS
```
 2) Build boot.asm:
```shell
$ nasm -f elf32 src/arch/asm/boot.asm -o src/arch/asm/boot.o
```
 3) Build the binary:
```shell
$ gcc -m32 -ffreestanding -fno-pic -fno-stack-protector -Isrc -c src/kernel/kernel.c -o src/kernel/kernel.o
```
 4) Link the kernel:
```shell
$ ld -m elf_i386 -T src/kernel/linker.ld src/arch/asm/boot.o src/kernel/kernel.o -o 1024
```
 5) Move the compiled kernel to the iso folder:
```shell
$ mv 1024 iso
```
 6) Generate the ISO:
```shell
$ xorriso -as mkisofs -o 1024OS.iso -b isolinux.bin -c boot.cat -no-emul-boot -boot-load-size 4 -boot-info-table iso
```
 7) Clean up temporary files:
```shell
$ rm src/arch/asm/*.o src/kernel/*.o
```

---

