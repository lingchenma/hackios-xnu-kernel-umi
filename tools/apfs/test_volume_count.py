#!/usr/bin/env python3
"""Check that every requested volume fits in the generated APFS container."""
from pathlib import Path
import subprocess
import sys
import tempfile

import apfs


def main():
    builder = Path(__file__).with_name('mkapfs.py')
    with tempfile.TemporaryDirectory() as tmp:
        work = Path(tmp)
        src = work / 'source'
        src.mkdir()
        (src / 'marker').write_bytes(b'volume test\n')
        for count in (1, 2, 3):
            names = [f'Volume{i}' for i in range(count)]
            image = work / f'{count}.apfs'
            subprocess.run([sys.executable, builder, '-o', image,
                            *(f'{name}={src}' for name in names)], check=True, stdout=subprocess.DEVNULL)
            container = apfs.Container(str(image))
            try:
                limit = container.nx['max_file_systems']
                assert limit == (image.stat().st_size + (512 << 20) - 1) // (512 << 20)
                assert count <= limit
                volumes = container.volumes()
                assert [v.volname for v in volumes] == names
                assert all(v.index < limit for v in volumes)
                assert len({container.nx['uuid'], *(v.vol_uuid for v in volumes)}) == count + 1
                for volume in volumes:
                    oid, _ = volume.lookup('/marker')
                    assert volume.inode(oid).contents() == b'volume test\n'
            finally:
                container.close()
        invalid = work / 'invalid.apfs'
        result = subprocess.run([sys.executable, builder, '-o', invalid,
                                 *(f'Volume{i}={src}' for i in range(101))], capture_output=True)
        assert result.returncode and b'at most 100' in result.stderr and not invalid.exists()
    print('APFS volume counts and UUIDs passed')


if __name__ == '__main__':
    main()
