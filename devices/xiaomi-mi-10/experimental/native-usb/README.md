# UMI native USB source checkpoint

This saves the implementation used for the successful `native-12` through
`native-14` temporary-image tests on 2026-11-17. It is an experimental
checkpoint, not a switch to native USB in the normal build. See
[USB-PAIRING.md](../../USB-PAIRING.md) for hardware results and limitations.

The later [firmware charger ownership experiment](ownership/README.md) tracks
native USB loss seen during encrypted-file testing, its old-kernel control,
and a separately pinned loader fix. It is not included in the original
`stage-checkpoint.py` patch set.

## Rebuilding the combined hardware and paired USB image

The archived passcode packer filtered out the Wi-Fi, Bluetooth, audio DSP,
speaker, microphone, camera, torch, modem, GNSS, SMS and sensor DSP arguments
and enforced a 61 MiB payload limit. The USB-only job omissions below also
assumed the modem was off. Reusing that profile on the daily data volume
hid working hardware. The regular UMI `boot.args` still contained those options.

From the repository root, on the build Mac with the two archived images and
the original private build tools, choose an empty output name:

```sh
mkdir -p "$UMI_OUTPUT"
python3 devices/xiaomi-mi-10/experimental/native-usb/tools/build-hardware-profile.py \
  "$UMI_ARCHIVE" "$UMI_OUTPUT/umi-hardware.img"
```

`UMI_ARCHIVE` is the parent of the archived `umi-darwin-boot.hVUKqc`,
`umi-darwin-data.679sy6`, `umi-native-xdci.ezTjFC`, `umi-devmode-handoff`,
`umi-keybag-recovery` and `zig-toolchain` directories. Use the existing
UMI-generated loader identity headers under `out/xiaomi-mi-10/` and the
archived `ios-sdks/iPhoneOS16.5.sdk` for the Screen Time directory helper.
The script checks the paired boot image and the baseline payload hashes, verifies
the helper volumes against their embedded bytes, merges the original hardware
files and the paired userspace, checks all packed entries and root permissions,
then reads back the final boot image. The JSON beside the image lists all
hardware-baseline-only paths and the exclusions. Raw device logs and firmware
stay in the private build or output directories.

