# 1024OS
~ Sistema simple hecho en C y Assembly. ~

---

# Que es 1024OS?
1024OS es un sistema operativo ligero, hecho en C y Assembly, usando el kernel 1024.
Este proyecto es un experimento de desarrollo de sistemas operativos desde cero, optimizado para ejecutarse en hardware real y emuladores.

---

# Caracteristicas
- **No necesita instalacion** → Es un LiveCD que de momento, no necesita instalacion.
- **Compatible en PCs viejas** → Probado en una pc con 4mb de RAM.
- **Multiboot** → Compatible con cargadores de arranque actuales (GRUB/Syslinux)
- **Hecho en C** → Su codigo principal, esta hecho en C, lo que le da velocidad al kernel.
- **Ligero** → El kernel actual, pesa 115kb
- **Simple** → Una terminal simple, tenemos planeado hacer una GUI.  

---

# Requisitos
- **CPU:** Intel 80386 (i386)
- **RAM:** 4MB (minimo)
- Al menos un **CD de 5MB** (no hemos probado usar el sistema con un pendrive, ni disquete.)
- **Firmware:** Legacy BIOS y UEFI x86_64 (ISO hibrida)
- **Monitor:** Compatible con VGA

---

# Dependencias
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

---

# Como obtener las dependencias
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
 1) Descarga [MSYS2](https://msys2.org)

 2) Abre la terminal de MSYS2

 3) Actualiza los paquetes:
 ```shell
 $ pacman -Syu
 ```

 4) Instala las dependencias:
 ```shell
 $ pacman -S mingw-w64-i686-toolchain nasm make xorriso
 ```

En Windows, `make` genera solo una ISO BIOS, tanto en hosts de 32 como de 64
bits. Linux genera una ISO híbrida BIOS + UEFI.
El kernel solicita VBE 800x600x32 para BIOS y usa el framebuffer si el cargador
y el adaptador de video lo proporcionan; en UEFI se elige un modo de al menos
640x480. Si el framebuffer no está disponible, conserva el modo VGA 13h.

---

# Compilar
 1) Clonar el repositorio:
 ```shell
 $ git clone https://github.com/andrszss/1024OS.git
 $ cd 1024OS
 ```
 2) Compilar:
 ```shell
 $ make
 ```

## Compilaciones de desarrollo en GitHub Actions
Cada `push` y pull request compila la ISO en GitHub Actions y la guarda como artefacto descargable durante 30 días. Es una compilación de desarrollo para probar cambios; puede tener errores y no es una versión estable ni una release.

Para descargarla, abre la ejecución en la pestaña **Actions** del repositorio y descarga **1024OS-development-ISO** en la sección de artefactos.

# Probar con QEMU
Instala QEMU en tu sistema. Después puedes compilar y ejecutar sin reiniciar el equipo:

```shell
$ make run
```

Para iniciar con UEFI (OVMF):

```shell
$ make run-uefi
```

Puedes indicar otra ruta de firmware con `OVMF_CODE=/ruta/a/OVMF_CODE.fd make run-uefi` o ajustar la memoria con `QEMU_UEFI_MEMORY=128M`.

Para iniciar QEMU detenido y escuchar conexiones de GDB:

```shell
$ make debug
$ make debug-uefi
```

---

# Compilar (manualmente)
 1) Clonar el repositorio:
```shell
$ git clone https://github.com/andreszss/1024OS.git
$ cd 1024OS
```
 2) Compilar el boot.asm:
```shell
$ nasm -f elf32 src/boot.asm -o src/boot.o
```
 3) Compilar el binario:
```shell
$ gcc -m32 -ffreestanding -fno-pic -fno-stack-protector -Isrc -c src/kernel.c -o src/kernel.o
```
 4) Enlazar el kernel:
```shell
$ ld -m elf_i386 -T src/linker.ld src/boot.o src/kernel.o -o 1024
```
 5) Mover el kernel compilado a la carpeta iso:
```shell
$ mv 1024 iso
```
 6) Generar la ISO:
```shell
$ xorriso -as mkisofs -o 1024OS.iso -b isolinux.bin -c boot.cat -no-emul-boot -boot-load-size 4 -boot-info-table iso
```
 7) Limpiar archivos temporales:
```shell
$ rm src/*.o
```

---

