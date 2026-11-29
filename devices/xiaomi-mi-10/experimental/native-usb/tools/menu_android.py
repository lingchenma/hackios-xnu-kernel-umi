"""Combine the UMI menu and this Mi 10's original Android boot v2 image."""

import hashlib
import struct
import subprocess
from pathlib import Path


# The memory map, initrd placement and raw Linux header were checked on this MIUI build.
STOCK_SHA256 = '350b437e5b51ef2c6742b6dca6144dbeda222fd4be3e1cdc9448c059662540cd'
PAGE = 4096
KERNEL_OFFSET = 2 * 1024**2


def align(size, boundary):
    return (size + boundary - 1) // boundary * boundary


class StockBoot:
    def __init__(self, path):
        boot = path.read_bytes()
        self.capacity = len(boot)
        if hashlib.sha256(boot).hexdigest() != STOCK_SHA256:
            raise ValueError('The single-slot menu needs the verified UMI V14.0.4.0.TJBCNXM boot backup.')
        if boot[:8] != b'ANDROID!' or struct.unpack_from('<II', boot, 36) != (PAGE, 2):
            raise ValueError('Unexpected Android boot header')
        self.header = boot[:PAGE]
        self.sections = []
        offset = PAGE
        for field in (8, 16, 24, 1632, 1648):
            size = struct.unpack_from('<I', boot, field)[0]
            self.sections.append(boot[offset:offset + size])
            offset += align(size, PAGE)
        if (boot[-64:-60] != b'AVBf' or struct.unpack_from('>Q', boot, len(boot) - 52)[0] != offset
                or any(self.sections[2:4]) or self.sections[4][:4] != b'\xd0\x0d\xfe\xed'):
            raise ValueError('Unexpected stock boot sections')
        self.kernel, self.ramdisk = self.sections[:2]
        self.text_offset, self.memory_size, self.flags = struct.unpack_from('<QQQ', self.kernel, 8)
        if self.kernel[56:60] != b'ARMd' or self.text_offset != 0x80000:
            raise ValueError('Unexpected stock Linux Image header')

    def write_loader_header(self, target):
        definitions = [f'#define STOCK_KERNEL_MEMORY {self.memory_size}ULL',
                       f'#define STOCK_KERNEL_BYTES {len(self.kernel)}ULL',
                       '#define STOCK_INITRD_AT 0xafeba000ULL',
                       f'#define STOCK_INITRD_BYTES {len(self.ramdisk)}ULL']
        for name, part in [('kernel', self.kernel), ('initrd', self.ramdisk)]:
            digest = ','.join(str(byte) for byte in hashlib.sha256(part).digest())
            definitions.append(f'static const uint8_t stock_{name}_hash[] = {{{digest}}};')
        target.write_text('\n'.join(definitions) + '\n')

    def pack(self, ios, tmp, zig):
        ios_offset = align(KERNEL_OFFSET + len(self.kernel), 16)
        size = ios_offset + len(ios)
        if size >= 0x8000000 or ios[56:60] != b'ARMd':
            raise ValueError('Combined kernel does not fit the measured UMI boot layout')
        obj, raw = tmp / 'prefix.o', tmp / 'prefix.bin'
        asm = Path(__file__).with_name('menu-prefix.S')
        subprocess.run(['clang', '--target=aarch64-linux-gnu', '-c', asm, '-o', obj,
                        f'-DTEXT_OFFSET={self.text_offset}', f'-DCOMBINED_MEM_SIZE={align(size, PAGE)}',
                        f'-DKERNEL_FLAGS={self.flags}', f'-DIOS_OFFSET={ios_offset}',
                        f'-DCOMBINED_FILE_SIZE={size}'], check=True)
        subprocess.run([zig, 'ld.lld', '--oformat=binary', '-Ttext=0', '-e', '_start', '-o', raw, obj], check=True)
        prefix = raw.read_bytes()
        if len(prefix) > PAGE or prefix[56:60] != b'ARMd':
            raise ValueError('Invalid single-slot entry point')
        kernel = prefix.ljust(KERNEL_OFFSET, b'\0') + self.kernel
        sections = [kernel.ljust(ios_offset, b'\0') + ios, *self.sections[1:]]
        header = bytearray(self.header)
        struct.pack_into('<I', header, 8, size)
        cmdline = header[64:576].split(b'\0', 1)[0] + b' umi_menu_entry=pending'
        if len(cmdline) >= 512 or any(header[608:1632]):
            raise ValueError('No space for the menu handoff marker in the stock command line')
        header[64:576] = cmdline.ljust(512, b'\0')
        digest = hashlib.sha1()
        for part in sections:
            digest.update(part)
            digest.update(struct.pack('<I', len(part)))
        header[576:608] = digest.digest() + bytes(12)
        image = bytes(header) + b''.join(part + bytes(-len(part) % PAGE) for part in sections)
        if (len(image) > self.capacity or len(sections[0]) != size
                or image[PAGE + KERNEL_OFFSET:PAGE + KERNEL_OFFSET + len(self.kernel)] != self.kernel
                or image[PAGE + ios_offset:PAGE + size] != ios):
            raise ValueError('Merged boot image failed readback')
        offset = PAGE + align(size, PAGE)
        for part in self.sections[1:]:
            if image[offset:offset + len(part)] != part:
                raise ValueError('Stock boot section failed readback')
            offset += align(len(part), PAGE)
        return image
