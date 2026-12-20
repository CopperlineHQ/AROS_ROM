# Copyright (C) 2026, The AROS Development Team. All rights reserved.

"""Create the bootchipfree test disk from the assembled boot block."""

import argparse
import struct
from pathlib import Path

BLOCK_SIZE = 512
BLOCKS = 1760
BOOT_SIZE = 2 * BLOCK_SIZE
# The span the boot block checks: a start and an end, after the bra.s at
# the entry point. An end of 0 stands for 64 KiB below the top of Chip RAM.
SPAN_OFFSET = 14
# Kickstart 3.1 after a disk is inserted late: 0x121C0 to 0x36D28 is free.
LATE_SPAN = (0x12200, 0x36000)
# A zero start selects an AllocMem request instead of a fixed address.
ALLOC_REQUEST = (0, 928 * 1024)


def checksum(boot):
    total = 0
    for offset in range(0, BOOT_SIZE, 4):
        total += struct.unpack_from(">I", boot, offset)[0]
        if total > 0xFFFFFFFF:
            total = (total & 0xFFFFFFFF) + 1
    return ~total & 0xFFFFFFFF


def pattern(block):
    return bytes((block * 39 + offset * 17 + (offset >> 3)) & 255
                 for offset in range(BLOCK_SIZE))


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("bootblock", type=Path)
    parser.add_argument("destination", type=Path)
    mode = parser.add_mutually_exclusive_group()
    mode.add_argument("--late", action="store_true",
                      help="check what Kickstart leaves after a late insert")
    mode.add_argument("--alloc", action="store_true",
                      help="allocate 928 KiB on a 1 MiB Chip-only machine")
    arguments = parser.parse_args()

    code = arguments.bootblock.read_bytes()
    if len(code) > BOOT_SIZE or code[:3] != b"DOS":
        parser.error(f"{arguments.bootblock} is not a boot block")
    if code[12:14] != b"\x60\x08":
        parser.error(f"{arguments.bootblock} has no span at offset {SPAN_OFFSET}")
    boot = bytearray(code.ljust(BOOT_SIZE, b"\0"))
    if arguments.late:
        struct.pack_into(">II", boot, SPAN_OFFSET, *LATE_SPAN)
    elif arguments.alloc:
        struct.pack_into(">II", boot, SPAN_OFFSET, *ALLOC_REQUEST)
    struct.pack_into(">I", boot, 4, 0)
    struct.pack_into(">I", boot, 4, checksum(boot))

    disk = bytearray(boot)
    for block in range(2, BLOCKS):
        disk += pattern(block)
    arguments.destination.write_bytes(disk)


if __name__ == "__main__":
    main()
