# Xiaomi Mi 10 (UMI, Snapdragon 865)

This device port follows the `hakios` branch of unified upstream `7867dc140043cdc3151886d67735b3894414e7bf`.
The previous UMI kernel and userland history is retained by the integration merge.

<a id="锁屏密码进度与剩余步骤2026-11-22"></a>

## 锁屏密码进度与剩余步骤

更新于 2026-11-24。**原有 iOS 镜像的锁屏壁纸和原生密码键盘已由用户确认恢复。独立测试卷已验证改密中断后跨整机重启恢复；日常设置中的改密和关闭密码仍待验收。开发者模式因系统报告设备未激活而无法开启。**

| 项目 | 已有证据 | 验证范围 |
|---|---|---|
| 锁屏与显示 | `native-124` 使用原用户数据，用户确认锁屏和桌面壁纸、密码键盘正常。`native-129` 用同一正常镜像观察到从锁定到认证解锁，桌面画面可见壁纸和图标 | 129 的画面只覆盖桌面。后续密码故障测试在后台运行，未复测锁屏画面或 Metal/OpenGL |
| 改密、错误计数与等待 | `native-127/128` 验证改密互斥，锁屏和改密合计 8 次错误后经安卓重启仍执行 32 秒等待，到期后正确密码可用、旧密码被拒绝 | 8 MiB 独立卷，使用合成密码和受保护测试条目。[实机结果](experimental/native-keybag-transaction/gate-recovery-results.json) |
| 改密时服务中断 | `native-131` 发现保存失败后认证服务未自动恢复。`native-132` 验证提交前失败后原密码和条目可用，扣次后服务退出也能自动恢复。`native-136` 在新密码已落盘、服务尚未安装新记录或回执时中断，自动重启后新密码可用、旧密码被拒绝、原条目可读，只推进一代 | `native-138` 跨整机重启读回第 4 代，确认新密码可用、旧密码被拒绝、最初的条目可读。132、136、138 均同步成功并返回原厂安卓。[故障记录](experimental/native-keybag-transaction/persistent-fault-results.json) |
| 关闭密码 | `native-132/138` 均验证清空请求被拒绝。138 在改密并重启后复测，提交序号和袋内容保持一致，原受保护条目仍可读 | 尚未实现成功关闭密码后的数据处理，也未在真实用户数据上清空密码 |
| 开发者模式 | `native-137` 解锁后成功复用原有 USB 配对。手机拒绝显示开发者开关，原因是设备未激活；Xcode 报告相同状态 | 在原用户环境恢复原厂激活服务后，`native-141` 的配对与日志读取正常，激活状态查询两次超时，服务反复退出。同一内核的无界面对照 `native-143` 仍报告 UIK 操作不受支持。原厂崩溃报告在 `native-144/145` 确认服务启动时发生 `SIGTRAP`，具体原因未定。小米 10 尚无已知的苹果官方激活路径。[实机崩溃报告摘要](USB-PAIRING.md#stock-crash-report-from-the-existing-user-environment) |

### 日常使用还剩哪些验收

以下四个阶段按验收结果划分。第 1 阶段已有部分通过，当前没有足够数据估算完成日期。

| 顺序 | 下一项工作 | 通过条件 |
|---|---|---|
| 1 | 补齐隔离卷上的改密故障恢复 | 跨重启复读已由 138 通过。用可重建的独立副本补测两个客户端同时认证或改密，以及持久写入中断。每次恢复只接受已提交的记录，重试计数和等待符合预期 |
| 2 | 接入保留原用户设置的候选镜像 | 保留当前可用镜像作回退。用原生设置与密码键盘验证设密、改密、取消、错码和等待提示，复查壁纸及现有 USB 配对 |
| 3 | 完成关闭密码和重启后的密码验证 | 先在隔离卷用当前密码授权关闭。应保留的条目可恢复，只允许在设有密码时存在的钥匙串条目在成功关闭后删除；取消、错码、写入失败及重启都能得到确定结果。再在候选镜像验收改密后新密码跨重启可用、旧密码失效，以及关闭后重新设密 |
| 4 | 同一候选集中回归，验收后再接入日常构建 | 同轮核对锁屏及桌面壁纸、重锁、密码键盘、USB 配对和日志、GPU 的 Metal/OpenGL 绘制，以及触控、音频、网络和睡眠唤醒 |

整卷加密单独跟踪。当前 `/private/var` 仍未整体加密。后续还有保护类和钥匙串迁移、真实 UFS 加密读写与启动恢复、正式卷初始化与验收三个阶段。[加密计划](ENCRYPTION-PLAN.md)

[锁屏历史](LOCKSCREEN-PASSCODE.md) · [后台测试及排除的轮次](experimental/native-keybag-transaction/README.md)

<a id="hardware-usb-regression"></a>

### 2026-11-25 · 完整硬件与锁屏、USB 的合并验证

之前用于密码和 USB 的临时打包脚本会主动过滤 Wi-Fi、蓝牙、音频 DSP、扬声器、麦克风、相机、手电筒、SDX55、GPS、短信及传感器 DSP 的启动参数。该脚本为 61 MiB 的测试载荷预留空间。关闭基带后，还需要去掉测试版的通话服务作业，否则 SpringBoard 会在启动时一直等待。后来用这套配置验证日常功能，才出现多项功能一起消失。普通 UMI 构建仍保留相关驱动和配置。[旧 USB 测试的原因](USB-PAIRING.md#why-the-previous-images-went-black)

对两个归档镜像中实际打包的 APFS 卷逐项比对，硬件基线独有 148 个路径，其中固件树 101 项、SDX55 资源 14 项、工具 27 项、启动作业 5 项、测试数据 1 项（计数含目录）。除已知问题外，还涉及手电筒、GNSS、短信、待机采样，以及相机、GPU、电池和网络诊断工具。恢复镜像从硬件基线补齐载荷，沿用配对版本的激活配置，并停用两个会主动保持亮屏或反复探测存储的实验作业。原有七个 GPU 固件的内容在两个输入镜像中完全一致。

第四版镜像使用原用户数据临时引导。内核装入后的字节、入口和 `__TEXT` 地址与配对版本一致。辅助卷根目录为 `0755`，645 个条目通过独立读回，实际内核命令行为 606/607 字符。CommCenter 由系统直接启动，避免旧测试工具在无卡时等待约 100 秒才运行原生服务。真机基础启动自检 21/21 通过。

| 项目 | 本轮真机结果 |
|---|---|
| 锁屏、壁纸、显示 | 实际画面有彩色壁纸、时间及底部按钮，原密码完成首次认证解锁。界面合成持续产生 OpenGL 绘制帧；独立 Metal 运算尚未复测。 |
| 相机、手电筒 | 观察到前置 S5K3T2 与后置 S5KHMX 都实际开始送流，手电筒按 iOS 请求亮、灭。拍照保存和录像回放仍需单独验收。 |
| 麦克风、扬声器 | 语音备忘录出现录音波形，驱动连续每秒收到 48,000 帧，有非零峰值且读错误为 0。iOS 播放非静音数据时功放启动，静音后正常关闭。 |
| 指南针、定位服务 | Compass 读取到两千多个磁力计样本。「设置 → 隐私与安全」的定位入口得到用户确认。室外卫星定位精度待测。 |
| Wi-Fi、蓝牙 | 原生 Wi-Fi 服务一次扫描返回 37 个结果，自动加入时未选到网络，网页访问待验。蓝牙能打开，设置的搜索列表为空。蓝牙服务在一轮扫描中记录 47 条 BLE 广播，设置会话收到 0 条。 |
| USB | 原密码解锁后，Mac 使用既有配对完成加密连接并读取 275,064 字节系统日志。配对记录前后相同。 |
| 蜂窝、通话、短信 | 无 SIM 卡状态下，`umi-cell-v21.img` 实机在 120 秒全程测试中保持状态栏「无SIM卡」、隐藏搜索信号条、控制中心蜂窝数据开关置灰禁用，且跨过 60 秒窗口不再回退；插物理 SIM 卡后，基于 `cell-fix1` 实机镜像（`umi-battery-cell-fix1.img`）在卡槽 2 中国联通 5G NR SA 下完成 `en1` DNS/HTTP 200、WMS/IMS 就绪，用户实测打电话、蜂窝上网与发送短信均恢复正常。 |

临时镜像 `umi-hardware-v4.img` 的 SHA-256 为 `8ccb0739682ce2b421c37983b6d8dc14e45e557e6eaa1349c93c0804eda4f3c5`。真机使用 `fastboot boot`，正常开机用的安卓启动分区保留原样。[构建、读回校验和启动说明](experimental/native-usb/README.md#rebuilding-the-combined-hardware-and-paired-usb-image)

本轮主机回归覆盖显示、Metal 启动参数、相机会话与预览、SDX55 设置及无卡状态、解锁后 USB 交接窗口。整仓 `prepare.py verify` 仍会报告提交 `4b09a24` 修改过的 `xnu/files/osfmk/arm64/loader_return.c` 与上游模板清单不一致，本次归档镜像的独立构建和读回已通过。

**屏幕使用时间。** 旧提交 `c7dcce0` 隔离了 PosterBoard 的壁纸存储，并在首次初始化时为 ScreenTimeAgent 创建数据库目录。第四版保留了原版的隔离库、目录清单和 ScreenTimeAgent 作业。实机记录了 `store isolation installed`。这次 06:13:10，设置进入 `STAdminPersistenceController`，随后界面快照超时，10 秒的场景更新看门狗也触发。现有日志没有报告该数据库已删除。另查到持久卷已初始化时，启动代码会提前返回，跳过目录清单。第五版在 launchd 启动前以 mobile 身份补查目录，缺失时才创建，保留现有数据文件。主机测试覆盖首次创建、重复启动、保留文件及 inode、拒绝符号链接和同名普通文件，镜像 646 个条目通过读回。与第四版逐项对比，辅助卷仅变动启动脚本及新增的目录检查工具，内核、加载器代码、设备树和硬件参数一致。页面能否恢复仍须在实机上确认。[旧修复](#screen-time-and-wallpaper-storage)

**第九版复查。** 11 月 25 日 22:19:34，设置创建了 `STAdminPersistenceController`；22:20:43 界面快照超时，22:20:49 起多次触发 10 秒的场景更新看门狗。第九版的启动日志记录了 PosterBoard 壁纸存储隔离已加载。镜像中的隔离库及 ScreenTimeAgent 作业和此前硬件基线逐字节一致，启动脚本也调用了数据库目录检查。该次操作的日志没有出现 `RMAdminStore-Local.sqlite` 文件名或该库被删除的记录。页面卡顿已复现。

**第十版数据库实测。** 11 月 25 日在原用户数据卷上、launchd 启动前，以 `mobile` 身份检查。既有 `Application Support` 和 `com.apple.remotemanagementd` 都可写、可进入。主库 `RMAdminStore-Local.sqlite` 可读，大小为 516,096 字节，16 字节 SQLite 文件头有效；WAL 为 2,344,312 字节，SHM 为 32,768 字节。三个文件的属主、属组均为 501。检查仅读取元数据和主库文件头，未读取使用记录或重建文件。这次启动没有复现旧故障中的数据库缺失。库页和 WAL 的一致性、设置主线程的阻塞点仍待确认。镜像与第九版只有目录检查程序和它的启动命令发生变化。

**屏幕使用时间打开卡死定位与修复（2026-11-26）。** 在临时诊断镜像 `umi-st-diag.img`（基于 `v12final` 充电内核）上，启动前只读副本经 `libsqlite3` 验证 `PRAGMA quick_check` 与 `PRAGMA integrity_check(10)` 均为 `ok`（99 个对象，`wal_checkpoint` 569/569 帧正常）。解锁后线程栈采集显示，`Preferences` 与 `ScreenTimeWidgetExtension` 主线程均阻塞在 `CoreData` (`NSXPCStore`) -> `xpc_connection_send_message_with_reply_sync`，而 `ScreenTimeAgent` 在首次解锁前被拉起（`MKBUserUnlockedSinceBoot() == 0`），因 `mkjobs.py` 清除了 `com.apple.ScreenTimeAgent.plist` 的 `LaunchEvents` 而一直空等在 `CFRunLoopRunSpecific`，未收到 `com.apple.mobile.keybagd.first_unlock` 从而未启动 `[STAgent start]`。在 `devices/xiaomi-mi-10/overlays/userland/mkjobs.py` 与 `devices/xiaomi-mi-10/experimental/native-usb/tools/build-hardware-profile.py` 保留 `LaunchEvents.com.apple.notifyd.matching` 后，实机测试（`st-test1`）与用户均确认「设置 → 屏幕使用时间」及桌面小组件均恢复正常打开（0 次主线程卡顿，加载 84 条历史使用记录），同时构建并校验了无诊断插桩镜像 `umi-screentime-v13.img`。日志同时记录新增使用记录持久化时 `ScreenTimeAgent` 仍因 `UsageTrackingAgent` / `ContextKit` 返回 `com.apple.siri.context` Code 7（`Feature is disabled or unavailable`）而失败，留待后续单独处理。

**原生 USB 亮屏断连定位与修复（2026-11-28）。** 针对 `st-test1`（149 秒断连）与 `usb-diag1`（28 秒断连，Mac 端报 `0xe00002ed` 传输错误后设备消失），在 `UmiDwc3Xdci.cpp` 的临时寄存器监控版本 `usb-diag1` 留存日志中观测到：掉线前 `GCTL=0x102000`（`DSBLCLKGTNG=0`），掉线后在未触发 `XDCI_POWER_OFF`（`pwoff=0`）的情况下，`DWC3`（`dctl=0xf00000`、`gctl=0x102001`、`gusb2=0x102500`）与 `QSCRATCH`（`hs=0x10000000`、`ss=0`）同时退回硬件上电复位默认值；而在稳定运行的对照 `usb-diag2`（571 秒，含自动锁屏与物理拔插重连）和 `usb-diag3` 中，全程 `gctl=0x102001`（`DSBLCLKGTNG=1`）。提交 `b3719be` 更新 `devices/xiaomi-mi-10/experimental/native-usb/driver/UmiDwc3Xdci.cpp`：在 `gdsc()` 中同时清除 `HW_CONTROL` 与 `SW_COLLAPSE`（`rmw(reg, 3u, 0)`），在 `XDCI_CONTROLLER_RESET()` 中显式置位 `GCTL.DSBLCLKGTNG=1`，并增加轻量看门狗线程 `usbWatchdogThread`（正常零日志输出，仅在连续两次检测到意外上电复位丢失 `hs`/`ss`/`gusb2`/`dctl` 配置时重配时钟、PHY 与 PIPE 并执行 `cable(false) -> cable(true)` 自动恢复）。干净镜像 `umi-usb-v14.img` 及后续 `umi-st-v15.img` 两轮实机均通过 Phase A（180 秒 syslog `rc=0`）+ Phase B（90 秒空闲 `9/9` 在线）+ Phase C（30 秒复测 `rc=0`）并正常原生重启回安卓。

**屏幕使用时间使用记录持久化修复（2026-11-28）。** 日志分析表明 `coreduetd` 已正常写入并查询应用使用事件（`count=84` 等），但 `UsageTrackingAgent` 经 `Categories` 调用 `ContextKit`（`ContextService`）为网页域名分类时，因缺少 `com.apple.MobileAsset.ContextKit` 索引资产（`No effective index path; isClassCLocked=0`）返回 `com.apple.siri.context` Code 7（`Feature is disabled or unavailable`），导致 `ScreenTimeAgent` 在 `STFetchUsageOperation` 中直接放弃落盘（`Cannot persist usage, unable to fetch`）。提交 `3330b49` 新增 `devices/xiaomi-mi-10/overlays/userland/src/umi_usagetracking.m` 并接入 `overlays/userland/build.sh` 与 `experimental/native-usb/tools/build-hardware-profile.py`，仅注入 `UsageTrackingAgent` 进程挂钩 `CTCategories` / `CTCategory` 域名分类方法：正常返回时原样透传，仅当收到 `com.apple.siri.context` 或 XPC `4099` 错误时回退返回标准 `Other`（`DH1009`）分类并清除错误。含该修复的 `umi-st-v15.img`（助卷 647 条目读回一致）实机启动确认 `UMI UsageTracking: installed 4 ContextKit fallback hooks`，全程 0 次 `Code 7` 或 `Cannot persist usage` 报错，`UsageTrackingAgent` 正常汇总使用时长（如 `546s`、`53s`、`14s`、`778s`），`ScreenTimeAgent` 在 Phase A 回补落盘 `Fetched 12 reports`（Nov 18 至 Nov 28）并在后续增量周期持续记录 `Successfully persisted reports` 与 `Successfully persisted usage`。

**无 SIM 卡全链路状态修复（2026-11-28）。** 当未插 SIM 卡运行 SDX55 会话时，此前存在三处断层导致界面出现「无服务」或 60 秒后退回「正在搜索」：（1）`CommCenter` 启动早于 `umi_commcenter_start()` 发布 `AppleBaseband`，导致 `umi_commcenter_boot.c` 在构造函数检查 `!sdx55_online()` 后提前退出，既未接管 `BootControllerLegacy` 也未安装状态桥；（2）`umi_cell_settings.m` 未同步拦截现代 iOS 16 状态栏聚合链路及 `STTelephonyStateProvider`（且 `registrationStatus` 枚举 `2` 为 `registered`、`3` 才为 `notRegistered`）；（3）SDX55 上线后空卡槽上报 `card_state == 2`（`error_cards != 0`、`present_cards == 0`），使 `umi_pcie2.c` 中 `sdx55_wait_registration` 在 60 秒后返回 `ETIMEDOUT` 并退出 `sdx55_run_data_call`，随后 `umi_commcenter_stop()` 与 `sdx55_status_session(false)` 将 `cell_view.active` 清零。本次统一修复上述三层：（a）`umi_commcenter_boot.c` 无条件安装状态桥并在 `attach_running_modem()` 中有界轮询 `sdx55_online()`，`umi_commcenter_state.m` 在无卡时向 `CTXPCServer` / `CTXPCClientHandler` 上报 `kCTSIMSupportSIMStatusNotInserted`、`kCTRegistrationStatusNotRegistered`、0 格信号、`nil` 运营商及不可用蜂窝数据；（b）`umi_cell_settings.m` 挂钩 `STTelephonyStateProvider`（`isSIMPresentForSlot:NO`、`needsUserIdentificationModule:YES`、`isRadioModuleDead:NO`、`registrationStatus=3`）、`SBStatusBarStateAggregator` / `_UIStatusBarCellularItem` / `_UIStatusBarSignalView` / `UIStatusBarServer`（顶部状态栏显示 `无SIM卡` / `No SIM` 并隐藏搜索信号条）、`ConnectivityModule`（控制中心蜂窝开关 `setInoperative:YES` / `setEnabled:NO` 并显示 `无 SIM 卡`）与设置「蜂窝网络」页面；（c）`umi_pcie2.c` 在 `seconds == 0` 交互会话遇到 `ENODEV` 或 `ETIMEDOUT && present_mask == 0` 时保持 `cell_view.active` 与 `CommCenter` 挂载状态并每 2 秒轮询 `CELL_UIM` 等待关机或后续插卡（仅在 `present_cards != 0` 时重触发注册）。实机验证镜像 `umi-cell-v21.img`（助卷 647 条目 `apfsck -cw` clean）在 Mi 10 上通过 120 秒配对系统日志抓取（`5,939,200` 字节、`36,868` 行，覆盖 60 秒超时窗口后），`STTelephonyStateProvider` 与 `SettingsCellular` 全程保持 `kCTSIMSupportSIMStatusNotInserted` / `notRegistered`，全程 0 次「无服务」、「正在搜索」或搜索信号条重现。

**发热定位、按需动态调频 `cpufreq=2` 与 SMB5 交接后 AICL 修复（2026-11-28）。** 针对 `umi-cell-v21` 运行期间设备明显发热的问题（启动即进入 `heavy`、核心峰值 `79.5 °C`、`53` 次降频、电池净电流 `−812` 至 `−1256 mA` 且电池温度 `46.0 °C`），通过临时诊断内核 `umi-cpu-diag1` 每 5 秒采集全核忙碌率与按进程 / 内核线程 CPU 耗时，确认桌面待机状态下 7 核总占用仅 `21%–40%`（平均单核 `3.0%–5.7%`，无恶意后台死循环空转）。真实原因有两项：（1）`cpufreq=1` 将小/大/超大核全程固定在 `1804 / 2419 / 2841 MHz` 最高频率/电压档位，仅靠 `75 °C` 被动阈值才降频，轻载待机即维持 `62.0–72.1 °C`，打开「设置」或触发前台绘制/缓存清理时即冲至 `79.1 °C`；（2）`oem pair-usb` 交接重新枚举 USB 后，SMB5 硬件输入限流跌回 `500/500 mA`（`aicl=0`），而 `umi_smb5_update_icl()` 因配置寄存器 `0x70` 仍保持 `3000 mA` 而提前返回，未重跑 AICL，导致系统长期由电池以约 `1 A` 补充供电并加剧机身与电池升温。本次合入两项修复：（a）新增 `overlays/xnu/files/bsd/dev/umi_cpu_policy.h` 并在 `hakios.cpufreq.c`、`hakios.thermal.c`、`hakios.input.h`、`loader.c`、`loader-hardware-cmdline.patch`、`boot.args` 与 `build-hardware-profile.py` 默认启用 `cpufreq=2` 按需调频（待机回落 `800 / 1000 / 1200 MHz` 目标下限、默认上限 `1600 / 2000 / 2250 MHz`、电池 `>= 43.0 °C` 启用 `1300 / 1550 / 1750 MHz` 温控上限并在降至 `<= 41.0 °C` 满 15 秒后解除）；（b）在 `umi_pm8150b_battery.h` 检测 `target_ma > 500 && settled_ma <= 500 && !(aicl_status & 0x01)` 时限频触发 `RERUN_AICL`（带 3 tick 冷却与最多 3 次重试）。主机策略测试 `python3 devices/xiaomi-mi-10/tools/test-umi-cpu-policy.py` 通过；Mi 10 实机 `umi-cpu-fix1.img`（开机 + 120 秒解锁运行）全程请求频率在待机回落 `787 / 940 / 1190 MHz`，开机最高温度由 `77.9 °C` 降至 `56.6 °C`，桌面待机回落至 `57.0–58.5 °C`（`nominal`，操作瞬时峰值 `67.1 °C`），`heavy` 降频次数降为 **`0` 次**，USB `ICL(settled)` 恢复至 `1350 mA`（`aicl=0x41`）、电池净电流转为 `+397` 至 `+436 mA`（`charging=1`），且无 SIM 卡状态保持正常。

**待机与熄屏发热修复：熄屏待机、GPU 按负载调频、内存带宽按需投票（2026-12-05，`32ca205`）。** cpu-fix1 之后亮屏待机仍为 `57.0–58.5 °C`，熄屏时也是 `60.8→57.7 °C`。原因是 iOS 熄屏只把 CoreBrightness 背光系数设为 0，本移植没有对应通路：面板保持原亮度，`cpufreq=2` 的 `800/1000/1200 MHz` 频率下限不降，RPMh 内存投票常驻 `16383`，GPU 固定 `587 MHz`。修复后 backboardd 按触摸检测模式写入 `kern.hakios.display_on`。熄屏时面板 DCS `0x51` 置 0，取消 CPU 下限并封顶 `1200/1400/1400 MHz`。GPU 每 100 ms 按 3D 核心忙碌度在 `305–587 MHz` 间调频，内存只在亮屏且 GPU/CPU 忙时投 `16383`，其余时间投 `1024`。实机 `umi-standby1`（内存启动）亮屏待机 `44.2–46.9 °C`（内存满档仅占 8% 时间），熄屏 7 分钟以上 CPU `300/710/844 MHz`、`45.7→43.0 °C`，无 GMU、RPMh 或 panic 错误。日常 `run.sh ios` 镜像已换用该内核。[实测与开关](#locked--display-off-standby-heat)

**插卡蜂窝会话稳定性与故障隔离修复（2026-11-28）。** 针对合并镜像插入物理 SIM 卡后偶发无法上网、短信或通话的问题，`umi_pcie2.c` 中 `sdx55_run_data_call()` 此前在交互模式（`seconds == 0`）仅对无卡（`present_mask == 0`）重等待，一旦在插卡或热插拔过渡期间遇到注册超时（`ETIMEDOUT`）、WDA/WDS 配置错误或运行期 `sdx55_data_bearer()` 报错（如 `ENETDOWN`），就会退出会话并联动调用 `sdx55_voice_finish()`、`sdx55_sms_finish()` 与 `umi_commcenter_stop()`。本次在交互模式下保留语音、短信和 `CommCenter` 在线状态并按 5 秒退避重试注册与 WDS 承载（仅当 `CELL_UIM` 报告拔卡或换卡时重置等待并去激活旧 UIM 槽位），同时在 `sdx55_voice_begin()` 重置 `poll_after`/`ims_after = 0`、在 `umi_sdx55_sms.inc` 清理 `sms_worker.subscription`、将 SDX55/通话/蜂窝设置状态同步输出至内核 `printf` / `os_log`，并在 `test-sdx55-data-call.py` 新增 `interactive_hotplug_and_wds_recovery()` 测试。22 项 SDX55 与硬件策略主机测试全部通过；Mi 10 实机 `umi-battery-cell-fix1.img`（SHA-256 `d4b87ac6fb88dd90fe38b6d387b3e909299893868de55b6d387b3e909`，实测卡槽 2 中国联通 `46001` 5G NR SA、`en1` DNS 与 HTTP 200 通过、SMS 接收就绪、IMS `registration=2 voice=2`）由用户实测确认打电话、蜂窝上网与发送短信均恢复正常，SMB5 充电（`ICL settled 1150–1200 mA`、`charging`）与 `cpufreq=2` 保持正常。

**存储容量对齐与 SystemGroup 容器权限前置修复（2026-11-29）。** 此前 `libMobileGestaltExtensions.dylib` 的 `NANDSize()` 通过 `IOBSDNameMatching(..., "disk0")` 读取 IOKit `"Size"` 属性，而 `hakios.ufs.c` 未注册 `disk0` 导致 `TotalDiskCapacity` 返回 `-1`；同时 `StorageData.framework`（`STStorageDiskMonitor`）通过 `getattrlist("/", {ATTR_VOL_SIZE | ATTR_VOL_SPACEFREE})` 读取只读根文件系统 `system.apfs`（`2,889,625,600` 字节，约 `2.89 GB`），与基于 `/dev/ufs_data`（`/private/var`，`73,014,444,032` 字节）的可用空间及「设置 → 通用 → 关于本机」显示严重不一致。本次修复分两部分合入仓库：（1）在 [overlays/xnu/hakios.ufs-disk0.patch](overlays/xnu/hakios.ufs-disk0.patch) 中为 `iokit/Kernel/hakios.stubs.cpp` 新增 `hakios_register_disk0(uint64_t size_bytes)`，并在 `bsd/dev/hakios.ufs.c` 新增 `hakios_ufs_register_disk0()` 于初始与二次 `hakios_ufs_init()`（IOKit 平台就绪后）按 `ufs_part_bytes(ufs_volume_part)`（或 `"darwin"` 分区）向 IOKit 注册带 `"BSD Name"="disk0"` 与 64 位 `"Size"` 属性的 `disk0` IOService；（2）新增 [overlays/userland/src/umi_storage_settings.m](overlays/userland/src/umi_storage_settings.m) 并由 `build-hardware-profile.py` 编入 `lib/umi-gps-ui.dylib`，按需在 `Preferences` 加载时 hook `STStorageDiskMonitor`（`init` 与 `updateDiskSpace`）及 `PSGAboutDataSource`（`_setValue:forSpecifierWithKey:`），统一通过 `getattrlist("/private/var", ...)` 同步 `_deviceSize`、`STStorageSpace` 与 `User Data Capacity`。Mi 10 实机启动 `umi-battery-cap1.img`（`sha256: 55a36ec03a887a00b6008441cb313a6e969b387f2795c906c31647e7c48630a8`）已验证通过配对 USB 读取 `TotalDiskCapacity = 73014444032`（精确等于 `TotalDataCapacity 70137794560 + TotalSystemCapacity 2876649472`）、「关于本机」显示 `73 GB`（可用 `71.41 GB`）、「iPhone 储存空间」显示 `TOT: 73.01 GB / USE: 2.14 GB / AVL: 70.87 GB`（UI `2.14 GB of 73 GB used on device`）。针对实机核查发现的后续两项问题（`-[STStorageDiskMonitor updateDiskSpace]` 实为 `void` 返回并写入 `_storageSpace` 导致 `cap1` 将 `Purgeable` 覆盖为 `0 KB`，以及持久 HFS 卷上 `/private/var/containers/Shared/SystemGroup/*` 存在 `-2/-2` / `000` 或属主异常导致 `installcoordinationd`、`AssetCacheLocatorService`、`analyticsd`、`bluetoothd` 等服务持续报 `Code=13` `Permission denied`），在 `umi_storage_settings.m` 改用 `void` 原函数签名并经 `object_getIvar` 与 `_purgeableBytes` / `purgeableBytes` 保留原可清理空间，同时新增 [systemgroup-repair.c](experimental/native-usb/tools/systemgroup-repair.c) 并接入 [build-hardware-profile.py](experimental/native-usb/tools/build-hardware-profile.py) 在 `exec /sbin/launchd.ios` 前运行 `/redwood/bin/systemgroup-repair` 修正各已知 SystemGroup 容器属主（`mobile:501`、`_analyticsd:263`、`_iconservices:276`、`root:0`）与最小遍历权限；`umi-battery-cap2.img`（`sha256: b39976959841f7f9f4e07945a5810fdb0bf45cb44d6af7db3d9bdeefe6ecdb99`）已完成 `-Wall -Wextra -Werror` 编译打包、APFS `apfsck -cw` 与全部 25 项宿主机测试，待下一次实机启动核验 `Purgeable` 数值与 `SystemGroup` 守护进程日志。

**iOS 关机直接断电修复（2026-11-29）。** 此前在 iOS 中执行「设置 → 通用 → 关机」或滑动关机时，内核在 `bsd/kern/kern_shutdown.c` 传入 `HOST_REBOOT_HALT`，经 `osfmk/kern/machine.c` 调用 `halt_all_cpus(FALSE)` 后，与普通重启一样调用无参 `loader_return()` -> `loader_jump(0, 0)`，导致 UEFI loader 在 `hc_take_back()` 后清屏打印 `"the session is over; the phone is in the loader."` 而不真正断电。为以最小改动复用现有多核收敛、外设静默与 UEFI/PSCI 复位路径：（1）在 `xnu/files/osfmk/arm64/loader_return.c` 新增 `loader_poweroff()` 与原子标志 `loader_poweroff_requested`，并在 `loader_jump()` 中按该标志传入退出原因码 `3`（保障经 `psci_smp_stop_others()` 移交到主核 7 时仍可准确传递关机意图并完整静默 UFS/GPU/Wi-Fi/SDX55/ADSP/DWC3）；（2）在 `xnu/hakios.patch` 的 `halt_all_cpus(boolean_t reboot)` 中于 `!reboot` 时调用 `loader_poweroff()`；（3）在 `devices/xiaomi-mi-10/loader/loader.c` 与 `devices/xiaomi-mi-10/experimental/native-usb/patches/loader-hardware-cmdline.patch` 中，在 `hc_take_back("the kernel came back")` 之后检查 `loader_ctx[CTX_REASON] == 3`，直接调用 UEFI `ST->rt->reset_system(2 /* EfiResetShutdown */, 0, 0, NULL)` 并保留 `psci_call(0x84000008u, 0, 0, 0)` 兜底断电；重启（`reboot == TRUE`）、`oem stop` 与 kernel panic 仍保持原因码 `0` 返回 loader 收集日志。构建验证通过 `umi-battery-poweroff1.img`（`sha256: 0f4bf51386e2b5de1d3de317f36ae3847ef03a365efdff8ba0b7f8c5695d669c`，APFS `apfsck -cw` clean，647 项读回一致）及 25 项宿主机测试，小米 10（`ef040a59`）实机由用户验证可直接关机断电、不再显示 `"the session is over"`。

**锁屏改密、清除密码与全卷加密现状（2026-11-28）。** `passcode-v16` 已在保留用户数据的环境下补全锁屏修改密码与清除密码流程（`umi_aks_state.h`、`umi_aks_crypto.h`、`item-keys.c`、`UmiAksNative.h`、`ui-controller.c`），主机 ASan/UBSan 测试与实机跨重启设置/清除密码均通过；`/private/var` 全卷 `CPROTECT` 加密仍处于未开启状态（受 `hakios.ufs.c` 拒绝 `bufattr_cpx`、`hfs.h` 临时夹具保护开关、`UmiHfsKeys.h` 仅支持单试验卷 A/C 类密钥以及 `MiniAppleKeyStore.cpp` 仍用旧测试封装限制，待按 [加密计划](ENCRYPTION-PLAN.md) 继续推进）。

**蓝牙搜索（第四版实机）。** 11 月 25 日 06:09:16、22、35，`bluetoothd` 在三轮扫描中分别记录 54、39、47 条 BLE 广播，每轮丢包均为 0。最后一轮结束时，设置会话报告收到 0 条。同期也发起过经典蓝牙查询，BLE 计数无法判断经典耳机能否被发现。06:09:22 设置请求关闭蓝牙，次秒守护进程因 `SIGSEGV` 退出。重启后系统找到了蓝牙自己的共享容器，但 SQLite 对其 `Library/Database` 执行 `lstat` 返回 `EACCES`。“已配对设备”缓存创建失败一次，“其他设备”缓存失败八次，扩展错误码均为 3338。设置会过滤广播，这些记录还不能确定缓存错误是否足以解释空列表。旧提交 `b7122b2` 记录过经典设备发现和加密配对，本轮主机 H4 分帧及 QCA 应答测试通过。

**第六版候选。** 用户解锁后，现有蓝牙兼容库检查 HFS 持久卷上的蓝牙缓存目录。遇到访问被拒或必需目录缺失时，它才请求原生容器管理器恢复现有蓝牙组的标准目录结构，并记录结果。主机测试覆盖健康目录、锁屏、系统拒绝请求、符号链接及已有文件的内容和 inode。镜像的 646 个条目已读回校验，与第五版相比只有 `/lib/libhakios.bluetooth.dylib` 变化。[构建与验证说明](experimental/native-usb/README.md#rebuilding-the-combined-hardware-and-paired-usb-image)

11 月 25 日用原有配对读取第四版报告目录，解锁后又完成了系统报告归集。`DiagnosticLogs` 为空，归集前后均未找到 `bluetoothd` 的独立报告。系统日志记录了 PID 24 因 `SIGSEGV` 退出，随后 PID 316 再次扫描。重启时保留的控制台也未找到该次蓝牙故障的调用栈。

<a id="bluetooth-v6-device-test"></a>

**第六版实机验证（11 月 25 日）。** 通过原生诊断服务重启，从原厂安卓临时启动校验过的第六版镜像。原密码解锁后，Mac 使用现有配对成功采集 iOS 系统日志。下表时间取自这次启动的手机日志。

| 观察项 | 实机结果 |
|---|---|
| 设备发现 | 06:52:55、06:53:07，蓝牙服务分别统计到 21、30 条 BLE 广播，丢包均为 0。两轮设置会话各收到 0 条。尚未验证发现可配对的经典蓝牙设备。 |
| 关闭蓝牙 | 06:52:56，设置发起关蓝牙请求，PID 25 在同一秒因 `SIGSEGV` 退出。系统重新启动了 PID 200，随后恢复扫描。 |
| 缓存目录 | 新进程请求容器管理器恢复目录，系统返回 `client is not entitled`（代码 55）。访问 `Library/Database` 仍返回 `EACCES`（13），“已配对设备”和“其他设备”缓存仍打不开。 |
| 设置返回桌面 | 用户看到打开蓝牙后设置退回桌面。06:53:07，SpringBoard 记录了来源为 `HomeButton` 的返回桌面请求；下一秒设置仍为 PID 195，状态为 `suspended, isAlive: true`。本次归集没有找到设置或蓝牙服务的独立崩溃报告。 |

**第六版状态栏电量（11 月 25 日）。** 手机 19:22 的桌面截图右上角显示数字 80，图标内只有一小段红色填充，并带有闪电。启动日志曾记录 80%。截图前后，内核在 19:21:33 以 3713 mV 估算 12%，在 19:24:33 以 3704 mV 估算 10%。同期配对 USB 电池接口返回 `BatteryCurrentCapacity=100`、`HasBattery=false`、`GasGaugeCapability=false`。第四版和第六版的启动参数都含有 `battery=1`，这会选择加载器的电池读取路径并跳过 ADSP 电量计。红色填充与低电量估值相符，数字与开机值相同；实际剩余容量和数字停留在 80 的具体位置还未确认。后续用电量计样本核对系统电源服务和状态栏的更新。

<a id="umi-battery-device-test"></a>

**PM8150B 电量计与 SMB5 充电（11 月 25 日）。** 原厂安卓的 `bms`、`battery` 分别对应 PM8150B 电量计和 SMB5 充电器。在同一根 Mac USB 线上，安卓报告正在充电，电量从 12% 升到 18%，充电计数也随之增加。第七版保留 `battery=1` 的固件初始化，通过 PMIC 的只读接口检查电量及电压、电流的两份寄存器读数一致后，将测量值公布给 iOS 电源服务。USB 连接、充电阶段和电池端净电流分别判断。镜像对比确认 646 个用户态条目以及 GPU、显示和 USB 启动参数与第六版相同。

| 验证项 | 结果 |
|---|---|
| 状态栏与系统电源服务 | 切换前安卓为 18%。第七版解锁后用户看到接近 18%，配对接口同时报告 `HasBattery=true`、`GasGaugeCapability=true`、`BatteryCurrentCapacity=18`。随放电电量计随后报告 17%。第六版的开机数字滞留问题在这次验证中已消失。 |
| Mac USB 数据口（第八版） | 第八版 SMB5 记录输入有效、充电使能、USB 输入未暂停，识别结果为 SDP（普通下行数据端口）。输入限流及自动检测后的限流均为 500 mA。电池端多次测得净放电，例如 −538 mA，此时 iOS 报告外部电源已接入、未在充电。 |
| SMB5 充电修复（2026-11-26，`v11diag`/`v12fix`/`v12final`） | `v11diag` 实机读出 Mac USB-C 口在 `TYPE_C_SNK_STATUS_REG`（`0x215:0x06`）广播 `0x02`（Type-C 3.0 A），`USBIN_LOAD_CFG_REG` 已启用 `ICL_OVERRIDE_AFTER_APSD_BIT`，`FCC=1500 mA`、`FV=4400 mV`，仅 UEFI 将 `USBIN_CURRENT_LIMIT_CFG_REG`（`0x213:0x70`）留在 500 mA。`v12fix`/`v12final` 确认 `0x213`/`0x216`/`0x210` 的 SPMI 属主均为 0（HLOS），按 Type-C Rp（3.0 A / 1.5 A）优先与 APSD 回退配置 `SW_OVERRIDE_HC_MODE` 并触发 `AICL_CMD_REG`（`0x216:0x44`）重跑 AICL。实机 `ICL(max/status/settled)` 升至 `3000/1700/1700 mA`，电池净电流转正至 `+445`–`+733 mA`，`charging=1`，桌面右上角显示绿色充电图标与闪电；回退安卓前后 `Charge counter` 分别实增 `+22,183 uAh`（`v12fix` 90 秒，本地构建截图已确认）和 `+15,685 uAh`（`v12final` 85 秒）。 |

本次 `v12fix`/`v12final` 在 `oem darwin-usb-delay` 启动后、未执行 `oem pair-usb` 交接的阶段完成验证（温度仍由 UEFI 缓存提供 28–30 °C；若执行 `oem pair-usb`，`charger-owner.patch` 会将缓存温度置为 −273 °C 并由 `hakios.battery.cpp.patch` 移除 `Temperature` 属性）。切回 500 mA 普通 SDP 端口的回退逻辑已合入代码，和独立墙充/PD 充电头一样仍待实机单独切换复测。寄存器定义及转换依据来自[小米 UMI 燃料计驱动](https://github.com/MiCode/Xiaomi_Kernel_OpenSource/blob/umi-q-oss/drivers/power/supply/qcom/fg-util.c)、[SMB5 寄存器定义](https://github.com/MiCode/Xiaomi_Kernel_OpenSource/blob/umi-q-oss/drivers/power/supply/qcom/smb5-reg.h)和[SMB5 限流逻辑](https://github.com/MiCode/Xiaomi_Kernel_OpenSource/blob/umi-q-oss/drivers/power/supply/qcom/smb5-lib.c)。

## 第九版蓝牙搜索实机记录

2026-11-25，用户确认第九版可以在「设置 → 蓝牙」搜到设备。手机在 22:18:37 和 22:18:42 两次记录 `Discovered device`。期间 Mac 开着蓝牙设置，主机报告可被发现。日志没有确认列表中的设备身份。设置的 BLE 会话仍报告交付 0 条广播，该计数无法单独判断列表是否可用。

第六版曾请求系统重建蓝牙缓存目录，被容器管理器拒绝（代码 55）。第九版移除了这个请求，并在原生解锁后以蓝牙服务身份只读检查目录。实测服务 UID/GID 为 501/501，共享目录和蓝牙容器均可进入，但容器内的 `Library` 属主和属组均为 −2，模式为 000，进入时返回 `EACCES`。服务明确记录会因此忽略部分未配对设备。这解释了缓存打不开的原因。此次发现设备时权限依然如此，尚不能确定之前列表为空的唯一原因。

关蓝牙仍有故障。22:18:50，设置关闭蓝牙，PID 25 开始退出协议栈，下一秒因 `SIGSEGV` 终止。22:18:52，开启蓝牙的请求由新进程 PID 188 处理。系统报告服务尝试生成 309 崩溃报告，其写入服务没有连接成功；通过已有 USB 配对归集后未得到可用于确定故障函数的报告。配对、音频及开关稳定性仍待验证。

第九版相对于手机原先的第八版仅更新蓝牙兼容库并加入原装按需 ReportCrash 作业，辅助卷 647 个条目全部读回一致。内核逐字节相同，功能启动参数相同。主机测试覆盖缺失目录、拒绝访问、符号链接和已有数据保护。

## 系统文件选择器 · 2026-11-29

**日常 iOS 已能打开文件选择器。「在我的 iPhone 上」已在隔离测试中可浏览、新建文件夹和存储照片，修复已加入日常镜像并刷入手机（12 月 6 日，见本节末尾）。** 实机隔离日志已确认，首次解锁后，`fileproviderd` 加载用户的 File Provider 资料库时，因日常数据卷为 HFS 而跳过该卷。此前在原有 HFS 数据卷上，先将两份旧索引备份到 Mac。迁移后，手机保留的两份原件与 Mac 备份的 SHA-256 逐一匹配。iOS 重新生成了 `SystemDataOnly` 和普通索引，两份文件的 inode 均已改变。用户解锁后再次点开「Install IPA File」，「浏览」页面正常打开。

2026-11-29 原生 USB 接管后的实机截图显示，「浏览」只列出标签，缺少「位置」和「在我的 iPhone 上」。Mac 已从普通 AFC 的 `/Downloads` 回读一个 7,901 字节的测试 IPA，并与原文件逐字节比对通过。AFC 的媒体目录和文件选择器是两个不同的访问入口。手机 UFS 系统镜像包含 `fileproviderd`、本地存储扩展和「文件」App 的主程序，实机日志也记录了 `fileproviderd` 进程活动。当前验收尚未覆盖在选择器中选中该 IPA。

用户在「编辑」中打开该位置后，点「完成」位置再次消失。同期 DocumentManagerCore 报告 `storageURLs is empty`。离线只读核对容器元数据后，确认 `group.com.apple.FileProvider.LocalStorage` 已存在，其下缺少 `File Provider Storage`。一次性工具以 `mobile` 身份补建了该目录和 `Downloads`，将同一测试 IPA 复制过去并完整读回。用户复测仍只有标签。因此补目录尚未修复位置列表，此工具未加入日常镜像。

系统自带的「文件 → 浏览」也缺少本地位置。用同一份日常数据作只读底本，在内存副本中让 `launchd` 以 `mobile` 身份运行原厂 `fileproviderctl`。五轮检查（包括解锁并打开「文件」后）均能读到下载目录中的测试 IPA。`listproviders` 均列出 `com.apple.FileProvider.LocalStorage`，但 `domain list` 均显示 `Local Storage (disabled)`。20F66 扩展的 `Info.plist` 声明默认启用。先前从 `/etc/rc` 启动的查询收到了 XPC 错误 141，未得到服务端状态。本地位置为什么保持停用、启用后能否枚举下载项，仍需验证。

日常卷的 `Library/Application Support/FileProvider` 中已有迁移完成标记，仅照片提供程序保存了 `Domains.plist`。两次隔离对照分别复测了迁移和启用状态。移开标记后，系统重新生成标记，本地位置仍停用。另一次仅为本地默认位置创建状态文件，`mobile` 实际读回 `Enabled = true`，服务仍报告停用。原厂工具枚举本地根目录返回 `NSFileProviderErrorDomain -2001`（找不到提供程序）。这两种改动只用于内存副本。

从日常卷只读提取了用户先前操作时的日志。按同一次启动、进程号和错误顺序与 USB 日志核对，选择器的 6 次 `Failed to set the provider` 后均出现 `storageURLs is empty`。系统「文件」进入前台时也出现这两条错误。隔离启动后，原厂工具列出 8 个扩展，本地扩展登记了 1 个存储地址，指向含测试 IPA 的共享容器。现有两份 LaunchServices 索引均已收录该扩展。

在内存副本上，把列表给出的提供程序标识传给原厂 `fileproviderctl domain connect`，命令返回 `NSPOSIXErrorDomain 22`，指出位置标识为 `(null)`。随后枚举仍返回 `-2001`。

**开关为何恢复为关闭。** 在内存副本上单独启用 `com.apple.FileProvider` 的调试日志，并从已配对的 USB 会话读取归档。服务记录首次解锁，紧接着在 `Loading home libraries` 阶段记录 `Non-eligible device /dev/ufs_data [50331650]: non-apfs`，跳过这个卷。对测试 IPA 调用 `statfs` 得到 `hfs`、挂载点 `/private/var`、本地可写。服务随后把本地位置返回给原生「文件」，状态为 `disabled`，根 URL 和数据库 URL 均为空。21:34:58 和 21:36:31 的两次启用请求都通过了服务的访问检查，均返回 `NSCocoaErrorDomain 4`（文件不存在）。

**下一步与验收。** 当前端口把 APFS 挂载为只读，申请升级为可写时返回 `EROFS`。在 Mac 的一次性 APFS 镜像上核对了底层写入工具。在已有文件长度内改写后，重新打开读回和独立 `apfsck` 均通过。对文件尾追加、越界写、空文件、目录与压缩文件的 5 项拒绝写入检查也均通过。要验证可写 APFS 方案，需要先在隔离测试卷上通过建目录、写文件、原子重命名及重新挂载读回，再确认服务能在用户目录所属卷建立资料库。最终以系统「文件」和「Install IPA File」都能进入「在我的 iPhone 上 → 下载项」、重开后仍可选中测试 IPA 为准。此次调试配置和候选状态文件均未用于日常数据卷。[APFS 挂载实现](../../xnu/files/bsd/miscfs/apfs/apfs_vfsops.c)

**现有系统镜像的挂载能力。** 从日常 `system.apfs` 读回了 `mount_lifs`、`lifs.kext` 的可执行文件与清单、APFS 探测与挂载工具，以及 File Provider 功能配置。这 6 个文件均与 20F66 提取件逐字节一致。在使用日常内核的实机内存副本上，苹果的 `livefiles_apfs.dylib` 可以加载。对独立测试镜像和临时目录运行原厂 `mount_lifs` 时，系统返回 `Operation not supported by device`，工具退出码为 71，未建立挂载。同期 `statfs` 显示系统根为只读 APFS，`/private/var/mobile` 为可写 HFS。恢复上述系统文件无法改变这台手机的挂载结果，本地位置仍待实机验收。

**2026-11-29，独立 APFS 卷实机读写通过。** 在小米 10 上，iOS 16.5 自带的 `livefiles_apfs` 打开了独立的 8 MiB APFS 镜像，创建了 `Downloads`，写入临时文件、同步并重命名。卸载并关闭镜像后，再次打开并挂载，读回内容一致，旧文件名已消失。第二轮写入实际的 `UMI-FilePicker-Test.ipa`。将手机写出的完整镜像读回 Mac，`apfsck -cw` 通过，独立读取器取出的 IPA 为 7,901 字节，与原包逐字节相同。测试卷及其写入均位于隔离环境。[手机端 APFS 读写测试](experimental/file-provider-storage/test-userfs.c) · [测试卷生成和 Mac 对照](experimental/file-provider-storage/make-test-volume.py)

**系统挂载与「文件」验收。** 同一份 APFS 在日常内核上通过 `mount(2)` 挂载后为只读，种子文件可读，第一次建目录即返回 `EROFS`。隔离版加入原版 LIFS 组件后，实机可以查到 IOKit 服务和 VFS 注册。把普通镜像文件路径直接交给 `mount_lifs` 时，挂载返回 `EIO`。另一项实机对照把手机写出的 APFS 只读挂到本地文件提供程序的 `File Provider Storage` 目录，普通 `mobile` 用户经系统路径读到了同一份 IPA，SHA-256 为 `0ff448a6535c54b54dbe6ab0342040f01248a460da2a6f2d17cce43ca931bc2e`。此时用户主目录 `/var/mobile` 仍在 HFS 上。隔离版连续八次查询都显示 `Local Storage (disabled)`，用户解锁后实测「文件 → 浏览」仍只有标签。日常数据卷尚未迁移。[系统挂载测试](experimental/file-provider-storage/test-volume.c)

早期使用日常内核测试时，原厂磁盘镜像工具 `hdik` 返回 `kIOReturnNoDevice`。隔离版通过系统 UserFS 服务登记普通镜像时得到 `NSCocoaErrorDomain 4097` 和零个卷。用于注册的三个原厂服务清单都在启动镜像中，与原件相比仅调整了标准错误日志路径。随后在隔离内核中补入了磁盘镜像驱动，实测结果如下。

磁盘镜像驱动的兼容性检查定位到 `IOStorageFamily` 用到的三个缺失接口，分别为 `IOService::_Dispatch`、`Start_Invoke` 和 `Stop_Invoke`。在单独的内核源码副本上，用本机 Xcode 的 `iig` 生成实现并编译，因生成代码引用了 XNU 8796 的 `IORPC` 中不存在的 `kernelContent` 字段而失败。随后从苹果下载 Xcode 14.3.1（14E300c），经系统验签后，在独立源码副本上用其中的 iig（DriverKit-256.100.5）重新生成了 17 组接口。编译和磁盘镜像驱动链接均通过。实机从内存启动到原生锁屏，原厂 hdik 发布了新的 /dev/disk0，8 MiB 大小和整盘 SHA-256 都与测试镜像相符。挂载阶段，Disk Arbitration 服务被按需启动，测试程序重试仍未取得会话。原厂 mount_apfs 对这个整盘节点返回退出码 66（找不到文件或目录）。随后改用这个已验证的 BSD 设备名向 UserFS 查询，锁屏时返回 0 个卷和 NSCocoaErrorDomain 4097。另一次内存启动带入了原厂 APFS 内核驱动及其原始依赖。corecrypto 记录上电自检通过，随后在 Image4 验证器初始化时内核报告 “failed to get crypto algorithm: 2”，没有进入文件系统测试。上述两种结果均未达到手机可写挂载或界面验收条件。

11 月 30 日的隔离测试中，原探针的 14 轮查询均发生在锁屏状态，探针于 01:36 退出。09:13 的实机日志记录屏幕已解锁，系统「文件」进入过前台；用户确认本地位置仍未出现。两段日志之间没有解锁后的 UserFS 查询，不能将锁屏时的 4097 归因于这次打开「文件」。下一版探针改为等待真实的锁屏状态通知，解锁后分别检查测试盘和普通用户的 File Provider 位置。Mac 已验证从锁定到解锁、启动时已经解锁两种情况。此次镜像把此前的 8 MiB APFS 容器原样放入 10 MiB 的 GUID 分区表测试盘。经校验 653 个辅助卷条目后，从内存启动手机。iOS 发布了整盘 /dev/disk0 和分区 /dev/disk0s1，两者的容量和 SHA-256 分别与对应的测试文件一致。22:34，普通用户和磁盘测试进程都收到了从锁定到解锁的状态通知。查询同一测试分区时，UserFS 在解锁前后均返回 0 个卷和 NSCocoaErrorDomain 4097。解锁后，普通用户测得主目录仍位于 /dev/ufs_data 上的可写 HFS，原厂 fileproviderctl 明确列出 Local Storage (disabled)。原厂 mount_apfs 对测试分区返回退出码 66。解锁没有改变本地位置的启用状态。

**隔离卷复测与容量。** 用仓库内的 `test-userfs.c` 重新构建测试程序，以 `mobile` 身份在小米 10 上执行，日志记录 `APFS test PASS (0)`。Mac 用原生 APFS 驱动挂载手机写出镜像的副本，也通过了 IPA 校验、写入、同步、重命名和重新挂载读回。在另一次隔离启动中，以 `mobile` 身份只统计主目录的文件元数据，得到 6,322 个普通文件条目和 7,492 个目录，按条目合计约 404 MiB 已分配空间，其中 369 个文件条目有多个硬链接。8 MiB 镜像适合单文件验证。已在 Mac 生成 1 GiB 的独立 APFS 镜像，并从只读挂载点逐字节核对标记文件和下载项 IPA。该镜像尚未在手机上承载主目录。

在 Mac 上，把手机写出的 8 MiB 镜像复制到临时目录并附加。一个镜像同时出现了原始磁盘、APFS 容器和卷三个设备节点。隔离测试程序现在先核对新出现的整盘大小和 SHA-256，再按卷 UUID 找到 UMIFilesTest。Mac 的 Disk Arbitration 将它挂为本地可写 APFS，测试程序校验了下载项中的 IPA，写入并同步标记文件，重命名、卸载、再次挂载后读回成功。这项对照只验证了 Mac 上的挂载流程。

**11 月 30 日，实机能识别测试分区，仍未发布 APFS 卷。** 从隔离 iOS 正常接入带 GPT 的测试镜像后，磁盘服务收到了 `/dev/disk0` 和 `/dev/disk0s1`，两者的容量和 SHA-256 均与输入一致。手机上的 `fsck_apfs -n` 认出了含有测试 IPA 的 `UMIFilesTest`，卷和容器均通过只读校验。原厂磁盘服务随即记录对分区的 APFS 探测失败。接入后第 0、5、20 和 45 秒，IOKit 都只列出整盘与 GPT 分区，没有出现 APFS 卷节点或测试卷的挂载点。

**同版本格式对照。** 在同一台手机的隔离环境，用 iOS 16.5 自带的 `newfs_apfs`（2142.122.2）在新建的 8 MiB 临时文件内创建 `UMIFilesNative`，工具退出码为 0。把这个容器放入相同布局的 GPT 镜像并重新接入。手机上的 `fsck_apfs -n` 再次确认卷和容器完好，磁盘服务仍在同一分区的 APFS 探测阶段失败。旧镜像和本机新建的镜像复现了相同的探测失败。两次测试的写入均在内存副本中。

**直接挂载分区。** 在另一轮内存启动中，校验了含测试 IPA 的整盘与分区哈希，把真实的 `/dev/disk0s1` 交给原厂 `mount_lifs`，并对目标目录调用 `statfs`。工具报告 `Input/output error`，退出码 71，目标目录仍属于 HFS。当前内核自带的 APFS 实现会给挂载设置 `MNT_RDONLY`，其 vnode 操作表也缺少写文件、创建目录和重命名。[挂载标志](../../xnu/files/bsd/miscfs/apfs/apfs_vfsops.c) · [vnode 操作](../../xnu/files/bsd/miscfs/apfs/apfs_vnops.c)

**同一容器的卷标识已修正并实机验证。** 应用通过 `getattrlist(ATTR_VOL_UUID)` 查询挂载卷时，移植驱动原先返回容器的 `nx_uuid`。现从选中卷的超级块读取 `apfs_vol_uuid`。镜像生成器也按每 512 MiB 向上取整的规则预留卷槽，避免小测试容器写入第二个卷后，内核只能枚举第一个。对同一份双卷镜像做了两次内存启动，使用相同的磁盘驱动和辅助卷。旧内核对两个卷均返回容器 ID `FCA8041E…`。修复版分别返回 `BDC77CDE…`、`1E4C97D6…`，两个结果均与磁盘卷超级块逐字节一致。包含测试 IPA 的镜像逻辑大小为 512 MiB 加一个 4 KiB 块，原厂 `hdik` 从只读辅助卷接入成功。[实机卷标识测试](experimental/file-provider-storage/test-volume-uuid.c) · [镜像卷数回归测试](../../tools/apfs/test_volume_count.py) · [Apple File System Reference，第 32 页](https://developer.apple.com/support/downloads/Apple-File-System-Reference.pdf#page=32) 12 月 6 日起该修正编入日常内核（`install-fix.macho`，在 `standby1` 基础上只重编 `bsd/miscfs/apfs`），随启动菜单镜像刷入。主机工具 `apfs-tool info` 现输出每个卷的 UUID，[写入回归](../../tools/apfs/write-tests.py) 的 `volume-uuid` 项核对三卷镜像中每个卷都返回自己的 UUID，且都不等于容器的 UUID。

Mac 构建的同源 APFS 读取器可以枚举两个卷。主机测试校验了 119 个字段偏移、19 个结构体大小，以及 Python 和 C 读取器各 9 个稀疏读取用例。现有写入、拒绝写入和断电回归共 78 项通过，另对本机两份已生成镜像的副本运行了检查，2 项通过。主机使用 macOS 版校验器，测试存储镜像使用工具自带的 `--dense` 选项。原厂 `rootfs.dmg` 和 `flashboot.apfs` 两项缺少本地镜像，未执行。 12 月 6 日起，[build-apfsck.sh](../../tools/apfs/build-apfsck.sh) 会在 `xnu-deps/build/apfsprogs` 中的校验器无法在本机运行时（例如 Linux 容器留下的 ELF 版本），把同一提交导出到 `apfsprogs-<系统>-<架构>` 另行构建，macOS 上用 [host-shim/apfsprogs](../../tools/apfs/host-shim/apfsprogs/) 代替 Linux 和 OpenSSL 头文件；`write-tests.sh`、`check-image.sh` 都经它取得校验器。没有 7-Zip 时，写入回归注明跳过该读取器，只比较另外两个读取器；`mkstore.py` 在没有 `fallocate` 的 Mac 上保留稠密镜像。当天在 Mac 上运行全部写入回归共 96 项，全部通过（含新增的 `volume-uuid` 和 Mac 原生挂载），`run-tests.sh` 的格式、卷数与稀疏读取检查也全部通过；需要 `rootfs.dmg` 和 `userland/*.apfs` 的几项仍因缺少本地镜像而跳过。

**UserFS 查询返回 4097 的原因。** 在隔离启动中让原厂服务输出自身日志。普通用户（UID 501）和测试进程（UID 0）都能查到 `com.apple.filesystems.localLiveFiles` 的 Mach 端口。原厂 `userfsd` 报告外接卷服务已就绪，随后针对测试进程 PID 明确记录拒绝连接，客户端在同一笔请求得到 4097。此次请求尚未返回卷列表；早先用这个探针得到的零条结果不能用于判断盘内是否有卷。原厂磁盘服务自身对测试分区的探测失败则是独立观测。修复版上，普通用户的主目录仍在 HFS 上，`fileproviderctl domain list` 仍列出 `Local Storage (disabled)`。临时服务日志配置仅用于内存测试。

**12 月 1 日，修复自制 APFS 镜像在苹果驱动上的挂载失败。** 镜像原先能通过 `fsck_apfs -n` 和 `apfsck -cw`，Mac 的 APFS 驱动在加载空间管理器时却报告 `spaceman_sanity_check`。对照苹果 `newfs_apfs` 生成的同容量镜像，发现第二存储设备即使为空，地址表的起始偏移仍指向主设备地址表的末尾。生成器以前把它留为 0。只修正该字段并重算校验和后，同一份卷可由 Mac 原生驱动读写挂载，创建、同步、重命名、卸载并重新挂载读回均通过。[镜像生成器](../../tools/apfs/mkapfs.py) · [原生挂载回归](../../tools/apfs/write-tests.py)

小米 10 的隔离 iOS 用同一内核、同一个普通用户（UID 501）和同一份测试 IPA，对比了两个 8 MiB 测试卷。旧格式在原厂 `livefiles_apfs` 打开卷时返回错误 2。修正偏移后，该引擎成功创建 `Downloads`、写入并同步 7,901 字节的测试 IPA、重命名，关闭并重新打开镜像后逐字节一致。两份镜像只在上述字段和对应校验和上有差别。[实机读写程序](experimental/file-provider-storage/test-userfs.c)

一次性镜像的事务工具现支持在单叶目录树中建目录、跨目录移动单硬链接文件，并在释放队列中保留上一检查点依赖的块。主机在重命名的 17 个写入边界模拟中断，又连续提交 20 次并逐次恢复上一检查点。小米 10 另做了系统只读挂载对照，普通用户在中断镜像中只找到原名 `sample.tmp`，在完成镜像中只找到 `Downloads/UMI-FilePicker-Test.ipa`，两份文件的 SHA-256 均与原包一致。[事务工具](../../tools/apfs/txn-probe.py) · [APFS 空间管理器格式](https://developer.apple.com/support/downloads/Apple-File-System-Reference.pdf#page=160)

**12 月 1 日，隔离挂载点通过已有文件的写入测试。** 首版把匿名测试镜像接入 APFS 驱动后，调用方申请了读写挂载，实机的 `statfs` 却仍报告只读。XNU 注册 APFS 时设置了 `MNT_RDONLY`，初次挂载的读写请求会另记为 `MNTK_WANTRDWR`。隔离内核现只对经过检查的匿名普通文件处理该请求。实机上，UID 501 通过挂载路径用一次 `write` 覆盖了已有的 7,901 字节文件，随后跨 4 KiB 边界改写、还原并执行 `fsync`。关闭重开和卸载后只读重挂均逐字节比对通过，SHA-256 均为 `0ff448a6535c54b54dbe6ab0342040f01248a460da2a6f2d17cce43ca931bc2e`。越界写、打开其他用户的私有文件进行写入、只读重挂后申请读写，分别返回 `EFBIG`、`EACCES`、`EROFS`。内核补丁仅用于临时启动镜像。[隔离内核补丁](experimental/file-provider-storage/isolated-image-write.patch) · [实机 POSIX 测试](experimental/file-provider-storage/test-mounted-write.c)

主机事务工具增加 `--create-file`，可在小型测试卷的同一个检查点分配文件数据块、登记物理块的所有者、创建 inode 和目录记录。空间不足或目标已存在时，原镜像逐字节保持一致。创建非空文件的 19 个中断位置均经独立校验，恢复时文件要么尚未出现，要么内容完整。Mac 原生 APFS 和小米 10 内核均读到了这种事务创建的文件。小米 10 对它也通过了上面的覆盖写和重挂测试。另在只读测试盘对原厂 `apfs_userfs.util` 做了对照，以 BSD 名称、块设备描述符和原始设备描述符分别探测同一分区，三者均返回 `FSUR_UNRECOGNIZED`。[事务实现](../../tools/apfs/txn-probe.py) · [断电与原生挂载回归](../../tools/apfs/write-tests.py)

**实机验收仍未通过。** 在可写挂载的 `Downloads` 中，目录所有者 UID 501 调用 `mkdir`、`open(O_CREAT)`、`rename` 均返回 `EROFS`（30）。现有内核写入路径只更新已有文件的连续数据块，创建、增长、重命名需要通过内核提交目录树及空间管理器事务。主机事务工具目前限于单叶树和单个分配区，尚不能用于约 404 MiB 的完整用户主目录。待这些操作能通过系统挂载点完成并经重挂验证后，再在隔离用户主目录复测「文件」重开后仍显示「在我的 iPhone 上」，以及巨魔「Install IPA File」能选择下载项里的测试 IPA。日常镜像维持已验证版本。

**12 月 5 日，绕过 HFS 资格检查后「在我的 iPhone 上」已出现，但仍不可写。** 反汇编 20F66 的 `FileProviderDaemon`，资格函数（未滑动地址 `0x1c3c89a40`）读取 `struct statfs`：依次拒绝只读卷、非本地卷，再用 `strcasecmp("apfs", f_fstypename)` 判定，只有这一项挡住了 `/dev/ufs_data`。新增 [umi_fileprovider.c](overlays/userland/src/umi_fileprovider.c)，经 `inject.conf` 注入 `fileproviderd` 和 `LocalStorageFileProvider`。它先核对指令字和 GOT 原值，再改写缓存中 `strcasecmp` 的共享 GOT 槽（`0x1daddcd88`）。只有当调用返回到该检查、参数为 `"apfs"`/`"hfs"` 且挂载点为 `/private/var` 时，才返回相等。写时复制隔离启动（物理盘只读，写入只进内存）中，首次解锁后服务记录接受该卷，`fileproviderctl domain list` 首次列出不带 `(disabled)` 的 `Local Storage`，根目录指向 `<GroupContainers>/…/File Provider Storage`。用户确认「文件 → 浏览」出现「在我的 iPhone 上」，但没有「新建文件夹」，照片「存储到文件」的「存储」为灰色。完整日志显示 `LocalStorageFileProvider` 取根项失败（`itemForItemID` → `FP -1005`），同时多次记录 `[25: Inappropriate ioctl for device]`。扩展唯一的 `ffsctl` 调用为 `_IOR('J', 71, uint64_t)`（APFS 专用），只接受 `EPERM`/`ENOTSUP`。HFS 返回 `ENOTTY` 时该函数直接返回 -1。该库已拦截 `ffsctl`/`fsctl`（APFS `'J'` 命令在 HFS `/private/var` 上的 `ENOTTY` 改报 `ENOTSUP`），并改写缓存中 `ffsctl`/`fsctl`/`fcntl`/`ioctl` 的 GOT 槽，记录 `ENOTTY` 来源。第四轮确认库已载入扩展，但 11 次报错都未经过这四个函数。当时据此推测 25 是 `ioctl(TIOCGWINSZ)` 留下的残留 `errno`，12 月 6 日的追踪否定了这一推测（见下段）。隔离测试脚本在 `out/xiaomi-mi-10/hardware-usb/daily/file-picker-test/fp-hfs-eligibility/`（`build.py`、`repro.py`）。日常镜像未加入此库。另：`darwin-usb-delay` 模式下要在 iOS 启动后约 90 秒内执行 `oem pair-usb`，超时会失去 USB；loader 模式下设备序列号为大写 `EF040A59`，`fastboot -s` 要用 `fastboot devices` 列出的原样序列号。

**12 月 6 日，定位并修复 `-1005`，新建文件夹与存储到文件在隔离测试中可用。** 扩展日志 `[ERROR] %@ %{errno}d` 中的 25 不是调用当时的 C `errno`，而是被抛出的 `NSError`（POSIX 域）的 code。为找出它的来源，隔离镜像给扩展加了诊断库：主程序 160 个文件系统相关导入经 GOT 跳板记录失败调用、路径和 `errno` 变化；`libsystem_kernel` 的 `cerror`/`cerror_nocancel` 被替换，凡以 `ENOTTY` 失败的系统调用都记下调用号和回溯；扩展与 `fileproviderd` 的 `os_log` 参数改为公开。实机结果指向同一链路：扩展对 `File Provider Storage`、`Downloads` 及其中每个条目调用 `fpfs_fgetfileattrs` 均返回 -1。该函数先调 `fpfs_fget_parent_syncroot`，即 `ffsctl(fd, _IOR('J', 74, uint64_t))`（`0x40084a4a`，查询最近的同步根祖先），任何错误都直接失败。HFS 对这个 APFS 专用命令返回 `ENOTTY`（系统调用 245），于是本地存储的所有条目，包括根目录，都以 POSIX 25 失败，扩展报告 `-1005`。此前的拦截没有生效，是因为 `FileProvider.framework` 经分支岛（未滑动 `0x1a25742b8`，`adrp/add/br` 直达 `libsystem_kernel` 的 `ffsctl` 桩 `0x1c1857f88`）调用，不经过 GOT。

[umi_fileprovider.c](overlays/userland/src/umi_fileprovider.c) 现把这个分支岛改指 `umi_ffsctl`。在 HFS `/private/var` 上，同步根的两个查询（`'J'` 74 父级、`'J'` 72 本身）返回 0，即「没有同步根」，与 APFS 上不含同步根的目录树结果相同；其余 `'J'` 命令仍把 `ENOTTY` 改报 `ENOTSUP`。分支岛所在页和 `cerror` 所在页都同时存放其他正在使用的代码（`cerror` 页里还有 `mach_vm_protect` 本身），改页期间不能执行该页代码，所以改写时直接发出 `mach_vm_protect` 陷阱（-14），只用普通写入，刷新指令缓存的函数位于 `libsystem_platform`。第一版诊断库用 `vm_protect` 改写 `cerror` 页，扩展因此在加载后立即 SIGBUS。`dlsym("ffsctl")` 会返回本库被 interpose 的 `umi_ffsctl` 自身，所以转发目标改为逐字核对过的桩地址。14:33 的写时复制隔离启动（物理盘只读）中，扩展对 `0x40084a4a` 得到「无同步根」，不再出现 `-1005`。用户在「在我的 iPhone 上」新建了「未命名文件夹」，并从照片把 `IMG_0004.PNG` 存入该位置。

**`fileproviderd` 崩溃已修复。** 本地存储开始工作后，`fileproviderd` 每 5–15 秒以 SIGBUS 退出并由 launchd 重启。加上信号处理器后退出信号变为 SIGILL，说明故障线程的栈已耗尽，内核无法投递信号。改用任务级 Mach 异常端口，由独立线程读取故障线程的寄存器和帧链：九次崩溃的回溯都是本库 `umi_fcntl` 调用自身（栈深超过 200 层，故障地址紧贴栈底）。原因是该库通过 `dlsym("fcntl")` 取「原函数」，而 dyld 对被 interpose 的符号返回本库的包装函数；本地存储启用后，`fileproviderd` 才开始经过这个包装调用 `fcntl`。修正后删除只用于记录的 `fcntl`/`ioctl` 包装，`ffsctl`、`fsctl` 改为调用逐字核对过的 `libsystem_kernel` 系统调用桩（`0x1c1857f88`、`0x1c185b760`）。dyld 已对缓存的 GOT 槽应用 interpose，原先的 GOT 改写一并删除。15:42 的写时复制隔离启动中，`fileproviderd` 在约 6 分钟内没有崩溃，全程为同一进程。用户新建了文件夹 `yyy`，并从照片把 `IMG_0005.PNG` 存入其中。剩下的两条 `-1005` 来自未登录的 iCloud Drive（`clouddocs/root`），与本地存储无关。

**仍待解决。** `fpfs_pkg_enable_dirstat`（`0x80084a02`）和 `fpfs_pkg_dirstat`（`0xc0284a20`）在 HFS 上得到 `ENOTSUP`，扩展对 `.ipa` 等条目仍记一条 `[45: Operation not supported]`，未影响浏览和写入。仍需在日常系统上验收「Install IPA File」能选择下载项中的测试 IPA。诊断库与生成脚本在 [file-provider-storage/trace](experimental/file-provider-storage/trace/)。

**12 月 6 日，加入日常镜像并刷入。** [build-hardware-profile.py](experimental/native-usb/tools/build-hardware-profile.py) 现编译 `umi_fileprovider.c` 为 `lib/umi-fileprovider.dylib`，并在 `etc/inject.conf` 中注入 `fileproviderd` 与 `LocalStorageFileProvider`。新日常镜像（`310510b8…`）与上一版相比，辅助卷只多出该库和一行注入配置，内核（`standby1.macho`）与其余文件逐字节相同。16:04 从内存启动新镜像，使用手机上真实的 HFS 数据卷，解锁后 `fileproviderd` 接受该卷，首次在真实数据卷上登记本地存储并写入域配置，采集的约 6 分钟日志中没有崩溃，也没有 `-1005`。采集期间未打开「文件」，新建文件夹和存储照片在真实数据卷上尚无日志记录。带启动菜单的镜像（`9ddf561a…`）已写入 boot 分区：刷写前核对 boot 为上一版菜单 `e3296e57…`、recovery 为 `ff80bd36…`；随后以内存启动的原厂安卓回读 112,365,568 字节，与新镜像一致，recovery 未变。经新菜单正常重启，16.8 秒出现菜单，按记住的选择 46.9 秒进入安卓。上一版日常镜像与菜单镜像保存在 `out/xiaomi-mi-10/hardware-usb/daily/pre-fileprovider/`。

修复前，同一入口提示「找不到请求的 app 扩展」。此前 `cap7` 的点按日志记录了 `UIDocumentPickerViewController` 在呈现远程视图时弹出警告。修复前的诊断在手机上读取扩展文件，并以 `mobile` 身份按标识符查询了 5 轮，每轮均得到下表结果。

| 系统扩展 | 实机主程序 | 查询结果 | 同一框架内可查到的扩展 |
|---|---|---|---|
| `com.apple.DocumentManagerUICore.Service` | 5,578,544 字节，0755 | 0 条 | `AddTagsActionExtension` |
| `com.apple.FileProvider.LocalStorage` | 8,981,616 字节，0755 | 0 条 | `FPSpotlightIndexer` |

实机能读取 `extensions.plist` 中的 `com.apple.DocumentManager.Service` 扩展点定义，按此扩展点查询仍返回 0 条。只读扫描在 `/private/var/mobile/Containers/Data/InternalDaemon/<容器>/Library/Caches/` 找到了普通和 `SystemDataOnly` 两份 LaunchServices `.csstore`。此前清理脚本检查的四个目录均未覆盖这里。这两份缓存成为隔离对照的测试对象。修复前该轮 USB 日志接力超时，点按弹窗由用户确认，对应的 UIKit 日志来自此前的 `cap7`。

镜像打包已修正框架内大扩展可执行文件的筛选。用原始 20F66 文件清单与改动前的 Git 版本比较，新增 5 个主程序，原先选中的文件全部保留。Mac 从现有 `system.apfs` 读回这 5 个扩展及 2 个对照扩展的主程序和 `Info.plist`，14 个文件与本地提取件逐字节一致。打包回归可运行 `python3 -m unittest discover -s sysimage -p test_select_system.py`。

**隔离卷对照。** 空白内存卷缺少原生密码状态，系统在扩展查询前主动重启。随后以同一系统卷和原有 HFS 用户环境为只读底本，把所有数据卷写入转到 192 MiB 的内存写时复制层。在启动 `launchd` 之前，确认容器的 `MCMMetadataIdentifier` 为 `com.apple.lsd`，在副本中移开上述两份缓存（4,636,672 和 4,112,384 字节）。iOS 自行重新生成两份缓存。五轮查询中，`com.apple.DocumentManagerUICore.Service` 和对应扩展点均从 0 条恢复为 1 条，同框架对照仍为 1 条。两轮使用相同内核，同一原厂扩展点清单，原卷缓存保留。普通 `mobile` 客户端查询 `com.apple.FileProvider.LocalStorage` 仍返回 0，该扩展点限制查询宿主，单凭这个结果无法判断文件列表能否显示。用户又从原入口打开系统文件选择器，确认文件列表或「浏览」页面已经出现。验收在选择文件前结束。

**已有数据卷的修复方式。** 使用补齐系统扩展的 20F66 系统镜像时，可在硬件镜像构建命令上显式加 `--refresh-document-picker`。启动工具核对系统版本和两个苹果扩展，按容器元数据定位 `com.apple.lsd`，以 `mobile` 身份把两个指定索引原样保存在该容器的 `.umi-document-picker-20F66-v1/`。已有备份的索引跳过，iOS 在原缓存目录建立新索引。新数据卷可由系统首次启动自行建库。主机测试覆盖备份、重复启动、中断后续跑和符号链接，实机隔离对照过程中未刷写分区。[构建工具](experimental/native-usb/tools/build-hardware-profile.py) · [缓存迁移测试](experimental/native-usb/tools/test-document-picker-refresh.py)

此次诊断使用原版 `installcoordinationd`，日志仍有 `Code=45`，与扩展查询失败的因果关系尚未验证。25 个硬件与 USB 主机测试和 2 个打包、缓存迁移回归测试均已通过。RPMh 测试桩在 SDK 已定义 `__printflike` 时沿用系统定义，默认编译选项下通过。干净候选镜像的辅助卷共 649 个条目，均通过 APFS 读回校验。使用相同的写时复制加载器再次启动这份候选镜像，正式工具在实机报告缓存迁移完成。候选镜像不含临时探针。

**12 月 6 日，安装服务的数据保护等级报错已修复并刷入。** 日常 iOS 的 `/private/var` 是未开启内容保护的 HFS 卷，内核对 `fcntl(F_SETPROTECTIONCLASS/F_GETPROTECTIONCLASS)` 返回 `ENOTSUP`（45）。修复前实机日志中，`installcoordinationd` 每 10 秒报一次「Failed to create data directory … Code=45」后退出并被 launchd 重启；`installd` 每次启动报 3 条「Failed to create directory … Code=45」；`MobileInstallationHelperService` 无法建立每用户数据目录。新增 [umi_installcoordination.c](overlays/userland/src/umi_installcoordination.c)，经 `inject.conf` 注入这三个进程。只有设置或读取保护等级失败、错误为 `ENOTSUP`、文件位于 HFS `/private/var` 时，设置请求按成功返回，读取请求返回 D 级（无保护），其他 `fcntl` 结果原样返回，内核检查不变。进程自身的导入用 `__interpose` 拦截。共享缓存里的框架经分支岛直接跳到 `libsystem_kernel` 的 `fcntl`，不经过 dyld 的 interpose。追踪调用点后，MobileSystemServices、MobileInstallation、InstallCoordination、InstalledContentLibrary 四个分支岛（20F66 未滑动地址 `0x1d58e6ac4`、`0x1afb08d24`、`0x1a93d97b8`、`0x1b68df8e8`）在逐字核对后改指包装函数；距离本库超过 adrp ±4 GB 的分支岛，改为经缓存中已被 interpose 的 `fcntl` 共享 GOT 槽（`0x1daddad80`）跳转。第一轮只改了前三个，MobileSystemServices 的分支岛超出跳转范围，`installd` 仍有 `Code=45`；第二轮补上 GOT 槽方式后发现 `installd` 的错误实际来自 InstalledContentLibrary，第三轮补上后通过。[systemgroup-repair.c](experimental/native-usb/tools/systemgroup-repair.c) 同时把 `lsd.iconscache` 设为 276、`mobile.installationhelperlogs` 设为 33，修复 `/private/var/db/lsd`（501）、`/private/var/installd`（33）、`PlugInKit-Annotations` 和 `containers/Data/System`（只修属主未知的项），找不到 `SystemGroup` 目录时不再提前退出。

实机验证：三轮内存启动均使用手机上真实的 HFS 数据卷。最后一轮日志中，`installd` 和安装辅助服务都载入了该库，四个分支岛全部改指成功，`installd` 有 8 次「set 4 -> accepted」，安装相关的 `Code=45` 为 0（剩余 4 条来自 `symptomsd` 的预测功能，与安装无关），「Failed to create per user data dir」消失，`iconservicesagent` 的 `Code=513` 写入失败也不再出现。这一版同时带上内核 APFS 卷 UUID 修正（见下文「同一容器的卷标识」）。带启动菜单的镜像（`0bb824a6…`）已写入 boot 分区：刷写前核对 boot 为上一版菜单 `9ddf561a…`、recovery 为 `ff80bd36…`，以内存启动的原厂安卓回读 112,369,664 字节一致，recovery 未变；经新菜单重启 16.8 秒出现菜单，46.8 秒进入安卓。用户在菜单中选择 iOS 后，从磁盘启动的系统日志给出同样结果（四个分支岛改指成功，`Code=45` 与 `Code=513` 均为 0）。仍未验收：实际安装一个 IPA；采集窗口内 `installcoordinationd` 没有启动，因此没有它的日志，只能确认它不再每 10 秒反复退出。另：第二轮测试中，iOS 配对成功约 30 秒后 USB 消失，重插数据线无效，由用户长按电源键回到安卓；之后两轮正常。

## Source isolation

All UMI implementations live here. Shared upstream sources in `drivers/`, `xnu/files/`,
`userland/src/`, `wifi/lx/`, the shared loader, and `xnu/hakios.patch` remain
unchanged. `upstream-templates.sha256` records their contents;
`python3 devices/xiaomi-mi-10/prepare.py verify` checks that invariant.

`overlays/xnu/files/` contains the UMI-specific driver variants and helpers.
`drivers/umi/conf` selects the device wrappers through `CONFIG_HAKIOS_UMI`.
`prepare.py` stages implementations and the Bluetooth startup hook into the
generated Apple tree. `xnu-device.patch` also retains the
32 MiB peripheral mapping window required by the working UMI port.

`overlays/wifi/` selects QCA6390 PCIe/MHI and retains UMI authentication fixes.
`overlays/userland/` holds UMI firmware packaging, Bluetooth startup, and its
controller compatibility library. The build scripts stage these into private
copies under `out/xiaomi-mi-10/`; they do not replace upstream templates.

The loader and UEFI source port are likewise device-local (`loader/`, `uefi/`).
The supplied device tree is `prebuilt/device-tree.dtb`. Firmware, generated Apple
identity headers, build output, captures, and credentials remain outside git.

See [the upstream integration record](UPSTREAM-SYNC.md) for pinned Metal/UEFI
dependencies, the native defconfig and validation limits.

## Building

Set `THEOS` to a toolchain directory containing `sdks/iPhoneOS16.5.sdk`; prepare
XNU's dependencies with upstream `xnu-deps/setup.sh` when needed. Keep your own
extracted iOS files in `sysimage/`, and the phone's firmware in the ignored
`fw-gpu/`, `fw-audio/`, `fw-haptic/`, `fw-wifi/`, and `fw-bluetooth/` directories.
UMI Bluetooth needs `htbtfw20.tlv` and `htnv20.bin`; its firmware is embedded only
in the generated kernel tree. No vendor firmware is committed here.

Compass needs the phone's SLPI image (`slpi.mdt` and its split segments) in the
ignored `fw-slpi/` directory and the sensor registry at `fw-sensors/registry.tar`.
The UMI build stages these local inputs for the sensor DSP.

```sh
devices/xiaomi-mi-10/build-wifi.sh
devices/xiaomi-mi-10/build-kernel.sh -j8 -k
devices/xiaomi-mi-10/build-loader.sh
devices/xiaomi-mi-10/build-userland.sh
```

The kernel is `out/xiaomi-mi-10/xnu/BUILD/obj/DEVELOPMENT_ARM64_BCM2837/mach.development.bcm2837`.
The images and loader are `out/xiaomi-mi-10/{root.apfs,system.apfs,loader.efi}`.
Build or supply a UMI UEFI image implementing the existing XNUP hook:
`UEFI_FD=/path/to/SILICIUM_UEFI.fd`, with the device-local UEFI source in `uefi/`.
The UMI FD is 3 MiB at `0x9fc00000`; packaging rejects another model's DTB.

## RAM boot

```sh
devices/xiaomi-mi-10/run.sh reload
devices/xiaomi-mi-10/run.sh ramdisk
XL_SECS=1800 devices/xiaomi-mi-10/run.sh run
```

`run.sh` uses a generated, device-selected copy of upstream `xl`. It shares the
phone lock with the earlier UMI workspace and refuses to fall back to a POCO
kernel or loader. Nothing is flashed. The default arguments are in `boot.args`;
they keep touch, keys, haptics, audio, GPU, scan synchronization, Wi-Fi, Bluetooth,
and all eight cores. The GPU scales between 305 MHz and the stock maximum of 587 MHz
(see [standby heat](#locked--display-off-standby-heat)).

For live USB logs, use `bootcpu=7 cpus=7` instead of the eight-core pair in
`boot.args`. `XL_FOLLOW=5 XL_FOLLOW_KEEP=1` retains timing snapshots. `thermal=2`
is an optional comparison mode: CPU caps are not applied, while sensors,
pressure reporting and the emergency shutdown stay active. It is not a default.

The upstream compositor currently uses OpenGL ES through Mesa. This update
follows upstream's unfinished Metal status; it does not claim a Metal compositor.
The UMI display variant retains the validated staging/cache fixes and releases
source ownership after staging so rendering can overlap panel presentation.

The physical panel buffer and the CPU staging buffer each hold a complete
1080 x 2340 frame (10,108,800 bytes with the bootloader's stride). Increasing
their dimensions adds memory traffic. Command-mode copies instead use the full
measured DMA idle interval, subject to the copy duration plus a safety margin,
rather than accepting frames only in its first 128 lines (about 0.9 ms).
The DMA completion is checked between two phase reads to reject refresh wraps.
The wait sleeps through the known active scan interval and polls only near the
idle boundary, rather than spinning a CPU core throughout the wait.

## Keybag durability and keychain preparation

The isolated [keybag recovery prototype](experimental/keybag-recovery/README.md)
adds staged password changes, authenticated two-bank records, persistent retry
accounting, and class-separated synthetic item-key wrapping. Host and temporary
boot observations are recorded there. It does not replace the live system bag,
ordinary keychain or USB pairing, and does not encrypt the 80 GiB partition.
See [the integration plan](ENCRYPTION-PLAN.md) for the remaining boundaries.

## Native USB pairing

Lock-screen passcodes are not yet enabled in the normal build. The separate
[passcode and data-protection investigation](LOCKSCREEN-PASSCODE.md)
records the missing keybag/HFS interfaces, the loader entropy defect, and
isolated encrypted-fixture tests. The opt-in
[independent AppleKeyStore experiment](experimental/keybag/README.md)
adds native create/save/load/change-secret interfaces for synthetic bags,
without granting access to the system bag or replacing paired USB credentials.
Passing those tests does not enable encryption for the current user data volume.
The next [encrypted-volume experiment](experimental/crypt-volume/README.md)
adds a separate authenticated 16 MiB block device under HFS. After the
initial snapshot tests, live encrypted file writes and authenticated redo
recovery passed across an Android reboot (`native-26/27`), with identical
file hashes, rejected wrong credentials, and paired USB/syslog preserved.
This is not encryption of `/private/var` or native per-file data protection.
The user chose native lock-screen unlock before migration and permits
erasing iOS test data. The next [state-interface experiment](experimental/keybag-state/README.md)
keeps system-bag access isolated while checking actual locked/unlocked state.
The [system-bag management experiment](experimental/system-keybag/README.md)
now preserves the original daemon's candidate/save/install ordering. Native
tests `30/31` passed cross-reboot loading, password replacement, wrong-password
rejection and generated-file decryption while preserving paired USB. In
`native-34`, the original keybagd transaction, with its file paths relocated to
an isolated test directory, also saved and installed the same encrypted bag and
passed authentication checks. A zero API return without an installed bag is
explicitly treated as a failure. `native-37` additionally passed the original
`keybagd --init` isolated-file load and original MobileKeyBag lock/unlock/event
APIs; SpringBoard observed real state changes and exactly one first unlock.
`native-38/40` also passed entitled/unentitled UID 501 access checks. The pending
boot variant displayed the original restart-passcode page before loading the
saved bag. USB pairing survived, and password-protected syslog became available
after authentication. A subsequent user-entered password survived reboot;
`native-47` fixed the temporary image's relock authentication mismatch. The user
confirmed repeat locks require a password and a wrong password cannot enter the
desktop. Three complete relock/unlock cycles were verified in final telemetry, with
unchanged saved keybag ciphertext. This round used retained firmware diagnostics
and did not re-test native USB pairing. Production boot orchestration, retry
policy, protection-class integration and encrypted data migration remain
incomplete; the current HFS user-data volume is not encrypted.

The [native-password encrypted-volume test](experimental/system-volume/README.md)
passed write/read/relock/reboot checks in `native-48/49`. The separate
[class-A file-protection stage](experimental/file-protection/README.md) then
passed `native-59/60`: with the fixture still mounted, locking denied both an
already-open descriptor and new file opens, cleared cached file keys, and
correct authentication restored the original hash. The same ciphertext survived
a return through Android and a read-only remount. Wrong-password refusal was
confirmed by the user. Existing USB pairing still read version/model, syslog
was refused before authentication and worked afterward, and normal restart
returned to original Android. These results cover only generated fixtures;
current iOS data is unchanged. The next
[class-C lifetime extension](experimental/file-protection-classes/README.md)
passed locked read/create, uncached remount and three-file reboot recovery in
`native-61/62`. However, native USB disconnected in `native-62` before a paired
session could be verified, so that run failed USB regression.
Normal iOS shutdown returned through the temporary loader, retained logs were
saved, and original Android boot was confirmed. Full user-data encryption
remains disabled pending the remaining protection/bootstrap work. A subsequent
old-kernel control reproduced the USB failure; a loader fence preventing UEFI
`GetChargingAction` calls after native USB handoff passed v12 and v13 controls
(`native-65/66`). The latest A/C fixture retained its hashes, existing pairing
survived physical reconnect, and 180-second plus post-reconnect 30-second
syslog captures succeeded. See the [ownership fix and telemetry limits](experimental/native-usb/ownership/README.md).

A temporary UMI image reached the iOS home screen and completed the stock
**Trust This Computer** flow on 2026-11-17. An encrypted USB session read
iOS 16.5 and the image's `iPhone10,3` / `D22AP` identity; i4Tools identified
the connected device as an iPhone X running 16.5 (20F66). A reboot reused
the pairing, and native `syslog_relay` delivered 720 KiB of logs in 20 seconds.
A follow-up AFC test exported a 280,668-byte HEIC through i4Tools File
Management; its bytes matched an independent read-only download and the
image decoded successfully. The i4Tools Photos page remains blocked by
the unactivated-device dialog. Native logs were also captured for 150 seconds.
The previous black screen came from
a modem-disabled helper still reserving CommCenter services with a diagnostic
that could not finish. This is an isolated USB test, pending normal-build
integration and cellular regression tests. [Findings, limits, and next checks](USB-PAIRING.md).

## F2FS shrink and restore

On 2026-11-15, the Mi 10 booted the stock and patched Android
`4.19.325-20250429-73a8cedf-perf+` kernels in turn using `fastboot boot`.
Both used the same RAM-only initramfs and test layout. An independent 512 MiB
tmpfs-backed loop image used `dm-default-key` and `fscrypt` with synthetic raw
keys. The final extent of an encrypted test file reached byte 411041792,
past the proposed boundary at byte 402653184.

| Kernel | After shrinking to 384 MiB | After restoring the original ciphertext image |
|---|---|---|
| Stock | The ioctl returned success. The SIT journal still referenced segment 184, and remount failed with `EUCLEAN`. | The full image hash and all eight file hashes matched. |
| Patched | Read-only `fsck.f2fs` found no errors. The file extent moved inside the new boundary, the volume mounted directly, and all eight hashes matched. | The full image hash and all eight file hashes matched. |

The patch drains the SIT journal during a resize checkpoint even when the
dirty entry count is zero. The [source backport](android/f2fs-resize-sit-73a8cedf.patch)
targets UMI Android kernel revision `73a8cedfee02256cb19a7974f0beadf95c580048`
and follows [the upstream fix](https://kernel.googlesource.com/pub/scm/linux/kernel/git/chao/linux/+/a6ede405455106bf42164ec96fd84008c5aabdd9).
The hardware test used equivalent ARM64 instructions in a temporary copy of
the stock kernel image. The [image builder](tools/build-f2fs-test-boot.py)
requires that exact stock kernel SHA-256 and a locally prepared gzip-compressed
`newc` initramfs. It writes two host-side images for `fastboot boot`.

Both temporary environments left Android partitions unmounted. After
returning to Android, `/data` mounted normally. The primary and backup GPT
regions of all six UFS units, the boot, recovery and vbmeta partitions, and
four sampled Android files matched their earlier SHA-256 values. The proposed
80 GiB allocation remains pending.

### Hardware-wrapped keys

A RAM loop probe returned `EOPNOTSUPP` when `dm-default-key` requested
`wrappedkey_v0`. The Mi 10 exposes its built-in UFS controller and no
independent block device with a compatible inline encryption path. A USB
drive or RAM loop lacks access to the controller's keyslots, and the kernel
[software fallback](https://android.googlesource.com/kernel/common/+/refs/tags/android15-6.6-2024-11_r15/Documentation/block/inline-encryption.rst)
cannot use hardware-wrapped keys.

On 2026-11-15, disassembly of the test device's stock MIUI 14 `vold`
showed that `generateWrappedStorageKey` supplies both `STORAGE_KEY`
(`0x700002d2`) and Qualcomm's `FBE_ICE` boolean (`0x70003f49`). The
rollback-resistance tag is added separately by the stock helper. The test
requests no rollback resistance and checks the returned authorizations.
It uses synthetic AES-256 keys in Keystore2's `BLOB` domain.

| Test | Result |
|---|---|
| TEE-generated key with `STORAGE_KEY` alone | Ephemeral export returned `-17` (`UNSUPPORTED_KEY_FORMAT`). |
| TEE-generated key with both tags | Two ephemeral exports succeeded. |
| Known 32-byte seed imported via Keystore2 with `FBE_ICE`, with or without `STORAGE_KEY` | Import succeeded. Ephemeral export returned `-17` in both cases. |
| Two mappings with separate exports of the same generated key | All 256 sectors matched. |
| Mapping with a second generated key | All 256 sectors differed from the first key's output. |
| Mapped output compared with raw UFS | All 256 sectors differed. The raw UFS sample was unchanged across the test. |

Each temporary target used `dm-default-key` with `wrappedkey_v0` and
`DM_READONLY_FLAG`. The test verified `BLKROGET` before reading the
first 1 MiB of UFS `userdata` as 256 sectors of 4096 bytes. It removed
the mappings, kept keys and samples in process memory, and logged only
statuses and counts. Android stayed booted with `/data` mounted.

#### Native UFS F2FS shrink and restore

On 2026-11-15, MIUI `V14.0.4.0.TJBCNXM` passed an end-to-end
restore test on an independent 62 MiB volume on UFS LUN 4. The test
verified both GPT copies and the SHA-256 of the entirely zero, unallocated
range before exposing LBAs `245760`–`261631` as a temporary kernel block
view (4 KiB LBAs). It ran the SIT-patched kernel via `fastboot boot` with
the original Android ramdisk and device tree. Android's normal Keymaster
service imported two independent synthetic `FBE_ICE` keys without rollback
resistance, one for `dm-default-key` metadata encryption (`wrappedkey_v0`)
and one for the `fscrypt` v2 `IV_INO_LBLK_64` file policy.

| Stage | Result |
|---|---|
| Shrink `62 MiB → 54 MiB` | The protected tail file's extent end moved from byte `58,720,256` to byte `21,553,152`, below the `56,623,104`-byte boundary. Read-only `fsck.f2fs`, mount and all three file SHA-256 checks passed. |
| Restore | The fixture's original raw ciphertext was written back at the same LBAs. The entire 62 MiB matched the pre-shrink SHA-256. |
| Reboot and remount | Stock Android booted and Keymaster freshly exported both temporary keys. The restored raw ciphertext hash, the read-only filesystem check and all three file hashes matched. |
| Cleanup | The temporary block view and mappings were removed. The complete unallocated range matched its original all-zero SHA-256. The 12 GPT regions and Android `boot`, `recovery` and `vbmeta` hashes matched, and `/data` was mounted on the original Android kernel. |

This test covers the independent fixture. The full backup and restore of
Android `userdata`, and the proposed 80 GiB allocation, remain pending.
The [native test runner](tools/ufs-wrapped-key-test/native-f2fs/run.py)
performs a read-only preflight by default. The separate write mode requires
root ADB, UMI Fastboot, Zig 0.13, a JDK, Android SDK `d8`, and a verified
raw copy of the connected device's `boot` partition. Its write window is
fixed to the tested 62 MiB range and it verifies the complete gap is zero
before proceeding.

```sh
src=devices/xiaomi-mi-10/tools/ufs-wrapped-key-test/native-f2fs
python3 "$src/run.py" --serial YOUR_ADB_SERIAL

build=$(mktemp -d)
"$src/build.sh" "$build"
python3 "$src/run.py" --serial YOUR_ADB_SERIAL --build-dir "$build" \
    --stock-boot /path/to/boot.img --write-test-window
```

#### Known-seed import and AES-XTS reference

On stock MIUI `V14.0.4.0.TJBCNXM`, disassembly of `libkm_compat.so`
confirmed that the KeyMint compatibility layer drops the vendor
`FBE_ICE` tag when it filters key parameters. Xiaomi's `generateKey`
adds it back before the HAL call. `importKey` sends only the filtered
parameters. In a direct test against `IKeymasterDevice@4.0/default`,
including `FBE_ICE` made both raw import and export return `0`.
Omitting it left import working and reproduced `-17` at export.
[AOSP compatibility code](https://android.googlesource.com/platform/system/security/+/refs/heads/android13-release/keystore2/src/km_compat/km_compat.cpp)

The [Android 13 VTS reference](https://android.googlesource.com/platform/test/vts-testcase/kernel/+/refs/heads/android13-release/encryption/utils.cpp)
derives a 64-byte AES-XTS key from a known seed using AES-CMAC. The probe
re-encrypts the output of each read-only mapping and compares it to the raw
UFS sample. An independent OpenSSL implementation agreed with the software
reference on synthetic data and detected a corrupted sector.

| Reference or control | Result |
|---|---|
| Direct HAL, two independent imports of the same seed | All 256 sectors matched each other. |
| Direct HAL, a separate seed | All 256 sectors differed from the first seed's output. |
| Kernel software `dm-crypt` using the reference key | 256/256 sectors matched the reference. |
| UFS inline `dm-default-key` using the same raw reference key | 0/256 sectors matched the reference. |
| UFS inline `dm-default-key` using the two hardware-wrapped seeds | 0/256 sectors matched the reference for each seed. |

The raw-key inline result also differs, so the comparison has not isolated
the hardware KDF from the UFS inline path. The exact mismatch remains open.
Both probes ran on the same stock Android boot. All temporary mappings were
removed, `/data` stayed mounted, and the 12 primary and backup GPT regions
matched their previous hashes.

#### Reproduce the read-only control

Use a booted UMI with root ADB shell access and Android 13. From the
repository root, build the Java probe with a JDK and Android SDK Build
Tools' `d8`, and the static ARM64 helper with Zig 0.13:

```sh
src=devices/xiaomi-mi-10/tools/ufs-wrapped-key-test
build=$(mktemp -d)
mkdir "$build/classes" "$build/dex"
javac --release 8 -d "$build/classes" "$src"/*.java
d8 --min-api 33 --output "$build/dex" "$build"/classes/*.class
zig cc -target aarch64-linux-musl -static -O2 -Wall -Wextra \
    "$src/read-compare-input.c" -o "$build/read-compare-input"
python3 "$src/run-readonly-vts.py" --serial YOUR_ADB_SERIAL \
    --helper "$build/read-compare-input" --dex "$build/dex/classes.dex"
python3 "$src/run-readonly-vts.py" --serial YOUR_ADB_SERIAL \
    --helper "$build/read-compare-input" --dex "$build/dex/classes.dex" \
    --direct-keymaster
```

`GENERATED_WRAPPED_READ_ONLY_CONTROL_PASS` confirms the generated-key
comparison. `FULL_AOSP_REFERENCE_VERIFIED` separately reports whether
the known-key hardware and software comparison ran and matched.

## Validation

The kernel, Wi-Fi object, Mesa, userland images and UMI loader build. The actual
scan-reader register-model test passes (`python3 devices/xiaomi-mi-10/tools/test-display.py`).
The template checksum test passes. The Android RAM-boot package builds with the
supplied UMI device tree and UMI UEFI layout. The updated kernel and matching
iOS images booted on UMI; touch initialized, the GPU rendered apps at its
587 MHz setting, and the audio DSP and Wi-Fi interface initialized. The user
confirmed that the build works, while scrolling skips/freezes remain. This
source migration does not claim to resolve that remaining performance issue.

## Screen Time and wallpaper storage

On UMI's iOS 16.5 (20F66) RAM boot, PosterBoard's lookup for the wallpaper
store returned the shared `/var/mobile/Library/Application Support` directory.
A filesystem trace showed a wallpaper store reset removing ScreenTimeAgent's
`com.apple.remotemanagementd/RMAdminStore-Local.sqlite` and its companion
files. SQLite reported an I/O error, and Settings could crash when opening
Screen Time.

The UMI userland build creates the Screen Time database's parent directory
at boot. It changes PosterBoard's wallpaper store URL to the
`com.apple.PosterBoard` subdirectory when the original URL resolves to the
shared directory. A container-specific URL passes through unchanged.
PosterBoard continues to manage and reset the contents of its own store.
The UMI kernel accepts the full startup library list by matching init's
4 KiB configuration buffer.

On 2026-11-15, the updated RAM image reached the home screen, and
**Settings → Screen Time** opened without crashing on UMI. This check
covered opening the page. Wallpaper editing and saving, Screen Time
limits, and usage history still need separate validation.

## Default language, keyboard, and time zone

A fresh UMI RAM boot starts in Simplified Chinese with mainland China as the
region. The mobile user's global preferences enable the stock Simplified
Pinyin keyboard first, followed by English and Emoji. The image uses the
existing iOS localizations, PingFang font, and Pinyin dictionaries.

The build seeds the host's time zone into the fresh iOS data volume. On macOS
it reads the zoneinfo link at `/etc/localtime`. On Linux it tries `timedatectl`,
then the localtime link and `/etc/timezone`. It uses UTC when the host zone
cannot be read or is unavailable in the iOS image. On a host set to
`Asia/Shanghai`, the initial offset is UTC+8.

On 2026-11-15, a UMI RAM boot of iOS 16.5 (20F66) displayed the Simplified
Chinese home screen labels without missing glyphs. In Notes, Simplified
Pinyin produced a selectable `你好` candidate for `nihao`. The user confirmed
the mainland China region and Beijing time. The build was also checked with
the Mac's `Asia/Shanghai` and a simulated Linux `Europe/Berlin` setting.

## Home screen idle heat

In the iOS 16.5 (20F66) UMI image, Visual Voicemail's `vmd` kept retrying
its connection to Apple CommCenter while the home screen was idle. It used
98–99% of one CPU core, and `launchd` used another 25–26%. The UMI build
omits `com.apple.voicemail.vmd` in both the default and native CommCenter
configurations. The SDX55 integration provides voice, SMS, and Internet PDP
state, and Visual Voicemail still has no backend on this port.

On 2026-11-15, Android reported a battery temperature of 38.5°C before each
run in the table. These runs used the same USB connection, a display brightness
setting of 500 out of 1000, and a two-minute unlocked home screen measurement.
CPU load is the mean across the seven cores assigned to XNU. The loader's USB
core is outside that measurement. The hotspot is the median of 13 readings,
each taken from the hottest chip sensor at the time.

| Configuration | Average XNU CPU load | Median CPU hotspot | Battery during window |
| --- | --- | --- | --- |
| Default `cpufreq=1`, with `vmd` | 21.6% | 70.9°C | 38 → 40°C |
| Adaptive `cpufreq=2`, with `vmd` | 23.7% | 57.0°C | 39 → 40°C |
| Default `cpufreq=1`, with the `vmd` fix | 2.1% | 56.2°C | 39 → 40°C |

The adaptive policy lowered the requested clocks and chip temperature while
`vmd` continued running. Omitting the job removed the dominant idle workload.
The battery read 40°C at the end of each short run. Longer sessions and case
temperature remain to be measured.

On the fixed image with the default CommCenter configuration, the stock Phone
app reached the carrier's voice menu and hung up through the native call
screen. The stock Messages app sent a carrier SMS over IMS and displayed the
multipart reply. The phone returned to Android after the test.

A separate RAM boot with native CommCenter and the default `cpufreq=1`
completed a 120-second sample with no `vmd` process. Native CommCenter reported
the baseband booted, and the TCP probe succeeded with `en1` as the primary
interface. During the first 40.1 seconds on the unlocked home screen, average
XNU CPU load was 2.4%, the median CPU hotspot was 55.8°C, and the battery
reading held at 38°C. The screen locked later in the run, so only that initial
interval was used for the unlocked idle measurements. The phone returned to
Android after the test.

### Locked / display-off standby heat

The 2026-11-28 `umi-cpu-fix1` log showed the phone as hot with the display off
as on: during a 54-second display-off interval the CPU requested
`787/940/1516 MHz` and the hottest sensor read `60.8 → 57.7 °C`, the same
as on the unlocked home screen. iOS turns the display off with CoreBrightness's
backlight factor, which on an iPhone reaches the display driver's backlight.
`MiniIOMobileFramebuffer` has none, so nothing reached the panel or the kernel:

- the AMOLED kept its DCS `0x51` brightness;
- `cpufreq=2` kept its `800/1000/1200 MHz` floor;
- the RPMh memory vote stayed at the maximum `16383` (MC0/SH0), holding DDR
  and its bus at their top clock and voltage.

Fix:

- backboardd's hook (`overlays/userland/src/inject.c`) reports the display
  state via the new `kern.hakios.display_on` sysctl. The touch detection mode
  follows iOS's display state exactly in that log (`0xfe`/`0xff` with every
  `backlight factor:0`; `0x1`, `0x101` or `0` with every factor 1). Off is
  reported only after the display has been on once.
- Display off: `hakios.display.c` sends DCS `0x51` level 0 and restores the
  user's level when the display comes back on. `hakios.cpufreq.c` removes the
  CPU floor and caps the groups at `1200/1400/1400 MHz`
  (`umi_cpu_standby_limits()`).
- GPU speed by demand (`hakios.adreno.c`, `umi_gpu_policy.h`): a kernel thread
  samples the 3D core's own busy time every 100 ms (the always-on counter it
  writes around each submission). It sends the GMU the same
  `HFI_GX_BW_PERF_VOTE` message the start sends, under HakiosGPU's lock between
  submissions. The level rises one step from 65% busy, two from 90%, and falls
  one step after three samples under 30%, across 305–587 MHz. Three refused
  votes stop the scaling. `adreno_dcvs=0` or an explicit `adreno_speed=N`
  keeps a fixed speed.
- Memory vote by demand (`hakios.cpufreq.c`, `umi_ddr_wanted_vote()`): the
  full `16383` holds while the display is on and the GPU (busy ≥15% or above its
  lowest level) or a CPU group (≥70%) was busy within `ddr_hold_ms` (default
  2000). Otherwise the vote drops to `ddr_low` (default `1024`, the loader's level,
  measured at the firmware's 12.0–12.4 GB/s). It always drops with the display
  off. Writes take `hakios_rsc_lock`, and three failures stop further lowering.
  `ddr_demand=0` restores the old always-full vote with the screen on, and
  `ddr_low=0` disables lowering.
- `umi_standby=0` turns off the panel and display-off limits. The 30-second
  thermal line now includes the memory vote, and the GPU minute line includes
  its current speed.
- `python3 devices/xiaomi-mi-10/tools/test-umi-cpu-policy.py` covers the
  CPU, GPU, and memory policies.

Commit `32ca205`. On 2026-12-05, `umi-standby1` was RAM-booted with `fastboot boot` on the Mi 10.
The image was the daily UFS image with only the kernel and `libhakios.dylib`
replaced. Logs came from paired `syslog_relay` over 6 × 175 s, with USB
connected:

| State | CPU request (MHz) | GPU | Memory vote | Hottest CPU sensor |
| --- | --- | --- | --- | --- |
| 11-28 `cpu-fix1`, home screen idle | 787/940/1190 | 587 fixed | 16383 | 57.0–58.5 °C |
| 11-28 `cpu-fix1`, display off | 787/940/1516 | 587 fixed | 16383 | 60.8 → 57.7 °C |
| `standby1`, screen on, idle | 787/940/1190 | 305 MHz | 1024; full 8% of 647 s | 44.2–46.9 °C |
| `standby1`, display off for 7+ min | 300/710/844 | 305 MHz | 1024 | 45.7 → 43.0 °C |

The GPU sensors read 41–44 °C. Display off and wake by the power button
both followed iOS. The log has no GMU, RPMh, or panic errors. Not yet
checked: whether the panel looked fully black, heavy GPU loads such as games
and video, and battery temperature after handoff (not reported). The
ambient temperature differed from 11-28.

The daily `run.sh ios` image (`out/xiaomi-mi-10/hardware-usb/daily/umi-ios.img`)
was rebuilt from the same kernel (`battery-kernel/standby1.macho`). Its kernel and
helper volume match the tested image byte for byte. The previous daily image is
kept in `daily/pre-standby1/`. The boot menu in the phone's `boot` partition was
rebuilt with the same kernel and written on 2026-12-05 (SHA-256 `e3296e57…`; see
[the UEFI notes](uefi/README.md#standby-kernel-in-the-resident-menu-2026-12-05)).

#### Open checks for the standby fix

These items are not yet confirmed on the phone. Check them first when the
standby, GPU, or memory changes are suspected:

1. **Panel fully black with the display off.** The `standby1` run confirmed the
   display-off state only from the kernel side
   (`cpufreq: display off, standby limits on`). The panel command's result goes
   to the loader log, not to iOS syslog:
   `display: iOS turned the display off; panel level 0 (ok|FAILED)`. Look at the
   locked phone in a dark room or photograph it. If it glows, read that line
   with a `bootcpu=7 cpus=7` session (`oem log`). `FAILED` means
   `umi_dsi_send_backlight()` found DSI busy or not in command mode. A dim glow
   after `ok` means DCS `0x51` level 0 is not black on this panel. In that case
   send DCS `0x28` (display off) instead, which needs a matching `0x29` on wake.
   `umi_standby=0` disables the panel change while you check.
2. **Heavy GPU loads: games, video, fast scrolling.** In `standby1` the GPU
   stayed at 305 MHz with only light UI, and the scaler logged 4 level changes.
   Play a 3D game and a full-screen video for several minutes. Then check:
   `adreno: GPU NN% busy: A -> B MHz` lines (the first 16 changes). The
   minute line `its clock is set to … (…, N changes)`. HakiosGPU's 5-second
   `the GPU worked … us on each of …` lines. `ddr: memory bandwidth vote 16383
   (GPU or CPU at work)`. For stutter, compare one boot with `adreno_dcvs=0`
   and one with `ddr_demand=0`. If only the first is smooth, lower
   `UMI_GPU_UP`/`UMI_GPU_JUMP` or raise `UMI_GPU_IDLE_SAMPLES` in
   `umi_gpu_policy.h`. If only the second is smooth, raise `ddr_hold_ms`. The
   busy figure counts the core's time per submission (`gpu_exact=1`, after
   `CP_WAIT_FOR_IDLE`). With `gpu_exact=0` it reads low.
3. **Longer standby, battery, and current.** The run lasted 7 minutes with USB
   attached, where temperatures settled near 43 °C. Battery temperature is not
   reported after the USB handoff (`battery - C`). Measure an unplugged
   30-minute standby, then compare the percentage drop and the case temperature
   with Android.
4. **Wake paths.** The power button and the idle timer worked. Tap-to-wake
   (`touch detection mode 0xfe`), notifications, and incoming calls with the
   display off were not exercised.
5. **The boot menu in the `boot` partition.** Done on 2026-12-05: the resident
   menu (`e3296e57…`) now carries `standby1.macho`. If the menu's iOS entry
   misbehaves, write `daily/pre-standby1/umi-menu.img` (`480a7b29…`) back to
   `boot` and compare.

## Known issue: Translate voice input

On UMI running iOS 16.5 (20F66), Translate starts capturing microphone samples
but does not produce a transcript. Camera audio recording, recording playback,
and ringtone previews were confirmed on the device. Translate's MobileAsset
configuration download reached HTTP 200. StreamingUnzipService then aborted
installation when the RAM filesystem returned `ENOTSUP` for the file protection
class query. The role of Apple's online recognition service remains unverified.

## SDX55 mobile data RAM test

Build the UMI images with `UMI_GPS=1` so they include the local SDX55 firmware,
the three `fw-sdx55/mdm1m9kefs*.bin` snapshots, and the native Location Services
job. Use current snapshots read from this phone's Android modem partitions.
Keep the snapshots local. Select the mobile data profile for the run with
`UMI_CELLULAR=1 XL_SECS=3600 devices/xiaomi-mi-10/run.sh run`.

The cellular profile provides IPv4 via `en1` and keeps the modem registered
for the iOS session. The Cellular Data switch in Settings and the Control
Center button stop or start the WDS packet session while the radio stays
registered. Settings shows the serving network and measured LTE or NR RSRP.
The status bar derives its signal bars from the modem's RSRP. The external
modem starts after the SLPI magnetometer produces its first sample or the
startup wait expires.

An explicit `sdx55_data_secs=180` or `sdx55_data_secs=600` still selects a timed
diagnostic session. The previous `UMI_CELLULAR=1` profile set a 600-second
limit. When it expired, the SDX55 worker closed the WDS session, removed the
IPv4 address on `en1`, and cleared the reported radio state while iOS kept
running. This made the status-bar signal disappear and stopped cellular data.
The regular profile now leaves that limit unset. On a timed RAM return or
host stop, the worker closes the WDS session and releases its DMA resources
before the kernel returns to the loader. As a fallback, the kernel asserts
the modem's hardware reset if DMA is still active.

## Native CommCenter RAM test

The experimental iOS 16.5 (20F66) bridge lets Apple's CommCenter attach to the
already started SDX55. CoreTelephony reads SIM presence and readiness from the
modem's UIM state and the serving operator name from its NAS state. The bridge
maps one unambiguous physical SIM to the first logical iOS line. The Internet
query reports PDP 0 on `en1` when the selected SDX55 data session is up and
`en1` has a usable IPv4 address.

The SDX55 driver still establishes and closes the WDS session and owns modem
power and reset. CommCenter reports the session state through its native APIs.
The existing cellular data controls request changes through the SDX55 driver.
`UMI_COMMCENTER=1` includes the bridge in a UMI userland build. The RAM test
also explicitly loads the stock CommCenter job after the SDX55 comes online.

On 2026-11-15, an independent CoreTelephony client reported one active
subscription, a ready SIM, the same operator name as NAS, and an active
IPv4 PDP 0 on `en1`. With cellular data disabled, PDP 0 became inactive.
After re-enabling data and obtaining an IPv4 address, it became active again
on `en1`. A default-route TCP connection also passed with native CommCenter
running.

On the same native CommCenter test image, Safari loaded a new page with Wi-Fi
disabled. Phone called 10010 from the green keypad button, played the carrier
menu, and hung up through the native full-screen interface. Messages sent an
ordinary SMS to 10010 and displayed the automatic reply. The phone returned
to Android after testing.

On the session-long cellular profile, all 61 samples over 15 minutes showed the
SIM ready, NR registered, IMS voice available, and IPv4 on `en1`. TCP probes
bound to `en1` passed at startup, 11 minutes, and 14 minutes 30 seconds into
sampling. The host stop returned the cellular worker with `errno=0` and the
SMMU context was restored before the phone returned to Android.

## SDX55 outbound call RAM test

Build the UMI loader and userland with the mobile data inputs above, using
`UMI_GPS=1` for the userland build. Set `UMI_VOICE_CAL_DIR` for the kernel
build or place the local handset calibration in `fw-audio/voice-cal/`. The
tested handset configuration uses four tables (`cvs-static.bin`,
`cvp-device.bin`, `cvp-static.bin`, and `cvp-dynamic.bin`) and their
`columns-{7,8,9}.bin` descriptors. Set `UMI_VOICE_SPEAKER_CAL_DIR` to the
same set of files extracted for the stock speaker calibration pair (TX 43,
RX 15). Keep the source tables and generated images local.

For the system call screen and Recents, pass `UMI_CALLSERVICESD=/absolute/path/to/callservicesd`
along with `UMI_GPS=1` to `devices/xiaomi-mi-10/build-userland.sh`. Use the
signed `System/Library/PrivateFrameworks/TelephonyUtilities.framework/callservicesd`
from the same iOS 16.5 (20F66) root volume. The RAM image enables Phone's
CallKit background mode and marks Visual Voicemail unavailable on SDX55.
The local Apple binary and generated images stay outside Git.

Start with `UMI_CELLULAR=1 UMI_VOICE=1 XL_SECS=3600 devices/xiaomi-mi-10/run.sh run`.
Once SDX55 has registered, open Phone → Keypad, enter a number, and
tap the green call button. With the call service installed, Phone reports
the baseband's call state to CallKit and opens the system call screen.
Tap a single-number cellular voice entry in Recents to redial. Use the system
speaker button to switch between the receiver and speaker. The compatibility
sheet provides audio and hangup controls if native presentation fails.

On an earlier first call after boot, CallKit returned `MaximumCallGroupsReached`
(error 7) immediately after the provider became ready. Phone opened the
compatibility sheet and the baseband completed the call. Phone now retries that
CallKit request up to three times at 600 ms intervals using the same call UUID.
It waits for the start action before submitting the native dial request to the
baseband. If the full-screen scene is still inactive after a transition request,
InCallService requests the full-screen presentation again for the same call.

Settings → Cellular → Voice Service displays the baseband's IMS registration
and voice availability. The optional `sdx55_voice_diag=1` boot argument enables
DSP and modem diagnostics.
Logs include call states, voice frame counts and per-second signal levels.
They omit dialed numbers and audio samples.

### Hardware validation

On 2026-11-14, UMI running iOS 16.5 (20F66) registered for IMS voice, reached the
10010 menu, and completed manual hangups acknowledged by the modem. With the
stock speaker calibration and a reference from both Cirrus outputs, the user
could talk to the 10010 system and receive the expected spoken response. The
remote side ended that call and the modem reported cause 390. ADC1 and ADC4
remain the two voice microphones.

The WCD9380 earpiece is the default output. The user confirmed the call
could switch to speakerphone and back to the earpiece, the remote system
responded to speech, and a manual hangup completed. The handset profile
uses its own voice calibration.

On 2026-11-15, Phone reached the keypad without the startup black screen.
The green keypad button and a 10010 entry in Recents both placed a call
into the full-screen system call UI. The system speaker button switched the
audio output, and the modem acknowledged hangups from the system red button.

In a separate cold-boot test on 2026-11-15, the first call to 10010 from the
green keypad button stayed on the native full-screen call page. The user
heard the carrier menu and ended the call with the red system button. The log
confirmed the native view, connection, and hangup. The first CallKit request
succeeded, so the retry path was not exercised in this test.

### Pending call features

The in-call keypad is disabled. DTMF digits are not sent to the SDX55 yet,
so numeric options in an automated phone menu are unavailable. A future
change needs to forward CallKit's in-call digit actions to the active modem
call and verify that the far end recognizes them. Incoming calls and the
system microphone mute button still need hardware validation.

### Repeatable gaps in IVR playback

The protected amplifiers stay ready through pauses. Speaker playback reads
directly from the CVS stream-end tap. In an iOS speaker call with the previous
calibration, the far-end prompt went back up the call while the caller stayed
silent. Repetition was already present in the decoder with increasing frame
sequences. With the original speaker calibration and the corresponding DSP
topology, the median number of speech-sized uplink frames during strong prompts
fell from 44 to 0 per second. The user then confirmed a two-way conversation
with the 10010 system.

`python3 devices/xiaomi-mi-10/tools/test-sdx55-voice.py` and
`python3 devices/xiaomi-mi-10/tools/test-sdx55-ims.py` exercise the call
worker and IMS data session with a simulated modem.

## SDX55 carrier SMS in Messages

The stock Messages app on iOS 16.5 (20F66) sends and receives ordinary 3GPP
text messages through the UMI's physical SIM. The bridge uses private iOS
interfaces verified against this build.

### Build and run

Build the UMI kernel and loader as above. Use the same local SDX55 firmware
and modem snapshots as the mobile data test. Build a matching userland with
both `UMI_GPS=1` and `UMI_SMS=1` to load the SMS bridge only in `imagent`.
When building a combined SMS and Phone image, also supply `UMI_CALLSERVICESD`
and the handset calibration described in the outbound call section.

```sh
UMI_GPS=1 UMI_SMS=1 devices/xiaomi-mi-10/build-userland.sh
devices/xiaomi-mi-10/run.sh reload
devices/xiaomi-mi-10/run.sh ramdisk
UMI_CELLULAR=1 UMI_VOICE=1 XL_SECS=3600 devices/xiaomi-mi-10/run.sh run
```

The SMS bridge remains available while the SDX55 worker is running. After
`SMS receive ready` and IMS registration appear in the loader log, open
Messages and send an ordinary text to one number using the green Send button.
Check for the text on the destination phone, then reply and verify that the
reply appears in Messages. Save the loader log, end the RAM session with
`devices/xiaomi-mi-10/run.sh stop`, and use `devices/xiaomi-mi-10/run.sh reboot`
if the handset is still at the loader.

### SMS transport and Messages integration

- **Sending.** When CommCenter has no active subscription for Messages,
  `imagent` uses the SIM slot that the modem worker bound to Wireless
  Messaging Service (WMS). The bridge encodes the original text as GSM
  7-bit or Unicode, splits it at character boundaries as needed, and submits
  each part via QMI WMS Raw Send. It selects SMS over IMS when IMS is
  registered on that subscription. It reports the result through Messages'
  original completion callback after all parts are accepted or a part fails.
  Waiting for the network reply leaves the modem worker free to service calls.
  There is no automatic retransmission after a timeout.
- **Receiving.** The modem worker delivers validated SMS-DELIVER records to
  the stock Messages service and restores the modem's receive routes when
  the session ends. The bridge decodes GSM 7-bit and Unicode, rejoins
  concatenated parts, and acknowledges a transfer after Messages accepts
  the text or its part is stored in the reassembly queue.
- **Logs.** `SMS send result errno=0 qmi=0` records modem acceptance.
  Confirm delivery by checking the other device or the service's reply.
  `Messages completion accepted= 1` records acceptance of an incoming text
  by Messages. The SMS diagnostics omit phone numbers and message bodies.

### Validation and coverage

On 2026-11-15, the UMI sent a single-part text to 10010 from Messages over
IMS. WMS returned success and Messages completed the send. The carrier's
two-part automatic reply was reassembled and displayed as one message in
the same conversation. Stock Android on the same SIM also sent to 10010 and
received a reply. After the iOS test the phone returned to Android.

The host tests cover WMS framing and acknowledgments, receive route restore,
GSM 7-bit and Unicode, and multipart encoding and decoding.

```sh
python3 devices/xiaomi-mi-10/tools/test-sdx55-sms.py
python3 devices/xiaomi-mi-10/tools/test-sdx55-voice.py
python3 devices/xiaomi-mi-10/tools/test-sdx55-ims.py
```

The verified path is ordinary single-recipient SMS over IMS. Multipart
sending and SMS without IMS still need hardware verification. MMS, group
messages and iMessage are outside the bridge's scope. The SMS test included
IMS registration and host call checks. Hardware calls were verified separately
in the outbound call test above.


### 2026-11-20: native keybag save transactions (isolated)

The [native transaction experiment](experimental/native-keybag-transaction/README.md)
connects a separate copy of the original iOS 16.5 keybagd to an authenticated,
mirrored transaction journal and per-client test bags. A save failure cannot install
its candidate; a successful save precedes installation. Ordinary item tests use
verified AKS class numbers 6/7, explicit legacy fixture conversion and fail-closed
handling for unsupported classes. See the experiment's results for device evidence.

This does not replace the live password service or migrate the system keychain.
The original shared-cache AKS calls bypassed diagnostic interposition, and the
read-only guard stopped that attempt before authentication. The isolated IOKit
client is not a claim that securityd/SecItem integration is complete. Existing
credentials, native USB code, Android/GPT/boot partitions and the 80 GiB encryption
state remain unchanged; no repeated user PIN testing is requested at this stage.

The follow-up [ordinary AKS experiment](experimental/ordinary-aks/README.md) now
routes the original shared-cache framework into an explicitly entitled, root-only
kernel test client. `native-78/79` passed creation and cross-Android-reboot reading,
A/C lifecycle checks, wrong-secret rejection and previous test-item compatibility.
The real system bag's serialized contents and flags stayed unchanged. This resolves
framework isolation for test clients only; live securityd/SecItem and full
data-volume encryption remain pending. See the updated
[encryption progress and plan](ENCRYPTION-PLAN.md) for the next steps and limits.

The [save-recovery follow-up](experimental/native-keybag-transaction/SAVE-RECOVERY.md)
adds explicit committed/unchanged/uncertain outcomes and exact-payload replay.
`native-81/82` verified the original diagnostic daemon across a post-commit error,
an exit before install/reply, rejection of the obsolete password request, and an
Android reboot. Subsequent changes retained the original test file key. This is
still isolated validation; live keychain migration and full data-volume encryption
remain pending.

The [retry-policy follow-up](experimental/native-keybag-transaction/RETRY-POLICY.md)
now saves failure counts together with the opaque keybag record in the diagnostic
daemon. Verification requires a durable attempt debit; authorization requires a
durable successful reset. Host tests cover 36 error and 36 process-exit points.
`native-83/84` passed service-exit recovery, failed-debit/reset refusal and retention
of five failures across an Android reboot. After the recorded wait, a successful
change still decrypted the original test file key; the real system bag stayed
unchanged. This is an opt-in software experiment with public test policy keys,
not hardware anti-rollback or a change to the live lockscreen policy. Native USB
pairing still needs the later combined regression test.

The [isolated SecItem experiment](experimental/isolated-securityd/README.md) now
executes the original iOS keychain code in a private filesystem root with two
explicitly isolated AKS clients. `native-91` passed CRUD and A/C relock semantics
in memory; `native-92/93` then passed on-disk SQLite integrity, encrypted test-bag
save/reload, wrong-password rejection and recovery of the same A/C values across
an Android reboot. The real system bag stayed unchanged. These results do not
replace live securityd, prove other protection classes or encrypt the 80 GiB
partition. All sessions returned to stock Android; native USB pairing awaits
the later combined regression. The updated [encryption plan](ENCRYPTION-PLAN.md)
records the failed diagnostic rounds and the remaining integration work.

The [paired transaction tests](experimental/isolated-securityd/TRANSACTIONS.md)
connect the original diagnostic keybagd save/retry path to that isolated disk
database. `native-94/95` passed candidate-save failure, post-commit error recovery,
lost-reply recovery and a further password change after a stock Android reboot.
The original A/C values remained readable and failure counts persisted. Six fresh
database processes passed CRUD, relock and SQLite checks; the real system bag's
serialization and flags stayed unchanged. The kernel and original service/USB
helper files were retained. Live authentication notifications, other protection
classes, legacy migration and combined native USB regression remain pending;
these results do not authorize or implement full data-volume encryption.
Both sessions flushed with `errno=0` and returned to stock Android; the final
read-only check confirmed `umi / V14.0.4.0.TJBCNXM` with boot completion reported.

The [isolated lifecycle tests](experimental/isolated-securityd/LIFECYCLE.md)
observe first authentication and current lock state separately. A password
removal request against a protected test bag preserves the committed bag and
returns an error. A separate SQLite fixture verifies legacy wrapping conversion,
rollback after a process exit, and readability after reboot and further rekeys.
The test uses known synthetic `HKwr` records. Live keychain migration still
requires a way to establish the origin and integrity of actual legacy records.
