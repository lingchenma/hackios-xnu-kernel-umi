"""Exercise the pre-launch cache migration against temporary macOS directories."""
from pathlib import Path
import subprocess
import tempfile

HERE = Path(__file__).resolve().parent
NAMES = ("SystemDataOnly-com.apple.LaunchServices-4035-v2.csstore",
         "com.apple.LaunchServices-4035-v2.csstore")
BACKUP = ".umi-document-picker-20F66-v1"

with tempfile.TemporaryDirectory() as tmp:
    root = Path(tmp)
    source = root / "main.m"
    source.write_text(r'''
#define main device_main
#include "refresh-document-picker.m"
#undef main
int main(int argc, char **argv) {
    if (argc != 2) return 2;
    int container = openDirectory(AT_FDCWD, argv[1]);
    int caches = openDirectory(container, "Caches");
    if (container < 0 || caches < 0) return 2;
    return refreshCaches(container, caches) == 0 ? 0 : 1;
}
''')
    binary = root / "refresh"
    subprocess.run(["xcrun", "--sdk", "macosx", "clang", "-Wall", "-Wextra", "-Werror", "-fobjc-arc",
                    "-I", str(HERE), str(source), "-framework", "Foundation", "-o", str(binary)], check=True)

    def fixture(name):
        container = root / name
        cache = container / "Caches"
        cache.mkdir(parents=True)
        return container, cache

    def run(container, expected=0):
        rc = subprocess.run([str(binary), str(container)]).returncode
        assert rc == expected, (container, rc)

    container, cache = fixture("ordinary")
    for i, name in enumerate(NAMES):
        (cache / name).write_bytes(bytes([i]))
    other = cache / "unrelated.csstore"
    other.write_bytes(b"leave in place")
    old = [(cache / name).stat().st_ino for name in NAMES]
    run(container)
    for i, name in enumerate(NAMES):
        saved = container / BACKUP / name
        assert saved.read_bytes() == bytes([i]) and saved.stat().st_ino == old[i]
        assert not (cache / name).exists()
        (cache / name).write_bytes(b"rebuilt")
    run(container)
    assert all((cache / name).read_bytes() == b"rebuilt" for name in NAMES)
    assert other.read_bytes() == b"leave in place"

    container, cache = fixture("interrupted")
    backup = container / BACKUP
    backup.mkdir(mode=0o700)
    (backup / NAMES[0]).write_bytes(b"first original")
    (cache / NAMES[0]).write_bytes(b"first replacement")
    (cache / NAMES[1]).write_bytes(b"second original")
    run(container)
    assert (cache / NAMES[0]).read_bytes() == b"first replacement"
    assert (backup / NAMES[0]).read_bytes() == b"first original"
    assert (backup / NAMES[1]).read_bytes() == b"second original"

    container, cache = fixture("fresh")
    run(container)
    assert not (container / BACKUP).exists()

    container, cache = fixture("symlink")
    (cache / NAMES[0]).write_bytes(b"keep")
    outside = root / "outside"
    outside.write_bytes(b"unrelated")
    (cache / NAMES[1]).symlink_to(outside)
    run(container, 1)
    assert outside.read_bytes() == b"unrelated"
    assert (cache / NAMES[0]).is_file() and not (container / BACKUP).exists()
    (cache / NAMES[1]).unlink()
    (cache / NAMES[1]).write_bytes(b"keep")
    (container / BACKUP).symlink_to(root)
    run(container, 1)
    assert all((cache / name).is_file() for name in NAMES)

print("PASS: cache backup, repeat boot, interrupted migration, fresh volume and symlink handling")
