# recrof 引擎的 PXA Core 2 移植


Quake 0.5.0 的当前配置见 [专用说明](../../quake/README.md)：Core 2.1
主循环、原采样率 PCM、Host 显示转换与有界光照缓存。下文按日期保留的实验结果
不代表当前生产配置。五个正式入口统一从 SD 读取游戏资源，不再提供包内资源版本。桌面[图标及来源](ICONS.md)随引擎包安装。

四个上游仓库对应五个独立应用：`quake`、`quake2`、`duke3d`、`command-conquer` 和 `red-alert`。后两者共享 Vanilla-Conquer 源码。每个应用的 `upstream.json` 固定了移植使用的上游提交。引擎源码和授权文件保留在各自目录中。

## 构建

从 pxa-projects 根目录执行。需要仓库的 PXA SDK、WASI SDK 34、wamrc；首次下载 Binaryen 130：

```sh
local/pxa-apps/common/recrof/tools/setup.sh
tools/app.sh build quake --board doit-gamekit --source-root local/pxa-apps --target esp32s31 --output local/recrof-build/final
```

把 `quake` 替换成其他应用名即可。GameKit 是 ESP32-S31 / RISC-V32，须使用 `esp32s31`；ESP32-S3 使用 `esp32s3`，两种 AOT 不能混用。`--target wasm` 生成便携 WASM 包；逗号分隔目标可合并多架构 AOT。输出文件为 `pxa-<应用名>.pxa`，使用本工作区的开发发布者密钥签名。设备必须信任对应发布者。

Quake、Duke3D、C&C 和 Red Alert 默认使用 Core 2.1 主循环；其他游戏的回调构建使用 Asyncify。所有正式入口要求 FS 0.3 `app-media-root`，通过 Host 绑定固定资源目录；固定映射缓冲要求宿主正确实现 pinned linear memory 原地增长。

## 原采样率 PCM 音频

`PXA_RECROF_NATIVE_PCM=ON` 与 `PXA_RECROF_MAIN_LOOP=ON` 配合使用，签名清单需声明
Audio `[0, 10]` 和 Core 2.1 主循环执行模型。Quake、Duke3D 和 DOOM 正式包默认开启，其他游戏继续使用各自已验证的配置。
首次收到引擎 PCM 时按实际采样率、声道数打开会话，C/C++ 主循环通过事件端口等待结果。
Quake、Quake II、Duke3D 保留 11025Hz 双声道；C&C/RA 恢复上游的 22050Hz 双声道混音。
游戏端只合并至最多20ms的数据包，不再重采样、混成单声道或忽略满队列错误。

Host 返回 `WOULD_BLOCK` 时先协作让出执行权，再重试同一包；后台/恢复时丢弃旧的
未提交分包，与 Host 的 flush 一致。采样率或声道改变会重开会话，无法提供精确格式
时记录错误并停止音频提交。日志 `PXA PCM source=… sink=…` 分别显示源与实际输出格式。
单扬声器的 Host 会合并两侧音源；该日志不表示设备具有立体声扬声器。

该路径仍需在设备上验证声音、DMA连续性和帧率。Node 的 PCM 逐字节测试只能证明
提交协议、分包和重试行为，不能作为物理播放或设备性能数据。

## 导入资源

引擎源码不包含商业游戏资源。为本地测试导入的数据不会加入 Git。请使用自己有权使用的版本，重新分发应用包前核对资源授权。

```sh
python3 local/pxa-apps/common/recrof/tools/import_data.py quake /path/to/pak0conv.pak
python3 local/pxa-apps/common/recrof/tools/import_data.py quake2 /path/to/Quake2
python3 local/pxa-apps/common/recrof/tools/import_data.py duke3d /path/to/DUKE3DCONV.GRP
python3 local/pxa-apps/common/recrof/tools/import_data.py command-conquer /path/to/CNC-DOS-data
python3 local/pxa-apps/common/recrof/tools/import_data.py red-alert /path/to/RedAlert-data
```

