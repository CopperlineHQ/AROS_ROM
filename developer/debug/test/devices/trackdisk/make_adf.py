# Copyright (C) 2026, The AROS Development Team. All rights reserved.

import argparse
from pathlib import Path


def main():
    parser = argparse.ArgumentParser(description="Create the trackcache test disk")
    parser.add_argument("destination", type=Path)
    arguments = parser.parse_args()
    with arguments.destination.open("xb") as disk:
        for sector in range(1760):
            disk.write(bytes(
                (sector * 39 + offset * 17 + (offset >> 3)) & 255
                for offset in range(512)
            ))


if __name__ == "__main__":
    main()
