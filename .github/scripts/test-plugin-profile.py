#!/usr/bin/env python3
"""Exercise shared arguments and lock parsing without a platform SDK."""
import json
from pathlib import Path
import subprocess
import sys
import tempfile
import unittest

SCRIPTS = Path(__file__).resolve().parent
ROOT = SCRIPTS.parents[1]


class PluginProfileTest(unittest.TestCase):
    def test_profile(self):
        for qt, dev in (("5", "ON"), ("6", "ON"), ("6", "OFF")):
            with self.subTest(qt=qt, dev=dev):
                api = "/tmp/locked api/plugins"
                result = subprocess.check_output(
                    ["bash", "-ec", 'source "$1"; plugin_profile "$2" "$3" "$4"; '
                     'printf "%s\\n" "${PLUGIN_PROFILE_ARGS[@]}"',
                     "_", str(SCRIPTS / "plugin-profile.sh"), qt, dev, api], text=True)
                self.assertEqual(set(result.splitlines()), {
                    "-DBUILD_PLUGINS=ALL", f"-DBUILD_DEV_PLUGINS={dev}",
                    f"-DQT_DEFAULT_MAJOR_VERSION={qt}", f"-DPLUGINS_ROOT_DIR={api}",
                    "-DUSE_QT6=" + ("ON" if qt == "6" else "OFF"),
                })

    def test_lock(self):
        lock = json.loads((ROOT / "dependencies.lock.json").read_text())
        command = [sys.executable, str(SCRIPTS / "resolve-plugin-dependencies.py")]
        result = subprocess.check_output(command, cwd=ROOT, text=True)
        self.assertEqual(dict(line.split("=", 1) for line in result.splitlines()),
                         {"QT_VERSION": lock["qt"]["modern"],
                          "PSI_API_PIN": lock["psi"]["commit"],
                          "QCA_TAG": lock["qca"]["tag"],
                          "QCA_COMMIT": lock["qca"]["commit"]})
        with tempfile.TemporaryDirectory() as directory:
            lock["qca"]["commit"] = "not-a-sha"
            (Path(directory) / "dependencies.lock.json").write_text(json.dumps(lock))
            result = subprocess.run(command, cwd=directory, capture_output=True)
            self.assertNotEqual(result.returncode, 0)
            self.assertEqual(result.stdout, b"")


if __name__ == "__main__":
    unittest.main()