资源统一导入 `.game-data/<游戏>/files/`，与应用源码和签名包分离。导入资源无需重新编译引擎，使用下文的部署工具写入 Host 指定的媒体根。设置和存档写入应用私有 `data/`。导入器统一小写文件名，检查大小写冲突、符号链接和已有文件内容；不同内容不会被静默覆盖。构建时如果发现旧 `assets/game`，会报错，防止误打包大型资源。

正式包只携带引擎和少量元数据，通过固定媒体根读取资源，不对缺失文件查询包内 Assets。
两页共享缓存合并小于512字节的只读 SD 请求，按打开的句柄隔离，关闭即失效；
大块顺序读取直接走 READ_AT，私有文件不缓存。C&C/RA 的 DOS 虚拟路径统一
ASCII 小写，包括私有设置和存档的写入，避免为每个归档成员重复扫描目录。
替换 SD 游戏资源后应重新打开游戏。

C&C/RA 复用最多八个空闲的只读 MIX 归档句柄，重开时恢复零游标并保留请求
cookie。启动阶段最多保留五分钟，首个游戏画面出现时关闭这批空闲句柄；正常
游戏阶段仍在空闲 500ms 后由 Clock 关闭。私有命名空间变化会使旧的覆盖层判断
失效，读取报错的句柄不复用。这样可减少初始化反复打开同一批资源包的等待，
同时限制 Host 句柄占用，及时识别私有文件覆盖。

红警通过 GameRender 1.2 转换、缩放原始索引画面和鼠标光标；C&C 的 320 像素
AOT 路径保留 Guest 软件转换。红警读取新任务时重新显示阶段提示和等待计时，
同一阶段复用上述有界归档缓存，首个引擎画面出现后恢复正常寿命。

Quake 必须使用上游 PXA MCU 格式 3 转换器生成的 PAK；普通 PC PAK 不能直接使用。转换器源码位于 `quake/tools/MCUPackConverter`，在有 `pak0.pak` 的目录运行转换器会生成 `pak0conv.pak`。目前只接入 `pak0.pak`，未验证完整注册版的其他 PAK。转换器可在 Linux 下编译：

```sh
cc -O2 local/pxa-apps/quake/tools/MCUPackConverter/*.c -lm -o /tmp/pxa-quake-pakconvert
# 在包含原版 pak0.pak 的目录运行 /tmp/pxa-quake-pakconvert
```

Duke3D 必须先转换 GRP：

```sh
python3 -m pip install mido
python3 local/pxa-apps/duke3d/tools/PythonCVT/mcugrpcvt.py DUKE3D.GRP DUKE3DCONV.GRP
```

Quake II 使用标准 `baseq2/pak0.pak`。C&C 可导入 DOS 试玩版的 DEMO.MIX、DEMOL.MIX、SOUNDS.MIX、SPEECH.MIX，或完整零售版资源；DOS/试玩版自动使用低分辨率。Windows Gold 需要自己的 CCLOCAL.MIX 等完整配套资源。Red Alert 使用 REDALERT.MIX 和战役 MAIN.MIX，或完整的展开资源；默认采用 Windows 素材模式并缩放输出。不要把 Windows 的 CCLOCAL.MIX 直接重命名成 DOS 的 LOCAL.MIX。仅有 OpenRA 的最小联机资源集不能作为完整单人战役的验收依据。

## 操作

UI 指针事件使用 dp，Surface 画面使用像素。运行时保留启动环境及环境变化中的
`density_q16`，先把触摸坐标换算为像素，再处理画面缩放和留黑边；安全区也在
同一像素空间计算。修改触屏布局时须同时检查低于和高于 160 DPI 的屏幕。
画面外的留黑边不接收新的触摸按压；已有拖动仍可在画面外松开，避免按钮卡住。
画面比窗口大时，触摸坐标按居中的裁切位置换算。

射击游戏：左半屏拖动控制前后移动和横移；右半屏拖动转向及俯仰；按钮 MENU 打开菜单，WPN 切武器，USE 使用，JMP 跳跃，FIRE 射击。菜单内用左侧上下拖动选择，FIRE 确认。手柄方向键移动，X/B/Y/A 分别抬头/低头/左转/右转，R 射击、L 跳跃，START 菜单、SELECT 使用。菜单里 A 确认、B 返回。

