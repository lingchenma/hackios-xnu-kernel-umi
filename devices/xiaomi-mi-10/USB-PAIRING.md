# Native USB pairing on UMI

The tested adapter, kernel/loader patches, ABI bindings, and host checks are
saved as an [experimental source checkpoint](experimental/native-usb/README.md).
The UFS hardware profile uses the prepared native-prelink build inputs.

<a id="daily-ufs"></a>

## Daily UFS boot from macOS, 2026-11-29

From the repository root, run `./devices/xiaomi-mi-10/run.sh ios` with the
Mi 10 connected in Android with USB debugging authorized, or in stock fastboot.
The launcher uses the device's configured `ANDROID_SERIAL`, verifies the local
image against its build manifest and loads it into RAM. The read-only iOS
system and the writable `/private/var` are on the phone's UFS. Stock Android
still starts after an ordinary power cycle.

To prepare the local daily boot image with the existing UFS build inputs:

```sh
profile=out/xiaomi-mi-10/hardware-usb
mkdir -p "$profile/daily"
python3 devices/xiaomi-mi-10/experimental/native-usb/tools/build-hardware-profile.py \
  "$UMI_ARCHIVE" "$profile/daily/umi-ios.img" \
  --battery-kernel "$profile/battery-kernel/install-fix.macho"
```

Since 2026-12-05 the daily kernel is `standby1.macho` (standby, GPU and memory
scaling; the earlier `battery-cap9.macho` lacks them). The builder also rebuilds
backboardd's `libhakios.dylib` from `overlays/userland/src/inject.c`, which reports
the display state to the kernel.

Since 2026-12-06 the builder also compiles `overlays/userland/src/umi_fileprovider.c`
into `lib/umi-fileprovider.dylib` and injects it into `fileproviderd` and the
Local Storage extension, so "On My iPhone" works on the HFS `/private/var`
(see the device README, 系统文件选择器). The daily image and the boot-menu image
on the phone's boot partition were rebuilt with it; the previous pair is kept in
`$profile/daily/pre-fileprovider/`.

Since the second 2026-12-06 build the daily kernel is `install-fix.macho`:
`standby1` plus the APFS driver's per-volume `f_uuid` (only
`bsd/miscfs/apfs` was rebuilt). The builder also compiles
`overlays/userland/src/umi_installcoordination.c` into
`lib/umi-installcoordination.dylib`, injected into `installcoordinationd`,
`installd` and `com.apple.MobileInstallationHelperService`, which accepts the
data-protection class requests that HFS `/private/var` answers with `ENOTSUP`;
`systemgroup-repair` additionally fixes the owners of `lsd.iconscache`,
`installationhelperlogs`, `/private/var/db/lsd` and `/private/var/installd`.
The daily image (`04fb9bd3…`) and the boot-menu image on the boot partition
(`0bb824a6…`) were rebuilt with them; the previous pair is kept in
`$profile/daily/pre-install-fix/`.

When `bsd/miscfs/apfs` changes in the incremental kernel tree
(`$profile/battery-kernel/xnu`), touch `bsd/miscfs/apfs/*.[ch]` before
`xnu-build.sh`. The first `install-fix` build recompiled only `apfs_lib.o`,
`apfs_write.o`, `apfs_vnops.o` and `apfs_store.o`. It missed
`apfs_vfsops.o`, which returns `f_uuid`, and the two `hakios.*` files that
include `apfs_lib.h`, so the resulting kernel still had the old behaviour.
The flashed `install-fix.macho` (`bffd51eb…`) was built after the touch;
that build recompiled all ten objects.

`UMI_ARCHIVE` is the directory containing the pinned UMI build inputs. The
daily build uses the existing file-picker indices and omits the one-time
migration. The earlier index-maintenance boot kept USB with the loader for
logs. In the direct boot path the loader also omitted the mailbox address
that the iOS USB worker requires in mode 4. Direct and deferred handoff now
publish the same release signal after firmware stops the controller.

On the Mi 10, macOS detected USB `05ac:12a8` on the original port. The saved
pairing opened an SSL session and reported iOS 16.5, `iPhone10,3` and
`D22AP`. Finder listed the iPhone, i4Tools displayed the iPhone X device
information page, and `fastboot devices` returned zero entries.

## Handoff after first unlock, 2026-11-21

