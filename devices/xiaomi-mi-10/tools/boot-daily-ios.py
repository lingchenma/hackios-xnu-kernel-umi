#!/usr/bin/env python3
"""Boot the UFS iOS installation on a USB-connected Mi 10 from macOS."""

import argparse
import hashlib
import json
import os
from pathlib import Path
import plistlib
import subprocess
import sys
import time


def output(*args, timeout=8):
    return subprocess.check_output(args, stderr=subprocess.STDOUT, timeout=timeout)


def fastboot_serial(serial):
    for line in output('fastboot', 'devices').decode().splitlines():
        fields = line.split()
        if len(fields) >= 2 and fields[0].lower() == serial.lower() and fields[1] == 'fastboot':
            return fields[0]
    return None


def usb_devices():
    tree = plistlib.loads(output('/usr/sbin/ioreg', '-a', '-l', '-p', 'IOUSB'))
    pending = tree if isinstance(tree, list) else [tree]
    while pending:
        node = pending.pop()
        if 'idVendor' in node and 'locationID' in node:
            yield node
        pending.extend(node.get('IORegistryEntryChildren', []))


def wait_for(description, check, timeout):
    deadline = time.monotonic() + timeout
    while time.monotonic() < deadline:
        result = check()
        if result:
            return result
        time.sleep(0.5)
    raise SystemExit(f'Timed out waiting for {description}.')


def matching_fastboot(serial, product):
    current = fastboot_serial(serial)
    if current:
        try:
            fields = output('fastboot', '-s', current, 'getvar', 'product', timeout=3).decode().splitlines()
        except (subprocess.CalledProcessError, subprocess.TimeoutExpired):
            return None
        for line in fields:
            if line.startswith('product:') and line.split(':', 1)[1].strip() == product:
                return current
    return None


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('mode', choices=('ios', 'menu'), help='boot iOS directly or choose on the phone')
    args = parser.parse_args()
    serial = os.environ['ANDROID_SERIAL']
    directory = Path(__file__).resolve().parents[3] / 'out/xiaomi-mi-10/hardware-usb/daily'
    image = directory / f'umi-{args.mode}.img'
    manifest = json.loads(image.with_suffix('.json').read_text())
    if (bool(manifest.get('boot_menu')) != (args.mode == 'menu') or
            hashlib.sha256(image.read_bytes()).hexdigest() != manifest['image_sha256']):
        raise SystemExit('Daily boot image differs from its build manifest.')
    ports = [d['locationID'] for d in usb_devices() if
             d.get('USB Serial Number', '').lower() == serial.lower()]
    if len(ports) != 1:
        raise SystemExit('Connect the selected Mi 10 in Android or stock fastboot to start iOS.')
    current = fastboot_serial(serial)
    if not current:
        adb = ['adb', '-s', serial]
        if output(*adb, 'shell', 'getprop', 'ro.product.device').strip() != b'umi':
            raise SystemExit('Selected Android device is not a Mi 10 (umi).')
        output(*adb, 'reboot', 'bootloader')
    elif not matching_fastboot(serial, 'umi'):
        raise SystemExit('This boot needs stock fastboot. A running loader session was left alone.')

    def wait_product(name):
        current = wait_for(name, lambda: matching_fastboot(serial, name), 60)
        return ['fastboot', '-s', current]

    stock = wait_product('umi')
    mode = output(*stock, 'getvar', 'is-userspace').decode().splitlines()
    if 'is-userspace: yes' in mode:
        raise SystemExit('The device is in fastbootd. Start from stock bootloader fastboot.')
    print('Loading the daily boot image into RAM…', flush=True)
    output(*stock, 'boot', str(image), timeout=70)
    if args.mode == 'menu':
        print('Choose on the phone. Volume Up or Down switches systems. Power confirms.')
        return
    loader = wait_product('xnuloader')
    print('Starting iOS from UFS and handing over USB…', flush=True)
    output(*loader, 'oem', 'darwin-usb')

    def native_usb():
        return any(d['locationID'] == ports[0] and (d['idVendor'], d.get('idProduct')) == (0x05ac, 0x12a8)
                   for d in usb_devices()) and not fastboot_serial(serial)

    wait_for('the native iOS USB device on the same Mac port', native_usb, 100)
    print('macOS found the iOS USB interface on the same port. The Mi 10 is absent from fastboot.')


if __name__ == '__main__':
    try:
        main()
    except subprocess.CalledProcessError as error:
        sys.exit(error.output.decode(errors='replace').strip() or str(error))
    except (OSError, subprocess.TimeoutExpired, ValueError, KeyError) as error:
        sys.exit(str(error))