Duke3D 单按 SELECT 在松开时执行“使用”。按住 SELECT 后，R 或 X 切换下一把武器，
L 或 B 切换上一把。每次按下只切换一次。先松开 SELECT 时，组合用的另一颗键
要松开后才恢复原功能。使用手柄后轻触画面可恢复悬浮按钮，再点 WPN 即可换武器。

策略游戏：触摸映射鼠标左键，带右键标志的指针映射右键；右上角 OK 确认任务/简报，RMB 按钮在上一个游戏光标位置执行右键，便于触屏取消选择。策略游戏的原有阻塞键盘等待会主动让出执行权，以便接收后续 PXA 输入事件。当前没有联机功能。

GameKit 手柄使用 PXA 的 controller 0。所有游戏使用以下映射：

| 按键 | Quake / Quake II / Duke3D 游戏内 | 射击游戏菜单 | C&C / Red Alert |
| --- | --- | --- | --- |
| 方向键 | 前进、后退、左右平移 | 导航 | 移动光标 |
| A | 右转镜头 | 确认 | 左键，按住并移动可拖选 |
| B | 低头 | 返回 | 右键、取消选择 |
| X | 抬头 | — | 回车 |
| Y | 左转镜头 | — | H，回到基地 |
| L / R | 跳跃 / 射击 | — | L + 方向键滚动地图，R 加速光标 |
| START | 打开菜单 | 返回 | Escape、菜单 |
| SELECT | 使用（按引擎原有绑定） | 回车 | 回车 |

DOOM 使用相同的移动、左右转向和 R 开火布局；经典引擎没有跳跃或上下视角，
L 改为使用，X 切武器、B 自动地图、SELECT 跑步。菜单仍为 A 确认、B 返回。

Quake 按每个引擎帧的时间采样手柄转向；Duke3D 按固定模拟步长采样，补跑多个
模拟步时每步都有均匀转向输入，避免将一帧累计量集中交给第一个模拟步。射击、
跳跃等动作不会重置仍按住的转向计时。两款游戏在消费按键队列前非阻塞读取
待处理的事件，减少渲染期间排队的输入再多等一个引擎帧。其他移植继续由 Clock 按经过时间累计，
重复的完整状态刷新不重复按下，不重新开始计时。FPS 每次最多累计250ms，
策略游戏光标最多累计64ms，限制长时间阻塞后的跳动。进入或离开
射击游戏菜单会释放旧动作；当时按住的键须松开后再按。切后台、环境变化和
controller 0 断开会释放手柄输入；其他编号不会抢占这一单人席位。
按下手柄有效按键后，所有触控悬浮按钮自动隐藏，同时释放此前的触控动作；
松开按键、空闲状态刷新及前后台切换不会重新显示按钮。隐藏时跳过按钮绘制和
命中检测。重新触屏的第一下只恢复按钮，不触发射击、点击或拖动；下一次触屏
正常操作。手柄断开也会恢复按钮。触屏后仍按住的手柄键不会反复隐藏按钮，
须有新的按下动作才切回手柄模式。触摸与手柄可以并用，某一来源松开不会释放
另一来源仍按住的动作。Quake 与 Duke3D 的手柄方向键和镜头键彼此独立，可同时移动、
转头、跳跃和开火。换武器使用触屏 WPN，“使用”由 SELECT 触发；触屏仍可在右半屏空白区域
上下拖动。策略游戏的手柄点击使用游戏光标位置，不会被触摸
RMB/OK 覆盖层改写。

Quake 与 Duke3D 的触屏视角位移在引擎更新时采样，使用10ms时间常数分散批量
到达的移动事件，并保留总位移及小数精度。手柄转向独立取样，不经过该滤波。
切换输入来源、菜单或前后台时清空剩余触屏位移，避免恢复时突然转动；松指事件
携带的最后一段移动也会累计。滤波减少输入突跳，不能代替提高画面帧率。

目前 SDK 的控制器事件只有12位数字按键，没有模拟轴、扳机强度或震动数据；
这里不将其描述为模拟摇杆支持。SELECT+START、SELECT+X、SELECT+L/R 等
GameKit 系统组合键由板卡先处理，保留原有桌面、鼠标与音量操作。

