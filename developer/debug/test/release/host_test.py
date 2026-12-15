# Copyright (C) 2026, The AROS Development Team. All rights reserved.

"""Run the release workflow's shell steps against temporary ROM banks."""

import hashlib
import os
from pathlib import Path
import subprocess
import tempfile
import unittest

import yaml


WORKFLOW = Path(__file__).resolve().parents[4] / ".github/workflows/release.yml"


class ReleaseTests(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        # Keep the Actions "on" key as a string.
        cls.workflow = yaml.load(WORKFLOW.read_text(), Loader=yaml.BaseLoader)

    def setUp(self):
        temp = tempfile.TemporaryDirectory()
        self.addCleanup(temp.cleanup)
        self.root = Path(temp.name)
        self.banks = self.root / "build/bin/amiga-m68k/AROS/boot/amiga"
        self.banks.mkdir(parents=True)
        self.assets = self.root / self.action_inputs("build", "upload-artifact")["path"]
        for name, byte in (("aros-rom.bin", b"R"), ("aros-ext.bin", b"E")):
            (self.banks / name).write_bytes(byte * 524288)

    def action_inputs(self, job, action):
        steps = self.workflow["jobs"][job]["steps"]
        return next(s["with"] for s in steps if s.get("uses", "").startswith(f"actions/{action}@"))

    def run_step(self, job, step_id, cwd):
        steps = self.workflow["jobs"][job]["steps"]
        script = next(s["run"] for s in steps if s.get("id") == step_id)
        # Record the CLI arguments without contacting GitHub.
        stub = 'gh() { printf "%s\\n" "$@" > "$RUNNER_TEMP/upload"; }\n'
        return subprocess.run(
            ["bash", "-eo", "pipefail", "-c", stub + script], cwd=cwd,
            env={
                "PATH": os.environ["PATH"],
                "RUNNER_TEMP": str(self.root),
                "GITHUB_REPOSITORY": "owner/repo",
                "GITHUB_REF_NAME": "v1.0-rc.1",
            },
            capture_output=True, text=True,
        )

    def test_published_release(self):
        self.assertEqual(self.workflow["on"]["release"]["types"], ["published"])
        self.assertEqual(self.action_inputs("build", "upload-artifact")["name"],
                         self.action_inputs("publish", "download-artifact")["name"])
        (self.banks / "unrelated.bin").write_bytes(b"extra")
        result = self.run_step("build", "package", self.root)
        self.assertEqual(result.returncode, 0, result.stderr)
        names = ["aros-rom.bin", "aros-ext.bin"]
        self.assertCountEqual([p.name for p in self.assets.iterdir()], names + ["SHA256SUMS"])
        for name in names:
            data = (self.banks / name).read_bytes()
            self.assertEqual((self.assets / name).read_bytes(), data)
            digest = hashlib.sha256(data).hexdigest()
            self.assertIn(f"{digest}  {name}", (self.assets / "SHA256SUMS").read_text())
        result = self.run_step("publish", "upload", self.assets)
        self.assertEqual(result.returncode, 0, result.stderr)
        args = (self.root / "upload").read_text().splitlines()
        self.assertEqual(args[:2], ["release", "upload"])
        self.assertEqual(args[args.index("--repo") + 1], "owner/repo")
        self.assertIn("--clobber", args)
        self.assertEqual(args[-4:], ["v1.0-rc.1", *names, "SHA256SUMS"])

    def test_missing_bank(self):
        (self.banks / "aros-ext.bin").unlink()
        self.assertNotEqual(self.run_step("build", "package", self.root).returncode, 0)

    def test_truncated_bank(self):
        (self.banks / "aros-rom.bin").write_bytes(b"short")
        self.assertNotEqual(self.run_step("build", "package", self.root).returncode, 0)

    def test_damaged_download(self):
        result = self.run_step("build", "package", self.root)
        self.assertEqual(result.returncode, 0, result.stderr)
        (self.assets / "aros-ext.bin").write_bytes(b"X" * 524288)
        self.assertNotEqual(self.run_step("publish", "upload", self.assets).returncode, 0)
        self.assertFalse((self.root / "upload").exists())


if __name__ == "__main__":
    unittest.main()
