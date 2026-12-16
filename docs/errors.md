# helpxdx-together V1.0.2 错误码

在右侧聊天栏找到 `HX` 开头的编号，在本页搜索即可。报错后先核对游戏里的任务和名单。只有游戏明确提示可用时才使用 `/helpxdx reset` 或 `/helpxdx cancel`。如果日志显示 `commands=0`，请勿发送插件指令。

排查联机问题时，可在双方的 `nativePC/plugins/helpxdx-together.log` 中搜索相同的 `event`。队员的 `follow outcome` 包含总耗时 `total_ms` 和查房次数 `queries`。同一类结果可能有多种原因，请对照 `code=HX…` 和 `reason`。日志里的原版回调数值与本表的 HX 编号分开记录。

## 广播与猎人状态

| 编号 | 游戏提示 | 日志原因 |
| --- | --- | --- |
| HX101 | 已收不到所长的广播，本次接取已停止。请确认所长仍在待命。 | `broadcast_gone` |
| HX102 | 所长已换发邀请，已停止核对上一场。 | `broadcast_replaced` |
| HX103 | 广播中的集会所或场次信息无效，已跳过。 | `broadcast_invalid` |
| HX104 | 集会所身份已变化，已停止跟随。 | `hall_changed` |
| HX105 | 你不在据点，已跳过本次救援。 | `outside_town` |
| HX106 | 集会所连接尚未确认，已跳过本次救援。 | `offline` |
| HX107 | 你已有任务，已跳过本次救援。 | `has_quest` |
| HX108 | 你正在等待进房，已跳过本次救援。 | `pending_join` |
| HX109 | 你已在任务房，已跳过本次救援。 | `in_room` |
| HX110 | 所长端暂时无法写入救援广播，正在重试。 | `broadcast_write` |

## 查房与场次核验

| 编号 | 游戏提示 | 日志原因 |
| --- | --- | --- |
| HX201 | Steam 未受理查房请求，无法核实场次。 | `query_refused` |
| HX202 | Steam 返回查房失败，无法核实场次。 | `query_failed` |
| HX203 | 等待 Steam 查房回复超时，无法核实场次。 | `query_timeout` |
| HX204 | 房间缺少记录长度，无法核实场次。 | `size_missing` |
| HX205 | 房间记录长度异常，无法核实场次。 | `size_invalid` |
| HX206 | 房间没有返回任务记录，无法核实场次。 | `data_missing` |
| HX207 | 房间任务记录无法解码，无法核实场次。 | `data_invalid` |
| HX208 | 同一房间的场次标记已变，已停止接取。 | `start_changed` |
| HX209 | 房间任务编号已变，已停止接取。 | `quest_changed` |
| HX210 | 房间的成员或任务数据无效，无法核实场次。 | `record_invalid` |
| HX211 | 提交前查房结果已失效，已停止接取。 | `room_invalidated` |
| HX212 | 本机查验超过 10 秒，已停止接取。 | `check_timeout` |

## 菜单和任务选择界面

| 编号 | 游戏提示 | 日志原因 |
| --- | --- | --- |
| HX301 | 10 秒内未找到任务选择界面。请打开任务板再退出，请所长重接。 | `screen_missing` |
| HX302 | 检测到多个任务选择界面。请退出任务板，再请所长重接。 | `multiple_screens` |
| HX303 | 任务选择界面的类型不一致，已停止接取。 | `screen_conflict` |
| HX304 | 任务选择界面与当前游戏版本不匹配，请检查版本和界面模组。 | `screen_mismatch` |
| HX305 | 游戏界面列表暂不可读，已停止接取。 | `gui_invalid` |
| HX306 | 菜单未能在 10 秒内关闭，请手动退出菜单后重试。 | `menu_open` |
| HX307 | 等待游戏窗口就绪超过 10 秒，请关闭弹窗后重试。 | `window_wait` |
| HX308 | 保存状态发生变化。请等保存结束后再接取。 | `save_changed` |
| HX309 | 待命窗口状态发生变化，请先确认当前任务。 | `prepare_changed` |
| HX310 | 提交前有窗口打开，请关闭后再试。 | `window_changed` |
| HX311 | 游戏界面已重建，已停止本次接取。 | `context_changed` |
| HX312 | 任务选择界面正忙，请等当前操作结束。 | `callback_busy` |
| HX313 | 游戏正在处理手动接取，请等待处理结束。 | `original_join_active` |
| HX314 | 游戏正在处理特殊保存，请等待保存完成。 | `save_pending` |

## 参加条件与提交