手柄策略与 RTS 适配器的原生 ASan/UBSan 测试：

```sh
bash local/pxa-apps/common/recrof/tests/run_controller.sh
python3 local/pxa-apps/common/recrof/tests/test_quake_controls.py \
  --output local/artifacts/quake-controls/$(date +%Y%m%d-%H%M%S)
python3 local/pxa-apps/common/recrof/tests/test_duke_controls.py \
  --output local/artifacts/duke-controls/$(date +%Y%m%d-%H%M%S)
```

Duke3D 游戏内一次键盘更新接收不同按键的并发按下，避免移动、跳跃、开火逐个排队；
同一个键的快速按下/松开至少保留一次可见的按下状态。菜单仍逐次处理导航和确认。

输入方式自动切换的运行时回归（实际执行 callback/main-loop 与 FPS/RTS 四种
Wasm 组合，逐帧检查悬浮按钮像素及按键事件；不代表设备帧率）：

```sh
python3 local/pxa-apps/common/recrof/tests/run_input_mode.py \
  --project-root . --output local/artifacts/game-input-mode/$(date +%Y%m%d-%H%M%S)
```

## 平台适配与限制

Quake另有默认关闭的`PXA_QUAKE_LIT_CACHE`性能实验：在变体的`CMakeLists.txt`
中于`add_subdirectory(../quake ...)`前设置该选项为`ON`，可测试保持逐像素相同
结果的光照系数缓存。短跨度或纹理行变化快时走原内核，不增加堆缓存。先运行
`python3 local/pxa-apps/common/recrof/tests/run_quake_lit_span.py`；该测试从当前
vendor提取参考算法，检查20万组跨度并运行ASan/UBSan。桌面热点收益不代表
设备FPS，尚未通过相同场景设备A/B前保持默认关闭。

- 软件绘制、RGB565 双缓冲 guest-mapped Surface；以 320×240 为逻辑屏幕，按显示器尺寸缩放。
- 使用 PXA Clock 和独立引擎栈；Quake、Duke3D、C&C 和 Red Alert 使用原生主循环，其他正式配置使用 Asyncify，后台暂停并释放按键。
- 可选 `audio.playback` 权限；Quake、Duke3D 提交原采样率 PCM，其他回调构建仍使用 16 kHz 单声道；拒绝权限仍可游戏。Duke 已在真机开启音乐和音效并核对设置，持续输出与欠载情况仍需分别量化。
- 标准 stdio/POSIX 调用桥接到私有 FS 与只读 SD 媒体根，虚拟 Flash 使用文件保存 NOR 数据。
- 不使用 ESP32 的 GPIO、SDMMC、DMA、FreeRTOS 或 Flash 直映射驱动。
- 当前正式清单的线性内存上限：Quake 3.5 MiB、Quake II 10.1875 MiB（ESP32-S31 为 9.9375 MiB）、Duke3D 5.5 MiB、C&C 6.75 MiB、RA 9.1875 MiB；另需 Host、代码、显示和音频内存。实际装载资格与速度需要真机验证，不能据此承诺在 8 MiB PSRAM 设备上均可运行。
- Red Alert 在该 16 MiB 设备使用便携 WASM；AOT 代码还需要连续的可执行内存，应用切换后的碎片会导致分配失败，不能只按总剩余内存判断。
- Red Alert 的规则解析、地图初始化和维护回调按协作预算让出执行，保持原来的处理顺序，同时允许系统处理输入与加载反馈。
- Quake/Duke3D 的虚拟 NOR 保存区使用 4 个 8 KiB 页的只读缓存；修改、重新打开和批量保存会保持缓存与已提交页一致，不改变磁盘格式。Duke3D 的资源页缓存为 192 页（1.5 MiB），减少场景内反复读取相同资源。
- WAMR 无 Wasm 异常处理，原引擎 setjmp/longjmp 错误恢复改为显示错误并等待重新打开应用。正常主循环不依赖 longjmp。
- `duke3d-sd` 已在 16 MiB PSRAM 的 GameKit / ESP32-S31 上自动读取固定 SD 资源并进入屋顶关卡，完成短时 FPS 与内存测量；其他游戏、音频连续性及长期稳定性仍待真机验收，见 `VALIDATION.md`。