The compact kernel uses the loader's existing zero-fill behavior. Its original
mapped bytes, entry state and `__TEXT` address are compared before packaging.
The loader gives the hardware arguments priority over the optional version
string and rejects a truncated command line. Use the temporary `fastboot boot`
and delayed USB procedure below. See the [device results](../../README.md#hardware-usb-regression)
for the configuration actually booted and the limits of the hardware checks.

Starting with candidate v5, the boot script invokes `screentime-store` before
launchd. The persistent UFS mount skips the original skeleton pass on later
boots. This check drops to mobile, creates missing Screen Time directories
with their skeleton modes and checks access to existing directories. It opens
directories only, rejects symlinks at those entries, and leaves existing
contents and permissions intact. The screen and hardware results recorded for
v4 predate this change.

Candidate v6 built the existing UMI Bluetooth support library with an
after-unlock check for the Bluetooth system group's cache directory on HFS.
If access fails with `EACCES`, or a required directory is missing, the daemon
asks the native container manager to restore the existing group's standard
directory structure. The daemon logged the OS result. All 646
helper entries passed readback. Comparison with v5 found a single changed
entry, `/lib/libhakios.bluetooth.dylib`. The v6 image SHA-256 is
`4b61b4272de02767aee150d522d4dfb98f037b2b46c5b2db0a72c729c637ac10`.
On the November 25 physical boot, the container manager denied the daemon's
request with code 55, and the cache directory still returned `EACCES`. The
daemon also exited with `SIGSEGV` when Settings turned Bluetooth off.
[Scan counts and Settings process state](../../README.md#bluetooth-v6-device-test)

Starting with v9, the Bluetooth check reads directory metadata from within
the daemon after unlock. The host test covers a missing directory, search
permission denial, a symlink and preservation of existing data. To collect a
native crash report in a diagnostic boot, pass `--bluetooth-crash-reports`
to include the original 20F66 on-demand ReportCrash job. The v9 device image
uses the same kernel as the v8 already on the phone. Its helper adds the
reporter job and changes the Bluetooth library. All 647 entries passed readback.

## Sources and prerequisites

- `driver/UmiDwc3Xdci.cpp`: SM8250 DWC3 peripheral adapter, UMI HS PHY values,
  GIC interrupts, private SMMU context, Apple controller publication, and
  controller/SMMU quiesce before returning to UEFI. The adapter derives from
  UniXNU-gts7xlwifi; its notice and license are retained in `driver/LICENSE`.
- `driver/OriginalUsbXdciABI.h` and `usb-abi-20F66.json`: the 20F66 arm64
  AppleUSBXDCI layout used by this adapter. These bindings are specific to
  the original kernel image hash and slide in `source-lock.json`.
- `driver/native-usb-load.inc`: late metaclass registration and the
  firmware-to-XNU ownership mailbox. Validated mode is `umixdci=4`.
- `patches/`: loader handoff and layout validation, the BSD attach hook,
  USB quiesce on return, and the Mini-AMFI XML-entitlement fallback needed
  by the stock pairing service. Audit-token and signature checks remain.
- `host/`: paired metadata, syslog relay, and read-only AFC checks using
  the installed i4Tools libraries. They neither manufacture a pairing
  record nor activate the device. Output files are created exclusively
  with owner-only permissions. Connect only the intended test iOS device.

The patch bases are the already prepared UFS/HFS test loader and XNU
8796.121.2 native-prelink tree. **These are not patches against a clean
repository HEAD**; the preceding storage/prelink experiment is a separate
prerequisite. Exact before/after hashes and upstream revisions are recorded
in `source-lock.json`. Apple kernelcache modules, firmware, signing material,
pair records, raw logs, and photographs are not included.

Check or apply to disposable copies of those prepared trees:

```sh
python3 tools/stage-checkpoint.py --xnu /path/to/test-xnu --loader /path/to/test-loader --check
python3 tools/stage-checkpoint.py --xnu /path/to/test-xnu --loader /path/to/test-loader
```

The script checks every prerequisite before applying a patch. It does not
prepare partitions, flash, or boot a device. The normal UMI build inputs
remain unchanged.

## Build and handoff recipe

1. Build the prepared XNU tree with its existing 20F66 native-prelink
   support. Capture a successful `IOKitBSDInit.cpp` compiler invocation:
   `xnu-cxx.args` has its working directory on the first line and one
   argument per following line. Keep the platform SDK and kernel flags.
2. Copy the three driver sources into a separate build directory. Run
   `tools/compile-bridge.py BUILD_DIR` with the repository's `xnu-env.sh`
   loaded. It reuses that compiler recipe.
3. Set `PYTHONPATH` to the pinned XnuPrelink checkout. Run
   `tools/bind-bridge.py ABI_DIR BUILD_DIR`, where `ABI_DIR` contains the
   supplied `usb-abi-20F66.json`. It checks all 265 vtable slots, emits
   `usb-bindings.o`, and moves the subclass constructors out of automatic
   kernel initialization into `UmiDwc3Xdci.late.o`.
4. Link both objects into the prepared XNU kernel alongside its existing
   platform objects. Run XnuPrelink's `native_prelink.py` with that kernel,
   the hash-matched original 20F66 arm64 kernel, slide `-0xfc4000`, and roots
   `com.apple.driver.AppleUSBXDCI` and `com.apple.driver.AppleUSBDeviceMux`.
   The dependency closure also includes IOUSBDeviceFamily and AppleUSBCommon.
5. In a **copy** of the USB-only helper tree and its APFS manifest, omit
   `com.apple.mobileactivationd.plist`, `com.apple.CommCenter-noncellular.plist`,
   `com.hakios.umi.cc-network-check.plist`, and
   `com.hakios.umi.baseband-check.plist`. The modem is disabled in this
   isolated test; leaving those diagnostic jobs registered blocks desktop
   startup. Preserve stock lockdownd, the existing display/GPU firmware,
   helper permissions, and the saved data volume. Do not apply these
   omissions to the normal cellular build. Do not report activation success.
6. Assemble with the existing temporary UFS boot packer. The verified flow
   uses `fastboot boot` and `oem darwin-usb-delay`. For an image with the
   passcode observer enabled, `tools/wait-unlocked-handoff.py` waits for
   native authentication before sending `oem pair-usb`. XNU waits up to
   90 seconds for the mailbox. See the [post-unlock comparison](../../USB-PAIRING.md)
   for the archived and current image results.
   The early native-12/14 tests used a bounded return timer. Later passcode
   tests explicitly disable that countdown at the user's request; they use
   normal diagnostics restart or Settings shutdown to return through the loader
   and collect final logs. (As of 2026-11-29, Settings Shut Down passes exit
   reason `3` through `loader_poweroff()` so the loader invokes
   `EfiResetShutdown` / `PSCI_SYSTEM_OFF` after `hc_take_back()`, while Restart,
   `oem stop`, and kernel panics still return to the loader for log capture.)
   Quiesce and panic/watchdog recovery remain required.

The optional stack/UI probes in the test helper are diagnostic artifacts,
not prerequisites for the pairing fix. They are not included here. The
`csops` patch retains the tested status-only logging; it logs neither XML
entitlements nor pairing secrets. Normal-build integration and combined
cellular/USB regression testing remain pending.

Build and use the host checks on macOS:

```sh
bash host/build.sh /path/to/host-output
/path/to/host-output/i4-paired-info
/path/to/host-output/paired-syslog /path/to/new-capture.raw 20
/path/to/host-output/afc-photo-check /DCIM
```

Use `existing-pair DEVICE_ID info 0` or
`existing-pair DEVICE_ID /path/to/new-capture.raw 60` when verification must
use an already saved pairing. `DEVICE_ID` is the native USB identifier from
usbmux, separate from the Fastboot or firmware diagnostic identifier.

With a helper that includes the stock MobileActivation job,
`existing-pair DEVICE_ID activation-state 0` reads the state from the daemon
through an existing encrypted pairing. A successful query prints the returned
state. A service error returns a nonzero exit code. A 20-second timeout on the
whole probe exits with code 124. See the [paired device test](../../USB-PAIRING.md#status-query-using-the-saved-pairing)
and the [libimobiledevice read API](https://docs.libimobiledevice.org/libimobiledevice/latest/mobileactivation_8h.html).

For a selected file, pass its `/DCIM/...` path and a new local output path.
The AFC tool only opens remote files read-only, limits downloads to 64 MiB,
and does not overwrite an existing local file. Metadata and logs may be
private; retain them locally. The native service tests do not establish
official Apple activation or photo-album UI availability.