In `native-105`, the boot script handed off DWC3 before the first unlock.
The Mac's retrospective USB log shows 480 Mbps enumeration, configuration 1
and usbmux registration. About 13.5 seconds later the bulk IN endpoint `0x81`
failed with `0xe00002ed` and the host reported `hardware connection lost`.
The earlier host probe also compared a firmware diagnostic serial with the
native USB serial and could miss a registered device. Configuration success
and a missing device in that probe describe different stages of the failure.

The controlled follow-up waits for the native passcode observer to report an
authenticated, effectively unlocked session before releasing USB. It compares
the host pairing record on the USB device selected by the actual usbmux
identity. The host check starts an SSL session using the saved HostID and
compares the pairing record bytes across both images.

| Case | Temporary boot artifact | Device information | Native syslog |
|---|---|---|---|
| `native-106` | Exact archived image from paired `native-66` | iOS 16.5, `iPhone10,3`, `D22AP` | 18 s, 229,376 bytes, 1,311 lines |
| `native-107` | Exact image from failing `native-105`, with handoff after unlock | Same identity, same stored trust record | 60 s, 1,449,984 bytes, 9,023 lines |

Both runs used the existing passcode and pair record and returned through
the loader to stock Android after a normal diagnostics restart. The updated
handoff sequence passed with the current image. The DWC3 transaction error's
underlying trigger before first unlock remains unconfirmed.

For the temporary passcode build with the observer enabled, start
`oem darwin-usb-delay` as usual, then use
[`wait-unlocked-handoff.py`](experimental/native-usb/tools/wait-unlocked-handoff.py)
with the selected device's Fastboot serial and `--boot-start-monotonic` set to
`time.monotonic()` recorded immediately before sending `oem darwin-usb-delay`.
The helper checks the current console and the original boot's remaining window
before requesting handoff. Starting the helper later must not reset that window.

### Developer Mode

On 2026-11-22 the user reported that Settings showed no Developer Mode switch.
In `native-130`, the host requested USB handoff several minutes after boot and
lost connectivity. The native worker in that image polls for about 90 seconds.
The loader can release USB even after the worker has stopped waiting. In
`native-133/134/135`, the host observed no authenticated unlock within the
window and did not request handoff. None of these runs confirmed Developer Mode.

A temporary candidate extends the worker's nominal wait from 90 to 300 seconds.
On 2026-11-24 host readback matched the working image's loader, boot arguments,
ramdisk, and all non-kernel payload entries including the helper filesystem.
The native USB components matched the baseline prelink manifest.

In `native-137` on 2026-11-24, the phone reported an authenticated unlock,
the host requested handoff at 61.5 seconds, and usbmux registered the device
at 63.5 seconds. The original pairing opened an SSL session. The device returned
Developer Mode off. A 12-second native syslog capture recorded 122,880 bytes.

The host reported `Invalid service` when requesting the settings switch.
During a second request, the phone's own `lockdownd` logged `ServiceProhibited`
and explicitly identified the unactivated state as the reason. Xcode also
listed the USB device as unavailable because it was unactivated. This run
establishes USB connectivity and the reason that the reveal request failed.
It exercised the first 62 seconds of the extended window.