## 同步上游

上游引擎、转换器和许可证的映射集中在 `upstreams.json`，PXA 平台实现单独维护。正式入口只有一份；C&C 与 RA 共用引擎并一起更新两个版本锁。无需复制第二份源码。

在工作区根目录执行：

```sh
python3 local/pxa-apps/common/recrof/tools/upstream.py check all
python3 local/pxa-apps/common/recrof/tools/upstream.py prepare duke3d --output /tmp/duke-update
# 审阅 plan.json、files/ 以及 adaptations.patch。
# 有冲突时编辑 files/ 内的文件，再登记解决结果：
python3 local/pxa-apps/common/recrof/tools/upstream.py resolve /tmp/duke-update duke3d/vendor/Game/src/control.c
python3 local/pxa-apps/common/recrof/tools/upstream.py apply /tmp/duke-update
```

`check` 只查询远端提交。`prepare` 缓存 Git 对象，用锁定的旧上游、本地 PXA 版本和目标上游做三方合并，输出审阅目录；它不修改工作区，也不执行下载的代码。默认目标为远端 HEAD，`--ref` 可指定完整提交 SHA；指定 SHA 且缓存已有对象时可以离线准备。全局 `--cache` 可以复用已有仓库，例如 `--cache local/upstream`。

冲突不会自动覆盖，二进制冲突也需明确解决；`resolve --take local` 或 `--take upstream` 可明确选择一边。`apply` 在写入前校验本地与候选哈希、文件模式、路径及全部冲突状态，拒绝过期方案，对普通写入异常回滚，并最后更新版本锁。它不自动提交或推送。合并后检查 Git diff，重新构建并做真机回归；上游资源格式变化时须重新运行转换器。干净合并仅说明源码合并成功。

2026-10-19 检查四个上游 HEAD 均与当前锁定提交一致；四套真实映射的无更新准备结果均为 0 个修改、0 个冲突，现有适配补丁已可单独导出。测试覆盖新增、删除、局部适配保留、文本/二进制冲突、过期编辑、符号链接/越界路径、模式变化和失败回滚。

## 测试工具

`PXA_RECROF_MAIN_LOOP=ON` 选择 Core 2.1 事件端口路径。包须声明至少 `[2,1]`，且唯一的 `main` UI Component 须包含 `"execution_model":"main-loop"`；Host 必须支持该执行模式。引擎在现有运行线程保留调用栈，`port_yield` 等待普通事件并直接分发，不使用 Asyncify 进口或续栈缓冲。RPC 等待期间仍处理输入和生命周期；后台暂停游戏，停止或替换由 Host 终止整个调用。公共层默认回调路径；Quake、Duke3D、C&C 和 Red Alert 的包选择主循环，以减少续体插桩造成的代码及运行时内存开销。此开关本身不证明真机帧率或完整音频质量。

C&C 和 Red Alert 的掌机配置跳过启动片头；战役影片和游戏内重播入口保留。
首次进入多人游戏入口时读取多人地图列表，单人启动不提前扫描。
只读文件查找在私有根和媒体根都明确返回 `NOT_FOUND` 时复用结果。RTS 加载期间
最多保留64个路径、最长五分钟，首个真实游戏帧清空加载缓存；游戏内过期时间为一秒。路径先统一
大小写与冗余分隔符，私有命名空间发生修改时立即失效。媒体 I/O 错误、权限拒绝和
存储不可用不计入该缓存。两个 RTS 端口均短暂复用只读 MIX 句柄及其读缓存。
加载期间还会完整枚举私有 `data` 根目录，用有界索引跳过确认不存在的平级资源查询。
私有文件仍优先于 SD；新建、删除或重命名使索引失效。子目录、目录枚举失败、超出
容量或超过五分钟均回到正常查找；游戏运行阶段不使用该目录快照。
RTS 读取引擎按键队列前也会收取待处理输入，空闲时最多每 8 ms 查询一次事件端口。
Red Alert 用 64 项借用引用缓存减少已解压精灵索引的重复哈希查找。它引用原索引中的
值，重新哈希后仍然有效；删除剧场索引项前必须清空这些引用。更改索引生命周期时，
运行 `command-conquer/tests/shape_slot_test.cpp` 检查重新哈希、覆盖、冲突和清空。

