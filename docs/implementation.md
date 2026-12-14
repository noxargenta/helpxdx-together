# 15.23.00 实现依据

适用 Steam App 582010，构建 15539686，窗口版本 421810。开发机的游戏主程序 SHA-256 为 `C2EBBBD2C49F216D484E31A5219BED419EB1E5E7D206D02CBA040A3AB79D90EA`。版本表使用加载后的映像相对偏移，启动时检查 PE 时间戳、映像大小、函数入口与救援分支的直接调用关系。不要将这些位置照搬到其它版本。

## 公开资料

- [LuaEngine](https://github.com/HalcyonAlcedo/LuaEngine/tree/c883a00) 的 `dllmain.cpp` 展示了加载时机和防止重复初始化的方法，现有 Lua 任务表没有公开按场次加入救援的操作。
- [mhw-toolkit](https://github.com/eigeen/mhw-toolkit/tree/0a59348) 的 `game_export.rs` 和 `game_util.rs` 提供单例、玩家以及本地系统消息调用约定。
- [SharpPluginLoader](https://github.com/Fexty12573/SharpPluginLoader/tree/b2ac5cb) 的 `Assets/Common/AddressRecords.json`、`CoreModule.cpp`、`Quest.cs`、`Gui.cs`、`Steam/Matchmaking.cs` 提供帧更新、任务状态、活动窗口和 Steam 接口参考。[开发文档](https://fexty12573.github.io/SharpPluginLoader/Development/)
- [Steamworks ISteamMatchmaking](https://partner.steamgames.com/doc/api/ISteamMatchmaking) 提供 GetLobbyOwner、GetLobbyMemberData、SetLobbyMemberData、RequestLobbyData 和 GetLobbyData。[ISteamUtils](https://partner.steamgames.com/doc/api/ISteamUtils) 提供服务器时间。游戏已经加载 steam_api64.dll。
- [SafetyHook](https://github.com/cursey/safetyhook) 与 [Zydis](https://github.com/zyantific/zydis/tree/v4.1.0) 静态链接，使用 [LuaEngine 收录的合并源文件](https://github.com/HalcyonAlcedo/LuaEngine/tree/c883a00/deps/safetyhook)。许可文本随包提供。

## 本机核对

- 玩家聊天界面从 `0x1D7E1A0` 调用 `0x1A53100`，传入已编辑文本，调用后原版清除发送标志。更早版本的开源样例挂在输入框清空例程。这里选择在发送入口消费本地命令。右侧系统提示由 `0x1A540D0` 在本机生成。
- `sMhNetwork` 的索引 1 是集会所，索引 0 是任务，状态结构间距 `0xAE0`。当前 Steam 大厅号分别在 `+0x54228` 和 `+0x53748`。用原版的联网状态和 Steam 所长身份交叉检查。
- 所长进入救援分支时，`uGUIQuestSelect` 在 `0x1141B5A` 调用 `0x1B03280(net, 0, index)`。普通集会所任务走 `0x1B02E20`。列表由 `net+0x53890` 和 `net+0x538A0` 给出，条目的 `+0x10` 是解出的任务，`+0x20` 是原版用于指定目标的大厅号。索引只在所长本机有效，绝不传给队员。
- 目的场次由 Steam 任务大厅号、任务编号和救援起算时间共同识别。消息只存于当前玩家在集会所的成员数据。队员只读当前所长名下的键。初次进入、重新启用和所长切换时忽略已经存在的广播。
- Steam 匹配信息的 `BinarySize` 与 `BinaryData` 在 `0x21E0060` 读取。原版 `cSessionBinaryQuest` 的虚函数表在 `0x324CFF8`，对象长 `0x188`。长度函数 `0x1315880` 返回 253。构造与解包入口为 `0x1313560` 和 `0x1315650`。网络记录首字节为模式，随后四个 47 字节成员、27 字节任务、29 字节扩展数据和 8 字节状态。整数按大端排列。
- 原版数据检查使用独立生成的样本，在隔离的 x64 仿真环境运行本机原版解码例程，系统锁和内存拷贝使用本地测试替身。原版读取任务号 66801，两个时间字段分别为 1700000100 和 1700000112，上限 4，四个成员位置中只有第一个有效。样本仅用于检查格式。没有在仓库里分发游戏代码、存档或联机采样。
- 原版 `sQuest+0x54` 等于 1 是已接取，`+0x4C` 是任务号，`+0x12FF0` 是选中索引。原版撤销路径将这三个值依次重置为 0、-1、-1。游戏载入和加入审批是异步的。只检查接取标志会过早显示成功。

## 0.1.2-test 的任务类别兼容处理

0.1.1-test 的日志在 `0x019751B0` 报入口不匹配时，加载器已经执行了插件，尚未开始安装钩子或访问 Steam。LuaEngine 的 `deps/ghidra_export.h` 将这里标为 `MH::Quest::GetCategory`。[Strackeror 的 QuestLoader 实现](https://github.com/Strackeror/MHW-QuestLoader/blob/HEAD/Plugins/QuestLoader/dllmain.cpp) 会接管这个函数。[查找规则](https://github.com/Strackeror/MHW-QuestLoader/blob/HEAD/Plugins/QuestLoader/signatures.h) 中的 `GET_CATEGORY` 使用函数开头之后的特征定位。旧日志没有记录修改来源，不能据此认定某一个插件必然冲突。

原版入口保持原检查。仅当该函数开头符合预期跳转、剩余特征及原版参加条件检查中的调用位置都吻合，且目标直接或通过单个已识别的中转指向与本插件同目录的 `QuestLoader.dll` 可执行映像时，才允许共存。名称与路径不代表对第三方文件做过签名认证。模组继续使用游戏入口，保留原版参加条件检查，不撤销其他模组的改动。其余函数入口仍逐一检查。联机消息和 0.1.1-test 相同。

离线测试以合成数据模拟入口、调用点和所属模块，覆盖直接跳转、中转、未知来源、调用关系异常及多处不匹配。未在朋友的实际模组组合中验证。

## 0.1.3-test 的队员检查

0.1.1 的初始场次查询每隔约 900 毫秒重试，最多三次。旧版在窗口阻塞时，每隔 1.5 秒主动丢弃成功回调并重新请求。如果后续回调缺失，结果可能是 09。如果一直无法提交，10 秒时结果为 05。使用 100 毫秒步长模拟旧版本，在首次查询均无响应、等待窗口并于 6 秒后中断刷新、窗口持续阻塞三个场景中分别于 3.3 秒、9.3 秒和 10 秒结束。不同原因会造成相同的结果码，这个复现不能唯一确定现场原因。

新版从首次读到有效场次开始计时。菜单阻塞期间不周期性重发查询。提交条件满足且数据已使用 1.5 秒时，先刷新再提交。参照 [SharpPluginLoader 的 Unit 类](https://github.com/Fexty12573/SharpPluginLoader/blob/b2ac5cb/SharpPluginLoader.Core/Unit.cs) 区分对象的更新和绘制标志。排除两者都关闭且没有其他活动指示的菜单对象。这是需要实机验证的判定，真实保存、已接任务和待命仍保留检查。日志只记录检测阶段、游戏窗口类型和状态值，不记录 SteamID、玩家名或聊天正文。

## 0.1.5-test 的普通菜单判断

在 0.1.4 的模拟环境中让开始菜单对象停留在列表，关闭 Move 和 Draw，保留 UnitParam 为 2。按 100 毫秒步长模拟，10 秒内出现了 32 次额外返回、零次提交。UnitParam 的这些位没有足够依据单独判定普通菜单仍在活动。现在普通菜单停止更新且停止绘制后不再触发返回。保存与任务待命仍在状态不明确时阻止提交。

`inactive_menus` 覆盖开始菜单、厨房、装备箱和两个受保护窗口。日志分别统计场次查询次数、返回请求次数、实际写入键盘状态次数与检查耗时。模拟仅验证该输入下的控制流程，不能确认用户当时的窗口状态。

## 0.1.6-test 的启动兼容

从启动后约 2 秒开始探测，每 250 毫秒采样一次，连续三次结果相同且关键接口通过后再启用。最晚约 10 秒结束检查。所有重试都发生在修改入口之前。

主更新入口原样时保留已有路径。识别到受支持的外部跳转且 [Main:Update](https://github.com/Fexty12573/SharpPluginLoader/blob/b2ac5cb/Assets/Common/AddressRecords.json) 对应的 13 字节特征完整时，改在函数内单独注册一次回调，不修改已有跳转。无法识别入口或备用位置时停止加载。键盘、任务名、调查、特殊与探索接口分别检查，任何依赖不可用接口的调用都会跳过。

离线测试使用独立的 x64 测试函数及实际 SafetyHook 验证两个回调的次数、原函数返回值和禁用后的恢复。另有组合测试覆盖 QuestLoader、启动状态变化、非核心接口缺失以及保护窗口。不能据此判断用户电脑上具体哪个插件改动了入口。

## 0.1.7-test 的常驻保存窗口检查

两次 0.1.6 日志都在场次和资格检查通过后等待 `uGUICommonSaveLoad flags=B param=8`，直到 10 秒超时，未发送返回键。SharpPluginLoader 的 Unit.cs 把 0xB 的三个位解释为 Move、Draw、Fix，未提供可靠的存档读写状态。仅凭这两条字段不能确认正在保存或确认空闲。

本版仅在队员空闲、没有正在跟随的场次时记录观察值。对同一集会所、角色、区域、聊天窗口、保存窗口对象、Rno 和文件信息做对照。至少 3 秒、8 次有效采样，间隔超过 750 毫秒重新开始。收到新信号时确定本轮可使用的观察结果。只有该对象符合日志中的精确标志、窗口状态和文件信息仍吻合时才继续遍历。对未知状态、第二个保护窗口和已接任务保持原有检查。提交与键盘回调都复核。

通过 SteamPath 或 steamclient64.dll 所在目录定位 Steam 用户数据目录，按当前 Steam 账号编号拼接应用 582010 的存档路径。用 GetFileAttributesExW 读大小和最后写入时间，不记录账号、路径或存档内容。Windows 文件属性可能延迟更新，无法排除正在进行的写入。此方法不能替代游戏自身明确的存档状态。

离线测试覆盖连续两次模拟接取、信号后新增窗口、文件信息缺失或变化、观察中断、角色界面变化、第二个保护窗口与键盘检查。文件属性测试使用独立的临时测试目录和人工数据。

## 0.1.8-test 的本地诊断

相同大厅号、救援起算时间和任务编号按固定顺序计算 32 位 FNV-1a 短编号，用于查找多台电脑上相同场次的记录。短编号可能重复，仅用于日志。联机消息、参加资格、匹配和去重仍使用原始字段。时间戳为电脑本地时间，耗时来自单调时钟。Steam 回调耗时包含主线程轮询间隔。

窗口等待每两秒补记进度，原版接取等待在状态变化或约两秒后记录。回调仅保存接受状态及原始返回码，输出由主更新线程完成。离线测试覆盖同场编号、不同时间的场次区分、敏感字段排除、审批成功、拒绝、满员、忙碌、未响应、正式回调失败和超时日志。

## 验证范围

上述依据来自所列开源资料、本机该版本运行时代码和离线数据验证。需要至少两台正常联网的客户端验证实际的集会所广播、任务接取、菜单返回与角色待命。实际测试范围以随包说明为准。
