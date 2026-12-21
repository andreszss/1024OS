#!/usr/bin/env python3
"""Convert a minimal ELF64 shared object into a PE32+ EFI Application (BOOTX64.EFI)."""

import struct
import sys

PAGE_ALIGN = 0x1000
FILE_ALIGN = 0x200
HEADERS_SIZE = 0x400

R_X86_64_NONE = 0
R_X86_64_RELATIVE = 8
IMAGE_REL_BASED_DIR64 = 10


def align_up(value, align):
    return (value + align - 1) & ~(align - 1)


def parse_elf64(data):
    if data[:4] != b"\x7fELF" or data[4] != 2 or data[5] != 1:
        raise ValueError("Input must be 64-bit little-endian ELF")
    e_entry, e_phoff, e_shoff = struct.unpack_from("<QQQ", data, 24)
    e_shentsize, e_shnum, e_shstrndx = struct.unpack_from("<HHH", data, 58)

    sh_off = e_shoff + e_shstrndx * e_shentsize
    shstr_offset = struct.unpack_from("<Q", data, sh_off + 24)[0]

    sections = {}
    for i in range(e_shnum):
        off = e_shoff + i * e_shentsize
        sh_name, sh_type, sh_flags, sh_addr, sh_offset, sh_size = struct.unpack_from(
            "<IIQQQQ", data, off
        )
        end = data.index(b"\x00", shstr_offset + sh_name)
        name = data[shstr_offset + sh_name : end].decode("ascii")
        sections[name] = {
            "type": sh_type,
            "flags": sh_flags,
            "addr": sh_addr,
            "offset": sh_offset,
            "size": sh_size,
            "data": data[sh_offset : sh_offset + sh_size] if sh_type != 8 else b"",
        }
    return e_entry, sections


def build_reloc_section(reloc_offsets):
    if not reloc_offsets:
        # Empty valid block so firmware sees a present .reloc section
        return struct.pack("<II", 0, 8)

    pages = {}
    for rva in sorted(set(reloc_offsets)):
        page = rva & ~0xFFF
        pages.setdefault(page, []).append(rva & 0xFFF)

    out = bytearray()
    for page in sorted(pages):
        entries = [(IMAGE_REL_BASED_DIR64 << 12) | off for off in pages[page]]
        if len(entries) % 2 == 1:
            entries.append(0)  # IMAGE_REL_BASED_ABSOLUTE padding
        block_size = 8 + len(entries) * 2
        out += struct.pack("<II", page, block_size)
        for e in entries:
            out += struct.pack("<H", e)
    return bytes(out)


def make_section_header(name, vsize, vaddr, rsize, roff, chars):
    return struct.pack(
        "<8sIIIIIIHHI",
        name.encode("ascii").ljust(8, b"\x00"),
        vsize,
        vaddr,
        rsize,
        roff,
        0,
        0,
        0,
        0,
        chars,
    )


