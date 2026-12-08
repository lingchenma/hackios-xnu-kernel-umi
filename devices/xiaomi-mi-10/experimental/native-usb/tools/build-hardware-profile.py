#!/usr/bin/env python3
"""Build a temporary full-hardware image from the archived UMI hardware and paired builds."""
import argparse
import gzip
import hashlib
import json
import os
import plistlib
from pathlib import Path
import runpy
import shutil
import stat
import struct
import subprocess
import sys
import tempfile
import time
import zlib

HERE = Path(__file__).resolve().parent
DEVICE = HERE.parents[2]
REPO = DEVICE.parents[1]
APFS = REPO / 'tools/apfs'
# Preserve the paired image's activation configuration. The two laboratory
# observers hold the display awake and periodically launch a storage probe.
OMIT = {'LaunchDaemons/com.apple.mobileactivationd.plist',
        'LaunchDaemons/com.hakios.umi-pair-screen-test.plist',
        'LaunchDaemons/org.hakios.umi.storagetest.plist'}


def require(ok, message):
    if not ok:
        raise ValueError(message)


def sha(data):
    return hashlib.sha256(data).hexdigest()


def entries(blob):
    require(blob[:4] == b'XNUP' and len(blob) == 8 + struct.unpack_from('<I', blob, 4)[0],
            'invalid XNUP size')
    fields = {}
    pos = 8
    while pos + 24 <= len(blob):
        name, size, flags = struct.unpack_from('<16sII', blob, pos)
        name = name.rstrip(b'\0')
        if not name:
            break
        end = pos + 24 + size
        require(not flags and end <= len(blob) and name not in fields, 'invalid XNUP entry')
        fields[name] = blob[pos + 24:end]
        pos += 24 + (size + 15) // 16 * 16
    require(pos < len(blob) and not any(blob[pos:]), 'invalid XNUP terminator')
    return fields


def payload(fields):
    body = bytearray()
    for name, data in fields.items():
        body += struct.pack('<16sII', name, len(data), 0) + data + bytes(-len(data) % 16)
    body += bytes(24)
    return b'XNUP' + struct.pack('<I', len(body)) + body


def boot_sections(boot):
    size, _, rd_size, _, second, _, _, page, version, _ = struct.unpack_from('<10I', boot, 8)
    require(boot[:8] == b'ANDROID!' and version == 1 and page == 2048 and not second, 'unknown boot image')
    decoder = zlib.decompressobj(31)
    body = decoder.decompress(boot[page:page + size])
    require(decoder.eof and decoder.unused_data[:4] == b'\xd0\x0d\xfe\xed', 'missing device tree')
    start = (page + size + page - 1) // page * page
    rd = boot[start:start + rd_size]
    require(not any(boot[start + rd_size:]), 'unexpected data after boot ramdisk')
    off = body.find(b'XNUP')
    while off >= 0:
        if off + 8 + struct.unpack_from('<I', body, off + 4)[0] == len(body):
            outer = entries(body[off:])
            if b'umi-data-kernel' in outer:
                return boot[:page], body[:off], outer, decoder.unused_data, rd
        off = body.find(b'XNUP', off + 4)
    raise ValueError('no embedded UMI data image')


def disk_records(image, dst):
    # Read the actual packed bytes. Some archival staging trees were reused
    # for later builds even though the original APFS images remained intact.
    import apfs
    disk = apfs.Container(str(image))
    records = {}
    try:
        volume = apfs.pick_volume(disk, None)
        root = volume.inode(apfs.ROOT_DIR_INO_NUM)
        require((root.owner, root.group) == (0, 0), 'unexpected helper root owner')
        dst.mkdir()
        dst.chmod(stat.S_IMODE(root.mode))
        def walk(directory, parent):
            for name, oid, _ in volume.dir_entries(directory):
                require(name not in ('.', '..') and '/' not in name, 'invalid APFS path')
                path = parent / name
                inode = volume.inode(oid)
                item = dst / path
                target = []
                if inode.is_dir:
                    item.mkdir()
                    walk(oid, path)
                elif inode.is_link:
                    target = [os.fsdecode(inode.symlink_target_bytes())]
                    item.symlink_to(target[0])
                else:
                    require(inode.is_reg, 'unexpected helper inode')
                    item.write_bytes(inode.contents())
                line = '\t'.join([format(inode.mode, 'o'), str(inode.owner), str(inode.group), str(path)] + target)
                records[str(path)] = (line, dst, inode.mode, target)
        walk(apfs.ROOT_DIR_INO_NUM, Path())
    finally:
        disk.close()
    return records


