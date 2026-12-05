## Common upstream integration (2026-10-29)

The source build now uses `hakios-uefi` at
`687fa6c6a5a70f43184de92980e0a76eea5f2c4b`, based on Mu-Silicium
`e51cd877e31c8fbb322032dc4cb6715e83d25ad3`. Run `uefi/apply.sh` and
`PREPARE=1 uefi/build.sh` from this device directory. These wrappers assemble
common BootShim/branding changes and the UMI platform into
`out/xiaomi-mi-10/Mu-Silicium`. `MU=/absolute/path` overrides the output.
The root `Mu-Silicium` checkout and tested prebuilt image remain the previous
hardware-verified version. A newly compiled FD must be RAM-boot-tested before
replacing that image. The UMI-specific RAM-only boot manager is retained.
Vendor modules are copied locally from `Mu-Silicium/Binaries/umi` when present;
a new machine must extract its own modules with `extract.py`.

The following record describes the earlier, device-tested base.

# Fresh UMI UEFI port

Mu-Silicium base: `42fe563791e51bf5500c2e470ed294ca0c94b97c`.
The `BASE` file pins the source; its submodule commits pin the dependencies.

Verified on the connected Xiaomi Mi 10 on 2026-10-22:

- temporary `fastboot boot out/umi-boot.img` accepted;
- user observed the Project Silicium logo and the UMI loader-handoff message;
- USB `product: xnuloader`, `version: 0.5`;
- loader log: `platform umi`, `display 1080 x 2340 at 9c000000`, `usb: started`;
- bundled XNU reached checkpoint 1 and returned;
- a normal eight-second XNU run initialized GICv3, timer PPI 27 and the
  framebuffer, then returned when its session timer expired (12,241 log bytes).

Subsequent RAM-disk diagnostics mounted APFS and executed static init as PID 1,
with both one CPU and four CPUs (`bootcpu=7 cpus=4`). Each ran 22 checks;
21 passed and the directory-skeleton check failed because that deliberately
minimal image did not include the iOS var.skel. Both returned to the loader.
Logs: `logs/145420-run.log` and `logs/145553-run.log`.

