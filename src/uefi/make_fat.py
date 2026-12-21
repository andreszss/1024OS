#!/usr/bin/env python3
"""Create a minimal FAT16 EFI System Partition image containing BOOTX64.EFI and 1024."""

import struct
import sys

SECTOR_SIZE = 512
TOTAL_SECTORS = 8192      # 4 MiB image (unambiguously FAT16)
SECTORS_PER_CLUSTER = 1
RESERVED_SECTORS = 1
NUM_FATS = 2
ROOT_ENTRY_COUNT = 512
ROOT_DIR_SECTORS = (ROOT_ENTRY_COUNT * 32) // SECTOR_SIZE  # 32
FAT_SIZE_SECTORS = 32     # Covers 16384 entries > 8192 clusters
DATA_START_SECTOR = RESERVED_SECTORS + NUM_FATS * FAT_SIZE_SECTORS + ROOT_DIR_SECTORS  # 97

ATTR_DIRECTORY = 0x10
ATTR_ARCHIVE = 0x20


def format_83(name):
    if "." in name:
        base, ext = name.rsplit(".", 1)
    else:
        base, ext = name, ""
    return base.upper().ljust(8)[:8].encode("ascii") + ext.upper().ljust(3)[:3].encode("ascii")


def dir_entry(name, attr, cluster, size):
    if name in (".", ".."):
        name83 = name.ljust(11).encode("ascii")
    else:
        name83 = format_83(name)
    return struct.pack(
        "<11sBBBHHHHHHHI",
        name83,
        attr,
        0,       # NTRes
        0,       # CrtTimeTenth
        0, 0,    # CrtTime, CrtDate
        0,       # LstAccDate
        0,       # FstClusHI (0 for FAT16)
        0, 0,    # WrtTime, WrtDate
        cluster, # FstClusLO
        size,
    )


def build_fat_image(bootx64_path, kernel_path, out_path):
    with open(bootx64_path, "rb") as f:
        bootx64_data = f.read()
    with open(kernel_path, "rb") as f:
        kernel_data = f.read()

    img = bytearray(TOTAL_SECTORS * SECTOR_SIZE)

    # Boot sector (BPB for FAT16)
    struct.pack_into(
        "<3s8sHBHBHHBHHHIIBBBI11s8s",
        img,
        0,
        b"\xEB\x3C\x90",
        b"1024OS  ",
        SECTOR_SIZE,
        SECTORS_PER_CLUSTER,
        RESERVED_SECTORS,
        NUM_FATS,
        ROOT_ENTRY_COUNT,
        TOTAL_SECTORS,
        0xF8,                  # Media descriptor (fixed disk)
        FAT_SIZE_SECTORS,
        63,                    # Sectors per track
        255,                   # Heads
        0,                     # Hidden sectors
        0,                     # Total sectors 32
        0x80,                  # Drive number
        0,                     # Reserved1
        0x29,                  # Boot signature
        0x10240E01,            # Volume ID
        b"1024OS EFI ",        # Volume label
        b"FAT16   ",           # FS type
    )
    img[510] = 0x55
    img[511] = 0xAA

    fat = [0] * (FAT_SIZE_SECTORS * SECTOR_SIZE // 2)
    fat[0] = 0xFFF8
    fat[1] = 0xFFFF
    next_cluster = 2

    def alloc_chain(data):
        nonlocal next_cluster
        if len(data) == 0:
            return 0
        nclusters = (len(data) + SECTOR_SIZE - 1) // SECTOR_SIZE
        first = next_cluster
        for i in range(nclusters):
            c = next_cluster
            next_cluster += 1
            fat[c] = 0xFFFF if i == nclusters - 1 else c + 1
            sec = DATA_START_SECTOR + (c - 2) * SECTORS_PER_CLUSTER
            chunk = data[i * SECTOR_SIZE : (i + 1) * SECTOR_SIZE]
            img[sec * SECTOR_SIZE : sec * SECTOR_SIZE + len(chunk)] = chunk
        return first

    def write_cluster_raw(cluster, data):
        sec = DATA_START_SECTOR + (cluster - 2) * SECTORS_PER_CLUSTER
        img[sec * SECTOR_SIZE : sec * SECTOR_SIZE + len(data)] = data

    # Allocate directories: /EFI (cluster 2), /EFI/BOOT (cluster 3)
    efi_clus = alloc_chain(b"\x00" * SECTOR_SIZE)
    boot_clus = alloc_chain(b"\x00" * SECTOR_SIZE)

    # Allocate files
    bootx64_clus = alloc_chain(bootx64_data)
    kernel_clus = alloc_chain(kernel_data)

    # Root directory: EFI/, 1024
    root_off = (RESERVED_SECTORS + NUM_FATS * FAT_SIZE_SECTORS) * SECTOR_SIZE
    root_entries = dir_entry("EFI", ATTR_DIRECTORY, efi_clus, 0) + dir_entry(
        "1024", ATTR_ARCHIVE, kernel_clus, len(kernel_data)
    )
    img[root_off : root_off + len(root_entries)] = root_entries

    # /EFI: ., .., BOOT/
    efi_entries = (
        dir_entry(".", ATTR_DIRECTORY, efi_clus, 0)
        + dir_entry("..", ATTR_DIRECTORY, 0, 0)
        + dir_entry("BOOT", ATTR_DIRECTORY, boot_clus, 0)
    )
    write_cluster_raw(efi_clus, efi_entries)

    # /EFI/BOOT: ., .., BOOTX64.EFI
    boot_entries = (
        dir_entry(".", ATTR_DIRECTORY, boot_clus, 0)
        + dir_entry("..", ATTR_DIRECTORY, efi_clus, 0)
        + dir_entry("BOOTX64.EFI", ATTR_ARCHIVE, bootx64_clus, len(bootx64_data))
    )
    write_cluster_raw(boot_clus, boot_entries)

    # Write both FAT copies
    fat_bytes = struct.pack(f"<{len(fat)}H", *fat)
    for fi in range(NUM_FATS):
        off = (RESERVED_SECTORS + fi * FAT_SIZE_SECTORS) * SECTOR_SIZE
        img[off : off + len(fat_bytes)] = fat_bytes

    with open(out_path, "wb") as f:
        f.write(img)


if __name__ == "__main__":
    if len(sys.argv) != 4:
        print(f"Usage: {sys.argv[0]} <BOOTX64.EFI> <1024> <efi.img>", file=sys.stderr)
        sys.exit(1)
    build_fat_image(sys.argv[1], sys.argv[2], sys.argv[3])