RTS 和 Quake II 启动时通过 `port_loading_stage` 显示当前阶段、动态等待条和已用时间。
Quake II 载入关卡时会重新计时，并复用最多两个空闲的只读 PAK 句柄。首帧接管显示
后会关闭加载时保留的句柄，恢复 500 ms 空闲超时。等待条表示仍在加载，不显示估算百分比。
修改这些路径后运行 `tests/run_startup.py --output <本地产物目录>`，检查真实文件桥
的重复查找、写入失效及 I/O 重试，以及加载画面在不同尺寸下的绘制边界。

`tests/host.mjs` 是协议级 Node 22 测试宿主，执行真实引擎并读取真实资源；它不能代替正式 PXA 模拟器。原生主循环包可设置 `PXA_TEST_MAIN_LOOP=1`，在同一文件、输入和后台测试中使用事件端口。`tests/simulator.py` 启动正式签名包、捕获运行日志和截图，检查异常、空白画面与正常 HOME 退出。`tests/fixture` 验证暂停期间的 C 栈对象、C++ 字符串、虚拟文件和路径解析。资源导入单元测试：

```sh
python3 -m unittest discover -s local/pxa-apps/common/recrof/tests -p 'test_*.py'
```

详细验收状态见同目录 `VALIDATION.md`，源码改动见 `PATCHES.md`，测试资源来源见 `TEST_DATA.md`。

Quake 的门和开关沿用原作自动触发机制，USE 按钮在 Quake 中没有独立动作。

