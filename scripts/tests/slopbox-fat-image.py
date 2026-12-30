#!/usr/bin/env python3
"""Write an empty FAT16 filesystem of 4 MiB, with sectors and clusters of 512 bytes.

Usage: slopbox-fat-image.py FILE

The layout is that of Microsoft's "FAT: General Overview of On-Disk Format": the boot sector,
two copies of the table, the root directory and the clusters.
"""
import struct
import sys

SECTORS, TABLE, ROOT_ENTRIES = 8192, 32, 512  # TABLE: sectors of one copy, for 8192 clusters


def main():
    boot = struct.pack("<3s8sHBHBHHBHHHII", b"\xeb\x3c\x90", b"SLOPINUX", 512, 1, 1, 2, ROOT_ENTRIES,
                       SECTORS, 0xf8, TABLE, 32, 64, 0, 0)
    boot += struct.pack("<BBBI11s8s", 0x80, 0, 0x29, 1, b"SLOPBOX    ", b"FAT16   ")
    boot = boot.ljust(510, b"\0") + b"\x55\xaa"
    table = b"\xf8\xff\xff\xff".ljust(TABLE * 512, b"\0")
    with open(sys.argv[1], "wb") as image:
        image.write((boot + 2 * table).ljust(SECTORS * 512, b"\0"))


main()
