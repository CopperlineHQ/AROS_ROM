# Copyright (C) 2026, The AROS Development Team. All rights reserved.

"""Exercise the checked-in configure script from fresh build directories."""

from pathlib import Path
import subprocess
import tempfile
import unittest


CONFIGURE = Path(__file__).resolve().parents[4] / "configure"


class TargetTests(unittest.TestCase):
    def configure(self, *args):
        build = tempfile.TemporaryDirectory()
        self.addCleanup(build.cleanup)
        result = subprocess.run(
            [str(CONFIGURE), *args], cwd=build.name, stdout=subprocess.PIPE,
            stderr=subprocess.STDOUT, universal_newlines=True,
        )
        return Path(build.name), result

    def test_default_target(self):
        build, result = self.configure()
        self.assertEqual(result.returncode, 0, result.stdout)
        config = (build / "bin/amiga-m68k/gen/config/target.cfg").read_text(encoding="latin-1")
        self.assertRegex(config, r"(?m)^AROS_TARGET_PLATFORM\s*:=\s*amiga-m68k$")
        self.assertRegex(config, r"(?m)^GCC_DEFAULT_CPU\s*:=\s*68000$")

    def test_classic_68020(self):
        build, result = self.configure(
            "--target=amiga-m68k", "--enable-target-variant=classic", "--with-cpu=68020"
        )
        self.assertEqual(result.returncode, 0, result.stdout)
        target = build / "bin/amiga-m68k-classic"
        config = (target / "gen/config/target.cfg").read_text(encoding="latin-1")
        self.assertRegex(config, r"(?m)^GCC_CONFIG_CPU\s*=\s*68020$")
        header = target / "AROS/Developer/include/aros/config.h"
        self.assertIn("#define AROS_VARIANT_CLASSIC", header.read_text())

    def test_unsupported_options(self):
        for option, message in (
            ("--enable-target-variant=android", "Unsupported target variant android"),
            ("--with-cpu=x86_64", "Unsupported CPU x86_64"),
        ):
            with self.subTest(option=option):
                build, result = self.configure(option)
                self.assertNotEqual(result.returncode, 0, result.stdout)
                self.assertIn(message, result.stdout)
                self.assertFalse((build / "Makefile").exists())

    def test_unsupported_targets(self):
        for target in ("pc-i386", "linux-x86_64", "amiga-ppc", "pc-m68k"):
            with self.subTest(target=target):
                build, result = self.configure("--target=" + target)
                self.assertNotEqual(result.returncode, 0, result.stdout)
                self.assertIn("Unsupported target " + target, result.stdout)
                self.assertFalse((build / "Makefile").exists())


if __name__ == "__main__":
    unittest.main()