def check_apfs(image, tree, check_tools):
    check = runpy.run_path(str(APFS / 'check-image.py'))
    main = check['main']
    main.__globals__.update(APFSCK=str(check_tools / 'apfsprogs/apfsck/apfsck'),
                            TOOL=str(check_tools / 'apfs-tool'), FNVSUM=str(check_tools / 'fnvsum'))
    args = sys.argv
    try:
        sys.argv = ['check-image.py', str(image), f'redwood={tree},manifest={tree}.manifest']
        try:
            main()
        except SystemExit as exc:
            if exc.code:
                raise ValueError("APFS readback failed") from exc
    finally:
        sys.argv = args


def make_helper(full, paired, tmp, check_tools, sdk, crash_reports=False, inspect_screen_time=False, refresh_document_picker=False):
    sys.path.insert(0, str(APFS))
    records = disk_records(full, tmp / "hardware-input")
    current = disk_records(paired, tmp / "usb-input")
    missing = sorted(records.keys() - current.keys())
    records.update(current)
    for path in OMIT:
        records.pop(path)
    dest = tmp / 'helper'
    dest.mkdir()
    full_mode = stat.S_IMODE((tmp / "hardware-input").stat().st_mode)
    paired_mode = stat.S_IMODE((tmp / "usb-input").stat().st_mode)
    require(full_mode == paired_mode == 0o755, 'helper root must be traversable by iOS services')
    dest.chmod(full_mode)
    for path, (_, tree, mode, target) in sorted(records.items()):
        item = dest / path
        if stat.S_ISDIR(mode):
            item.mkdir()
        elif stat.S_ISLNK(mode):
            item.symlink_to(target[0])
        else:
            shutil.copyfile(tree / path, item)
    # Keep the diagnostic executable available, but do not make the real
    # telephony service wait for the diagnostic's successful data call.
    plist = dest / 'LaunchDaemons/com.apple.CommCenter-noncellular.plist'
    job = plistlib.loads(plist.read_bytes())
    require(job.get('ProgramArguments') == ['/redwood/bin/cc-check'], 'unexpected CommCenter launcher')
    job['ProgramArguments'] = ['/System/Library/Frameworks/CoreTelephony.framework/Support/CommCenter']
    plist.write_bytes(plistlib.dumps(job))
    # ScreenTimeAgent waits on LaunchEvents notifyd matching for first_unlock when woken before unlock.
    st_path = 'LaunchDaemons/com.apple.ScreenTimeAgent.plist'
    require(st_path in records, 'missing ScreenTimeAgent launchd job')
    stock_st = plistlib.loads((REPO / 'sysimage/rootfs/System/Library' / st_path).read_bytes())
    notifyd_events = stock_st.get('LaunchEvents', {}).get('com.apple.notifyd.matching', {})
    require('com.apple.mobile.keybagd.first_unlock' in notifyd_events, 'missing ScreenTimeAgent first_unlock LaunchEvent')
    st_job = plistlib.loads((dest / st_path).read_bytes())
    st_job['LaunchEvents'] = {'com.apple.notifyd.matching': notifyd_events}
    (dest / st_path).write_bytes(plistlib.dumps(st_job, fmt=plistlib.FMT_BINARY))
    # An initialized UFS volume returns from mount_writable() before applying
    # var.skel. Reconcile the Screen Time store before any service opens it.
    program = 'bin/screentime-store'
    subprocess.run(['xcrun', '--sdk', 'iphoneos', 'clang', '-arch', 'arm64',
                    '-miphoneos-version-min=16.5', '-isysroot', sdk, '-Wall', '-Wextra', '-Werror',
                    HERE / 'screentime-store.c', '-o', dest / program], check=True)
    records[program] = (f'100755\t0\t0\t{program}', dest, stat.S_IFREG | 0o755, [])
    sg_program = 'bin/systemgroup-repair'
    subprocess.run(['xcrun', '--sdk', 'iphoneos', 'clang', '-arch', 'arm64',
                    '-miphoneos-version-min=16.5', '-isysroot', sdk, '-Wall', '-Wextra', '-Werror',
                    HERE / 'systemgroup-repair.c', '-o', dest / sg_program], check=True)
    records[sg_program] = (f'100755\t0\t0\t{sg_program}', dest, stat.S_IFREG | 0o755, [])
    rc = dest / 'etc/rc'
    commands = rc.read_text()
    launch = 'exec /sbin/launchd.ios\n'
    require(commands.count(launch) == 1, 'unexpected init startup commands')
    option = ' --inspect-database' if inspect_screen_time else ''
    before_launch = f'/redwood/{program}{option}\n/redwood/{sg_program}\n'
    if refresh_document_picker:
        picker = 'bin/refresh-document-picker'
        subprocess.run(['xcrun', '--sdk', 'iphoneos', 'clang', '-target', 'arm64-apple-ios16.5',
                        '-isysroot', sdk, '-Wall', '-Wextra', '-Werror', '-fobjc-arc', '-framework', 'Foundation',
                        HERE / 'refresh-document-picker.m', '-o', dest / picker], check=True)
        records[picker] = (f'100755\t0\t0\t{picker}', dest, stat.S_IFREG | 0o755, [])
        before_launch += f'/redwood/{picker}\n'
    rc.write_text(commands.replace(launch, before_launch + launch))
    if crash_reports:
        job_path = 'LaunchDaemons/com.apple.ReportCrash.plist'
        system = REPO / 'sysimage/rootfs'
        stock = (system / 'System/Library' / job_path).read_bytes()
        job = plistlib.loads(stock)
        require(job_path not in records and job['Label'] == 'com.apple.ReportCrash' and
                job['MachServices'].get('com.apple.ReportCrash') == {'ExceptionServer': {}} and
                job['ProgramArguments'] == ['/System/Library/CoreServices/ReportCrash', 'agent'] and
                (system / job['ProgramArguments'][0].lstrip('/')).is_file(),
                'unexpected stock crash reporter')
        (dest / job_path).write_bytes(stock)
        records[job_path] = (f'100644\t0\t0\t{job_path}', dest, stat.S_IFREG | 0o644, [])
    bluetooth = 'lib/libhakios.bluetooth.dylib'
    sources = DEVICE / 'overlays/userland/src'
    require(bluetooth in records and sha((dest / bluetooth).read_bytes()) ==
            sha((tmp / 'hardware-input' / bluetooth).read_bytes()), 'unexpected archived Bluetooth port')
    subprocess.run(['xcrun', '--sdk', 'iphoneos', 'clang', '-target', 'arm64-apple-ios16.5',
                    '-isysroot', sdk, '-O1', '-dynamiclib', '-fobjc-arc', '-install_name', '/redwood/' + bluetooth,
                    '-F', sdk / 'System/Library/PrivateFrameworks', '-framework', 'Foundation',
                    '-framework', 'CoreFoundation', '-framework', 'IOKit', '-weak_framework', 'MobileContainerManager',
                    '-weak_framework', 'MobileKeyBag', sources / 'inject_bluetooth.c', sources / 'umi_bluetooth_cache.m',
                    '-o', dest / bluetooth], check=True)
    # backboardd's hooks (display state for standby, brightness, touch) from the current overlay, as
    # userland/build.sh builds them: the archived library predates kern.hakios.display_on.
    libhakios = 'lib/libhakios.dylib'
    require(libhakios in records, 'missing archived libhakios')
    subprocess.run([REPO / 'xnu-deps/host/bin/xnu-clang', '-arch', 'arm64',
                    '-isysroot', REPO / 'xnu-deps/theos-mac/sdks/iPhoneOS16.5.sdk', '-O1',
                    '-I', REPO / 'userland/src', '-dynamiclib', '-install_name', '/redwood/' + libhakios,
                    '-framework', 'CoreFoundation', '-framework', 'IOKit', '-lobjc',
                    '-o', dest / libhakios, sources / 'inject.c'], check=True,
                   env=dict(os.environ, PATH=str(REPO / 'xnu-deps/host/bin') + ':' + os.environ['PATH']))
    usagetracking = 'lib/umi-usagetracking.dylib'
    subprocess.run(['xcrun', '--sdk', 'iphoneos', 'clang', '-target', 'arm64-apple-ios16.5',
                    '-miphoneos-version-min=16.5', '-isysroot', sdk, '-Wall', '-Wextra', '-Werror',
                    '-O1', '-dynamiclib', '-fobjc-arc', '-framework', 'Foundation', '-lobjc',
                    '-install_name', '/redwood/' + usagetracking,
                    sources / 'umi_usagetracking.m', '-o', dest / usagetracking], check=True)
    records[usagetracking] = (f'100755\t0\t0\t{usagetracking}', dest, stat.S_IFREG | 0o755, [])
    installcoord = 'lib/umi-installcoordination.dylib'
    subprocess.run(['xcrun', '--sdk', 'iphoneos', 'clang', '-target', 'arm64-apple-ios16.5',
                    '-miphoneos-version-min=16.5', '-isysroot', sdk, '-Wall', '-Wextra', '-Werror',
                    '-O2', '-dynamiclib', '-install_name', '/redwood/' + installcoord,
                    sources / 'umi_installcoordination.c', '-o', dest / installcoord], check=True)
    records[installcoord] = (f'100755\t0\t0\t{installcoord}', dest, stat.S_IFREG | 0o755, [])
    passcode_ui = 'bin/umi-passcode-ui'
    require(passcode_ui in records, 'missing archived umi-passcode-ui')
    subprocess.run(['xcrun', '--sdk', 'iphoneos', 'clang', '-arch', 'arm64',
                    '-miphoneos-version-min=16.5', '-isysroot', sdk, '-O2', '-Wall', '-Wextra', '-Werror',
                    '-Wno-deprecated-declarations', '-framework', 'IOKit', '-framework', 'CoreFoundation',
                    DEVICE / 'experimental/system-keybag/ui-controller.c', '-o', dest / passcode_ui], check=True)
    subprocess.run(['codesign', '--force', '--sign', '-', dest / passcode_ui], check=True)
    gps_ui = 'lib/umi-gps-ui.dylib'
    require(gps_ui in records, 'missing archived umi-gps-ui')
    subprocess.run(['xcrun', '--sdk', 'iphoneos', 'clang', '-target', 'arm64-apple-ios16.5',
                    '-isysroot', sdk, '-O2', '-Wall', '-Wextra', '-Werror', '-dynamiclib', '-fobjc-arc',
                    '-install_name', '/redwood/' + gps_ui,
                    '-I', DEVICE / 'overlays/xnu/files/bsd', '-F', sdk / 'System/Library/PrivateFrameworks',
                    '-framework', 'CallKit', '-framework', 'FrontBoardServices',
                    '-framework', 'CoreFoundation', '-framework', 'Foundation', '-framework', 'UIKit', '-lobjc',
                    sources / 'umi_cell_settings.m', sources / 'umi_voice_phone.m',
                    sources / 'umi_voice_system.m', sources / 'umi_storage_settings.m',
                    sources / 'umi_gps_settings.c',
                    '-o', dest / gps_ui], check=True)
    commcenter_boot = 'lib/umi-commcenter-boot.dylib'
    require(commcenter_boot in records, 'missing archived umi-commcenter-boot')
    subprocess.run(['xcrun', '--sdk', 'iphoneos', 'clang', '-target', 'arm64-apple-ios16.5',
                    '-isysroot', sdk, '-O1', '-Wall', '-Wextra', '-Werror', '-dynamiclib', '-fobjc-arc',
                    '-install_name', '/redwood/' + commcenter_boot,
                    '-I', DEVICE / 'overlays/xnu/files/bsd',
                    '-framework', 'CoreFoundation', '-framework', 'Foundation',
                    '-framework', 'CoreTelephony', '-framework', 'IOKit',
                    sources / 'umi_commcenter_boot.c', sources / 'umi_commcenter_state.m',
                    '-o', dest / commcenter_boot], check=True)
    inject_conf = dest / 'etc/inject.conf'
    inject_text = inject_conf.read_text()
    for line in (f'/redwood/{usagetracking} UsageTrackingAgent\n',
                 f'/redwood/{installcoord} installcoordinationd installd '
                 'com.apple.MobileInstallationHelperService\n'):
        if line not in inject_text:
            inject_text += line
    inject_conf.write_text(inject_text)
    # "On My iPhone" on the HFS /private/var: Local Storage eligibility, the sync-root query and the
    # APFS-only file controls (overlays/userland/src/umi_fileprovider.c), injected into fileproviderd and
    # the Local Storage extension.
    fileprovider = 'lib/umi-fileprovider.dylib'
    require(fileprovider not in records, 'archived helper already has umi-fileprovider')
    subprocess.run(['xcrun', '--sdk', 'iphoneos', 'clang', '-target', 'arm64-apple-ios16.5',
                    '-miphoneos-version-min=16.5', '-isysroot', sdk, '-Wall', '-Wextra', '-Werror',
                    '-O2', '-dynamiclib', '-install_name', '/redwood/' + fileprovider,
                    sources / 'umi_fileprovider.c', '-o', dest / fileprovider], check=True)
    records[fileprovider] = (f'100755\t0\t0\t{fileprovider}', dest, stat.S_IFREG | 0o755, [])
    fileprovider_line = f'/redwood/{fileprovider} fileproviderd LocalStorageFileProvider\n'
    inject_text = inject_conf.read_text()
    if fileprovider_line not in inject_text:
        inject_conf.write_text(inject_text + fileprovider_line)
    # Rotating on-disk runtime logger (2 MiB/file, keep 5 newest, mirrored to Files -> On My iPhone -> Logs).
    runtime_log = 'bin/umi-runtime-log'
    require(runtime_log not in records, 'archived helper already has umi-runtime-log')
    subprocess.run(['xcrun', '--sdk', 'iphoneos', 'clang', '-target', 'arm64-apple-ios16.5',
                    '-miphoneos-version-min=16.5', '-isysroot', sdk, '-Wall', '-Wextra', '-Werror',
                    '-O2', '-fobjc-arc', '-framework', 'Foundation',
                    sources / 'umi_runtime_log.m', '-o', dest / runtime_log], check=True)
    log_ent = tmp / 'umi-runtime-log.entitlements.plist'
    log_ent.write_bytes(plistlib.dumps({
        'com.apple.private.logging.stream': True,
        'com.apple.private.logging.diagnostic': True,
    }))
    subprocess.run(['codesign', '-f', '-s', '-', '--entitlements', str(log_ent),
                    str(dest / runtime_log)], check=True)
    records[runtime_log] = (f'100755\t0\t0\t{runtime_log}', dest, stat.S_IFREG | 0o755, [])
    runtime_log_job = 'LaunchDaemons/com.hakios.umi-runtime-log.plist'
    require(runtime_log_job not in records, 'archived helper already has umi-runtime-log job')
    (dest / runtime_log_job).write_bytes(plistlib.dumps({
        'Label': 'com.hakios.umi-runtime-log',
        'ProgramArguments': ['/redwood/' + runtime_log],
        'UserName': 'root',
        'RunAtLoad': True,
        'KeepAlive': True,
        'ProcessType': 'Background',
        'LowPriorityIO': True,
    }))
    records[runtime_log_job] = (f'100644\t0\t0\t{runtime_log_job}', dest, stat.S_IFREG | 0o644, [])
    dest.with_suffix('.manifest').write_text(''.join(records[k][0] + '\n' for k in sorted(records)))
    image = dest.with_suffix('.apfs')
    subprocess.run([sys.executable, APFS / 'mkapfs.py', '-z', '--plain', 'fw', '--plain', 'sdx55m',
                    '-o', image, f'redwood={dest},manifest={dest}.manifest'], check=True)
    import apfs
    disk = apfs.Container(str(image))
    try:
        root = apfs.pick_volume(disk, None).inode(apfs.ROOT_DIR_INO_NUM)
        require((root.mode, root.owner, root.group) == (stat.S_IFDIR | full_mode, 0, 0),
                'packed helper root metadata changed')
    finally:
        disk.close()
    check_apfs(image, dest, check_tools)
    return image.read_bytes(), missing