If iOS later reports a valid activation, repeat the paired status check and
request the switch. Enable it in Settings → Privacy & Security, restart into
the same iOS environment, confirm on the phone, and read back the enabled state.
[Apple's Developer Mode instructions](https://developer.apple.com/documentation/xcode/enabling-developer-mode-on-a-device)

### Activation on the Xiaomi Mi 10

On 2026-11-24, Android identified the connected phone as Xiaomi, device
`umi`, board platform `kona`. The iPhone model string in the paired session
comes from the iOS port. Apple's published activation procedure covers iPhone
and cellular iPad. There is no documented Apple activation route for this
Snapdragon device. [Apple's activation support article](https://support.apple.com/zh-cn/109326)

| Evidence | Observation |
|---|---|
| Helper filesystem extracted from the exact `native-137` boot image | Its launch jobs include `lockdownd` and MobileFileIntegrity. The `mobileactivationd` launch job is absent. The device log explicitly says the unactivated state prohibits the Developer Mode service. |
| Archived `native-9` device run with the MobileActivation job present | launchd started the daemon on demand and recorded 25 distinct processes exiting with `SIGTRAP`. The log identifies the exit signal but contains no diagnostic from the daemon establishing the cause. |
| Offline `native-139` with the stock iOS 16.5 launch job restored in an isolated helper | launchd started the stock executable as `mobile`. The daemon logged `Failed to bump UIK` and `Failed to commit UIK`, both returning `0xe00002c7` (`kIOReturnUnsupported`). |

`native-139` used a read-only system volume and RAM for user data. The
diagnostic helper requested launch at boot and sent daemon messages to the
console. The loader retained USB and the test ran offline. The host observed
one daemon start and no recorded daemon trap before requesting an orderly stop
76 seconds into the boot. A second boot of the same image, `native-140`, reproduced
both UIK errors; its early log has SHA-256
`768264dc784e442722f00a26f8c0fada16195da01085e2d153a20a121e90eb80`.
Both runs returned to stock Android. The cause of the earlier on-demand crashes
remains open. No activation request went to Apple.

#### Status query using the saved pairing

On 2026-11-24, `native-141` restored the same stock daemon job used in
`native-140` to a **test copy** of the interactive helper. The test used the
`native-137` kernel, loader and boot arguments, with the usual user volume.
The temporary helper omitted Wi-Fi and cellular jobs for the offline test.

| Run | Result |
|---|---|
| `native-141`, existing user data | After the user unlocked, the Mac opened an SSL session with the saved pair record. Two independent MobileActivation state queries each exceeded the 14-second observation limit. The device logged two service starts and six distinct daemon processes exiting with `SIGTRAP`. No query returned an activation state. During the check the Mac received 950,272 bytes of native syslog. The stored pair record matched its original bytes. |
| `native-142`, RAM user directory | The passcode initializer detected that its expected data was missing and requested a normal restart. The session ended before it could establish an activation result. |
| `native-143`, headless RAM user directory | The same kernel binary and MobileActivation job as in 141 ran with a read-only system disk. The helper omitted the interactive jobs and persistent-passcode initializer. The daemon reached both UIK calls and reported `0xe00002c7` for each. The host stopped the test after those messages. |

All three sessions returned to stock Android. The RAM test also differed in
startup jobs, storage configuration and USB ownership, so it cannot attribute
the crash to a particular file on the user volume. The retained logs identify
the exit signal but supply no daemon assertion or termination reason explaining
it. The interactive candidate with the restored job remains experimental.

#### Stock crash report from the existing user environment

On 2026-11-24, `native-144` used the same kernel, loader, activation job
and user volume as `native-141`. Its temporary helper included the original
`com.apple.ReportCrash` and `com.apple.osanalytics.osanalyticshelper` launch
jobs from the matching system image. The usual USB helper omits these jobs.
ReportCrash started and produced a `mobileactivationd` report (IPS type
309). A reader running as `mobile` obtained its termination summary.

`native-145` read the saved report using the working helper plus the reader.
It found two startup frames in `mobileactivationd` followed by `dyld`.
The report classified the termination as `SIGNAL`, code 5, with
`EXC_BREAKPOINT / SIGTRAP`. The summary did not identify a missing library,
access error or particular failing operation. The UIK errors seen in the
RAM-only runs remain a separate observation. Both runs returned to stock Android.

These checks restored crash reporting for a diagnostic boot. Official
activation and Developer Mode remain unavailable on this configuration.
Only the diagnostic summary is recorded here. [Apple's IPS format reference](https://developer.apple.com/documentation/xcode/interpreting-the-json-format-of-a-crash-report)

### Reading logs over the existing pairing

The [`existing-pair`](experimental/native-usb/host/existing-pair.c) host tool takes
the device's native USB identifier from usbmux. Use `info 0` for metadata or
a new output file and a duration in seconds for syslog. The tool uses
`StartSession` with the existing record and has no pairing creation path.

## Temporary-image result, 2026-11-17

The Xiaomi Mi 10 reached the iOS 16.5 home screen with a temporary UEFI
boot image. After UEFI released the DWC3 controller, the native Apple USB
device stack enumerated on the Mac. The user saw the system trust prompt
and tapped **Trust**. A subsequent encrypted lockdown session returned
success and read these values:

| Field | Observed value |
|---|---|
| `ProductVersion` | `16.5` |
| `ProductType` | `iPhone10,3` |
| `HardwareModel` | `D22AP` |

i4Tools 9.12 moved from its trust-timeout screen to the connected device
information page. Its device-details window showed **iPhone X**,
**iPhone10,3 (A1865)**, and **16.5 (20F66)**. These are the identity
values reported by the iOS image; the hardware remains a Xiaomi Mi 10.
The app still reported **not activated**. Pairing does not establish
Apple activation, iCloud, App Store, or Weather service availability.
Apple-model specifications displayed by i4Tools, such as the A11 CPU and
4 GB storage label, are not reliable descriptions of this Xiaomi device.

A second boot through Android reused the saved pairing without another
Trust action. An encrypted session successfully started and connected to
`com.apple.syslog_relay`. A 20-second capture received **737,280 bytes
(720 KiB), 4,988 newline-delimited lines**, including SpringBoard,
lockdownd, backboardd, and kernel records. This is a native iOS USB log
service, separate from the loader's Fastboot log mailbox. Developer Mode
settings were not changed in either test. The photo-access test below
extended capture to 150 seconds; longer sessions and all log categories
have not been verified.

The test used `fastboot boot` for the temporary UEFI image and retained
the iOS data volume in `darwin`. It did not flash Android, GPT, or any boot
partition. The session flushed the iOS data volume successfully and
returned to stock MIUI 14. This result is from the isolated USB test
build; native USB has not yet been integrated into the normal device
build or validated alongside cellular calls, SMS, and data.

## AFC and i4Tools photo export, 2026-11-17

Test case `native-14` reused the paired temporary kernel and no-modem
helper. The phone reached the home screen and established encrypted
lockdown sessions without another Trust action. No USB, entitlement, or
activation changes were needed for file access.

| Check | Observed result |
|---|---|
| Start and connect to `com.apple.afc` | Both returned success |
| Read `/DCIM` and `/DCIM/100APPLE` | Directory listing succeeded; one existing HEIC photo was present |
| i4Tools **Photos** page | Blocked by the **device not activated** dialog; selected **do not activate now** |
| i4Tools **More → File Management** | Opened `/DCIM/100APPLE`, selected the photo, and exported it to the Mac |
| Export integrity | 280,668 bytes; byte-for-byte and SHA-256 match with an independent read-only AFC download |
| Image decode | ImageIO decoded the exported HEIC successfully at 4032 × 3024 |
| Concurrent native syslog | 150-second capture: 6,021,120 bytes and 37,531 newline-delimited lines |
| Return to Android | iOS data flush returned `errno=0`; stock MIUI 14 reported `sys.boot_completed=1`, device `umi` |

The file-management route proves photo-file access and export through
i4Tools, but does **not** establish that its album browser, album grouping,
or thumbnail service works. Its Photos page stops at the activation check.
The isolated helper still omits the crashing MobileActivation daemon and
reports the actual unactivated state. AFC export does not require changing
that state or replacing the saved pairing.

For this temporary build, access existing camera files through
**More → File Management → `/DCIM/100APPLE` → Export**. The next separate
compatibility issue is MobileActivation and the Photos-page gate; do not
classify that UI restriction as a failed DWC3 transfer or an AFC crash.
The `XPC_ERROR_CONNECTION_INVALID` messages following afcd check-in
occurred alongside successful reads and export, so those messages alone
are not evidence of a failed transfer.

This session used `fastboot boot`, with no writes to Android partitions,
GPT, or boot partitions. The exported photo, independent AFC copy, image
decode checker, and raw USB logs remain in the local test workspace,
with results under `native-14` and `photo-export`, outside Git. The phone
was returned to stock Android after collection.

## Why the previous images went black

The small USB helper disabled the SDX55 startup arguments but retained a
CommCenter launch job whose executable was `cc-check`. That diagnostic
waits for `AppleIPAppender` and `AppleBaseband` before executing the real
CommCenter. Its launch job already reserves the CommCenter Mach service
names while it waits.

With the modem disabled, neither driver appeared. The check timed out
with `appender=0 baseband=0`, exited, and was started again by pending
requests. SpringBoard synchronously queried
`STTelephonyStateProvider` on its internal queue and never completed
startup. The rendered framebuffer was black before native USB took
ownership, which separated the display symptom from the USB handoff.

For this no-modem test helper, remove the CommCenter diagnostic job and
the two modem-only network/baseband checks from both the staging tree
and its manifest. Restore the original SpringBoard methods; returning
empty values from individual telephony accessors only moved the wait
to the next accessor. With the coherent no-modem configuration,
SpringBoard finished startup in **6.60 seconds**, the 35-, 60-, and
76-second framebuffer captures showed the home screen, and repeated
main-thread samples showed the normal UIKit event loop.

This omission belongs only to the isolated no-modem USB helper. The
normal cellular build still needs its working CommCenter/SDX55 path.

## Why pairing returned InvalidResponse

The stock `lockdownd` signing data includes the entitlement required by
`remotepairingdeviced`. Mini-AMFI did not construct an `OSEntitlements`
object, so `CS_OPS_ENTITLEMENTS_BLOB` did not expose that embedded XML to
the receiving service.

The experimental kernel reads the target executable's XML through the
existing `csblob_get_entitlements` CodeDirectory-slot validation when
the Mini-AMFI provider is active. The syscall's audit-token, process,
and signature-state checks remain in place. This supplies the existing
entitlement data; it does not replace the user's trust decision.

After that fix, a second wait occurred in MobileActivation. Its daemon
was repeatedly terminating with `SIGTRAP`. The temporary helper omits
that failing launch job, allowing the original pairing code to handle
the service's absence. It does not synthesize an activated state.
The resulting sequence was `PairingDialogResponsePending`, the user's
explicit Trust action, then successful pairing and an encrypted session.

## Remaining checks and integration

### Later transport-loss control, 2026-11-20

The class-A/C restart fixture in `native-62` passed file recovery but lost
native USB shortly after enumeration. An exact rerun of the preceding v12
kernel/helper (`native-63`) reproduced that loss, so it was not specific to
the new class-C extension. iOS continued running after USB vanished.

Two loader-only controls narrowed the issue to firmware charger-policy
polling during native USB ownership. Suspending all charger queries
(`native-64`) preserved pairing and a 45-second unlocked syslog capture.
Restoring ChargerEx presence/voltage reads while omitting only
`GetChargingAction` (`native-65`) passed 13 paired metadata queries across
120.83 seconds and a 30-second unlocked syslog capture. Locked syslog and
remote restart correctly returned Password protected. After unlock, the
original diagnostics service accepted a normal restart. No pairing records
or native authentication code changed.

The [separately pinned experiment](experimental/native-usb/ownership/README.md)
records the controls, source patch and battery-telemetry limitations. The
exact firmware side effect is not traced. Latest-kernel reconnect and sustained
logging checks then passed in `native-66`: the v13 A/C fixture recovered all
three original file hashes; a 180-second log stream continued across lock and
unlock, and physical unplug/replug restored the existing pairing plus a further
30-second capture. Native diagnostics accepted normal restart. This is still
an isolated no-modem image, not a normal cellular-build fix or full user-volume
encryption.

The fix was committed separately as `5b444d9`. Current passcode/data-volume
readiness and the remaining 80 GiB integration work are tracked in
[ENCRYPTION-PLAN.md](ENCRYPTION-PLAN.md).

### Normal-build work

1. Integrate the DWC3/native-stack changes and the entitlement fallback
   into UMI-specific build inputs, preserving shared upstream templates.
   Remove temporary syscall and thread probes from the release variant.
2. Resolve or explicitly handle the MobileActivation crash separately.
   Keep the stock trust decision and report actual activation state.
3. Re-test native USB with the normal SDX55, audio, and sensor configuration,
   including first-boot display, reconnect, sustained log capture, and
   return to Android. The isolated USB test does not cover those regressions.

Local evidence is archived under test case `native-12`: pre-handoff
framebuffers and stacks, the final firmware log, the sanitized pending
pair response, and the sanitized successful paired-session metadata.
Case `native-13` contains the reboot/pairing reuse test and the native USB
syslog capture. Case `native-14` adds the AFC directory checks, photo export,
and 150-second capture. The logging client uses the
[libimobiledevice syslog relay interface](https://github.com/libimobiledevice/libimobiledevice/blob/master/include/libimobiledevice/syslog_relay.h)
from the installed i4Tools libraries and saves raw output locally with
owner-only permissions.
Raw device logs, pairing records, certificates, firmware, and generated
Apple binaries are excluded from Git.