策略游戏的资源版本说明参考上游 [VanillaTD 安装说明](https://github.com/TheAssemblyArmada/Vanilla-Conquer/wiki/Installing-VanillaTD) 和 [VanillaRA 安装说明](https://github.com/TheAssemblyArmada/Vanilla-Conquer/wiki/Installing-VanillaRA)。


## 固定 SD 资源与真机性能目标

`quake`、`quake2`、`duke3d`、`command-conquer`、`red-alert` 是唯一正式入口，
包 ID 为 `pxa-<游戏>`，桌面名称没有 `SD` 后缀。它们只读取 Host 的 `app-media-root`，
不要求选择目录，也不会在 SD 不可用时退回 Flash 媒体目录。

新包携带签名发布者资料，通常对应 `/PXA/media/lucinhu/pxa-<游戏>/`；
同名发布者冲突时由 Host 注册表分配独立目录，部署工具查询真实绑定，不拼接昵称。
所选卷由设备策略决定，支持不同分区和挂载名称。私有数据跟随系统指定的应用存储根，
不假设设备有内部存储分区。`.game-data` 仅是开发电脑上的待导入资源。

先查看导入计划；实际传输只指定设备，不填写目录：

```sh
python3 local/pxa-apps/common/recrof/tools/stage_sd.py quake
PXADB_BAUD=2000000 python3 local/pxa-apps/common/recrof/tools/stage_sd.py quake --deploy \
  --port /dev/ttyACM0 --expected-serial 1c:29:04:d0:af:5e \
  --pxadb-dir /absolute/path/to/pxa-projects/tools/pxadb
```

默认使用开发根公钥 `.dev-signing/publisher-public.der`，发布身份可用
`--publisher-key` 指定根公钥 DER；有公钥轮换时应使用签名谱系的根公钥。
完整身份由发布者根密钥和应用 ID 组成；两个应用或发布者不会自动共用资源目录。
传输使用 PXADB 的完整 SHA-256 校验，重复导入相同文件可直接验证；资源导入不会发布应用。

迁移旧 `-sd` 包：先安装新引擎、停止应用，再运行以下命令。去掉 `--apply` 只检查计划。
需要支持 `package-storage`、`package-move-data` 和 `FSMOVE` 的 Host。

```sh
PXADB_BAUD=2000000 python3 local/pxa-apps/common/recrof/tools/migrate_sd.py quake \
  --port /dev/ttyACM0 --expected-serial 1c:29:04:d0:af:5e \
  --backup /path/to/local-backup/quake --apply
```

迁移会校验设备与发布者，先备份并验证全部存档，再由运行时所有者移动私有 `data/`，
逐文件迁移 SD 资源。已有目标存档或内容不同的资源会拒绝覆盖；应答丢失或完整记录写入后的中断，可使用同一个备份目录重试。迁移记录损坏时保留数据并报错。
能力授权元数据不跨 ID 迁移；新 ID 首次启动会重新显示音频等权限提示，确认后才会继续游戏。新包启动并确认存档、资源正常后，再归档旧包代码；工具不自动卸载旧包。
空间不足时可在备份旧包代码后归档旧包（保留数据），再安装新包；不要使用清除数据或卸载。
同一所选媒体卷内使用重命名，不复制整个 PAK。跨文件系统移动明确失败，保留数据供恢复。

本轮最低性能目标调整为 **真实设备、实际关卡至少 15fps**，保留原画质、音乐和音效。
分别记录稳定窗口的中位数、平均值、最低值和异常，加载或菜单不作为关卡 FPS。
构建与协议宿主运行均不能代替真机验收；测试程序的运行结果保存到调用时显式指定的本地产物目录。
游戏优先协商 Clock 0.3 的 8000us，设备不支持或配置失败时回退合法的 16ms。
后台取消、回到前台恢复；周期表示调度请求，不能据此直接推断游戏帧率。
Quake 和 Duke3D 只用首次前台时钟事件启动原生引擎，随后关闭周期时钟，
通过事件端口的输入、文件完成通知与等待截止时间驱动主循环；后台恢复也不重新
开启周期时钟。DOOM 的控制器累计及策略游戏的句柄清理仍依赖时钟，保留原调度。

## GameRender 显示转换

世界渲染、投影、深度和光照留在应用内。Host 在一次调用中完成
INDEX8 颜色转换、缩放和光标合成，同步返回后即可复用缓冲。

`PXA_RECROF_HOST_BLIT` 控制原生颜色转换；`PXA_RECROF_BULK_READ_COPY`
控制大块文件读取复制；`PXA_RECROF_PACKED_GAME_CODEC` 使用经过布局断言的
WASM 编码。这些开关的性能须在实际关卡测量。

```sh
python3 local/pxa-apps/common/recrof/tests/run_host_indexed_blit.py
python3 local/pxa-apps/common/recrof/tests/run_read_copy.py
```

私有 `PXA_QUAKE_RENDER_PROBE` 可通过应用媒体中的单字节模式文件选择
原生颜色转换（位 1）和光照缓存（位 4）。
位 8 对缓存命中重跑引擎以验证数据；诊断计时不能代替发布配置的测量。

Duke 原生输出候选在原有输入状态记录中附带 Host 批次、拒绝和执行计数，
用于核实加速路径实际执行。默认构建未因此增加新的日志条目。

2026-10-20 音频审计更正：现有公共桥接与 ESP Host 只提供 16kHz 单声道。
锁定 C&C 上游默认是 22.05kHz 立体声，其 PXA 混音器也曾改成 16kHz。
这意味着已有“音频开启”的 FPS 数据不能证明保留原音频质量；
完整采样率、声道和连续性验收仍待完成，不能靠静音或降低音质认定目标达标。

后续源代码先保留 U8 到 S16 转换中的左右声道，不在环形缓冲辅助函数提前下混。
旧的单声道 `port_pcm` 得到的平均值逐样本不变；源采样率、环绕顺序和每批最多
64 帧保持不变，临时转换块由 128 增至 256 字节，位于既有 Guest 栈内，不新增
Host SRAM/队列。GCC/Clang ASan/UBSan 与 WASM 测试覆盖全部 65536 种 U8 声道对、
U8/S16 环绕、空数据、批次及旧单声道结果。这只是保留来源的前置改动，当前 Host
仍然输出 16kHz 单声道，不能当作立体声或完整音频保真已实现。
公开源码 Quake/SD 为 0.4.8 / seq128，Duke SD 为 0.1.30 / seq31，Duke 为 0.1.3 / seq4；
这些新源码包尚未以新 AOT 上机，本轮真机数据对应更早、摘要已记录的测试产物。
