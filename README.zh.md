# HakiOS

[English](README.md) · 中文 · [Українська](README.uk.md)

**把 Apple 开源的 Darwin 内核（XNU，xnu-8796.121.2）运行在搭载高通 SoC 的 Android 手机上**，就像 Android 是 Linux 在手机上的
适配一样：有自己的引导程序、自己的驱动、自己的配置系统和自己的版本号。同一个内核也能在 QEMU 里运行，不需要任何 Apple 的东西，
也不需要任何手机的东西（`make qemu-open`）。

**文档：[docs/](docs/index.md)**，项目网站（`hakios-web`）上也有。可以从[入门](docs/getting-started/index.md)、
[移植设备](docs/porting/index.md)或[架构](docs/concepts/architecture.md)开始看。

## 能用什么

| | POCO X5 Pro 5G（`redwood`） | QEMU `virt` |
|---|---|---|
| 锁屏、主屏、控制中心、系统自带应用 | 可以 | 可以（慢：CPU 是模拟的） |
| 触摸、多点触控、按键 | 可以 | 可以 |
| 全部 8 个 CPU 核心，大核 2.4 GHz | 可以 | 否 |
| Adreno GPU 渲染（经 Mesa 的 OpenGL ES） | 可以 | 否 |
| 扬声器、麦克风、电池电量 | 可以 | 仅声音 |
| Wi-Fi、摄像头、振动 | 可以 | 仅网络 |
| `/private/var` 跨重启保留、Sileo、SSH | 可以 | 否 |
| Metal | 部分：有一个 Metal 能加载的设备，缓冲区和库可用，还不能绘制 | 部分 |
| 蜂窝网络 | 部分：调制解调器已启动、SIM 已绑定、能看到网络，尚未注册 | 否 |
| 蓝牙、本内核下的充电、Apple 的服务 | 否 | 否 |

每台设备各自的 `device.conf` 记录了每一项：[设备](docs/devices/index.md)。关于锁屏和应用的几行，描述的是你自己加上下文第 2 层之后的情况。

小米 10（UMI）的移植放在 [devices/xiaomi-mi-10/](devices/xiaomi-mi-10/README.md)，包含设备专用的驱动和构建覆盖层，状态见下一节。

## 小米 10（UMI，骁龙 865）：移植状态

下面每一项都是在手机上的内存会话里验证的（`fastboot boot` 进内存，不刷写任何分区，重启后手机回到它自己的
Android）。硬件、锁屏密码、蓝牙、充电、动态调频、原生 USB、屏幕使用时间以及蜂窝通话/上网/短信/无卡状态已更新至 **2026-11-28**，待机与熄屏温控已更新至 **2026-12-05**。默认启动参数在 [`devices/xiaomi-mi-10/boot.args`](devices/xiaomi-mi-10/boot.args)；构建和运行方法见
[devices/xiaomi-mi-10/README.md](devices/xiaomi-mi-10/README.md)。

### 已经可用（真机验证）

