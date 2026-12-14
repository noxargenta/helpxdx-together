# helpxdx-together 0.1.16-test

适用于 Steam PC《怪物猎人：世界／冰原》15.23.00（421810）。空闲队员会尝试接取当前集会所所长响应的同一场 SOS，进入原版待命后自行决定出发或取消。本版已通过离线模拟，仍需双机联机验证。

游戏完全退出后，所长和所有跟随的队员都安装同一份安装包。启动提示和 `/helpxdx status` 都显示实际加载版本。每个人都应看到 `0.1.16-test`。日志位于 `nativePC\plugins\helpxdx-together.log`，旧记录会保留，请从最新的启动行开始看。

仓库按版本保存源码。可以从 [Git 标签](https://github.com/noxargenta/helpxdx-together/tags) 查阅每版的完整源码。GitHub 的源码 ZIP 需要先按文末说明编译。使用安装包时，直接将其中的 `nativePC` 目录合并到游戏根目录。前置为 [Stracker's Loader](https://www.nexusmods.com/monsterhunterworld/mods/1982) 及其依赖，无需单独安装 SafetyHook。

## 本版变化

- 插件在本人右侧聊天栏的所有提示都沿用启动时的紫色，包括开关、状态、跟随结果和恢复提示。原版消息和其他玩家的聊天不受影响。
- 启动和退出角色时清理插件自己的临时状态。不会清空游戏缓存或强制打开任务板。
- 提交后 30 秒仍未确认进房会提示延迟，继续等待原版结果，从提交起最多观察 5 分钟。仅凭超时不会取消任务。
- 新增 `/helpxdx reset`，允许本人在满足条件时放弃本次超时的进房请求。已经进房但没有面板时仍使用 `/helpxdx cancel`。正常待命请用原版菜单。
- 上一轮任务已清除但进房请求仍残留时，暂停重复提交。原版清理完成且本轮广播仍有效时，重新查验场次。

## 保留的连续跟随行为

- 移除网络状态和任务标志的繁忙预判。只要角色在据点和集会所中，没有任务、任务房间或正在提交的请求，收到有效广播就查房。已关闭的后台任务选择窗口不会再被反复按返回。
- 取消后无需重开插件。所长再次选择同一场时，新一轮广播可以触发跟随。旧消息重放和同一轮心跳仍会被忽略。
- 房间缓存显示 4/4 也会尝试接取。原版请求失败后，只有同一场的记录仍显示满员才提示人数已满。原版参加资格和审批仍然有效。
- 所长等待原版批准的上限从 15 秒延长至 30 秒。仅在所长进入对应任务房间并获准待命后才广播。信号有效期仍为 15 秒。

## 本轮测试

1. 确认本轮启动有 `ready` 和 `main update active`。两人进入同一集会所，队员在据点空闲约 5 秒，不接任务，等保存图标消失。
2. 各自在聊天栏输入一次 `/helpxdx status`。右侧聊天栏应显示版本、开关、身份和状态。所长应看到“可选择救援”，队员应看到“空闲”。这条指令只记录本地状态，不改变开关，不发起任务。若队员没开菜单却显示“有菜单开启”或“等待窗口状态确认”，等 5 秒再查一次。仍未恢复时，可直接提供双方日志，先不用接救援。
3. 所长加入一场有足够空位的 SOS 后，先留在据点等待队员的结果。比较双方左侧任务名、成员和人数。队员用原版菜单取消，确认没有被原广播再次拉回。所长取消后选择另一场。如果第一场仍有空位，双方再次空闲后让所长重新选择第一场，检查队员能否再次待命。
4. 如果看不到名单或点出发无响应，先在队员端输入 `/helpxdx status`。双方保留本轮日志，并注明点出发的大概时间。不要反复点击。所长也可以在待命时输入一次状态命令，便于对照。

### 超过 30 秒仍未进入任务房

先输入 `/helpxdx status`。如果只是进房延迟，可以继续等。**只有提示可用 reset，且本人决定放弃这次跟随时**，才输入一次 `/helpxdx reset`。这会请求游戏取消本次跟随，即使它原本可能稍后成功。等待约 5 秒，看到已清除提示后再让所长重新选择救援。原广播不会重复接取。

若提示拒绝或清除未确认，请检查原版任务状态并保留日志。不要反复操作。空闲时执行 reset 只清理插件查房状态，不改变开关，不清除防重复记录，也无法取消旧版遗留的任务。

首次测试建议让队员直接在据点等待，记录跟随前是否打开过任务板或接待员菜单。当前还无法确定这是否影响首次进房。

### 已进任务房但面板一直不出现

确认进入任务房后，模组额外等 10 秒。只有聊天栏提示可以取消、本人确实想退出，才输入 `/helpxdx cancel`。这会请求游戏取消本次跟随。等候取消确认，最多约 5 秒。只有任务和房间都已清除，才提示已取消。模组不会因为面板超时自行退队。

这条命令只适用于本版刚跟随且面板从未确认的任务。自本次提交起最多 5 分钟有效。当前角色、集会所、区域、任务、房间、回调、审批和窗口状态都要能够核实。若面板已出现，请使用原版取消。若被拒绝或没有确认，保留日志并停止本轮测试。命令无法清理旧版本遗留的任务。

已有任务、处于任务房间、已提交接取或离开据点时会跳过本轮。查房和关闭菜单共用 10 秒，所长信号必须一直有效。每轮广播最多提交一次。

## 怎样对照几个人的日志

输入 `/helpxdx status` 后，右侧提示末尾显示诊断编号，例如“诊断 #1”。在本轮日志中搜索 `command="/helpxdx status"`，查看同一编号的 `id=1`、实际版本和 `received_local`。时间是各自电脑的本地日期和时间，精确到毫秒。随后一条同编号的 `manual status` 会记录处理时刻、开关、身份、跟随阶段、菜单状态和处理延迟 `delay_ms`。诊断编号每次启动重新计数，仅用于本机对照。

在所长日志找到 `host published SOS` 行，在队员的 `follower received SOS` 行核对相同的 `sos=` 场次编号和 `event=` 广播编号。同一场被重新选中时，前者相同，后者会变。所长最初选择的 `listed_sos=` 可能和最终发布的场次编号不同。再核对 `quest=` 任务号和测试时间。各电脑的时钟可能有偏差，各阶段的毫秒耗时在本机计算。

出现 `native SOS join queued` 表示已提交，`native room confirmed` 表示进入目标房间，`result=standby` 表示同时观察到待命窗口活跃。最终请以实际名单、手动出发和取消是否可用为准。若失败，请把各自的日志副本按“所长、队员1、队员2”命名后一起提供。不需要发送存档。日志保存在本机，插件不会自动上传日志，也不记录 Steam ID、完整房间号、普通聊天正文、玩家名、存档路径或内容。

## 空闲时仍然提示有菜单开启

0.1.10 的两份记录中，空闲时游戏都登记了 41 个普通菜单对象。新版对已识别的普通菜单只看当前状态，`flags=B` 不触发返回也不阻止接取。新增、替换、重排这些菜单均不影响保存窗口的观察。对已识别的活动菜单仍会尝试退出。判断依据是现有实机记录，未覆盖的界面状态可能误判。

队员执行 `/helpxdx status` 后，优先看日志的 `role=follower stage=idle menu=clear`。若界面与前次相同，可能看到 `background=41 active=0 uncertain=0`。具体数量会随游戏界面变化。所长无需队员侧采样，状态日志会显示 `menu=not_applicable`。

## 旧版卡在待命窗口或救援起算时间检查时

空闲时游戏可能已经创建 `uGUIQuestPrepare`。新版将其中的 `flags=B param=8 rno=0` 当作后台状态，允许新增、消失、重建和重复登记。提交前发现活动待命 `1B/8/0` 或其他无法确认的待命状态仍会阻止本次接取。保存窗口另行核对。

同一房间的任务编号相同，但救援起算字段不同，可能是列表与房间数据尚未同步，也可能是场次有变化。若首次发布时所长缓存缺失或无效，插件保留列表原值。队员会在原 10 秒内有限重查，持续失配时最多查询 6 次。只有匹配所长最终发布的任务房间号、任务号及起算值，并通过参加条件检查才会继续。无需同步电脑时钟。

## 旧版在 uGUICommonSaveLoad 等待 10 秒时

队员空闲时在收到所长信号前观察窗口。同一组 `flags=B param=8` 对象持续稳定至少 3 秒，且角色、区域、窗口状态和存档文件信息保持一致时，插件会将这组对象视为常驻对象。重复登记和顺序变化不影响判断。最多识别 4 个不同实例，活动待命、未知保存状态和超过上限时仍会阻止操作。新出现的保存窗口不会靠等待时间自动获得放行。

插件从 Steam 客户端安装目录定位当前账号的 `SAVEDATA1000`，仅查询文件大小和修改时间，不读取内容，不写入存档。文件信息不可用时无法确认常驻状态。窗口与文件信息只能辅助判断，可能漏掉刚开始或尚未落盘的保存操作。建议备份存档，并避免在保存过程中测试。

## 旧版在 0x01AF2B60 停用时

等游戏完全退出后再安装。两端建议使用同一份安装包。无需为兼容功能另装 SharpPluginLoader、QuestLoader 或 SafetyHook。插件启动时会等接口稳定，最长约 10 秒。出现 `main update - shared entry compatibility active` 表示采用共用入口兼容方式。正常原版入口没有这行。两种情况下均应看到 `ready` 和 `main update active`。若出现 `disabled`，请提供本次启动以来的插件日志。

出现 `optional - close menus manually` 时，队员要手动退出当前菜单。出现 `optional - generic quest messages` 时，成功提示会省略任务名。调查、特殊或探索任务接口不兼容时，仅跳过依赖该接口的任务。保存、已有任务和待命保护始终保留。

## 没看见启动提示时

首次进入据点且角色和聊天窗口稳定约 5 秒后，插件会请求显示一次紫色系统消息。若提前输入 `/helpxdx off`，只提示本次关闭，避免随后误报开启。切换集会所不会重发启动提示。

进入据点后可直接输入 `/helpxdx on`，即使本来就开着，也会再提示一次。无需接取任务。插件日志中 `startup notice submitted to local chat` 和 `command notice submitted to local chat` 分别表示调用了原版的启动和指令提示接口。接口不返回画面是否实际显示。确认插件加载请看本轮启动的 `ready` 和 `main update active`。

## 先核对测试角色

所长和要自动跟随的队员都必须运行 helpxdx-together 并开启功能。发出救难信号的玩家无需安装。QuestLoader 是单独的自定义任务加载器，不是本模组的前置。

广播格式未改变。测试前在两个客户端各自的日志中确认本次启动时间、版本、所长和队员角色，切换集会所后要等身份稳定。

## 遇到 0x019751B0 启动错误

先让报错一方退出游戏，覆盖同名 DLL 并重启。无需额外安装 QuestLoader 或 SafetyHook。先在标题页查看最新日志，确认有 `ready - local commands and SOS tracking installed` 和 `main update active`，再进集会所。

如有 `quest category - QuestLoader compatibility active`，表示识别到同目录 QuestLoader 并已启用兼容处理。原版入口不显示此行。如果仍有 `disabled - ...`，请提供从本次启动开始的全部插件日志和 plugins 文件名列表，无需反复接任务。

## 安装和卸载

1. 所长和需要跟随的队员都要安装模组。先确认 [Stracker's Loader](https://www.nexusmods.com/monsterhunterworld/mods/1982) 及其前置可用。无需额外安装 LuaEngine 或 SharpPluginLoader。安装包不含游戏、加载器或 Steam 文件。
2. 退出游戏。将 ZIP 中的 `nativePC` 合并到含有 `MonsterHunterWorld.exe` 的目录。最终文件应是 `nativePC\plugins\helpxdx-together.dll`。如有旧测试版，仅覆盖同名 DLL。不要删除整个 plugins 目录。
3. 建议先备份存档，在仅限邀请的集会所与熟悉的队友测试。先停用可能自动准备或出发的其他插件，便于判断待命效果。
4. 卸载时退出游戏，删除同名 DLL，可一并删除旁边的 `helpxdx-together.log`。

## 先做两人验证

1. 启动游戏进入据点，观察本人右侧聊天栏有无一次 `[helpxdx-together]` 开启提示。每次启动默认开启，不保存开关。分别输入 `/helpxdx off` 和 `/helpxdx on`，每次应只有本人收到一次提示。若指令被其他玩家看到，先停止测试并检查加载。
2. 两人进入同一集会所，在各自的 `nativePC\plugins\helpxdx-together.log` 中找到最近的启动行。两边都要有 `Steam matchmaking available`，所长应看到 `hall role - leader`，队员应看到 `hall role - follower`。缺任一项就先收集日志，无需反复接任务。
3. 队员留在据点并保持无任务，所长从「响应救难信号」选一场仍有至少两个空位的 SOS。优先用另一位知情朋友发出的信号。普通集会所任务不会触发。所长获准加入后先留在待命，队员无需自行搜索。
4. 核对队员进入的是同一场救援，任务发布者和成员一致，且保持待命。由本人决定出发或取消。取消后不应重复接取。下一轮再测试已有任务、用餐和装备菜单，以及所长关闭插件后不再带队。
5. 失败时提供两端最近一轮启动开始的插件日志，附所长和队员各自看到的提示。无需发送存档、账号、密码或完整游戏目录。

## 日志怎么看

| 最后一条相关记录 | 含义 |
| --- | --- |
| `ready - local commands and SOS tracking installed`、`main update active` | 插件加载成功且收到了帧更新，Steam 仍需单独核对 |
| `waiting for ...`、`Steam matchmaking exports unavailable` | 还在等待 Steam 库、接口、用户或时间，每 5 秒重试 |
| `host selected SOS`、`host published SOS` | 所长已选择 SOS，后者说明已请求 Steam 写入场次 |
| `host identity` | `room_corrected` 表示按已加入房间校准起算时间，`room_match` 表示原值一致。缓存缺失或无效分别记录 `list_missing_cache` 和 `list_invalid_cache` |
| `host stopped`、`host cleared SOS` | 所长停止发布的原因和清除信号的记录 |
| `follower received SOS` | 队员收到信号，`valid` 为有效性，`idle` 为空闲状态，`heartbeat_age_s` 为信号最近一次更新距今的秒数 |
| `offer accepted reason=reselected` | 所长重新选择了以前见过的场次，队员已开始重新核验 |
| `offer skipped` | `already_handled` 表示本轮已处理，`older_broadcast` 表示旧广播迟到 |
| `present_on_entry_or_enable`、`another_follow_in_progress`、`busy_during_replacement` | 分别表示进集会所或开启时已存在的广播、正在接取其他任务、所长换场时队员已有任务或已离开据点 |
| `manual status`、`hunter snapshot` | 手动状态和角色检查结果。`quest_room` 是任务房间连接状态，`quest_flag` 和 `net_state` 为原版字段值，具体含义仍待实测 |
| `net_advisory=1`、`selection window 9/8/0 state=background` | 网络数值只记录，不阻止提交。后者表示已识别到后台任务选择窗口 |
| `post-join failure` | 加入请求失败后的缓存记录。`same_room=1 full=1` 表示失败时同场缓存显示满员，无法证明拒绝的具体原因 |
| `menu snapshot`、`protected window`、`closeable window` | 列出最多 8 个受保护窗口、4 个活动菜单及 4 个仅供诊断的菜单。`truncated=1` 表明还有其他项 |
| `background`、`active`、`uncertain` | 普通后台菜单行数、可尝试退出的菜单行数和只记录的其他 B 状态行数 |
| `state=advisory`、`row_selected=1` | 普通菜单的其他 B 状态或列表有选中索引，单独出现时不阻止接取 |
| `state=idle_candidate`、`prepare_candidate=1` | 发现待命窗口的空闲特征。另看 `save observation` 的 `accepted=1` 确认保存窗口已取得稳定样本 |
| `prepare state changed`、`prepare_changed=1` | 发现活动或无法确认的待命状态，本次不会提交 |
| `host room snapshot`、`follower room snapshot` | 所长待命时的缓存和队员失配或恢复时的场次记录。`observed_sos` 是用于对照的短编号，`start=changed` 表示起算字段不同，`zero` 表示零值，`match` 表示该字段匹配。所长缓存缺失会记录 `missing` |
| `reason=quest_prepare`、`unknown_save_state`、`too_many_save_windows` | 分别表示检测到待命窗口、未知保存状态或未能确认的多个窗口 |
| `Steam room query`、`Steam room callback observed`、`room callback failed` | 查询次数、观察到 Steam 回应的耗时或明确的回调失败 |
| `room members`、`capacity` | 查验时场内人数和上限，空位仍可能变化 |
| `save observation` | 候选保存窗口是否符合常驻条件、采样次数、稳定时长和文件信息是否可用 |
| `checking exact SOS room` | 队员已收到所长场次，正在查验 |
| `stable save UI observed before offer` | 收到信号前已观察到稳定的常驻候选窗口，提交前会再核对 |
| `no stable save UI before offer` | 未能确认常驻窗口。如果没有保存窗口，跟随可正常继续 |
| `save metadata unavailable` 或 `save observation too short or changed` | 存档文件信息不可用，或信号发出前空闲状态没有稳定足够时间 |
| `save state changed` | 窗口、角色、区域或存档文件信息发生变化，本次不会提交 |
| `SOS check - waiting for room callback` | 正在等 Steam 返回对应救援场次，若后续有 room matched 即已通过 |
| `SOS check - room matched`、`eligibility passed` | 匹配到场次、通过本地资格预检 |
| `waiting for window`、`closing menu` 或 `GUI list unavailable` | 正在等待窗口、尝试退出菜单或暂时无法读取界面列表 |
| `refreshing after wait`、`room refreshed` | 菜单退出时原数据较旧，正在重新请求或已刷新 |
| `SOS inspection finished` | `elapsed_ms` 为检查耗时，`queries` 为查询次数，`back_requests` 为尝试返回次数，`back_pulses` 为写入游戏键盘状态的次数。游戏是否实际关闭窗口需结合后续日志判断 |
| `SOS stopped - local check timeout` | 本地等待已到 10 秒。查看上一条 SOS check 定位卡点 |
| `native submit checks passed`、`native selecting quest` | 提交前复核通过，随后准备调用原版选取任务 |
| `native selection confirmed`、`native room request returned queued=1` | 本地选取成功、原版房间请求已接受排队。仍需等游戏审批 |
| `native SOS join queued` | 队员已走完提交步骤，仍需等游戏确认 |
| `join context` | 提交时的请求残留、观察器和选择窗口状态，可用于比较首次与后续跟随 |
| `native SOS status timed out`、`recovery watch expired` | 前者表示进房延迟，后者表示观察期结束。超时不自动取消 |
| `recovery delayed=`、`manual reset` | 查看进房、面板、请求残留和手动恢复记录。请求取消后需看到 `cleared=1` 才确认已清除 |
| `native join callback`、`native join waiting` | 原版回调、审批和等待状态。原始 `code` 的具体含义可能未知，需结合最终结果 |
| `native room confirmed` | 房间、任务号、救援标记、审批和联网阶段匹配，继续等面板 |
| `native finish begin`、`native finish returned` | 原版接取完成步骤，预期顺序为 0 → 2 → 4 → 5。每步最多一次。5 只表示原版处理到了该阶段 |
| `native finish held` | 没有继续调用的原因。常见值包括回调未到、界面已有操作、保存状态变化或窗口未就绪 |
| `quest UI`、`local state` | 两端窗口和网络快照。prepare 和 select 各按 flags/param/rno 记录。source 区分所长、队员、手动查询、超时和事后观察 |
| `native standby confirmed`、`result=standby` | 待命窗口至少 3 次采样、持续 300 毫秒符合 1B/8/0。模组不能直接确认名单内容和出发按钮是否可操作 |
| `panel_unconfirmed`、`late_panel` | 前者为面板未确认，后者为稍后观察到面板。迟到的确认也会停用备用取消 |
| `depart_events`、`cancel_events` | 本次启动以来原版出发、取消入口的调用次数。启动行对应的 observer 为 0 时无法观测。调用次数不等于出发或取消成功次数 |
| `manual cancel` | 记录备用取消请求、拒绝原因及原版是否已清理。只有 cleared=1 才表示已观察到清理 |
| `follow outcome` | 后缀 04 已有任务、正在接取或不在据点，05 过期，06 失败后同场显示满员，07 失败，08 待命，09 无法核验或资格不符，0A 面板未确认 |
| `disabled - ...` | 检测到版本、接口冲突或运行异常，插件已停用 |

## 行为边界

- 开启时会尝试通过游戏的返回键退出已识别的厨房、道具箱、装备等菜单，未确认的编辑可能丢失。同一菜单状态连续返回 3 次或本场累计 8 次后等待手动退出。保存、已有待命和不支持的状态可能导致跳过或超时。插件不会按下确认出发。
- 所长关闭后停止发布，队员关闭后停止新的自动跟随。已经提交的请求仍会完成本地待命处理并反馈结果。已接任务由玩家自行取消。
- 所长在 Steam 集会所自己的成员数据里短暂共享集会所、所长、任务大厅标识、任务编号和时间。队员核验目标任务，未使用外部服务器。广播最长 15 秒，停止刷新超过 4 秒视为失效。初次加入集会所、切换所长和重新开启时忽略当时已存在的广播。
- 插件不能预留名额，加入仍取决于网络、任务容量、参加条件和任务发布者审批。当前是实验版，可能遇到菜单无法退出、加入失败或游戏异常。出现问题先停用。

## 从源码构建

在 Windows 上使用 Visual Studio 2022 的 x64 C++ 工具链、Windows SDK 和 CMake。SafetyHook 使用 C++23。源码包内包含所需第三方源码及许可。

```powershell
cmake -S . -B build -G "Visual Studio 17 2022" -A x64
cmake --build build --config Release --parallel
ctest --test-dir build -C Release --output-on-failure
```

编译产物位于 `build\Release\helpxdx-together.dll`。测试使用本地替身，不连接集会所、不操作存档。源码包的 `docs/implementation.md` 列出接口资料和适配依据。
