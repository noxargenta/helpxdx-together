# helpxdx-together 技术说明

[返回玩家指南](../README.md)

## 支持范围

面向 Steam App 582010 的 Windows x64 版《怪物猎人：世界／冰原》15.23.00（421810）。[游戏接口地址](../src/version.hpp)仍以此版本为准。V1.0.1 移除了启动时的映像时间戳、映像大小、函数签名、调用关系、跳转来源与模块名单比对。其他插件修改了函数入口时，不再据此停用模组或预先排除某类任务。若实际游戏布局不同，仍可能出现功能异常或游戏崩溃。

## 加载与局部故障

[插件入口](../src/plugin.cpp)等待加载器初始化后，[逐个安装回调](../src/hooks.hpp)。安装前只确认目标属于游戏进程主映像中已提交的可执行页面，避免写入空地址、数据页或别的模块。主循环优先使用函数内部的共享位置，安装失败才尝试函数入口。两处只启用一个。

- 带队需要主循环及救援选择回调。跟随需要主循环及原版任务记录回调。聊天、退出菜单与观察原版操作分别尝试安装。缺少键盘回调时可以手动退出菜单。无法确认出发、取消或另选任务时，插件不会在待命流程中改用重建的窗口。
- 本地提示提交失败时，将内容写入同目录日志，下次提示仍会尝试显示。任务名读取失败时改用通用成功提示。任务类别读取失败时跳过该次，同一广播后续仍可重试。
- 提交中断且没有待处理请求时结束本次尝试，已有请求时继续观察。待命界面的某个原版步骤发生异常后，不重复执行该步，继续等待游戏显示面板。
- 已捕获的接口异常不会清除全局就绪状态。无法安装任何回调时，DLL 仍留在进程内，日志记录原因，此时无法处理游戏内事件。操作系统、加载器或原生代码仍可能导致加载失败或进程终止。

## 从选择救援到原版待命

1. **识别所长。** [插件入口](../src/plugin.cpp) 只观察所长在任务选择界面响应 SOS 的分支。原版集会所任务和邀请不触发。通过游戏的集会所身份和 Steam 大厅所有者交叉核对。
2. **发布场次。** 原版确认 SOS 房间、任务号和审批，所长在据点待命时，插件用已加入房间的记录校准场次起算标记，随后冻结该次邀请。通过 Steam 集会所成员数据发布，约每秒更新一次。出发、取消、换任务、离开待命、切换集会所身份或关闭插件时停止，清除写入失败时尝试重发。Steam 更新有延迟，已提交的接取仍可能完成。
3. **去重与核验。** [跟随状态机](../src/together.cpp) 沿用 HX1 格式。`issued` 区分所长的选择轮次，`pulse` 随所长本机计时更新。所长可用 Steam 时间初始化序号，时间不可用或回退时沿用递增序号。队员不比较两端时钟，不计算广播或心跳年龄。场次起算标记用于核对同一房间的同一场任务，仍须一致。进入集会所或重新开启时可以响应已存在的邀请。所长重选同一场会产生独立序号。只在同一所长的邀请之间按序号选择最新一轮，接取不依赖心跳变化。可识别的其他 HX 通信版本提示 HX111。
4. **准备接取。** [查房](../src/game.cpp)、退出菜单、等待选择窗口共用本机 10 秒。按类型名和原版类型表交叉识别窗口，类型名不可读时允许唯一的原版表。重复登记同一对象只计一次。遇到不同对象、类型冲突或表不符时等待。最终检查若发现对象消失，且尚未登记监听或发起请求，继续在原期限内检查。等候超过 1.5 秒的房间数据需刷新。原版明确拒绝进房后，若相同场次记录显示已满，提示当前缓存人数，无法据此确定拒绝原因。
5. **确认待命。** [原版流程](../src/native.cpp) 确认目标房间和审批后，先等游戏自动展开面板。若选择窗口在进房过程中重建，首次调用原版完成步骤之前允许重新识别唯一且稳定的空闲实例，至少采样 3 次且持续 300 毫秒。已开始的步骤不会切换对象或重复调用。10 秒后不再启动新步骤序列，已启动的序列从首次调用起最多额外保留 1 秒完成。原版待命面板至少连续 3 次、持续至少 300 毫秒显示活动才报告成功。插件不会自动确认出发。

## 补接和原版任务状态

当前广播没有等待总时限。队员仍按[原有判定](../src/readiness.hpp)判断闲忙。忙碌时保留同一邀请的响应机会。临时失败和本轮查验超时后，至少间隔 4.5 秒再试，为原有保存窗口稳定采样留出时间。玩家取消后恢复空闲也可再次接取。关闭跟随后停止新尝试，已提交的请求继续观察。对连续相同的繁忙或错误状态，聊天栏仅提示一次。

只有原版参加条件明确拒绝才停止本轮重试。当前接口没有可靠的等级和剧情细分映射，统一显示 HX401。两人任务按房间数据提示当前人数，单次满员缓存不阻止原版进房。原版决定名额和审批。

