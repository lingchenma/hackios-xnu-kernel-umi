# HakiOS

English · [中文](README.zh.md) · [Українська](README.uk.md)

**Apple's open-source Darwin kernel (XNU, xnu-8796.121.2) on Android phones with a Qualcomm SoC**, the way Android is Linux on
phones: a boot loader of its own, drivers of its own, a configuration system and a version of its own. The same kernel runs in
QEMU with nothing of Apple's and nothing of any phone's (`make qemu-open`).

**Documentation: [docs/](docs/index.md)**, also on the project's website (`hakios-web`). Start with [Getting started](docs/getting-started/index.md), [Port a device](docs/porting/index.md) or the
[Architecture](docs/concepts/architecture.md).

## What works

| | POCO X5 Pro 5G (`redwood`) | QEMU `virt` |
|---|---|---|
| Lock screen, home screen, Control Center, the stock apps | yes | yes (slow: the CPU is emulated) |
| Touch, multitouch, buttons | yes | yes |
| All 8 CPU cores, the big one at 2.4 GHz | yes | no |
| GPU rendering on Adreno (OpenGL ES through Mesa) | yes | no |
| Speakers, microphone, the battery's level | yes | sound only |
| Wi-Fi, cameras, vibration | yes | network only |
| `/private/var` kept across reboots, Sileo, SSH | yes | no |
| Metal | partly: a device Metal loads; buffers and libraries; nothing drawn yet | partly |
| Cellular | partly: the modem is up, the SIM bound, the network seen; no registration yet | no |
| Bluetooth, charging under this kernel, Apple's services | no | no |

Every part, as each device's own `device.conf` records it: [Devices](docs/devices/index.md). The rows about the lock screen and the
apps describe what happens when you add layer 2 below yourself.

The Xiaomi Mi 10 (UMI) port is maintained in [devices/xiaomi-mi-10/](devices/xiaomi-mi-10/README.md), with device-specific drivers and build overlays.
Its status follows.

## Xiaomi Mi 10 (UMI, Snapdragon 865): status

These features were checked in RAM sessions on the phone (`fastboot boot`). A reboot returns
the phone to Android. Hardware, cellular (calls, data, SMS, and No-SIM state), Bluetooth, charging,
CPU thermal scaling, lock-screen passcode, native USB, and Screen Time updates are current through **2026-11-28**; standby and display-off thermals through **2026-12-05**. The default boot arguments are
[`devices/xiaomi-mi-10/boot.args`](devices/xiaomi-mi-10/boot.args); building and running are described in
[devices/xiaomi-mi-10/README.md](devices/xiaomi-mi-10/README.md).

### Working on the phone

