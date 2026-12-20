#!/usr/bin/env python3
# Copyright (C) 2026, The AROS Development Team. All rights reserved.
"""Build the CD32 placement regression disc with a live boot shell."""
import argparse
from pathlib import Path
import shutil
import subprocess
import tempfile


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("cdplacement", type=Path)
    parser.add_argument("output", type=Path)
    args = parser.parse_args()
    with tempfile.TemporaryDirectory() as folder:
        root = Path(folder)
        shutil.copyfile(args.cdplacement, root / "cdplacement")
        (root / "S").mkdir()
        # The preceding command exercises the boot shell's command buffers.
        (root / "S/Startup-Sequence").write_bytes(b"FailAt 21\nCD0:cdplacement\n")
        subprocess.run(["mkisofs", "-quiet", "-R", "-V", "CDTEST",
                        "-o", str(args.output), str(root)], check=True)


if __name__ == "__main__":
    main()