[窗口观察](../src/menu.cpp) 保留菜单、保存和待命保护。常驻保存窗口需要单轮查验前至少 3 秒的稳定样本。插件只查询当前账号存档文件的大小与修改时间。进房 30 秒未确认提示延迟，单次请求最长观察 5 分钟。上一请求仍有对应网络标记时避免重复提交。只有游戏明确拒绝且能核实本次请求归属等条件时才回滚。虚空任务由玩家在原版任务板或接待员处自行处理。

## 本地指令

只提供 `/helpxdx on`、`/helpxdx off`、`/helpxdx status`。旧版恢复指令在聊天回调可用时只显示移除提示。聊天指令和本地提示分别降级，指令不可用时请勿发送，提示不可用时内容写入日志。

## 本地日志

日志与 DLL 同目录。首次写入时也检查旧日志。单文件上限为 10,000,000 字节。下一行将超限时，先保留最后 5,000,000 字节范围内的完整行。文件写入失败时插件继续运行。日志不会上传，不记录完整 Steam ID、完整房间号、普通聊天或存档正文。

本次启动标记为 `helpxdx-together V1.0.3-Beta - loaded`。`capabilities` 中的 `host`、`follow`、`commands`、`main`、`menus` 和 `observers` 分别表示带队、跟随、指令、主循环、退出菜单和原版操作观察回调的安装情况。`notices` 的 −1 表示未尝试，0 表示仅记录日志，1 表示已提交本地提示。

输入 `/helpxdx status` 后，可按短编号 `sos` 和 `event` 对照两端记录。以下信息各自保留最近一次实际结果，尚未发生标为 `not_seen`。

| 字段 | 含义 |
| --- | --- |
| `last_offer` | 邀请的本地接收时间、场次、轮次和处理结果 |
| `last_query` | 查房请求时间、回调结果、次数和耗时 |
| `last_attempt` | 本轮是否提交、处理结果、[错误编号](errors.md)和原因 |
| `last_join` | 实际进房请求的原版返回值、回调、房间匹配、审批和耗时 |
| `last_panel` | 待命窗口激活、识别方式、重建、完成步骤和未确认原因 |
| `catchup` | 等待空闲、查房、等待进房或面板、重试、已成功或本轮条件不满足 |

`selection screen` 记录类型名、原版类型表、候选和重复对象数量、冲突以及等待时长。`follow outcome` 中的 HX 编号可对照错误码表。每轮查验独立记录，累计次数不会阻止补接。

## 构建

使用 Visual Studio 2022 的 x64 C++ 工具链、Windows SDK 和 CMake。依赖源码随仓库提供。以下命令在仓库根目录执行。

```powershell
cmake -S . -B build -G "Visual Studio 17 2022" -A x64
cmake --build build --config Release --parallel 4
ctest --test-dir build -C Release --output-on-failure
```

产物为 `build\Release\helpxdx-together.dll`。离线测试通过独立进程加载真实 DLL，使用汇编夹具验证主循环，并以模拟接口回放救援过程。测试不启动游戏，不访问真实存档。仅编译插件时可在配置阶段加上 `-DBUILD_TESTING=OFF`。真实联机仍取决于游戏版本、网络、任务容量与审批。

## 公开资料

- [LuaEngine](https://github.com/HalcyonAlcedo/LuaEngine/tree/c883a00) 的 `dllmain.cpp` 展示了加载时机和防止重复初始化的方法，现有 Lua 任务表没有公开按场次加入救援的操作。
- [mhw-toolkit](https://github.com/eigeen/mhw-toolkit/tree/0a59348) 的 `game_export.rs` 和 `game_util.rs` 提供单例、玩家以及本地系统消息调用约定。
- [SharpPluginLoader](https://github.com/Fexty12573/SharpPluginLoader/tree/b2ac5cb) 的 `Assets/Common/AddressRecords.json`、`CoreModule.cpp`、`Quest.cs`、`Gui.cs`、`Steam/Matchmaking.cs` 提供帧更新、任务状态、活动窗口和 Steam 接口参考。[开发文档](https://fexty12573.github.io/SharpPluginLoader/Development/)
- [Steamworks ISteamMatchmaking](https://partner.steamgames.com/doc/api/ISteamMatchmaking) 提供 GetLobbyOwner、GetLobbyMemberData、SetLobbyMemberData、RequestLobbyData 和 GetLobbyData。[ISteamUtils](https://partner.steamgames.com/doc/api/ISteamUtils) 可提供服务器时间，供所长生成兼容旧版的序号。游戏已经加载 steam_api64.dll。
- [SafetyHook](https://github.com/cursey/safetyhook) 与 [Zydis](https://github.com/zyantific/zydis/tree/v4.1.0) 静态链接，使用 [LuaEngine 收录的合并源文件](https://github.com/HalcyonAlcedo/LuaEngine/tree/c883a00/deps/safetyhook)。许可文本随包提供。

## 第三方许可

随插件分发 [SafetyHook](../third_party/safetyhook/LICENSE-SafetyHook.txt)、[Zydis](../third_party/safetyhook/LICENSE-Zydis.txt) 和 [Zycore](../third_party/safetyhook/LICENSE-Zycore.txt) 的许可文本。