| Area | Boot arguments | Notes |
|---|---|---|
| iOS 16.5 user space: lock screen, home screen, stock apps, Simplified Chinese resources | — | layer 2, built from your own IPSW |
| Settings → Screen Time | — | Opens without hanging (`37cc672`) and persists new usage reports (`3330b49`): on 2026-11-28 `umi-st-v15.img` backfilled 12 reports and recorded incremental `Successfully persisted usage` cycles with zero `com.apple.siri.context` Code 7 errors. [Earlier repair](devices/xiaomi-mi-10/README.md#screen-time-and-wallpaper-storage) · [Current investigation](devices/xiaomi-mi-10/README.md#hardware-usb-regression) |
| Home screen idle | `cpufreq=2` | The UMI build omits `vmd` and enables demand-based EPSS scaling (`cpufreq=2`) with battery warm limits (`>= 43 °C`). On `umi-cpu-fix1`, idle clocks dropped to `787/940/1190 MHz` (`57.0–58.5 °C`, `0` heavy throttles vs `62.0–79.5 °C` and `36–53` throttles under `cpufreq=1`). Since 2026-12-05 the GPU and memory vote also follow demand and the display-off state lowers the clocks: `44.2–46.9 °C` on an idle screen, `43.0–45.7 °C` with the display off ([standby measurements](devices/xiaomi-mi-10/README.md#locked--display-off-standby-heat)). [Thermal comparison](devices/xiaomi-mi-10/README.md#home-screen-idle-heat) · [Latest measurements](devices/xiaomi-mi-10/README.md#hardware-usb-regression) |
| Touch screen (FTS), multitouch, power and volume keys | `umi_touch=1 umi_keys=1` | |
| All eight CPU cores at their frequencies | `cpus=8 cpufreq=2` | `bootcpu=7 cpus=7` instead, to fetch live logs over USB (`cpufreq=1` remains available for fixed full-table clocks) |
| GPU rendering on the Adreno 650 (OpenGL ES through Mesa) | `gpu=1` | scaled by load between 305 and 587 MHz, the stock maximum (`adreno_dcvs=0`: fixed) |
| AMOLED brightness | — | DSI DCS `0x51`, with backboardd hooks |
| Speakers and microphone | `adsp=1 adsp_umi=1 sound=4 mic=4` | through the audio DSP |
| PM8150B fuel gauge, battery indicator and SMB5 charging | `battery=1` | v7 reported 18% on both Android and iOS. `v12fix`/`v12final` raised SMB5 ICL on a 3.0 A Type-C Mac link and re-ran AICL (`3000/1700/1700 mA`, `+445` to `+733 mA`, `charging=1`), and the 2026-11-28 fix re-runs AICL if `oem pair-usb` collapses `ICL(settled)` back to `500 mA` (`umi-cpu-fix1` recovered to `3000/1350/1350 mA`, `aicl=0x41`, `+397` to `+436 mA`). [Physical results](devices/xiaomi-mi-10/README.md#umi-battery-device-test) |
| Vibration | `umi_haptic=5` | |
| Flashlight | `torch=3` | channel 0 only, 125 mA at most, off after 30 s or at 45 °C ([FLASHLIGHT.md](devices/xiaomi-mi-10/FLASHLIGHT.md)) |
| **Wi-Fi** (QCA6390 over PCIe/MHI): scanning, joining, browsing | `wifi=1` | **fixed 2026-11-07**, see below |
| **Compass** (ak0991x magnetometer behind the sensor DSP, SLPI) | `slpi=1 slpi_attach=1` | **working 2026-11-07**; limits below |
| **SDX55 cellular data** | `UMI_CELLULAR=1` | Mobile data, network name, signal bars, and cellular data controls verified in RAM sessions. [Build and run](devices/xiaomi-mi-10/README.md#sdx55-mobile-data-ram-test) |
| **SDX55 carrier SMS** | `UMI_CELLULAR=1 UMI_VOICE=1`, built with `UMI_GPS=1 UMI_SMS=1` | Stock Messages sent a text over IMS and displayed the carrier's multipart reply. [Setup and validation](devices/xiaomi-mi-10/README.md#sdx55-carrier-sms-in-messages) |
| Models with up to 8 GiB of memory | — | |

### Partly working or experimental

| Area | State | What is missing |
|---|---|---|
| Rear camera (S5KHMX, `cam=5`) | real preview and photos saved to the library; 3008×2256 RAW10 source, AK7377 contrast focus in a conservative, uncalibrated range | front camera (S5K3T2) and the other rear modules; calibrated focus; a separately confirmed save-and-reopen of full-resolution photos ([CAMERA.md](devices/xiaomi-mi-10/CAMERA.md)). `cam=5` is not yet in the committed `boot.args` |
| Metal (`metal=1`) | native buffers, command queues and blits verified; an AIR shader executed on the Adreno 650 in an isolated test | a render pipeline and a Metal compositor: the home screen stays on OpenGL ES ([METAL.md](devices/xiaomi-mi-10/METAL.md)) |
| Bluetooth (QCA6390 over H4, `umi_bt=1`) | Device discovery in Settings confirmed on v9 (`31726b4`) by the user and twice in the phone log (`Discovered device`). | Running as UID/GID 501, the daemon still gets `EACCES` on `Library` (owner `-2`, mode `000`) and skips some unpaired devices; switching Bluetooth off still exits with `SIGSEGV` before restart. Pairing and audio remain unverified. [Device findings](devices/xiaomi-mi-10/README.md#第九版蓝牙搜索实机记录) |
| Compass accuracy | the dial follows the phone; hard iron is calibrated by one closed flat turn | the mapping of the sensor's X/Y axes to the phone's frame still needs correcting; without the SLPI fused orientation the heading assumes the phone lies flat |
| SDX55 cellular calls | Outgoing calls from the Phone keypad and Recents, the system call screen, speaker switching, and hangup verified on iOS 16.5 | In-call keypad (DTMF) is pending. Incoming calls and microphone mute still need hardware verification. [Call setup and validation](devices/xiaomi-mi-10/README.md#sdx55-outbound-call-ram-test) |
| Native CommCenter on SDX55 | Reads SIM readiness, the serving operator, and the active IPv4 Internet session as PDP 0 on `en1`. Disconnect, reconnect, calls, SMS, and browsing passed on the RAM test image. | The SDX55 driver owns session start and stop. [Scope and validation](devices/xiaomi-mi-10/README.md#native-commcenter-ram-test) |

The 2026-11-17 native USB test completed the system trust prompt, reused
pairing across a reboot, and captured 720 KiB of iOS logs in 20 seconds.
i4Tools displayed iPhone X and iOS 16.5 (20F66). A follow-up exported an
existing HEIC photo through i4Tools File Management; its bytes matched a
read-only AFC download and ImageIO decoded it successfully. The Photos
page still stops at the unactivated-device dialog. This temporary build
isolates USB from the modem; normal-build integration and cellular regression
tests remain pending. [USB pairing findings](devices/xiaomi-mi-10/USB-PAIRING.md).

On 2026-11-21, the temporary USB test waited for the first iOS unlock before
handing the controller from UEFI to iOS. The Mac reused the saved trust record
to read iOS 16.5 and `iPhone10,3` and capture 60 seconds of native system logs
(1,449,984 bytes, 9,023 lines). The pairing record was unchanged, and the phone
returned to stock Android. The cause of the USB drop before first unlock is
still unknown. [USB handoff comparison](devices/xiaomi-mi-10/USB-PAIRING.md#handoff-after-first-unlock-2026-11-21).

On 2026-11-25, a temporary Mi 10 image restored the hardware configuration removed for isolated passcode and USB tests. With both SIM slots empty, the phone displayed its lock-screen wallpaper, accepted the existing passcode, showed Location Services in Settings and reused its USB pairing. [Per-device results and remaining tests](devices/xiaomi-mi-10/README.md#hardware-usb-regression)

### Lock-screen passcode and data protection

The temporary iOS build saves the native lock-screen passcode across reboots,
requires it again after locking, and rejects an incorrect entry. Separate
experiments verified class A/C file access on a 16 MiB encrypted HFS volume,
password changes with recovery after a process exit, persistent retry counts,
and transactional conversion of known synthetic keychain entries.

On 2026-11-22, `native-119/120` verified shared failure accounting, retry
waiting, and recovery across an Android reboot on an independent 8 MiB HFSX
fixture. These backend checks passed, but the synthetic UI did not: its volatile
user directory and alphanumeric test credentials are not the normal lock-screen
environment. `native-124` used the unchanged earlier image with existing user
data; the user confirmed normal wallpaper and native passcode input. Failed
display experiments were withdrawn, and shared retry remains experimental.

Backend fixture packaging now excludes SpringBoard, PosterBoard and UI input
jobs by default. Normal lock-screen/USB acceptance must use a separate image
with the established user environment. Live password-service integration,
keychain migration, remaining protection classes and user-volume encryption
remain open. See the [encryption progress and plan](devices/xiaomi-mi-10/ENCRYPTION-PLAN.md).

As of 2026-11-24, tests on the phone's isolated volume cover both sides of a
passcode change. A failed save preserves the original passcode. If the service
exits after the new record is committed but before it replies, the new passcode
works after service restart. A subsequent device reboot confirmed that the new
passcode still works, the old one is rejected, and the original test item remains readable. The fixture still rejects passcode removal. Four acceptance
stages remain for daily use. The paired USB session works; iOS blocks Developer Mode because the device reports that it is unactivated.
[Current results and acceptance criteria](devices/xiaomi-mi-10/README.md#锁屏密码进度与剩余步骤)

### Storage validation

The single-slot UMI menu selected iOS 16.5 from RAM and reached the home
screen. Directly selecting Android and simulating an early iOS startup
failure both returned to stock Android. See the
[temporary boot menu test results](devices/xiaomi-mi-10/uefi/README.md#temporary-single-slot-menu).

On 2026-11-15, a temporary UMI UEFI loaded the phone's own UFS driver and read
the primary and backup GPT headers and entry arrays on all six logical units.
Both sets of CRCs matched Android. SHA-256 hashes of all 12 GPT regions matched
before and after the test, and the phone returned to Android. See the
[read-only UFS survey](devices/xiaomi-mi-10/uefi/README.md#read-only-ufs-survey).

On the same device, a separate RAM-boot comparison reproduced an Android F2FS
shrink failure when live blocks occupied the tail. The patched kernel shrank
the 512 MiB encrypted fixture to 384 MiB, remounted it and verified all eight
test files. Restoring the pre-shrink ciphertext image also passed its whole
image and file hash checks. On native UFS LUN 4, a separate `62 MiB → 54 MiB`
fixture passed tail relocation, exact ciphertext restoration and a read-only
remount after reboot using freshly exported hardware-wrapped keys. All three
file hashes matched, and the test range returned to its original all-zero
state. See the [native UFS F2FS test results](devices/xiaomi-mi-10/README.md#native-ufs-f2fs-shrink-and-restore).

On stock Android, the vendor `FBE_ICE` tag let Keymaster export a temporary
wrapped form of a TEE-generated test key without rollback resistance. Read-only
UFS mappings reproduced all 256 sampled sectors with the same key and gave
different results in all 256 sectors with a different key. The known-key
import and export also worked through the vendor HAL. The software AES-XTS
control matched all 256 sectors, while the UFS inline result matched zero.
See the
[wrapped-key test results](devices/xiaomi-mi-10/README.md#hardware-wrapped-keys).

### Not yet

- The other sensors behind the sensor DSP (accelerometer, gyroscope, light, proximity, pressure): the DSP reads their registry,
  but nothing is given to iOS yet, so there is no auto-rotation and no level.
- Apple's services: not supported and not a goal.

### Fixed recently

| Date | Problem | Cause | Fix | Commit |
|---|---|---|---|---|
| 2026-12-06 | Install services kept failing in daily iOS: `installcoordinationd` exited every 10 s with `Code=45`, `installd` logged "Failed to create directory … Code=45" at every start, the installation helper could not create the per-user data directory; every APFS volume of a container reported the same volume UUID | `/private/var` is an HFS volume without content protection, so the kernel answers `fcntl` get/set protection class with `ENOTSUP`, which these services treat as fatal; the shared-cache frameworks reach `fcntl` through branch islands that dyld's interposing does not touch. The APFS driver filled `f_uuid` with the container's UUID | New `umi_installcoordination.c`, injected into `installcoordinationd`, `installd` and the installation helper: a protection-class request failing with `ENOTSUP` on the HFS `/private/var` succeeds (class D when read), and the four frameworks' `fcntl` islands are re-aimed at the wrapper after a word-for-word check (through the interposed GOT slot when out of adrp range); `systemgroup-repair` also fixes `lsd.iconscache`, `installationhelperlogs`, `/private/var/db/lsd` and `/private/var/installd`; the APFS driver reports each volume's own UUID. On the device the install-related `Code=45` and `iconservicesagent`'s `Code=513` are gone; the new boot-menu image `0bb824a6…` is on the boot partition and was verified by starting iOS from the menu | this commit |
| 2026-12-05 | The phone stayed hot in standby and with the display off (`57–61 °C` either way on `umi-cpu-fix1`) | iOS turns the display off with CoreBrightness's backlight factor, which had no path here: the AMOLED kept its brightness, `cpufreq=2` kept its `800/1000/1200 MHz` floor and the RPMh memory vote stayed at the maximum `16383`; the Adreno 650 was fixed at `587 MHz` | backboardd reports `kern.hakios.display_on`; display off darkens the panel (DCS `0x51` = 0), drops the CPU floor and caps `1200/1400/1400 MHz`; the GPU scales `305–587 MHz` from its busy time every 100 ms; the memory vote is `16383` only while the display is on and the GPU or CPU is busy, `1024` otherwise. Measured: `44.2–46.9 °C` idle with the screen on (full vote 8% of the time), `45.7→43.0 °C` and `300/710/844 MHz` after 7 min display off. In the daily `run.sh ios` image | `32ca205` |
| 2026-11-29 | Settings **About** (~4 GB) and **iPhone Storage** (~2.89 GB) disagreed and `MobileGestalt` `TotalDiskCapacity` returned `-1` (`Purgeable` also read `0 KB` in `cap1`; persistent `SystemGroup` containers hit `Code=13` `Permission denied`) | `hakios.ufs.c` did not publish an IOKit `disk0` service with `"Size"` for `NANDSize()`, while `StorageData.framework` (`STStorageDiskMonitor`) queried `/` (`system.apfs` ~2.89 GB) instead of `/private/var` (`/dev/ufs_data`, `73,014,444,032` B); additionally `-[STStorageDiskMonitor updateDiskSpace]` returns `void` (so `cap1` lost `_purgeableBytes`), and HFS entries under `/private/var/containers/Shared/SystemGroup/*` retained `-2/-2` / `mode 000` or root-only ownership blocking `installcoordinationd`, `AssetCacheLocatorService`, `analyticsd`, and `bluetoothd` | Registered minimal `disk0` (`"BSD Name"="disk0"`, 64-bit `"Size"`) via `hakios_register_disk0()` / `hakios_ufs_register_disk0()` (`devices/xiaomi-mi-10/overlays/xnu/hakios.ufs-disk0.patch`) and added `devices/xiaomi-mi-10/overlays/userland/src/umi_storage_settings.m` in `lib/umi-gps-ui.dylib` redirecting `STStorageDiskMonitor` & `PSGAboutDataSource` to `/private/var`. `umi-battery-cap1.img` (`55a36ec0...`) verified on Mi 10 (`TotalDiskCapacity = 73014444032`, About `73 GB` / `71.41 GB`, iPhone Storage `2.14 GB of 73 GB`). Also added `Purgeable` `void`-return preservation (`_storageSpace` / `_purgeableBytes`) and pre-`launchd` `/redwood/bin/systemgroup-repair` (`devices/xiaomi-mi-10/experimental/native-usb/tools/systemgroup-repair.c`, `build-hardware-profile.py`) in `umi-battery-cap2.img` (`b3997695...`): build & 25/25 host tests pass, pending live-device boot check for `cap2` | this commit |
| 2026-11-29 | iOS Shut Down ended on the `"the session is over"` loader screen instead of turning the phone off (requiring a host/long-press power reset) | `halt_all_cpus(boolean_t reboot)` in `osfmk/arm64/machine_routines.c` ignored `reboot == FALSE` and called `loader_return()` -> `loader_jump(0, 0)`, and the UEFI loader always painted `"the session is over; the phone is in the loader."` after `hc_take_back()` instead of issuing `EfiResetShutdown` | Added `loader_poweroff()` with atomic `loader_poweroff_requested` in `xnu/files/osfmk/arm64/loader_return.c`, called it when `!reboot` in `halt_all_cpus()` (`xnu/hakios.patch`) so `loader_jump()` passes reason `3` across SMP master handoff after quiescing hardware, and handled `loader_ctx[CTX_REASON] == 3` in `devices/xiaomi-mi-10/loader/loader.c` and `devices/xiaomi-mi-10/experimental/native-usb/patches/loader-hardware-cmdline.patch` by calling `ST->rt->reset_system(2 /* EfiResetShutdown */, 0, 0, NULL)` with `psci_call(0x84000008u, 0, 0, 0)` fallback (Restart / `oem stop` / panic keep reason `0` and loader log return). Verified 25/25 host tests, `umi-battery-poweroff1.img` build (`sha256: 0f4bf513...`), and real Mi 10 hardware shutdown | `1cd6b17` |
| 2026-11-28 | With a physical SIM inserted on the merged `hardware-usb` build, modem found signal (`5G NR`) but cellular browsing, SMS, and calls could fail / drop out (`ETIMEDOUT`/`ENETUNREACH` or torn-down session) | `sdx55_run_data_call` in `umi_pcie2.c` only retried `seconds == 0` when `present_mask == 0`, so transient registration timeouts, WDA/WDS setup failures, hot-plug re-enumeration, or WDS bearer errors (`ENETDOWN`) exited the session and called `umi_commcenter_stop()`, `sdx55_voice_finish()`, and `sdx55_sms_finish()`; additionally `sdx55_voice_begin()` left stale poll/IMS deadlines and `sdx55_sms_finish()`/`announce()` could keep stale `subscription` state | Isolated transient registration/WDA/WDS failures and `sdx55_data_bearer` drops in `umi_pcie2.c` interactive mode (`seconds == 0`) so voice, SMS, and `CommCenter` remain alive across bearer retries (re-entering UIM wait only if SIM is removed); cleared `poll_after`/`ims_after` in `sdx55_voice_begin()`, reset `sms_worker.subscription` on announce/finish, mirrored SDX55/Phone/Settings diagnostics to kernel `printf`/`os_log`, and added `interactive_hotplug_and_wds_recovery()` to `test-sdx55-data-call.py`. Verified 22/22 host tests and on Mi 10 (`umi-battery-cell-fix1.img`, `en1` DNS/HTTP 200, IMS `registration=2 voice=2`, user confirmed calling, browsing, and SMS working) | `f4efae5` |
| 2026-11-28 | Severe overheating (`62.0–79.5 °C`, `36–53` heavy throttles) and `-812` to `-1256 mA` battery drain under iOS even when idle | Per-core/task profiling (`umi-cpu-diag1`) showed idle 7-core load was only 3.0%–5.7% (`sum=21%–40%`), but `cpufreq=1` pinned all clusters at `1804/2419/2841 MHz`; additionally `oem pair-usb` collapsed SMB5 settled ICL to `500 mA` (`aicl=0`) while `0x70` stayed at `3000 mA` | Enabled demand-based EPSS scaling `cpufreq=2` with `>= 43 °C` battery warm caps (`umi_cpu_policy.h`, `hakios.cpufreq.c`, `hakios.thermal.c`, `loader.c`, `boot.args`, `build-hardware-profile.py`) and updated `umi_smb5_update_icl()` to rerun AICL when `target_ma > 500`, `settled_ma <= 500`, and `!(aicl_status & 0x01)`; `umi-cpu-fix1` stayed at `787/940/1190 MHz` idle, `57.0–58.5 °C` (`0` throttles, `67.1 °C` touch peak), and recovered `ICL=1350 mA` (`+397` to `+436 mA`) | `e9d9fd3` |
| 2026-11-28 | With no SIM inserted, status bar showed searching bars / "No Service" (and reverted after 60 s), and Control Center cellular toggle stayed interactive | `umi_commcenter_boot.c` bailed out when `AppleBaseband` was published after `CommCenter` launch; `umi_cell_settings.m` lacked `STTelephonyStateProvider` / `SBStatusBarStateAggregator` No-SIM handling and used wrong registration enum; `umi_pcie2.c` tore down `cell_view.active` after the 60 s registration timeout because empty SDX55 slots report `card_state == 2` (`ETIMEDOUT`) | Polled `sdx55_online()` in `attach_running_modem` and installed `umi_commcenter_install_state_bridge()` eagerly; mapped No SIM cleanly across `CommCenter`, `STTelephonyStateProvider` (`kCTSIMSupportSIMStatusNotInserted`, `notRegistered=3`), status bar (`"No SIM"` / `"无SIM卡"`, signal bars hidden), Control Center (inoperative/disabled), and Settings; kept `cell_view` active in `umi_pcie2.c` when `seconds == 0` and `present_mask == 0`. `umi-cell-v21.img` passed 120 s paired syslog capture past the 60 s window with zero regressions | `bd79939` |
| 2026-11-28 | Lock-screen passcode change and removal on persistent storage (`passcode-v16`) | Native passcode change/removal needed full transaction, item-key, and reboot persistence handling across `umi_aks_state.h`, `umi_aks_crypto.h`, `item-keys.c`, `UmiAksNative.h`, and `ui-controller.c` | Completed passcode change and passcode removal flow (full-volume `/private/var` `CPROTECT` encryption remains off pending [ENCRYPTION-PLAN.md](devices/xiaomi-mi-10/ENCRYPTION-PLAN.md)); verified via host ASan/UBSan tests and Mi 10 cross-reboot testing | previous commit |
| 2026-11-28 | Screen Time opened historic data but failed to record new app usage (`Cannot persist usage`) | `coreduetd` recorded events, but `UsageTrackingAgent` -> `Categories` -> `ContextKit` (`ContextService`) failed web-domain categorization with `com.apple.siri.context` Code 7 (`No effective index path` / missing Lucene asset), aborting `STFetchUsageOperation` | Added `umi_usagetracking.m` (`lib/umi-usagetracking.dylib` injected into `UsageTrackingAgent`) to fall back to `Other` (`DH1009`) only when `ContextKit` returns `com.apple.siri.context` or XPC 4099; `umi-st-v15.img` backfilled 12 reports and logged `Successfully persisted usage` with zero Code 7 errors | `3330b49` |
| 2026-11-28 | Paired native USB (`0x05ac:0x12a8`) dropped intermittently while awake (`0xe00002ed` / hardware link lost) | `usb-diag1` captured `DWC3 GCTL=0x102000` (`DSBLCLKGTNG=0`) before `USB30_PRIM` (`DWC3` + `QSCRATCH`) reverted to POR defaults (`dctl=0xf00000`, `hs=0x10000000`, `ss=0`) at 28 s with `XDCI_POWER_OFF` never called; stable runs had `gctl=0x102001` | Updated `UmiDwc3Xdci.cpp`: cleared `HW_CONTROL` alongside `SW_COLLAPSE` in `gdsc()`, forced `GCTL.DSBLCLKGTNG=1`, and added `usbWatchdogThread` to re-initialize clocks/PHY/PIPE and re-enumerate if an unexpected POR reset occurs; `usb-v14` and `st-v15` each passed 180 s syslog + 90 s idle + 30 s syslog with 0 drops | `b3719be` |
| 2026-11-26 | Settings → Screen Time hung on persistent-data boots | `mkjobs.py` stripped `LaunchEvents` from `com.apple.ScreenTimeAgent.plist`; when woken before first unlock (`MKBUserUnlockedSinceBoot() == 0`), `ScreenTimeAgent` waited forever for `com.apple.mobile.keybagd.first_unlock`, blocking `STAdminPersistenceController` and `ScreenTimeWidgetExtension` in `CoreData` XPC | Preserved `LaunchEvents.com.apple.notifyd.matching` on `com.apple.ScreenTimeAgent.plist` in `mkjobs.py` and `build-hardware-profile.py`; verified zero stalls in Settings and widget reloads (new usage persistence still hits `com.apple.siri.context` Code 7) | this commit |
| 2026-11-26 | Battery discharged instead of charging under iOS on a Mac USB-C link (−255 to −1261 mA) | UEFI left `USBIN_CURRENT_LIMIT_CFG_REG` at 500 mA even though the Mac advertised Type-C 3.0 A (`TYPE_C_SNK_STATUS=0x2`), and the observer-only driver never raised ICL | Added HLOS SPMI writes under `hakios_spmi_lock()` in `umi_pm8150b_battery.h` to select ICL from Type-C Rp / APSD, apply `SW_OVERRIDE_HC_MODE`, and rerun AICL; `v12fix`/`v12final` settled at 1700 mA with `+445` to `+733 mA` net battery charge | this commit |
| 2026-11-25 | Settings Bluetooth list stayed empty and cache failed | `Library` inside the Bluetooth group container returned `EACCES` (`000`, owner `-2`); v6 container rebuild was denied with error 55 | Dropped the denied rebuild, added unlocked read-only container diagnostics plus stock on-demand `ReportCrash`; v9 discovered devices in Settings while isolating the `Library` permission failure | `31726b4` |
| 2026-11-25 | Status bar battery percent stuck at boot value 80 and paired USB reported no battery | `battery=1` used the loader cache path without direct PM8150B gauge reporting | Added coherent dual-shadow PM8150B fuel gauge reads published straight to `HakiosBattery`; v7 matched Android at 18% and updated live | this commit |
| 2026-11-07 | Wi-Fi showed as on but found no networks and could not be turned off, in every session since 2026-11-05 | `cbcal_restart_fw` had been set to `false`, so the firmware was not restarted between cold boot calibration (mode 7) and mission mode (mode 0); MHI failed with EIO and ath11k gave up 15 s after its start | `cbcal_restart_fw = true` again: ath11k's power down/up runs UMI's endpoint reset and post-calibration firmware reboot | `2df9ad2` |
| 2026-11-07 | Compass got no data in an ordinary boot | `slpi_attach=1` was missing from `boot.args`, so the sensor DSP's FastRPC session never started | added to `boot.args` | `93596c5` |
| 2026-11-07 | A fresh checkout could not build the kernel | `umi_sensor_registry.inc` was included, but its generator was not in the repository | `tools/embed-sensor-registry.py`, run by `build-kernel.sh` | `93596c5` |
| 2026-11-07 | Hard-iron calibration could be faked by a partial or back-and-forth movement | the center was taken from spans alone | closed-loop calibration: the field must leave its start, travel, enclose area and return | `93596c5` |
| 2026-11-06 | Compass crashed as soon as it opened (SIGSEGV at `0x8`) | a synthesized `CMDeviceMotion` with no internal state | the app's own `CompassTestDeviceMotion`, handed out only through its `CompassMotionManager` | `479e05a` |
| 2026-11-05/06 | The magnetometer never appeared (empty `mag` SUID) | the DSP asked for its persistent registry as a directory that was not served; FastRPC intents ran out at callback 65; QRTR flow control was ignored | apps_std `stat`/`opendir`/`readdir`, the phone's own 187 registry files, the right GLINK channel for `DONE_REUSE`, `RESUME_TX`, the SNS stream subscription | `866d151`, `e70070a`, `479e05a` |
| 2026-10-29 | Flashlight unavailable in a normal boot | `torch=3` missing from the profile | added | `818e0fc` |
| 2026-10-29 | Brightness, battery | — | DSI DCS `0x51`; battery indicator and UEFI charger protocol | `3343a83`, `77fa050` |

### Known problems

1. **Scrolling skips and freezes.** The display copy now uses the whole safe DMA idle interval and sleeps through the active scan
   (`403e230`), but scrolling still stutters. Open.
2. **The loader's USB link can stop.** After a long session, or after a Restart / panic / `oem stop` returns to the loader ("the session is over"; normal iOS Shut Down now powers off directly without staying in the loader),
   `fastboot devices` still lists the phone while every command fails with `Write to device failed (no link)`; the host can then
   neither fetch logs nor reboot it. The 2.6 GB system image upload also fails now and then (`xl: upload failed`) and leaves the
   phone in the loader. In both cases hold the power button for about 15 seconds. `loader_reboot_after=1` makes the loader reboot
   to Android by itself 60 seconds after the kernel returns (with a hardware watchdog behind it); this change is still in the working
   tree, not committed, and it does not cover a failed upload.
3. **Live logs stop during long sessions.** The phone keeps running, but the host's periodic log fetch over USB stops; the host then
   reports a hang although the session was fine.
4. **Compass limits**: axis mapping and tilt, above; the calibration needs one full flat turn after every boot.
5. **Camera limits**: above.

### Next

1. Commit the loader's autonomous recovery and extend it to a failed upload and to an idle loader, so a session can run unattended.
2. Correct the compass's axis mapping; give iOS the accelerometer for tilt compensation, the level and auto-rotation.
3. Bluetooth pairing and audio.
4. The scrolling performance of the display path.
5. The front camera, calibrated focus, and `cam=5` in the committed defaults.

## The three layers

1. **The open core**: the kernel port, the loader, the drivers, the tools. All source, in these repositories.
2. **What you put on top**: the kernel can start a user space that you supply. It was built so that it can start the iOS 16.5
   user space, which you lay out yourself from files you download from Apple; nothing of it is shipped, and nothing is
   circumvented to get it. Whether you may do that, and whether you want to, is your decision.
3. **Apple's services** (activation, Apple ID, iCloud, the App Store): not supported and not a goal.

By default the loader goes into RAM through `fastboot boot`, the system lives in RAM for a session, and a reboot brings the phone
back to its own Android. The one thing written by default is the loader's own log (a few KB) to the `logdump` partition; with
`ufs_write=1` the kernel writes only to a partition `darwin` that you create yourself. This is a research bench, not a ROM.

## Quick start

```sh
git clone https://github.com/oosexgang/hakios.git hakios
cd hakios
make doctor           # what this machine lacks, and what to do
make qemu-open        # the open kernel in QEMU: nothing of Apple's, nothing of a phone's
```

iOS in QEMU (Linux, 12 GB of disk, Apple's IPSW downloaded for you), and a session on the phone:
[QEMU](docs/getting-started/qemu.md), [On the phone](docs/getting-started/phone.md).

```sh
make redwood_defconfig   # the phone's configuration: the common kernel + the SC7280's + the phone's own
make kernel              # the kernel with the drivers that configuration builds
make phone SECS=600      # a 10-minute session on the phone, in RAM
```

The Xiaomi Mi 10 is built and run with its device directory's scripts:

```sh
devices/xiaomi-mi-10/build-wifi.sh          # the Wi-Fi driver object (ath11k.o)
devices/xiaomi-mi-10/build-kernel.sh -j8 -k # the kernel (and the SLPI registry table)
devices/xiaomi-mi-10/build-loader.sh
devices/xiaomi-mi-10/build-userland.sh
devices/xiaomi-mi-10/run.sh ramdisk         # upload the system image (it stays in the phone's RAM)
XL_SECS=600 devices/xiaomi-mi-10/run.sh run # a 10-minute session
```

## Repositories: common, SoC, device, UEFI

| Repository | What |
|---|---|
| [hakios](https://github.com/oosexgang/hakios) | **common**: the kernel port, every common driver, the loader, user space, the tools, this documentation, and `devices/qemu` |
| [hakios-sm7325](https://github.com/oosexgang/hakios-sm7325) | POCO X5 Pro 5G: its defconfig, status, UEFI platform, firmware script, and its SoC's layer (`soc/`: the Qualcomm SC7280 family) |
| [hakios-uefi](https://github.com/oosexgang/hakios-uefi) | HakiOS's UEFI: Mu-Silicium with HakiOS's boot path, banner and name |

`devices/manifest.conf` in the common repository names each one and the revision it is at; `tools/hakios-device.py sync` clones them
into `devices/` and `uefi/`. One repository per device: it carries its SoC's layer, and `tools/hakios-device.py new` makes one. [How the repositories fit](docs/porting/repositories.md).

```sh
git clone https://github.com/oosexgang/hakios.git && cd hakios
tools/hakios-device.py sync      # the SoC, device and UEFI repositories, at the revisions the manifest names
```

A device of your own is a repository over the common one: `tools/hakios-device.py new` makes it from the phone's own device tree,
with every phone driver left out until it is ported. Each driver is an option of the kernel's own configuration (`CONFIG_HAKIOS_*`,
XNU's `options` and `conf/files`), so a device's defconfig builds exactly the drivers it has.
[Port a device](docs/porting/index.md), [Drivers in the configuration](docs/drivers-config.md).

## What is in the repository, and what never is

In it: only our own code and data: the patch to Apple's open-source XNU (`xnu/hakios.patch`, APSL 2.0) and our files, the boot
loader, our programs and libraries, the tools, `prebuilt/` (built from this source; the loader **without** any Apple data:
`make loader` makes the one that starts iOS, on your machine, from your own IPSW), and the device and SoC directories.

Never in it: any file of iOS (you build the system image on your machine from an IPSW you get yourself and hand to
`sysimage/unpack.sh`; nothing is downloaded for you, decrypted or circumvented); the phone's firmware (pulled from your own phone into
`fw-*/`, which git ignores); keys, certificates, activation, or anything that would make the phone pass as an iPhone to Apple.

## Independent, and Apple-free at the core

HakiOS is an independent research project. It is **not affiliated with or endorsed by Apple**;
"iOS", "iPhone", "XNU" and "Apple" are named only to describe what the code works with. The core
kernel, the boot loader and the open tools build and run with nothing of Apple's:

```sh
make qemu-open      # the open kernel + a placeholder loader + a tiny raw-syscall user space, in QEMU
```

No IPSW, no iOS user space, no firmware. Booting the stock iOS user space (`make qemu`,
`make phone`) is an optional path that needs the IPSW and the phone's firmware, which you supply
from your own device.

## Licenses and the legal side

My code is under the license of the files it changes: the XNU patch under the Apple Public Source
License 2.0 (Apple publishes XNU under it; the terms are met: changes are published as source,
notices are kept), the rest as the file headers say. iOS, its images, Apple's trademarks and the
phone's firmware belong to their owners, are not in this repository and are not distributed by me;
everyone takes them from their own phone and their own IPSW. "iOS", "iPhone" and "Apple" are
named only to describe what the code works with. If you believe a file here infringes anyone's
rights, open an issue and I will remove it.

The detail is in separate files: `LEGAL.md` (what is and is not distributed, and the limits of
these statements), `COMPLIANCE.md` (how the APSL 2.0 and other terms are met, and the items still
to verify), `THIRD_PARTY_LICENSES.md` (every third-party component with origin and license), and
`NOTICE` (the short canonical list). None of this is legal advice.

hakios is an experimental project focused on bringing ios to android hardware. our goal is to make hakios free and accessible to everyone.

owners:
@oodze - founder
@netusd - adversting / ceo-dev
@wannqn - dev 
@hxfuxyyXD - dev
Rhaenja Hun（杭润嘉） — Developer / Sponsor

tym sicilium for the sources!

