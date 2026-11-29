"""Regression tests for framework plug-ins in the system image manifest."""
from pathlib import Path
import subprocess
import sys
import tempfile
import unittest


class SystemExtensionManifestTest(unittest.TestCase):
    def test_large_executable_and_bundle_resources(self):
        bundle = "System/Library/PrivateFrameworks/Example.framework/PlugIns/Picker.appex"
        mib = 1 << 20
        entries = [
            ("Picker", "-rwxr-xr-x", 9 * mib, True),
            ("Info.plist", "-rw-r--r--", 1024, True),
            ("InfoPlist.loctable", "-rw-r--r--", 6 * mib, True),
            ("Assets.car", "-rw-r--r--", 2 * mib, True),
            ("icon.png", "-rw-r--r--", 512, True),
            ("LargeResource", "-rw-r--r--", 9 * mib, False),
            ("Assets/OtherExecutable", "-rwxr-xr-x", 9 * mib, False),
        ]
        listing = "".join(
            f"Path = {bundle}/{name}\nMode = {mode}\nSize = {size}\n\n"
            for name, mode, size, _ in entries
        )
        expected = {f"{bundle}/{name}" for name, _, _, keep in entries if keep}
        with tempfile.TemporaryDirectory() as tmp:
            work = Path(tmp)
            (work / "rootfs.slt").write_text(listing)
            subprocess.run(
                [sys.executable, Path(__file__).with_name("select-system.py").resolve(),
                 "rootfs.slt", "system.files", "system.manifest"],
                cwd=work, check=True, capture_output=True,
            )
            self.assertEqual(set((work / "system.files").read_text().splitlines()), expected)
            manifest = {}
            for line in (work / "system.manifest").read_text().splitlines():
                mode, _, _, path, _ = line.split("\t")
                manifest[path] = mode
            self.assertEqual(set(manifest), expected)
            self.assertEqual(manifest[f"{bundle}/Picker"], "100755")


if __name__ == "__main__":
    unittest.main()