This verifies UEFI, USB and XNU handoff. iOS 16.5 has subsequently reached the SpringBoard home screen; see
[the iOS boot record](../../docs/UMI-BOOT.md#verified-ios-result-2026-10-22).
Logs and screen captures are under `logs/umi-uefi-first/` and the timestamped
`logs/144308-run-cp1.log`, `logs/144348-run.log` (local, untracked).

Initial boot image SHA256:
`7eafc24abb650790294503903555ed33fc1c28d5a11950f2d63aa19d32806e41`.
Initial raw FD SHA256:
`9f7ae84961110cd82320178a0ee582b0d69457e5b91c245a3eebe982fe0d27cb`.

## What changed

The device package follows Silicium's Kona platform and alioth package layout,
with SM8250 (not SM8250-AC), Mi 10 identity, a 1080x2340 simple framebuffer,
a memory map derived from this phone's own XBL `uefiplat.cfg`, and explicit
reservations for the DTB's low-memory hole and the 64 MiB XNUP container.
FD base/size are 0x9fc00000/0x300000; XNUP is at 0xf0000000.

Firmware drivers are extracted from this UMI's XBL, matched by file GUID to
the pinned Kona INF descriptions. No alioth driver executable is substituted.
Only the known Kona TzDxeLA app-loaded flag is changed (offset 0xd469,
0 -> 1, exact binary revision guarded). UFS/SD/filesystem drivers, vendor
panel initialization and DSP loaders are omitted from the initial image.
The display uses the scanout ABL already initialized. The UMI-local BDS
hook loads the EFI application directly from RAM; it writes no partition log.

## Rebuild

Keep local firmware dumps out of git. From the kernel repository:

```sh
# A clean checkout must be at uefi/umi/BASE, with its pinned submodules:
git clone https://github.com/Project-Silicium/Mu-Silicium.git Mu-Silicium
git -C Mu-Silicium checkout "42fe563791e51bf5500c2e470ed294ca0c94b97c"
git -C Mu-Silicium submodule update --init --recursive
python3 -m venv venv-uefi
venv-uefi/bin/pip install -r Mu-Silicium/pip-requirements.txt uefi_firmware==1.16

DTB=../umi.dtb uefi/umi/apply.sh
# The phone must report umi in recovery before pulling the firmware:
mkdir -p work/umi-firmware
adb pull /dev/block/bootdevice/by-name/xbl_4 work/umi-firmware/xbl_4.img
venv-uefi/bin/python uefi/umi/extract.py work/umi-firmware/xbl_4.img
# nasm, ndisasm, iasl, clang, lld-link and aarch64-linux-gnu-objcopy on PATH:
PREPARE=1 uefi/umi/build.sh
```

This host uses locally extracted nasm/iasl in `work/host-tools/usr/bin`, so:

```sh
PATH="$PWD/work/host-tools/usr/bin:$PATH" uefi/umi/build.sh
```

Output: `out/umi-boot.img`, containing UMI UEFI and its USB-resident EFI loader.
Test with `fastboot boot`, never `fastboot flash`.
The UEFI sources live in `files/`; firmware modules remain in ignored
`Mu-Silicium/Binaries/umi`. Update `files/` after source changes in Mu-Silicium.

<a id="umi-daily-menu"></a>

## Graphical Android and iOS menu on UMI

On macOS, `./devices/xiaomi-mi-10/run.sh menu` loads the graphical menu into RAM.
Volume Up selects the previous row and wraps from Android to iOS. Volume Down
selects the next row and wraps from iOS to Android. Power confirms. The five
seconds start when the menu has finished drawing and restart on a selection
change. The highlighted OS starts on timeout.

The menu reads and saves the existing `FB_LAST_ANDROID` flag in the checksummed
`darwin` boot record. A blank record defaults to Android. Other flags, boot
counters and trailing bytes are preserved. An invalid nonempty record is
left intact. Volume Down and Power use the PM8150 PON input. Volume Up uses
the separate active-low PM8150 GPIO6 input wired on this phone.

Build the single-slot menu for the measured UMI MIUI V14.0.4.0.TJBCNXM boot
image. Supply a complete backup from the phone. The builder checks its SHA-256.

```sh
profile=out/xiaomi-mi-10/hardware-usb
mkdir -p "$profile/daily"
python3 devices/xiaomi-mi-10/experimental/native-usb/tools/build-hardware-profile.py \
  "$UMI_ARCHIVE" "$profile/daily/umi-menu.img" --boot-menu \
  --stock-boot "$profile/daily/stock-boot-backup/boot.img" \
  --battery-kernel "$profile/battery-kernel/standby1.macho"
```

The stock Android v2 boot header supplies the original ramdisk and DTBs.
The prefix keeps ABL's final device tree in the reserved kernel region before
entering UEFI. The Android selection verifies the original Linux Image and
initramfs, exits boot services and passes that tree to Linux. The iOS
selection starts the UFS installation and hands USB to iOS. Omitting
`--stock-boot` builds the earlier Mac-loaded menu whose Android branch resets
the phone. That reset-based image requires the stock Android boot partition.

On 2026-11-29 the five-second combination ran from RAM. With Android stored,
it reached MIUI `sys.boot_completed=1` with `umi_menu_entry=android` in both
the kernel command line and the live device tree. A temporary test image
then called the menu's save function for iOS. Android read back the new
preference and verified that unrelated record bytes were preserved. The
same combination reported iOS as its initial selection and booted iOS 16.5
on timeout. The Mac reopened the original encrypted USB pairing, and the
phone was absent from fastboot. A physical-key run began on Android. The loader
found GPIO6 at observer APID 25 and logged `menu-highlight-ios 4 0` when
Volume Up was pressed. The user saw the check move to iOS. After five
seconds, the Mac reconnected to the paired iOS device.

The phone has one 128 MiB `boot` and one 128 MiB `recovery`. Both originals
were backed up and compared against on-device SHA-256 hashes before testing.
The first resident combination was written to `boot` using the unlocked stock
bootloader. The original Android image was then loaded into RAM to read
back all 112,353,280 installed bytes. The SHA-256 matched the local image
(`31509889f7033461799315a8aa8f0a5e081bccab71a6bbc46cd1e67e355cb7bf`).
The full 128 MiB `recovery` hash also matched its pre-install backup.
After shutdown the Mac subsequently saw the paired iOS 16.5 device again,
with no fastboot target.

### MIUI pattern unlock after selecting Android

The first installed menu could reach `sys.boot_completed=1` and still stall
on the pattern screen. Both correct and incorrect patterns appeared to wait.
In that boot `qseecomd` logged `Init rpmb_start ret = -1`; the kernel kept
reporting `Service 8192 does not exist` and user 0 remained `RUNNING_LOCKED`.
A RAM boot of the original MIUI boot image registered the RPMB listener,
unlocked the same user data and reached the MIUI launcher.

The single-slot Android branch now calls the Qualcomm SCM protocol's
`ScmExitBootServicesHandler` after parking USB and before acquiring the final
UEFI memory map. The native Android services take over from there. The
updated RAM image registered listener 8192, unlocked user 0 and reached the
launcher with the owner's existing pattern. The fix is confined to the
Android handoff. [Upstream SCM boot-services handoff](https://github.com/Project-Silicium/Mu-Silicium/commit/44f6c98f76d7e9c0b8458461ce9d5b8b0985f1fc)

During one resident reboot the phone stayed on the picker while the Mac was
polling its diagnostic USB interface. The same installed bytes subsequently
booted Android with the Mac passively observing the port. The UEFI command
loop had an unbounded transfer wait while the picker was open. The single-slot
menu now returns to its keys and timer if a USB transfer gets no completion
within 250 ms. It polls the keys before processing the next USB command. A
mock-controller check covered a missing completion, a successful reply, the
existing live-kernel timeout and the separate wait for a USB connection.

The revised resident image was read back in full. Its SHA-256 is
`480a7b29013221721f075c00f6c3b059bd18528d60040eeaf871bfa483bea185`;
the original Recovery hash still matched. In that boot the Mac received the
menu status at 9.62 s after the bootloader reboot request, saw the menu USB
interface disappear at 14.18 s, and reached Android ADB at 23.81 s. MIUI
reported boot completion at 39.99 s. These timestamps measure USB and OS
events; they do not time the first screen frame or a physical key release.
The RPMB listener started, user 0 reached `RUNNING_UNLOCKED`, credential
encrypted storage was available and the MIUI launcher was in the foreground.
After locking the phone again, the owner confirmed that MIUI displayed the
wrong-pattern message and accepted the original pattern.

Power confirms on a debounced release and immediately cancels the selection
timer. The last menu frame stays visible while the Android loader checks
the kernel and initramfs and hands control to Linux. Choosing iOS prepares
the UFS payload before starting XNU. The first OS frame can therefore appear
later than the button confirmation.

### Standby kernel in the resident menu, 2026-12-05

The resident menu was rebuilt with the standby, GPU, and memory scaling kernel
(`battery-kernel/standby1.macho`, commit `32ca205`). Apart from four bytes, it
differs from the previous resident image only in the iOS kernel and backboardd's
`libhakios.dylib`:

- the loader's three-byte PE timestamp;
- the entry stub's image-size field (offset `0x10`) and file-size constant
  (`0x118`), because the payload grew by 5,712 bytes;
- the boot epoch.

The stock Linux Image, ramdisk, DTB, header and the rest of the menu loader are
unchanged.

The sequence was `standby/flash-menu.py` under `out/xiaomi-mi-10/hardware-usb`:

1. In Android, `boot` read back as the earlier `480a7b29…` image, and recovery
   matched `ff80bd36…`.
2. Stock fastboot wrote `boot`, the only partition written.
3. The original Android image was RAM-booted for readback. All 112,357,376
   bytes matched the new image (SHA-256
   `e3296e57a40f29f9e7b319b77324f401787ee650506f2bafa8b3821c9e829f62`), and the
   recovery hash was unchanged.

On a normal reboot the menu reported `menu-ready` at 15.7 s. With Android
stored, MIUI completed boot at 46.5 s with `umi_menu_entry=android`, and
`qseecomd` registered the RPMB listener 8192. When the owner chose iOS on the
menu, the paired iOS device returned, and its syslog showed the new kernel's
`memory vote` thermal line and the GPU at 305 MHz `by demand`.

The local `daily/umi-menu.img` is this image. The previous resident image is
kept in `daily/pre-standby1/umi-menu.img`. Writing that file back to `boot`
from stock fastboot restores the earlier menu.

For stock startup, the original image for this phone is in
`out/xiaomi-mi-10/hardware-usb/daily/stock-boot-backup/boot.img`.
Its SHA-256 is `350b437e5b51ef2c6742b6dca6144dbeda222fd4be3e1cdc9448c059662540cd`.
From this UMI's stock bootloader, restoring that verified image to `boot`
returns the power-button boot path to MIUI. The menu and boot backups are
local build artifacts.

## Temporary single-slot menu

Include an `umi-ram-menu` entry in the loader's initial USB payload when
building an image for `fastboot boot`. A small marker file can supply the
entry. After the loader enumerates as `xnuloader`, stage the iOS system and
kernel payload in RAM as for a USB session. Use `bootcpu=7` in the kernel
payload so the loader keeps a separate core to supervise the session.

```sh
printf '1\000' > umi-ram-menu.flag
python3 xnuloader/mkpayload.py --usb -o umi-ram-menu.payload \
    loader.efi=out/xiaomi-mi-10/loader.efi umi-ram-menu=umi-ram-menu.flag
UEFI_TARGET=umi FD_BASE=0x9fc00000 FD_SIZE=0x300000 PAYLOAD_BASE=0xf0000000 \
    UEFI_FD="$UMI_UEFI_FD" DTB=devices/xiaomi-mi-10/prebuilt/device-tree.dtb \
    python3 devices/xiaomi-mi-10/tools/mkimage.py -p umi-ram-menu.payload -o umi-ram-menu.img
fastboot boot umi-ram-menu.img
fastboot getvar product  # wait for xnuloader
fastboot oem ramdisk
fastboot stage system.apfs
fastboot stage ios-run.bin
fastboot oem ram-menu
```

Short-press Volume Down to change the selection and Power to confirm.
The loader starts with Android highlighted and returns to Android after 90
seconds without confirmation. It also returns to Android when iOS stops or
the four-minute supervised session expires. A normal return gives USB eight
seconds to collect logs before resetting to the stock boot chain. Android
then goes through its normal boot. All test images are staged through USB in RAM.

On 2026-11-15, the following branches were tested on the single-slot UMI:

| Menu selection | Result |
|---|---|
| Android via Power | The loader recorded the selection and reset. Stock Android completed boot. |
| iOS (RAM) via Volume Down and Power | With the validated iOS 16.5 payload configuration, SpringBoard took over the display and the home screen appeared. The phone returned to stock Android after the session was stopped. An initial run with reduced boot arguments left the display black. |
| iOS (RAM) with an early-stop payload | XNU stopped at checkpoint 1. The loader reset automatically, and stock Android completed boot. This exercised a controlled startup failure. |

The six UFS units' primary and backup GPT regions, `boot`, `recovery`,
`vbmeta`, and four sampled Android files matched their pre-test hashes.

## Read-only UFS survey

The UMI loader accepts a local `umi-ufs-driver` payload entry. In this mode it
waits at the USB command interface. `oem survey` checks the dependencies of
the phone's own `UFSDxe.efi`, starts the driver from RAM, then reads the
primary and backup GPT headers and entry arrays through UEFI Block I/O. The
loader limits USB commands to the survey, log retrieval, variable queries and
reboot. The survey reads GPT only and does not start an OS or enable the
partition or filesystem drivers in the UEFI build.

Build the UMI loader as usual. From the repository root, use the UMI FD and
`UFSDxe.efi` extracted from your own phone's XBL as described above:

```sh
python3 xnuloader/mkpayload.py --usb -o umi-ufs-survey.payload \
    loader.efi=out/xiaomi-mi-10/loader.efi "umi-ufs-driver=$UMI_UFS_DXE"
UEFI_TARGET=umi FD_BASE=0x9fc00000 FD_SIZE=0x300000 PAYLOAD_BASE=0xf0000000 \
    UEFI_FD="$UMI_UEFI_FD" DTB=devices/xiaomi-mi-10/prebuilt/device-tree.dtb \
    python3 devices/xiaomi-mi-10/tools/mkimage.py -p umi-ufs-survey.payload -o umi-ufs-survey.img
fastboot boot umi-ufs-survey.img
fastboot getvar product  # wait for xnuloader
fastboot oem survey
fastboot oem log
fastboot get_staged umi-ufs-survey.log
fastboot reboot
```

The 2026-11-15 run enumerated six UFS logical units with 4 KiB blocks. Both
GPT headers and both entry arrays on each unit passed CRC checks against
Android's view. Android booted normally afterwards and the SHA-256 hashes of
all 12 GPT regions were identical across the test.