| 编号 | 游戏提示 | 日志原因 |
| --- | --- | --- |
| HX401 | 游戏未通过参加条件检查，请核对等级和任务解锁条件。 | `eligibility_rejected` |
| HX402 | 无法识别任务类别，请检查任务模组。 | `category_unknown` |
| HX403 | 游戏读出的任务与目标场次不符，已停止接取。 | `record_mismatch` |
| HX404 | 无法读取调查任务定义，请核对任务数据。 | `investigation_missing` |
| HX405 | 调查任务数据与所长选择不符，已停止接取。 | `investigation_mismatch` |
| HX406 | 本机缺少任务定义，请检查任务模组。 | `definition_missing` |
| HX407 | 提交时猎人已不再空闲，请确认当前任务。 | `hunter_busy` |
| HX408 | 提交时目标房间记录已变化，已停止接取。 | `room_changed` |
| HX409 | 无法登记进房回调，尚未提交请求。 | `listener_busy` |
| HX410 | 游戏未完成本地任务登记，尚未请求进房。 | `selection_failed` |
| HX411 | 提交时游戏接口异常，请检查当前任务状态。 | `submit_fault` |
| HX412 | 跟随接口不可用，请查看插件日志。 | `follow_unavailable` |

## 进房、审批和中断

| 编号 | 游戏提示 | 日志原因 |
| --- | --- | --- |
| HX501 | 游戏返回进房失败，请检查房间是否仍可加入。 | `callback_rejected` |
| HX502 | 任务房的加入审批未通过。 | `approval_denied` |
| HX503 | 游戏未受理进房请求，请核对任务状态。 | `not_queued` |
| HX504 | 已进入其他任务房，已停止本次跟随。 | `different_room` |
| HX505 | 进房后的批准状态已变化，请核对任务状态。 | `approval_changed` |
| HX506 | 猎人已切换区域，已停止本次跟随。 | `area_changed` |
| HX507 | 已检测到出发，已停止本次跟随。 | `departed` |
| HX508 | 已检测到本机取消任务，已停止本次跟随。 | `cancelled` |
| HX509 | 检测到手动选择任务，已停止本次跟随。 | `manual_selection` |
| HX510 | 本机任务状态已变化，已停止本次跟随。 | `quest_state_changed` |
| HX511 | 本机已选择其他任务，已停止本次跟随。 | `selection_changed` |
| HX512 | 等待进房结果已到观察上限，请查看原版任务状态。 | `watch_expired` |
| HX513 | 游戏已无待处理请求，未收到进房结果。 | `request_lost` |
| HX514 | 进房失败，当前房间记录显示人数已满。 | `full` |
| HX515 | 进房超过 30 秒，仍在等待确认，未自动取消。 | `slow_join` |
| HX516 | 上次进房请求尚未结束，已跳过本次救援。 | `residual` |

## 已进房，待命面板未确认

| 编号 | 游戏提示 | 日志原因 |
| --- | --- | --- |
| HX601 | 已进房，待命面板未稳定显示。 | `panel_not_visible` |
| HX602 | 已进房，尚未收到接取确认回调。 | `panel_no_callback` |
| HX603 | 已进房，原版待命窗口尚未就绪。 | `panel_prepare_blocked` |
| HX604 | 已进房，无法确认原版任务选择窗口。 | `panel_selection_changed` |
| HX605 | 已进房，菜单或保存状态阻止了待命面板展开。 | `panel_menu_blocked` |
| HX606 | 已进房，游戏展开待命面板时发生异常。 | `panel_transition_fault` |
| HX607 | 已进房，原版待命流程未进入预期阶段。 | `panel_unexpected_step` |

## 手动恢复

| 编号 | 游戏提示 | 日志原因 |
| --- | --- | --- |
| HX701 | 未能确认可重置的跟随请求，未取消任务。 | `reset_refused` |
| HX702 | 未确认请求已清除，请查看原版任务状态。 | `reset_unconfirmed` |
| HX703 | 当前无法安全取消本次跟随，请查看原版任务状态。 | `cancel_refused` |
| HX704 | 未确认任务已取消，请查看原版任务状态。 | `cancel_unconfirmed` |

## 插件功能

| 编号 | 游戏提示 | 日志原因 |
| --- | --- | --- |
| HX801 | 主循环不可用，当前仅提供诊断。 | `frames_missing` |
| HX802 | 所长带队接口不可用，请查看日志。 | `host_missing` |
| HX803 | 聊天指令不可用，请查看日志。 | `commands_missing` |

[返回玩家指南](../README.md)