def merged_args(hardware, paired):
    result = {}
    for data in (hardware, paired):
        for word in data.rstrip(b'\0').decode('ascii').split():
            key, value = word.split('=', 1)
            if key in result and result[key] != value and key not in ('epoch', 'loader_return_after'):
                raise ValueError(f'conflicting boot argument {key}')
            result[key] = value
    # Both zero options default to zero. cpuload only records periodic diagnostic samples.
    for key in ('sdx55_return', 'loader_return_after'):
        require(result.pop(key) == '0', f'{key} would change behavior')
    result.pop('cpuload', None)
    if result.get('cpufreq') == '1':
        result['cpufreq'] = '2'
    result['epoch'] = str(int(time.time()))
    return (' '.join(f'{k}={v}' for k, v in result.items()) + '\0').encode()


def build(archive, tmp, output, battery_kernel=None, crash_reports=False, inspect_screen_time=False, refresh_document_picker=False, boot_menu=False, stock_boot=None):
    require(not stock_boot or boot_menu, '--stock-boot requires --boot-menu')
    stock = None
    if stock_boot:
        stock = runpy.run_path(str(HERE / 'menu_android.py'))['StockBoot'](stock_boot)
    native = archive / 'umi-native-xdci.ezTjFC'
    full = archive / 'umi-darwin-data.679sy6/baseline-helper'
    paired = native / 'helper-secitem-preflight-105'
    tools = archive / 'umi-keybag-recovery/host-apfs'
    sys.path.insert(0, str(APFS))
    paired_boot = (archive / 'umi-devmode-handoff/developer-long.img').read_bytes()
    require(sha(paired_boot) == '5c2ef881f4fb193580579f169fb8e7e5af95896dd012115ce9c3c819c321f152',
            'unexpected paired image revision')
    header, prefix, outer, dt, rd = boot_sections(paired_boot)
    inner = entries(outer[b'umi-data-kernel'])
    slot = (archive / 'umi-darwin-boot.hVUKqc/slot0.img').read_bytes()
    original = slot[4096:4096 + struct.unpack_from('<Q', slot, 16)[0]]
    require(slot[:8] == b'HKBOOT02' and hashlib.sha256(original).digest() == slot[64:96], 'invalid hardware slot')
    require(sha(original) == 'cd3c3b8c5da9e472c3d8030ade55c632231535fa5a758681912aa63463a2acec',
            'unexpected hardware baseline revision')
    hardware = entries(original)
    for src, embedded in [(full, hardware[b'ramdisk']), (paired, inner[b'ramdisk'])]:
        disk = src.with_suffix('.apfs')
        require(disk.read_bytes() == embedded, 'helper does not match archived image')
    helper, missing = make_helper(full.with_suffix('.apfs'), paired.with_suffix('.apfs'), tmp, tools,
                                  archive / 'ios-sdks/iPhoneOS16.5.sdk', crash_reports, inspect_screen_time, refresh_document_picker)
    source = native / 'loader.c'
    require(sha(source.read_bytes()) == '7b0cf8c13e3e3f5d047e5b14c8c8ced820e1736d7777071d85ebc756b2bfa1e4',
            'different loader ownership revision')
    shutil.copyfile(source, tmp / 'loader.c')
    subprocess.run(['patch', '-p1', '-i', HERE.parent / 'patches/loader-hardware-cmdline.patch'], cwd=tmp, check=True)
    disk_menu = native / 'ufs-disk-menu.c'
    require(sha(disk_menu.read_bytes()) == '01a076fb6de241cf15e05b99a7cb3c7b9729d74cbd35decc3cfd484ac62bccc3',
            'different ufs-disk-menu revision')
    shutil.copyfile(disk_menu, tmp / 'ufs-disk-menu.c')
    subprocess.run(['patch', '-p1', '-i', HERE.parent / 'patches/ufs-disk-menu-root-blocks.patch'], cwd=tmp, check=True)
    if boot_menu:
        menu = native / 'rammenu.c'
        require(sha(menu.read_bytes()) == '352e198d78a3ba8a3294318942404e51450f4064862553ac18f289195d5a2c01',
                'unexpected hardware-key menu revision')
        shutil.copyfile(menu, tmp / 'rammenu.c')
        for name in ('menu-screen.h', 'menu-preference.h'):
            shutil.copyfile(HERE / name, tmp / name)
        subprocess.run(['patch', '-p1', '-i', HERE.parent / 'patches/daily-boot-menu.patch'], cwd=tmp, check=True)
        subprocess.run(['swift', HERE / 'render-boot-menu.swift', tmp / 'umi-menu-art.h'], check=True)
        if stock:
            shutil.copyfile(HERE / 'menu-android.h', tmp / 'menu-android.h')
            stock.write_loader_header(tmp / 'stock-facts.h')
    obj = tmp / 'loader.obj'
    efi = tmp / 'loader.efi'
    subprocess.run(['clang', '--target=aarch64-unknown-windows', '-ffreestanding', '-fno-builtin',
                    '-fno-stack-protector', '-fshort-wchar', '-mgeneral-regs-only', '-O1', '-Wall',
                    '-Wextra', '-Wno-unused-parameter', '-DLOADER_UMI',
                    *(['-DUMI_SINGLE_SLOT'] if stock else []), '-I', native,
                    '-I', REPO / 'out/xiaomi-mi-10', '-I', DEVICE / 'loader', '-c', tmp / 'loader.c',
                    '-o', obj], check=True)
    zig = archive / 'zig-toolchain/zig-macos-x86_64-0.13.0/zig'
    subprocess.run([zig, 'lld-link', '/subsystem:efi_application', '/entry:efi_main', '/nodefaultlib',
                    '/base:0xA1000000', '/out:' + str(efi), obj], check=True)
    original_kernel = inner[b'kernel']
    compact = runpy.run_path(str(HERE / 'compact-kernel.py'))['compact']
    kernel = battery_kernel.read_bytes() if battery_kernel else original_kernel
    if battery_kernel:
        require(b'UMI PM8150B: SOC=' in kernel, 'missing UMI fuel gauge driver')
    inner[b'kernel'] = compact(kernel)
    inner[b'ramdisk'] = helper
    inner[b'cmdline'] = merged_args(hardware[b'cmdline'], inner[b'cmdline'])
    outer[b'umi-data-kernel'] = payload(inner)
    outer[b'loader.efi'] = efi.read_bytes()
    packed = payload(outer)
    require(len(packed) <= 63 * 1024**2, 'payload overlaps reserved firmware log')
    body = gzip.compress(prefix + packed, compresslevel=6, mtime=0) + dt
    h = bytearray(header)
    struct.pack_into('<I', h, 8, len(body))
    digest = hashlib.sha1()
    for part in (body, rd, b'', b''):
        digest.update(part)
        digest.update(struct.pack('<I', len(part)))
    h[576:608] = digest.digest() + bytes(12)
    image = bytes(h) + body + bytes(-len(body) % len(h)) + rd + bytes(-len(rd) % len(h))
    _, actual_prefix, actual_outer, actual_dt, actual_rd = boot_sections(image)
    require((actual_prefix, actual_dt, actual_rd) == (prefix, dt, rd) and actual_outer == outer
            and entries(actual_outer[b'umi-data-kernel']) == inner, 'boot image round trip failed')
    if stock:
        image = stock.pack(prefix + packed, tmp, zig)
    with output.open('xb') as dest:
        dest.write(image)
    audit = {'image_sha256': sha(image), 'helper_sha256': sha(helper), 'payload_bytes': len(packed),
             'original_kernel_sha256': sha(original_kernel), 'compact_kernel_bytes': len(inner[b'kernel']),
             'hardware_baseline_only_entries': missing, 'excluded_jobs': sorted(OMIT)}
    if battery_kernel:
        audit['battery_kernel_sha256'] = sha(kernel)
    if crash_reports:
        audit['stock_crash_reporter'] = True
    if inspect_screen_time:
        audit['screen_time_db_metadata'] = True
    if refresh_document_picker:
        audit['document_picker_cache_refresh'] = True
    if boot_menu:
        audit['boot_menu'] = True
        if stock:
            audit['single_slot_android'] = True
    output.with_suffix('.json').write_text(json.dumps(audit, indent=2) + '\n')
    print(f'Verified {output}, XNUP payload {len(packed):,} bytes')


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('archive', type=Path)
    parser.add_argument('output', type=Path)
    parser.add_argument('--battery-kernel', type=Path,
                        help='prelinked paired kernel rebuilt with the UMI PM8150B driver')
    parser.add_argument('--bluetooth-crash-reports', action='store_true',
                        help='include the stock on-demand ReportCrash job in a Bluetooth diagnostic boot')
    parser.add_argument('--inspect-screen-time-store', action='store_true',
                        help='check Screen Time file metadata and SQLite header before launchd starts')
    parser.add_argument('--boot-menu', action='store_true', help='show the Android/iOS hardware-key picker on startup')
    parser.add_argument('--stock-boot', type=Path, help='include the backed-up UMI stock Android boot v2 image in the menu')
    parser.add_argument('--refresh-document-picker', action='store_true',
                        help='back up the two derived LaunchServices caches once before booting the updated 20F66 image')
    args = parser.parse_args()
    out = args.output.resolve()
    if out.exists() or out.with_suffix('.json').exists():
        parser.error('choose an unused output filename')
    os.umask(0o077)
    with tempfile.TemporaryDirectory(dir=out.parent) as scratch:
        build(args.archive.resolve(), Path(scratch), out, args.battery_kernel, args.bluetooth_crash_reports,
              args.inspect_screen_time_store, args.refresh_document_picker, args.boot_menu, args.stock_boot)
