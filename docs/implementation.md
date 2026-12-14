# helpxdx-together 技术说明

[返回玩家指南](../README.md)

## 支持范围

面向 Steam App 582010 的 Windows x64 版《怪物猎人：世界／冰原》15.23.00（421810）。启动时核对游戏映像、关键函数入口和调用位置。关键接口不匹配时停用插件，避免继续按不兼容的内存布局操作。版本表见 [src/version.hpp](../src/version.hpp)，兼容判断见 [src/compat.cpp](../src/compat.cpp)。

## 从选择救援到原版待命

1. **识别所长。** [插件入口](../src/plugin.cpp) 只观察所长在任务选择界面响应 SOS 的分支。原版集会所任务和邀请不触发。通过游戏的集会所身份和 Steam 大厅所有者交叉核对。
2. **发布场次。** 所长最多等待 30 秒确认原版批准与目标房间。确认待命后，从已加入房间校准起算时间，将目标房间、任务号、起算时间和广播时间写入所长的 Steam 集会所成员数据。无外部服务器。信号最长有效 15 秒，超过 4 秒未刷新即失效。
3. **去重与核验。** [跟随状态机](../src/together.cpp) 忽略入场、换所长或重新开启时已有的广播。相同场次按首次发布时间区分新一轮选择。每轮最多提交一次。队员通过 [Steam 接口](../src/steam.cpp) 查询指定房间，解码[场次记录](../src/record.cpp)，共同核对房间、任务号和起算时间。不会把另一场同名任务作为替代。
4. **准备接取。** 查房与退出菜单共用 10 秒，提交前复核广播、原版参加条件、已有任务和保存状态。人数缓存可能滞后，只有原版请求失败后同场缓存仍显示已满时才提示满员。该提示无法确定拒绝原因。
5. **确认待命。** [原版接取流程](../src/native.cpp) 分别跟踪本地登记、网络回调、房间身份、审批与待命界面。确认目标房间和审批后，仅在窗口状态符合预期时推进原版完成步骤。待命窗口连续至少 3 次、持续至少 300 毫秒显示为活动时才报告成功。插件不自动确认出发。

## 保存与恢复

[窗口观察](../src/menu.cpp) 区分后台对象、可关闭菜单、保存与待命窗口。保存窗口常驻时，需要广播前至少 3 秒稳定样本。为辅助辨别状态，插件仅查询当前账号 `SAVEDATA1000` 的文件大小和修改时间，不读取存档正文或写入存档。文件信息与界面观察都可能滞后，请避免保存期间操作。

提交 30 秒仍未确认进房时提示延迟，从提交起最长观察 5 分钟。相邻请求的回调使用不同结果槽。上次请求仍有对应网络标记时避免重复提交，标记清除且广播仍有效时重新查验。

| 情况 | 恢复方式 |
| --- | --- |
| 超时未进房 | `reset` 仅接受本次请求、同一角色与场次且没有进房、待命或成功证据的手动请求。还要核对保存、手动操作及至少 3 次持续 2 秒的采样 |
| 已进房，10 秒后仍未确认面板 | `cancel` 仅在本次请求归属、房间、回调和审批仍可核实且面板从未确认时可用 |
| 正常待命 | 使用原版取消。关闭插件只停止新的跟随 |
| 空闲 | `reset` 仅清理插件查房状态，保留开关和防重复记录 |

手动取消请求发出后最多等待 5 秒复核。插件不会仅凭超时取消任务。原版明确拒绝时，仅在确认请求归属等条件满足时回滚本次失败的提交。

## 本地日志

日志与 DLL 同目录，按本机时间追加。启动失败可查 `disabled`，正常加载可查 `ready`。对照两端的 `sos` 和 `event` 短编号，可区分同场与重新选择。短编号只用于查日志。所长发布、队员收到和最后结果分别记录为 `host published SOS`、`follower received SOS` 和 `follow outcome`。

`/helpxdx status` 记录收到指令的时间与处理时状态。手动恢复可查 `manual reset`、`manual cancel` 和 `cleared`。正式 DLL 不写周期性界面快照、心跳和逐步跟踪。插件不会上传日志，也不记录普通聊天内容、玩家名、Steam ID 或完整房间号。

## 构建

使用 Visual Studio 2022 的 x64 C++ 工具链、Windows SDK 和 CMake。依赖源码随仓库提供。以下命令在仓库根目录执行。

```powershell
cmake -S . -B build -G "Visual Studio 17 2022" -A x64
cmake --build build --config Release --parallel 4
ctest --test-dir build -C Release --output-on-failure
```

产物为 `build\Release\helpxdx-together.dll`。离线用例使用模拟接口，不启动游戏。仅编译插件时可在配置阶段加上 `-DBUILD_TESTING=OFF`。真实联机仍取决于游戏版本、网络、任务容量与审批。

## 公开资料

- [LuaEngine](https://github.com/HalcyonAlcedo/LuaEngine/tree/c883a00) 的 `dllmain.cpp` 展示了加载时机和防止重复初始化的方法，现有 Lua 任务表没有公开按场次加入救援的操作。
- [mhw-toolkit](https://github.com/eigeen/mhw-toolkit/tree/0a59348) 的 `game_export.rs` 和 `game_util.rs` 提供单例、玩家以及本地系统消息调用约定。
- [SharpPluginLoader](https://github.com/Fexty12573/SharpPluginLoader/tree/b2ac5cb) 的 `Assets/Common/AddressRecords.json`、`CoreModule.cpp`、`Quest.cs`、`Gui.cs`、`Steam/Matchmaking.cs` 提供帧更新、任务状态、活动窗口和 Steam 接口参考。[开发文档](https://fexty12573.github.io/SharpPluginLoader/Development/)
- [Steamworks ISteamMatchmaking](https://partner.steamgames.com/doc/api/ISteamMatchmaking) 提供 GetLobbyOwner、GetLobbyMemberData、SetLobbyMemberData、RequestLobbyData 和 GetLobbyData。[ISteamUtils](https://partner.steamgames.com/doc/api/ISteamUtils) 提供服务器时间。游戏已经加载 steam_api64.dll。
- [SafetyHook](https://github.com/cursey/safetyhook) 与 [Zydis](https://github.com/zyantific/zydis/tree/v4.1.0) 静态链接，使用 [LuaEngine 收录的合并源文件](https://github.com/HalcyonAlcedo/LuaEngine/tree/c883a00/deps/safetyhook)。许可文本随包提供。

## 第三方许可

随插件分发 [SafetyHook](../third_party/safetyhook/LICENSE-SafetyHook.txt)、[Zydis](../third_party/safetyhook/LICENSE-Zydis.txt) 和 [Zycore](../third_party/safetyhook/LICENSE-Zycore.txt) 的许可文本。