| 功能 | 启动参数 | 说明 |
|---|---|---|
| iOS 16.5 用户空间：锁屏、主屏、系统自带应用、简体中文资源 | — | 第 2 层，用你自己的 IPSW 构建 |
| 设置 → 屏幕使用时间 | — | 打开卡死与新使用记录持久化均已修复（`37cc672`、`3330b49`）：2026-11-28 `umi-st-v15.img` 实机 0 报错回补 12 份历史报告并持续写入 `Successfully persisted usage`。[早期记录](devices/xiaomi-mi-10/README.md#screen-time-and-wallpaper-storage) · [当前排查](devices/xiaomi-mi-10/README.md#hardware-usb-regression) |
| 触摸屏（FTS）、多点触控、电源键和音量键 | `umi_touch=1 umi_keys=1` | |
| 全部 8 个 CPU 核心及动态调频 | `cpus=8 cpufreq=2` | 需要通过 USB 实时取日志时改用 `bootcpu=7 cpus=7`；默认 `cpufreq=2` 按负载动态升降频（亮屏待机 `787/940/1190 MHz`、最热核心 `44.2–46.9 °C`；熄屏取消频率下限并封顶，回落 `300/710/844 MHz`、`43.0–45.7 °C`；`cpufreq=1` 仍保留固定全高频调试模式）。[待机实测](devices/xiaomi-mi-10/README.md#locked--display-off-standby-heat) |
| Adreno 650 GPU 渲染（经 Mesa 的 OpenGL ES） | `gpu=1` | 按负载在 `305–587 MHz` 间调频（原厂最高 587 MHz；`adreno_dcvs=0` 恢复固定频率） |
| AMOLED 亮度调节 | — | DSI DCS `0x51`，配合 backboardd 挂钩 |
| 扬声器和麦克风 | `adsp=1 adsp_umi=1 sound=4 mic=4` | 经音频 DSP |
| PM8150B 电量计、电池图标与 SMB5 充电 | `battery=1` | 第七版实机电量显示与安卓同为 18%。`v12fix`/`v12final` 在 Mac USB-C 3.0 A 口抬升 ICL 并重跑 AICL 至 `3000/1700/1700 mA`（`+445`–`+733 mA`）；2026-11-28 修复了 `oem pair-usb` 重新枚举后限流跌回 `500 mA` 的问题，`umi-cpu-fix1` 实测交接后自动重跑 AICL 恢复至 `3000/1350/1350 mA`（`+397`–`+436 mA`、`charging=1`）。[实机记录](devices/xiaomi-mi-10/README.md#umi-battery-device-test) |
| 振动 | `umi_haptic=5` | |
| 手电筒 | `torch=3` | 只用通道 0，最大 125 mA，连续 30 秒或电池 45 °C 自动关闭（[FLASHLIGHT.md](devices/xiaomi-mi-10/FLASHLIGHT.md)） |
| **Wi-Fi**（QCA6390，PCIe/MHI）：扫描、连接、上网 | `wifi=1` | **2026-11-07 修复**，见下文 |
| **指南针**（传感器 DSP（SLPI）后面的 ak0991x 磁力计） | `slpi=1 slpi_attach=1` | **2026-11-07 可用**，限制见下文 |
| **SDX55 运营商短信** | 用 `UMI_GPS=1 UMI_SMS=1` 构建，以 `UMI_CELLULAR=1 UMI_VOICE=1` 启动 | iOS 16.5 自带「信息」通过 IMS 发出普通短信，并把 10010 的两段回复合并显示为一条。[构建和验证](devices/xiaomi-mi-10/README.md#sdx55-carrier-sms-in-messages) |
| 最大 8 GiB 内存的机型 | — | |

### 部分可用或实验性

| 功能 | 现状 | 还缺什么 |
|---|---|---|
| 后置主摄（S5KHMX，`cam=5`） | 能看到真实预览，照片能存进相册；源图 3008×2256 RAW10，AK7377 反差对焦在保守、未校准的范围内工作 | 前置摄像头（S5K3T2）和其他后置模组；校准过的对焦；全分辨率照片"保存后再打开"尚未单独确认（[CAMERA.md](devices/xiaomi-mi-10/CAMERA.md)）。`cam=5` 还没有进入已提交的 `boot.args` |
| Metal（`metal=1`） | 原生缓冲区、命令队列、拷贝/填充已验证；隔离测试中一个 AIR 着色器在 Adreno 650 上正确执行 | 渲染管线和 Metal 合成器：主屏仍然走 OpenGL ES（[METAL.md](devices/xiaomi-mi-10/METAL.md)） |
| 蓝牙（QCA6390，H4，`umi_bt=1`） | 第九版（`31726b4`）用户确认设置可搜到设备，手机日志记录两次 `Discovered device`。 | 服务以 UID/GID 501 运行，共享容器内 `Library` 权限为 `000`（属主 −2）导致 `EACCES`，部分未配对设备被忽略；关蓝牙仍使服务 `SIGSEGV`（开启后重启）。配对、音频待验。[实机记录](devices/xiaomi-mi-10/README.md#第九版蓝牙搜索实机记录) |
| 指南针精度 | 表盘会跟着手机转动；平放转一整圈完成硬铁校准 | 传感器 X/Y 轴到手机坐标系的映射还需修正；拿不到 SLPI 融合姿态时，航向按手机平放计算 |

小米 10 从 Mac 日常启动 iOS 可运行 `./devices/xiaomi-mi-10/run.sh ios`。系统和用户数据从手机 UFS 读取，启动时 USB 自动交给 iOS。2026-11-29 实机验证，访达和爱思助手都识别到 iPhone，`fastboot devices` 输出为空。[镜像准备与 USB 实测记录](devices/xiaomi-mi-10/USB-PAIRING.md#daily-ufs)

小米 10 的双启动菜单可用 `./devices/xiaomi-mi-10/run.sh menu` 从 Mac 临时载入。菜单中用音量＋／－循环选择 Android 和 iOS，电源键立即确认。菜单从手机读取上次选择的系统，首次默认 Android。停留 5 秒自动启动，切换选项后重新计时。组合菜单已写入实机的单槽 `boot`，完整读回校验通过。原厂 Recovery 的整分区校验也已通过。[启动菜单与实机进度](devices/xiaomi-mi-10/uefi/README.md#umi-daily-menu)

安卓分支已补上高通固件的退出交接，修复原九宫格图案验证卡住的问题。菜单也给 USB 查询加了超时，优先处理实体按键。写回后实机确认错误图案会提示，原图案能解锁进入 MIUI 桌面。启动镜像和原厂 Recovery 均已读回校验。[安卓图案锁修复记录](devices/xiaomi-mi-10/uefi/README.md#miui-pattern-unlock-after-selecting-android)

2026-11-17 的原生 USB 临时版已恢复桌面，并在用户点击「信任此电脑」后
建立加密配对会话，读取 iOS 16.5 与镜像报告的 iPhone X 型号；爱思助手已
进入设备信息页，详情显示 16.5（20F66）。重启后配对仍可复用，原生 USB
日志服务在 20 秒内收到 720 KiB 日志。黑屏源于关闭基带后仍占用
CommCenter 服务入口的诊断作业。
后续已通过爱思「更多 → 文件管理」从 DCIM 导出一张现有 HEIC 照片，
与 AFC 只读下载的副本逐字节一致，ImageIO 解码成功。
爱思「照片」页仍被「设备未激活」提示拦住，尚未验证相册分类和缩略图浏览。
本轮未启用蜂窝功能，尚未合入日常构建；激活状态仍为未激活。
[USB 配对结果和待验证项](devices/xiaomi-mi-10/USB-PAIRING.md)

2026-11-21 的临时镜像在 iOS 首次解锁后才把 USB 控制器从 UEFI 交给 iOS。
Mac 复用原有信任记录读到 iOS 16.5 和 `iPhone10,3`，连续采集 60 秒原生系统日志
（1,449,984 字节、9,023 行）。配对记录逐字节一致，测试后手机已回原厂安卓。
首次解锁前 USB 掉线的原因仍未查明。[交接对照结果](devices/xiaomi-mi-10/USB-PAIRING.md#handoff-after-first-unlock-2026-11-21)。

2026-11-25，小米 10 的临时镜像恢复了之前为密码和 USB 测试精简的硬件配置。无 SIM 实机已验证彩色锁屏壁纸、原密码解锁、设置中的定位入口和既有 USB 配对。[逐项硬件结果及剩余测试](devices/xiaomi-mi-10/README.md#hardware-usb-regression)

### 锁屏密码与数据保护

临时 iOS 镜像已验证原生锁屏密码的设置、跨重启保留、再次锁屏要求密码和错码拒绝。
独立实验也通过了 16 MiB 加密 HFS 卷的 A/C 类文件保护、改密中断恢复、持久失败计数
及合成旧钥匙串条目的事务转换。

2026-11-22，`native-119/120` 在独立 8 MiB HFSX 卷上通过双入口失败计数、等待
以及跨安卓重启恢复。后台检查通过，但合成 UI 验收失败：空白内存用户目录和英文
测试密码不能代表正常锁屏环境。`native-124` 使用原有镜像及用户数据，用户确认
壁纸与原生密码输入正常。无效显示试验已撤回，共享重试仍未部署到正常系统。

后台夹具现在默认排除 SpringBoard、PosterBoard 和 UI 操作任务。真实锁屏、壁纸、
密码键盘与 USB 组合验收使用单独的正常用户环境。真实密码服务接入、关闭密码时的
数据处理、钥匙串迁移、其余保护类与用户卷加密仍待完成。
[自动测试记录](devices/xiaomi-mi-10/experimental/native-keybag-transaction/README.md)
和[加密实施计划](devices/xiaomi-mi-10/ENCRYPTION-PLAN.md)。

截至 2026-11-24，独立卷实机已验证改密保存失败后原密码仍可用，以及新密码已落盘、
服务在回执前退出后，新密码生效。后续实机重启复验确认新密码仍可用、旧密码被拒绝、原测试条目可读。关闭密码仍只验证了
拒绝请求时原数据保留。日常密码管理剩余四个验收阶段，实机已恢复 USB 配对，系统因设备未激活而拒绝开启开发者模式。
[逐阶段计划与验证记录](devices/xiaomi-mi-10/README.md#锁屏密码进度与剩余步骤)

### 尚未完成

- 待机温控修复（`32ca205`）的遗留验证：熄屏时面板是否真正全黑、游戏和视频等重负载下 GPU 按负载调频与内存按需投票是否流畅、拔线长时间待机的耗电与电池温度，以及轻点唤醒和来电唤醒。boot 分区里的双系统菜单已于 2026-12-05 换用新内核（`e3296e57…`，已回读校验）。排查步骤见[待机修复待验证项](devices/xiaomi-mi-10/README.md#open-checks-for-the-standby-fix)。
- 传感器 DSP 后面的其他传感器（加速度计、陀螺仪、光线、距离、气压）：DSP 已经读取它们的 registry，但还没有提供给 iOS，所以没有
  自动旋转，也没有水平仪。
- Apple 的服务：不支持，也不是目标。

### 近期修复

| 日期 | 问题 | 原因 | 修复 | 提交 |
|---|---|---|---|---|
| 2026-12-06 | 日常 iOS 中安装相关服务反复失败：`installcoordinationd` 每 10 秒报 `Code=45` 后退出重启，`installd` 每次启动报「Failed to create directory … Code=45」，安装辅助服务无法建立每用户数据目录；同一容器内各 APFS 卷返回相同的卷 UUID | `/private/var` 是未开启内容保护的 HFS 卷，内核对 `fcntl` 设置/读取数据保护等级返回 `ENOTSUP`，这些服务把它当成致命错误；共享缓存里的框架经分支岛直接调用 `fcntl`，dyld 的 interpose 管不到。APFS 驱动的 `f_uuid` 填的是容器 UUID | 新增 `umi_installcoordination.c` 注入 `installcoordinationd`、`installd` 和安装辅助服务：只在 HFS `/private/var` 上保护等级请求返回 `ENOTSUP` 时按成功（读取为 D 级）返回，并把四个框架的 `fcntl` 分支岛逐字核对后改指包装函数（超出 adrp 范围的经已 interpose 的 GOT 槽）；`systemgroup-repair` 补充 `lsd.iconscache`、`installationhelperlogs`、`/private/var/db/lsd`、`/private/var/installd` 等属主；APFS 驱动改为返回各卷自己的 UUID。实机安装相关 `Code=45` 与 `iconservicesagent` 的 `Code=513` 均为 0；新菜单镜像 `0bb824a6…` 已刷入 boot 并经菜单进入 iOS 验证 | 本次提交 |
| 2026-12-05 | iOS 待机和锁屏熄屏时手机仍发烫：熄屏与亮屏待机同为 `57–61 °C`（`umi-cpu-fix1`） | iOS 熄屏只把 CoreBrightness 背光系数设为 0，本移植没有对应通路：AMOLED 保持原亮度，`cpufreq=2` 保持 `800/1000/1200 MHz` 频率下限，RPMh 内存投票常驻最大 `16383`；Adreno 650 固定在 `587 MHz` | backboardd 按触摸检测模式写入 `kern.hakios.display_on`；熄屏时面板 DCS `0x51` 置 0、取消 CPU 下限并封顶 `1200/1400/1400 MHz`；GPU 每 100 ms 按忙碌度在 `305–587 MHz` 间调频；内存仅在亮屏且 GPU/CPU 忙时投 `16383`，其余时间投 `1024`。实机亮屏待机 `44.2–46.9 °C`（内存满档仅 8% 时间），熄屏 7 分钟 `45.7→43.0 °C`、CPU `300/710/844 MHz`；新日常镜像 `run.sh ios` 已采用。开关：`umi_standby=0`、`adreno_dcvs=0`、`ddr_demand=0`、`ddr_low=0` | `32ca205` |
| 2026-11-29 | 设置中「关于本机」（约 4 GB）与「iPhone 储存空间」（约 2.89 GB）容量不一致且 `MobileGestalt` `TotalDiskCapacity` 返回 `-1`（首版 `cap1` 中 `Purgeable` 读取为 `0 KB`；持久卷部分 `SystemGroup` 目录报 `Code=13` `Permission denied`） | `hakios.ufs.c` 未向 IOKit 注册带 `"Size"` 的 `disk0` 服务供 `NANDSize()` 读取，`StorageData.framework`（`STStorageDiskMonitor`）则统计只读根卷 `/`（`system.apfs` 约 2.89 GB）而非 `/private/var`（`/dev/ufs_data`，`73,014,444,032` 字节）；此外 `-[STStorageDiskMonitor updateDiskSpace]` 返回 `void` 导致首版 `cap1` 丢失 `_purgeableBytes`，持久 HFS 卷上 `/private/var/containers/Shared/SystemGroup/*` 存在 `-2/-2` / `000` 或属主异常并阻塞 `installcoordinationd`、`AssetCacheLocatorService`、`analyticsd` 与 `bluetoothd` | 在 `devices/xiaomi-mi-10/overlays/xnu/hakios.ufs-disk0.patch` 中通过 `hakios_register_disk0()` 与 `hakios_ufs_register_disk0()` 注册最小 `disk0` IOService（`"BSD Name"="disk0"`、64 位 `"Size"`），并新增 `devices/xiaomi-mi-10/overlays/userland/src/umi_storage_settings.m` 编入 `lib/umi-gps-ui.dylib` 将 `STStorageDiskMonitor` 与 `PSGAboutDataSource` 统一对齐到 `/private/var`；Mi 10 实机 `umi-battery-cap1.img`（`55a36ec0...`）已验证 `TotalDiskCapacity = 73014444032`、「关于本机」`73 GB`/`71.41 GB` 与「iPhone 储存空间」`2.14 GB of 73 GB` 一致。后续 `umi-battery-cap2.img`（`b3997695...`）补充修复 `Purgeable`（按 `void` 返回从 `_storageSpace` / `_purgeableBytes` 保留可清理字节）及 `launchd` 前置修复工具 `systemgroup-repair.c`（`build-hardware-profile.py`），已完成镜像构建与 25 项宿主机测试，尚待上机验证 `cap2` | 本次提交 |
| 2026-11-29 | iOS 关机后停在 `"the session is over"` 提示页，无法脱离电脑真正断电关机 | `osfmk/arm64/machine_routines.c` 中 `halt_all_cpus(boolean_t reboot)` 对 `reboot == FALSE` 与重启走同一条 `loader_return()` -> `loader_jump(0, 0)` 返回路径；UEFI loader 在 `hc_take_back()` 后无条件清屏并打印 `"the session is over; the phone is in the loader."`，未区分关机原因调用 `EfiResetShutdown` | 在 `xnu/files/osfmk/arm64/loader_return.c` 新增 `loader_poweroff()` 与原子标志 `loader_poweroff_requested`，并在 `xnu/hakios.patch` 的 `halt_all_cpus()` 中于 `!reboot` 时调用，使完成多核收敛与硬件静默后的 `loader_jump()` 传入原因码 `3`；在 `devices/xiaomi-mi-10/loader/loader.c` 与 `devices/xiaomi-mi-10/experimental/native-usb/patches/loader-hardware-cmdline.patch` 中于 `hc_take_back()` 后拦截 `loader_ctx[CTX_REASON] == 3`，直接调用 `ST->rt->reset_system(2 /* EfiResetShutdown */, 0, 0, NULL)` 并以 `psci_call(0x84000008u, 0, 0, 0)` 兜底断电（重启、`oem stop` 与 panic 仍走原因码 `0` 保留 loader 日志返回）。宿主机 25 项测试、`umi-battery-poweroff1.img` 构建（`sha256: 0f4bf513...`）及 Mi 10 真机关机验证通过 | `1cd6b17` |
| 2026-11-28 | 合并构建插物理 SIM 卡后可搜到 5G 信号，但蜂窝上网、发短信和打电话异常/掉线 | `umi_pcie2.c` 的 `sdx55_run_data_call()` 在交互模式（`seconds == 0`）下仅对 `present_mask == 0` 重试，插卡后遇到注册超时/瞬时失败、WDA/WDS 初始化错误、热插拔重枚举或运行中 `sdx55_data_bearer()` 报错即直接退出会话并连带关闭 `CommCenter`、语音与短信服务；同时 `sdx55_voice_begin()` 未重置轮询/IMS 截止时间，`sdx55_sms_finish()`/`announce()` 未清零 `sms_worker.subscription` | 在 `umi_pcie2.c` 交互模式中隔离注册/WDA/WDS 瞬时错误与 `sdx55_data_bearer()` 掉线（每 5 秒退避恢复，保持语音、短信和 `CommCenter` 在线，仅拔卡/换卡时重新进入等待）；在 `sdx55_voice_begin()` 清零 `poll_after`/`ims_after`，在 `umi_sdx55_sms.inc` 重置订阅状态，将 SDX55/通话/蜂窝设置日志同步输出到内核 `printf`/`os_log`，并在 `test-sdx55-data-call.py` 补测热插拔与 WDS 恢复。主机 22 项测试通过，`umi-battery-cell-fix1.img` 实机通过 `en1` DNS/HTTP 200 与 IMS 注册并由用户确认通话、上网、短信恢复正常 | `f4efae5` |
| 2026-11-28 | iOS 桌面待机与交互时设备严重发热（`62.0–79.5 °C`，`heavy` 降频 `36–53` 次）并伴随 `−812` 至 `−1256 mA` 大电流放电 | 诊断采样（`umi-cpu-diag1`）实测桌面待机 7 核总负载仅 3.0%–5.7%（`sum=21%–40%`），但 `cpufreq=1` 将小/大/超大核全程锁在 `1804/2419/2841 MHz`；同时 `oem pair-usb` 重枚举后 SMB5 硬件限流跌回 `500 mA`（`aicl=0`），而 `0x70` 仍为 `3000 mA` 导致未再触发 AICL | 接入按需动态调频 `cpufreq=2` 与电池 `>= 43 °C` 温控上限（`umi_cpu_policy.h`、`hakios.cpufreq.c`、`hakios.thermal.c`、`loader.c`、`boot.args`、`build-hardware-profile.py`），并在 `umi_smb5_update_icl()` 检测 `target_ma > 500 && settled_ma <= 500 && !(aicl_status & 0x01)` 时限频重跑 AICL；`umi-cpu-fix1` 实测待机回落 `787/940/1190 MHz`、`57.0–58.5 °C`（`0` 次降频，操作峰值 `67.1 °C`），USB 限流恢复 `1350 mA`、净充电 `+397` 至 `+436 mA` | `e9d9fd3` |
| 2026-11-28 | 未插 SIM 卡时状态栏显示「无服务」/「正在搜索」及搜索信号条、控制中心流量开关可点，且开机 60 秒后状态回退 | `umi_commcenter_boot.c` 在 `CommCenter` 早于 `AppleBaseband` 发布启动时直接退出构造函数；`umi_cell_settings.m` 未同步覆盖现代状态栏与 `STTelephonyStateProvider`；`umi_pcie2.c` 在空卡槽上报 `card_state == 2` 导致 60 秒超时返回 `ETIMEDOUT` 后关闭了 `cell_view.active` | `attach_running_modem` 轮询等待 `sdx55_online()` 并无条件安装状态桥；在 `CommCenter`、`STTelephonyStateProvider`（`kCTSIMSupportSIMStatusNotInserted`、`notRegistered=3`）、状态栏（显示 `无SIM卡`/`No SIM` 并隐藏搜索信号条）、控制中心（开关置灰禁用）及「设置 → 蜂窝网络」全链路对齐无卡状态；`umi_pcie2.c` 在交互模式下 `present_mask == 0` 时持续保持 `cell_view` 活跃并监听插卡。`umi-cell-v21.img` 实机 120 秒全程日志无回退 | `bd79939` |
| 2026-11-28 | 持久卷上锁屏修改密码与清除密码（`passcode-v16`） | 需完善改密/清密事务、条目密钥切换与跨重启保留逻辑 | 在 `umi_aks_state.h`、`umi_aks_crypto.h`、`item-keys.c`、`UmiAksNative.h` 与 `ui-controller.c` 完成改密与清密闭环（`/private/var` 全卷 `CPROTECT` 仍未开启，见 [ENCRYPTION-PLAN.md](devices/xiaomi-mi-10/ENCRYPTION-PLAN.md)）；主机 ASan/UBSan 测试与真机跨重启均已通过 | 前序提交 |
| 2026-11-28 | 「屏幕使用时间」能打开但无法写入新增使用统计（`Cannot persist usage`） | `coreduetd` 已正常记录事件，但 `UsageTrackingAgent` 经 `Categories` 调用 `ContextKit`（`ContextService`）为网页域名分类时因缺少本地 Lucene 索引返回 `com.apple.siri.context` Code 7，导致整次使用报告抓取与落盘中止 | 新增 `umi_usagetracking.m`（注入 `UsageTrackingAgent`），仅当 `ContextKit` 不可用（`com.apple.siri.context` / XPC 4099）时回退为 `Other`（`DH1009`）并清除错误；`umi-st-v15.img` 实机补写 12 份报告并持续落盘 | `3330b49` |
| 2026-11-28 | 已配对原生 USB（`0x05ac:0x12a8`）亮屏下偶发断连（`0xe00002ed`） | `usb-diag1` 抓到掉线前 `GCTL=0x102000`（`DSBLCLKGTNG=0`），28 秒后在未调用 `XDCI_POWER_OFF` 的情况下 `USB30_PRIM`（`DWC3` 与 `QSCRATCH`）回到上电复位默认值（`dctl=0xf00000`、`hs=0x10000000`、`ss=0`）；稳定轮次均为 `gctl=0x102001` | 在 `UmiDwc3Xdci.cpp` 中清除 `gdsc()` 的 `HW_CONTROL`、强制置位 `GCTL.DSBLCLKGTNG=1`，并加入 `usbWatchdogThread` 在检测到异常上电复位时自动重配时钟/PHY/PIPE 并重新枚举；`usb-v14` 与 `st-v15` 两轮均通过 180s 日志 + 90s 空闲 + 30s 复测（0 断连） | `b3719be` |
| 2026-11-26 | 持久数据卷上「设置 → 屏幕使用时间」打开卡死 | `mkjobs.py` 清除了 `com.apple.ScreenTimeAgent.plist` 的 `LaunchEvents`；在首次解锁前被唤醒时（`MKBUserUnlockedSinceBoot() == 0`），`ScreenTimeAgent` 永远等不到 `com.apple.mobile.keybagd.first_unlock`，导致 `STAdminPersistenceController` 与小组件在 `CoreData` XPC 同步调用中死等 | 在 `mkjobs.py` 与 `build-hardware-profile.py` 中为 `com.apple.ScreenTimeAgent.plist` 保留 `LaunchEvents.com.apple.notifyd.matching`；实机验证「屏幕使用时间」与小组件均 0 卡顿打开并加载历史记录（新增使用记录持久化仍报 `com.apple.siri.context` Code 7 待修） | 本次提交 |
| 2026-11-26 | iOS 下插在 Mac USB-C 口充电充不进去、净放电（−255 至 −1261 mA） | UEFI 将 SMB5 `USBIN_CURRENT_LIMIT_CFG_REG` 留在 500 mA，即使 Mac 广播 Type-C 3.0 A（`TYPE_C_SNK_STATUS=0x2`），原只读驱动也未抬高 ICL | 在 `umi_pm8150b_battery.h` 增加受 `hakios_spmi_lock()` 保护的 HLOS SPMI 写通道，按 Type-C Rp / APSD 设定 `SW_OVERRIDE_HC_MODE` ICL 并触发 `AICL_CMD_REG` 重跑；`v12fix`/`v12final` 实测 AICL 稳定在 1700 mA，净充电 `+445`–`+733 mA` | 本次提交 |
| 2026-11-25 | 蓝牙设置搜不到设备且缓存报错 | 第四/六版中 `bluetoothd` 容器 `Library` 权限异常触发 `EACCES`，主动调用容器管理器重建目录被拒（错误码 55） | 移除无效重建请求，改为解锁后以服务身份只读核查容器目录并保留原装按需 `ReportCrash` 作业，第九版设置实机搜到设备；定位 `Library` 属主 −2/模式 000 | `31726b4` |
| 2026-11-25 | iOS 状态栏电量数字停在开机值 80、配对报告无电池 | `battery=1` 走加载器路径且 `boot.args` 停在固件只读缓存 | 通过 PM8150B 只读双缓冲读取真值直报 `HakiosBattery`，解锁后电量与安卓同为 18% 并随充放电实时更新 | 本次提交 |
| 2026-11-07 | Wi-Fi 显示为开启，但扫描不到网络、也关不掉；2026-11-05 以后的每个会话都这样 | `cbcal_restart_fw` 被改成了 `false`，固件在冷启动校准（mode 7）和正常工作模式（mode 0）之间没有重启；MHI 报 EIO，ath11k 在启动 15 秒后放弃 | 改回 `cbcal_restart_fw = true`：ath11k 的断电/上电会执行 UMI 的端点重置和校准后固件重启 | `2df9ad2` |
| 2026-11-07 | 普通启动时指南针没有数据 | `boot.args` 里缺 `slpi_attach=1`，传感器 DSP 的 FastRPC 会话没有启动 | 加入 `boot.args` | `93596c5` |
| 2026-11-07 | 全新检出的仓库编不过内核 | 代码引用了 `umi_sensor_registry.inc`，但生成它的脚本没有入库 | 新增 `tools/embed-sensor-registry.py`，由 `build-kernel.sh` 调用 | `93596c5` |
| 2026-11-07 | 硬铁校准可能被半圈或来回晃动"骗过" | 只按各轴跨度取中心 | 闭环校准：磁场必须离开起点、走过足够路径、围出面积再回到起点 | `93596c5` |
| 2026-11-06 | 指南针一打开就闪退（SIGSEGV，地址 `0x8`） | 自己构造的 `CMDeviceMotion` 没有内部状态 | 改用 App 自带的 `CompassTestDeviceMotion`，只通过它自己的 `CompassMotionManager` 返回 | `479e05a` |
| 2026-11-05/06 | 磁力计始终不出现（`mag` SUID 为空） | DSP 以目录形式请求持久化 registry，而这个目录没有提供；FastRPC 的 intent 在第 65 次回调时耗尽；QRTR 流控被忽略 | 实现 apps_std 的 `stat`/`opendir`/`readdir`，提供本机自己的 187 个 registry 文件，`DONE_REUSE` 用正确的 GLINK 通道，回复 `RESUME_TX`，订阅 SNS 数据流 | `866d151`、`e70070a`、`479e05a` |
| 2026-10-29 | 普通启动里手电筒不可用 | 启动参数里缺 `torch=3` | 加入 | `818e0fc` |
| 2026-10-29 | 亮度、电池 | — | DSI DCS `0x51`；电池电量显示和 UEFI 充电协议 | `3343a83`、`77fa050` |

### 已知问题

1. **滑动掉帧、卡顿。** 显示拷贝已经用满整个安全的 DMA 空闲区间，并且在主动扫描期间休眠（`403e230`），但滑动仍然不流畅。未解决。
2. **loader 的 USB 链路会断。** 长会话之后，或重启 / panic / `oem stop` 返回 loader 之后（屏幕显示 "the session is over"；普通 iOS 关机已于 2026-11-29 改为直接断电，不再停留于该界面），`fastboot devices`
   仍能看到手机，但任何命令都报 `Write to device failed (no link)`，电脑既取不到日志也无法让它重启。上传 2.6 GB 系统镜像时也偶尔
   失败（`xl: upload failed`），手机会停在 loader。这两种情况都要长按电源键约 15 秒。`loader_reboot_after=1` 能让 loader 在内核返回
   60 秒后自己重启回 Android（另有硬件看门狗兜底）；这个改动还在工作区，**尚未提交**，而且不覆盖上传失败的情况。
3. **长会话中实时日志会中断。** 手机一直在正常运行，但电脑通过 USB 定时取日志会停下来，于是电脑端误报"内核无应答"。
4. **指南针的限制**：轴映射和倾斜补偿，见上文；每次开机后都需要平放转一整圈完成校准。
5. **摄像头的限制**：见上文。

### 下一步

1. 提交 loader 的自动恢复，并扩展到上传失败和 loader 长时间空闲的情况，这样会话可以无人值守地运行。
2. 修正指南针的轴映射；把加速度计提供给 iOS，用于倾斜补偿、水平仪和自动旋转。
3. 蓝牙配对和音频。
4. 显示路径的滑动性能。
5. 前置摄像头、校准过的对焦，以及把 `cam=5` 放进已提交的默认参数。

## 三个层次

1. **开放核心**：内核移植、引导程序、驱动、工具。全部是这些仓库里的源码。
2. **你自己放在上面的东西**：内核可以启动你自己提供的用户空间。项目的构建方式使它能够启动 iOS 16.5 用户空间，但那是你自己用从
   Apple 下载的文件在本机整理出来的；项目不提供其中任何内容，也不绕过任何限制去获取它。你是否可以这样做、是否愿意这样做，由你决定。
3. **Apple 的服务**（激活、Apple ID、iCloud、App Store）：不支持，也不是目标。

默认情况下，引导程序通过 `fastboot boot` 进入内存，系统在内存里运行一个会话，重启后手机回到它自己的 Android。默认只写一样东西：
loader 自己的日志（几 KB），写入 `logdump` 分区；开启 `ufs_write=1` 时，内核只会写入你自己创建的 `darwin` 分区。这是一个研究用的
试验台，不是 ROM。

## 快速开始

```sh
git clone https://github.com/oosexgang/hakios.git hakios
cd hakios
make doctor           # 检查本机缺什么，以及该怎么办
make qemu-open        # 在 QEMU 里运行开放内核：不含任何 Apple 的东西，也不含任何手机的东西
```

在 QEMU 里运行 iOS（Linux，12 GB 磁盘，使用你自己获取的 IPSW），以及在手机上运行一个会话：
[QEMU](docs/getting-started/qemu.md)、[在手机上](docs/getting-started/phone.md)。

```sh
make redwood_defconfig   # 手机的配置：通用内核 + SC7280 的 + 手机自己的
make kernel              # 按这个配置构建内核和它包含的驱动
make phone SECS=600      # 在手机上内存运行 10 分钟
```

小米 10 用设备目录里的脚本构建和运行：

```sh
devices/xiaomi-mi-10/build-wifi.sh          # Wi-Fi 驱动对象（ath11k.o）
devices/xiaomi-mi-10/build-kernel.sh -j8 -k # 内核（同时生成 SLPI registry 表）
devices/xiaomi-mi-10/build-loader.sh
devices/xiaomi-mi-10/build-userland.sh
devices/xiaomi-mi-10/run.sh ramdisk         # 上传系统镜像（常驻手机内存）
XL_SECS=600 devices/xiaomi-mi-10/run.sh run # 一个 10 分钟的会话
```

## 仓库：通用、SoC、设备、UEFI

| 仓库 | 内容 |
|---|---|
| [hakios](https://github.com/oosexgang/hakios) | **通用**：内核移植、所有通用驱动、引导程序、用户空间、工具、这份文档，以及 `devices/qemu` |
| [hakios-sm7325](https://github.com/oosexgang/hakios-sm7325) | POCO X5 Pro 5G：它的 defconfig、状态、UEFI 平台、固件脚本，以及它的 SoC 层（`soc/`：高通 SC7280 系列） |
| [hakios-uefi](https://github.com/oosexgang/hakios-uefi) | HakiOS 的 UEFI：带 HakiOS 启动路径、横幅和名称的 Mu-Silicium |

通用仓库里的 `devices/manifest.conf` 列出每个仓库及其版本；`tools/hakios-device.py sync` 会把它们克隆到 `devices/` 和 `uefi/`。
每台设备一个仓库，自带它的 SoC 层；`tools/hakios-device.py new` 可以新建一个。[这些仓库如何组合](docs/porting/repositories.md)。

```sh
git clone https://github.com/oosexgang/hakios.git && cd hakios
tools/hakios-device.py sync      # 按 manifest 指定的版本取 SoC、设备和 UEFI 仓库
```

你自己的设备是叠在通用仓库上的一个仓库：`tools/hakios-device.py new` 从手机自己的设备树生成它，所有手机驱动都先留空，等移植后再加。
每个驱动都是内核配置里的一个选项（`CONFIG_HAKIOS_*`，即 XNU 的 `options` 和 `conf/files`），所以设备的 defconfig 只构建它拥有的
驱动。[移植设备](docs/porting/index.md)、[配置中的驱动](docs/drivers-config.md)。

## 仓库里有什么，以及永远不会有什么

有的：只有我们自己的代码和数据：对 Apple 开源 XNU 的补丁（`xnu/hakios.patch`，APSL 2.0）和我们的文件、引导程序、我们的程序和库、
工具、`prebuilt/`（用这些源码构建；其中的 loader **不含**任何 Apple 数据：能启动 iOS 的那个由 `make loader` 在你的机器上用你自己的
IPSW 生成），以及设备和 SoC 目录。

永远不会有的：任何 iOS 文件（系统镜像由你在自己机器上用你自己获取的 IPSW 构建，交给 `sysimage/unpack.sh`；不替你下载、不解密、
不绕过任何东西）；手机的固件（从你自己的手机取到 `fw-*/`，git 忽略这些目录）；密钥、证书、激活，或任何让手机在 Apple 面前冒充
iPhone 的东西。

## 独立项目，核心不依赖 Apple

HakiOS 是一个独立的研究项目，**与 Apple 没有任何关联，也未获得 Apple 认可**；提到 "iOS"、"iPhone"、"XNU" 和 "Apple"，只是为了
说明代码与什么打交道。核心内核、引导程序和开放工具在不含任何 Apple 东西的情况下就能构建和运行：

```sh
make qemu-open      # 开放内核 + 占位 loader + 一个很小的、直接调用系统调用的用户空间，在 QEMU 里运行
```

不需要 IPSW、iOS 用户空间或固件。启动原版 iOS 用户空间（`make qemu`、`make phone`）是可选路径，需要 IPSW 和手机固件，由你从自己的
设备提供。

## 许可与法律

我的代码遵循它所修改文件的许可：XNU 补丁为 Apple Public Source License 2.0（Apple 以该许可发布 XNU；条款已满足：修改以源码形式
发布，保留了声明），其余以各文件头为准。iOS、其镜像、Apple 商标和手机固件属于各自的所有者，不在本仓库中，也不由我分发；每个人从
自己的手机和自己的 IPSW 取得它们。提到 "iOS"、"iPhone" 和 "Apple"，只是为了说明代码与什么打交道。若你认为这里的某个文件侵犯了
任何人的权利，请开一个 issue，我会删除它。

细节在单独的文件里：`LEGAL.md`（分发什么、不分发什么，以及这些声明的边界）、`COMPLIANCE.md`（APSL 2.0 和其他条款如何满足，以及
尚待核实的事项）、`THIRD_PARTY_LICENSES.md`（每个第三方组件的来源和许可）、`NOTICE`（简短的正式清单）。以上都不构成法律意见。

hakios 是一个实验性项目，目标是把 iOS 带到 Android 硬件上，并让 hakios 免费、人人可用。

维护者：
@oodze - 创始人
@netusd - 推广 / ceo-dev
@wannqn - 开发
@hxfuxyyXD - 开发
Rhaenja Hun（杭润嘉） — 开发 / 赞助

感谢 sicilium 提供的源码！