def convert(elf_path, efi_path):
    with open(elf_path, "rb") as f:
        elf_data = f.read()

    entry_rva, sections = parse_elf64(elf_data)
    text_sec = sections[".text"]
    text_rva = text_sec["addr"]
    text_bytes = text_sec["data"]
    text_vsize = len(text_bytes)
    text_rsize = align_up(text_vsize, FILE_ALIGN)

    data_sec = sections.get(".data")
    got_sec = sections.get(".got")
    bss_sec = sections.get(".bss")

    data_rva = data_sec["addr"] if data_sec else align_up(text_rva + text_vsize, PAGE_ALIGN)
    data_buf = bytearray()
    if data_sec:
        data_buf += data_sec["data"]
    if got_sec and got_sec["size"] > 0:
        pad = got_sec["addr"] - (data_rva + len(data_buf))
        if pad > 0:
            data_buf += b"\x00" * pad
        data_buf += got_sec["data"]
    data_rsize = align_up(len(data_buf), FILE_ALIGN)
    data_end = data_rva + len(data_buf)
    if bss_sec and bss_sec["size"] > 0:
        bss_end = bss_sec["addr"] + bss_sec["size"]
        if bss_end > data_end:
            data_end = bss_end
    data_vsize = data_end - data_rva
    if data_vsize == 0:
        data_vsize = FILE_ALIGN

    reloc_offsets = []
    rela_sec = sections.get(".rela.dyn")
    if rela_sec and rela_sec["size"] > 0:
        rela_data = rela_sec["data"]
        for off in range(0, len(rela_data), 24):
            r_offset, r_info, _r_addend = struct.unpack_from("<QQq", rela_data, off)
            r_type = r_info & 0xFFFFFFFF
            if r_type == R_X86_64_NONE:
                continue
            if r_type != R_X86_64_RELATIVE:
                raise ValueError(f"Unsupported ELF relocation type {r_type} at {hex(r_offset)}")
            reloc_offsets.append(r_offset)

    reloc_bytes = build_reloc_section(reloc_offsets)
    reloc_rva = align_up(data_rva + data_vsize, PAGE_ALIGN)
    reloc_vsize = len(reloc_bytes)
    reloc_rsize = align_up(reloc_vsize, FILE_ALIGN)

    size_of_image = align_up(reloc_rva + reloc_vsize, PAGE_ALIGN)

    text_file_off = HEADERS_SIZE
    data_file_off = text_file_off + text_rsize
    reloc_file_off = data_file_off + data_rsize

    # DOS header (64 bytes, e_lfanew = 0x40)
    dos = bytearray(0x40)
    dos[0:2] = b"MZ"
    struct.pack_into("<I", dos, 0x3C, 0x40)

    # PE signature + COFF header (4 + 20 = 24 bytes)
    pe_sig = b"PE\x00\x00"
    num_sections = 3
    opt_hdr_size = 240  # PE32+ with 16 data directories
    coff = struct.pack(
        "<HHIIIHH",
        0x8664,          # Machine = AMD64
        num_sections,
        0,               # TimeDateStamp
        0,               # PointerToSymbolTable
        0,               # NumberOfSymbols
        opt_hdr_size,
        0x0022,          # EXECUTABLE_IMAGE | LARGE_ADDRESS_AWARE
    )

    # PE32+ Optional Header
    opt = bytearray(opt_hdr_size)
    struct.pack_into(
        "<HBBIIIIIQIIHHHHHHIIIIHHQQQQII",
        opt,
        0,
        0x020B,          # Magic = PE32+
        1, 0,            # Linker version
        text_rsize,      # SizeOfCode
        data_rsize + reloc_rsize,  # SizeOfInitializedData
        0,               # SizeOfUninitializedData
        entry_rva,       # AddressOfEntryPoint
        text_rva,        # BaseOfCode
        0,               # ImageBase
        PAGE_ALIGN,      # SectionAlignment
        FILE_ALIGN,      # FileAlignment
        0, 0,            # OS version
        0, 0,            # Image version
        0, 0,            # Subsystem version
        0,               # Win32VersionValue
        size_of_image,   # SizeOfImage
        HEADERS_SIZE,    # SizeOfHeaders
        0,               # CheckSum
        10,              # Subsystem = EFI_APPLICATION
        0,               # DllCharacteristics
        0, 0,            # Stack reserve/commit
        0, 0,            # Heap reserve/commit
        0,               # LoaderFlags
        16,              # NumberOfRvaAndSizes
    )
    # Data Directory[5] = Base Relocation Table
    struct.pack_into("<II", opt, 112 + 5 * 8, reloc_rva, reloc_vsize)

    sh_text = make_section_header(
        ".text", text_vsize, text_rva, text_rsize, text_file_off, 0x60000020
    )
    sh_data = make_section_header(
        ".data", data_vsize, data_rva, data_rsize, data_file_off, 0xC0000040
    )
    sh_reloc = make_section_header(
        ".reloc", reloc_vsize, reloc_rva, reloc_rsize, reloc_file_off, 0x42000040
    )

    headers = bytearray(dos) + pe_sig + coff + opt + sh_text + sh_data + sh_reloc
    if len(headers) > HEADERS_SIZE:
        raise ValueError("PE headers exceed HEADERS_SIZE")
    headers += b"\x00" * (HEADERS_SIZE - len(headers))

    out = bytearray(headers)
    out += text_bytes + b"\x00" * (text_rsize - len(text_bytes))
    out += data_buf + b"\x00" * (data_rsize - len(data_buf))
    out += reloc_bytes + b"\x00" * (reloc_rsize - len(reloc_bytes))

    with open(efi_path, "wb") as f:
        f.write(out)


if __name__ == "__main__":
    if len(sys.argv) != 3:
        print(f"Usage: {sys.argv[0]} <input.elf> <output.efi>", file=sys.stderr)
        sys.exit(1)
    convert(sys.argv[1], sys.argv[2])
