# Changelog

## Cambios desde el restore a `07ca3c1`

### Kernel y memoria

- Se añadió lectura del mapa de memoria Multiboot y consulta de RAM utilizable.
- Se implementó un asignador de frames físicos de 4 KiB y el comando `memtest`.
- Se amplió `kmalloc`/`kfree` con bloques pequeños, coalescencia y asignaciones grandes de páginas contiguas.
- Se extendió `heaptest` para verificar bloques multi-página y recuperación de frames.
- `fetch` ahora muestra RAM usada y total.

### Interrupciones y diagnóstico

- Se añadieron IDT, remapeo del PIC, PIT a 100 Hz e interrupciones de teclado con cola.
- La shell espera con `hlt` cuando no hay entrada pendiente; `irqtest` comprueba el temporizador.
- Se incorporaron diagnósticos de excepciones en pantalla y por COM1, además de `faulttest`.

### Shell y comandos

- Se añadió historial de hasta ocho comandos, navegable con las flechas arriba y abajo.
- Se incorporó `calc` para operaciones enteras con suma, resta, multiplicación y división, con validación de división por cero y desbordamiento.
- Se añadieron `date` y `settime HH:MM:SS` para consultar y ajustar la hora del RTC en formato de 24 horas. El uptime se conserva al cambiar la hora.
- Se reorganizó `help` para separar comandos de uso general y de diagnóstico; se habilitaron las teclas necesarias para los nuevos comandos.

### Construcción y versiones

- Se añadieron objetivos `make run` y `make debug` para probar el kernel en QEMU.
- Se agregó un workflow de GitHub Actions para construir la ISO de desarrollo.
- Se ajustó el enlace en Windows para conservar el flujo PE → ELF con `objcopy` y resolver los nombres compartidos entre C y ensamblador.
- Se actualizaron las versiones visibles a 1024OS `0.5-rc1` y kernel `0.3-rc1`.
- Se guardaron capturas de las pruebas de memoria, interrupciones, diagnósticos y comandos bajo `artifacts/`.
