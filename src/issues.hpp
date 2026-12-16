#pragma once
#include "game.hpp"

namespace together::mhw {
// Stable player codes are independent of Notice ordinals and native return values.
struct Issue {
    const char* code{"OK"};
    const char* reason{"none"};
    const char* text{};
    explicit constexpr operator bool() const noexcept { return text != nullptr; }
};

namespace issues {
inline constexpr Issue BroadcastGone{"HX101", "broadcast_gone", "已收不到所长的广播，本次接取已停止。请确认所长仍在待命。"};
inline constexpr Issue BroadcastReplaced{"HX102", "broadcast_replaced", "所长已换发邀请，已停止核对上一场。"};
inline constexpr Issue BroadcastInvalid{"HX103", "broadcast_invalid", "广播中的集会所或场次信息无效，已跳过。"};
inline constexpr Issue HallChanged{"HX104", "hall_changed", "集会所身份已变化，已停止跟随。"};
inline constexpr Issue OutsideTown{"HX105", "outside_town", "你不在据点，回到据点并空闲后将自动尝试跟随。"};
inline constexpr Issue Offline{"HX106", "offline", "集会所连接尚未确认，正在等待。"};
inline constexpr Issue HasQuest{"HX107", "has_quest", "所长正在等待出发。你当前已有任务，恢复空闲后将自动尝试跟随。"};
inline constexpr Issue PendingJoin{"HX108", "pending_join", "正在等待上次进房结果，空闲后将自动尝试跟随。"};
inline constexpr Issue InRoom{"HX109", "in_room", "你已在任务房，空闲后将自动尝试跟随。"};
inline constexpr Issue BroadcastWrite{"HX110", "broadcast_write", "所长端暂时无法写入救援广播，正在重试。"};
inline constexpr Issue QueryRefused{"HX201", "query_refused", "Steam 未受理查房请求，无法核实场次。"};
inline constexpr Issue QueryFailed{"HX202", "query_failed", "Steam 返回查房失败，无法核实场次。"};
inline constexpr Issue QueryTimeout{"HX203", "query_timeout", "等待 Steam 查房回复超时，无法核实场次。"};
inline constexpr Issue SizeMissing{"HX204", "size_missing", "房间缺少记录长度，无法核实场次。"};
inline constexpr Issue SizeInvalid{"HX205", "size_invalid", "房间记录长度异常，无法核实场次。"};
inline constexpr Issue DataMissing{"HX206", "data_missing", "房间没有返回任务记录，无法核实场次。"};
inline constexpr Issue DataInvalid{"HX207", "data_invalid", "房间任务记录无法解码，无法核实场次。"};
inline constexpr Issue StartChanged{"HX208", "start_changed", "救援场次标记有变化，稍后将自动重新核验。"};
inline constexpr Issue QuestChanged{"HX209", "quest_changed", "房间任务编号已变，已停止接取。"};
inline constexpr Issue RecordInvalid{"HX210", "record_invalid", "房间的成员或任务数据无效，无法核实场次。"};
inline constexpr Issue RoomInvalidated{"HX211", "room_invalidated", "提交前查房结果已失效，已停止接取。"};
inline constexpr Issue CheckTimeout{"HX212", "check_timeout", "本轮查验超过 10 秒，稍后自动重试。"};
inline constexpr Issue ScreenMissing{"HX301", "screen_missing", "10 秒内未找到任务选择界面，稍后自动重试。可尝试打开任务板再退出。"};
inline constexpr Issue MultipleScreens{"HX302", "multiple_screens", "检测到多个任务选择界面。请退出任务板，插件会自动重试。"};
inline constexpr Issue ScreenConflict{"HX303", "screen_conflict", "任务选择界面的类型不一致，已停止接取。"};
inline constexpr Issue ScreenMismatch{"HX304", "screen_mismatch", "任务选择界面与当前游戏版本不匹配，请检查版本和界面模组。"};
inline constexpr Issue GuiInvalid{"HX305", "gui_invalid", "游戏界面列表暂不可读，已停止接取。"};
inline constexpr Issue MenuOpen{"HX306", "menu_open", "菜单未能在 10 秒内关闭，请手动退出菜单后重试。"};
inline constexpr Issue WindowWait{"HX307", "window_wait", "等待游戏窗口就绪超过 10 秒，请关闭弹窗后重试。"};
inline constexpr Issue SaveChanged{"HX308", "save_changed", "保存状态发生变化。请等保存结束后再接取。"};
inline constexpr Issue PrepareChanged{"HX309", "prepare_changed", "待命窗口状态发生变化，请先确认当前任务。"};
inline constexpr Issue WindowChanged{"HX310", "window_changed", "提交前有窗口打开，请关闭后再试。"};
inline constexpr Issue ContextChanged{"HX311", "context_changed", "游戏界面已重建，已停止本次接取。"};
inline constexpr Issue CallbackBusy{"HX312", "callback_busy", "任务选择界面正忙，请等当前操作结束。"};
inline constexpr Issue OriginalJoinActive{"HX313", "original_join_active", "游戏正在处理手动接取，请等待处理结束。"};
inline constexpr Issue SavePending{"HX314", "save_pending", "游戏正在处理特殊保存，请等待保存完成。"};
inline constexpr Issue EligibilityRejected{"HX401", "eligibility_rejected", "未满足任务参加条件，请检查 HR、MR 等级、剧情进度、过场动画及任务解锁情况。本轮停止重试。"};
inline constexpr Issue CategoryUnknown{"HX402", "category_unknown", "无法识别任务类别，请检查任务模组。"};
inline constexpr Issue RecordMismatch{"HX403", "record_mismatch", "游戏读出的任务与目标场次不符，已停止接取。"};
inline constexpr Issue InvestigationMissing{"HX404", "investigation_missing", "无法读取调查任务定义，请核对任务数据。"};
inline constexpr Issue InvestigationMismatch{"HX405", "investigation_mismatch", "调查任务数据与所长选择不符，已停止接取。"};
inline constexpr Issue DefinitionMissing{"HX406", "definition_missing", "本机缺少任务定义，请检查任务模组。"};
inline constexpr Issue HunterBusy{"HX407", "hunter_busy", "提交时猎人已不再空闲，请确认当前任务。"};
inline constexpr Issue RoomChanged{"HX408", "room_changed", "提交时目标房间记录已变化，已停止接取。"};
inline constexpr Issue ListenerBusy{"HX409", "listener_busy", "无法登记进房回调，尚未提交请求。"};
inline constexpr Issue SelectionFailed{"HX410", "selection_failed", "游戏未完成本地任务登记，尚未请求进房。"};
inline constexpr Issue SubmitFault{"HX411", "submit_fault", "提交时游戏接口异常，请检查当前任务状态。"};
inline constexpr Issue FollowUnavailable{"HX412", "follow_unavailable", "跟随接口不可用，请查看插件日志。"};
inline constexpr Issue CallbackRejected{"HX501", "callback_rejected", "未能加入救援房间。如仍显示已有任务，请前往任务板或接待员处取消任务。"};
inline constexpr Issue ApprovalDenied{"HX502", "approval_denied", "任务房的加入审批未通过。如仍显示已有任务，请前往任务板或接待员处取消任务。"};
inline constexpr Issue NotQueued{"HX503", "not_queued", "游戏未受理进房请求，请核对任务状态。如仍显示已有任务，请前往任务板或接待员处取消任务。"};
inline constexpr Issue DifferentRoom{"HX504", "different_room", "已进入其他任务房，已停止本次跟随。"};
inline constexpr Issue ApprovalChanged{"HX505", "approval_changed", "进房后的批准状态已变化，请核对任务状态。"};
inline constexpr Issue AreaChanged{"HX506", "area_changed", "猎人已切换区域，已停止本次跟随。"};
inline constexpr Issue Departed{"HX507", "departed", "已检测到出发，已停止本次跟随。"};
inline constexpr Issue Cancelled{"HX508", "cancelled", "已检测到本机取消任务，已停止本次跟随。"};
inline constexpr Issue ManualSelection{"HX509", "manual_selection", "检测到手动选择任务，已停止本次跟随。"};
inline constexpr Issue QuestStateChanged{"HX510", "quest_state_changed", "本机任务状态已变化，已停止本次跟随。"};
inline constexpr Issue SelectionChanged{"HX511", "selection_changed", "本机已选择其他任务，已停止本次跟随。"};
inline constexpr Issue WatchExpired{"HX512", "watch_expired", "等待进房结果已到观察上限，请查看原版任务状态。"};
inline constexpr Issue RequestLost{"HX513", "request_lost", "游戏已无待处理请求，未收到进房结果。"};
inline constexpr Issue Full{"HX514", "full", "救援房间当前显示人数已满。如出现虚空任务，请前往任务板或接待员处取消任务。"};
inline constexpr Issue SlowJoin{"HX515", "slow_join", "进房超过 30 秒，仍在等待确认，未自动取消。"};
inline constexpr Issue Residual{"HX516", "residual", "上次进房请求尚未结束，空闲后将继续尝试跟随。"};
inline constexpr Issue PanelNotVisible{"HX601", "panel_not_visible", "已进房，但待命面板未正常显示。如需取消，请前往任务板或接待员处处理。"};
inline constexpr Issue PanelNoCallback{"HX602", "panel_no_callback", "已进房，尚未收到接取确认回调。如需取消，请前往任务板或接待员处处理。"};
inline constexpr Issue PanelPrepareBlocked{"HX603", "panel_prepare_blocked", "已进房，原版待命窗口尚未就绪。如需取消，请前往任务板或接待员处处理。"};
inline constexpr Issue PanelSelectionChanged{"HX604", "panel_selection_changed", "已进房，无法确认原版任务选择窗口。如需取消，请前往任务板或接待员处处理。"};
inline constexpr Issue PanelMenuBlocked{"HX605", "panel_menu_blocked", "已进房，菜单或保存状态阻止了待命面板展开。如需取消，请前往任务板或接待员处处理。"};
inline constexpr Issue PanelTransitionFault{"HX606", "panel_transition_fault", "已进房，游戏展开待命面板时发生异常。如需取消，请前往任务板或接待员处处理。"};
inline constexpr Issue PanelUnexpectedStep{"HX607", "panel_unexpected_step", "已进房，原版待命流程未进入预期阶段。如需取消，请前往任务板或接待员处处理。"};
inline constexpr Issue ProtocolMismatch{"HX111", "protocol_mismatch", "所长的广播协议与本机不兼容，请核对双方插件版本。"};
inline constexpr Issue SteamUnavailable{"HX112", "steam_unavailable", "Steam 匹配接口暂不可用，请查看日志。"};
inline constexpr Issue FramesMissing{"HX801", "frames_missing", "主循环不可用，当前仅提供诊断。"};
inline constexpr Issue HostMissing{"HX802", "host_missing", "所长带队接口不可用，请查看日志。"};
inline constexpr Issue CommandsMissing{"HX803", "commands_missing", "聊天指令不可用，请不要发送插件指令。"};
} // namespace issues

inline Issue nativeIssue(NativeFailure cause) noexcept {
    switch (cause) {
    case NativeFailure::None: return {};
    case NativeFailure::FollowUnavailable: return issues::FollowUnavailable;
    case NativeFailure::CategoryUnknown: return issues::CategoryUnknown;
    case NativeFailure::RecordMismatch: return issues::RecordMismatch;
    case NativeFailure::InvestigationMissing: return issues::InvestigationMissing;
    case NativeFailure::InvestigationMismatch: return issues::InvestigationMismatch;
    case NativeFailure::DefinitionMissing: return issues::DefinitionMissing;
    case NativeFailure::EligibilityRejected: return issues::EligibilityRejected;
    case NativeFailure::HunterBusy: return issues::HunterBusy;
    case NativeFailure::RoomChanged: return issues::RoomChanged;
    case NativeFailure::WindowChanged: return issues::WindowChanged;
    case NativeFailure::ContextChanged: return issues::ContextChanged;
    case NativeFailure::ScreenMissing: return issues::ScreenMissing;
    case NativeFailure::CallbackBusy: return issues::CallbackBusy;
    case NativeFailure::OriginalJoinActive: return issues::OriginalJoinActive;
    case NativeFailure::SavePending: return issues::SavePending;
    case NativeFailure::ListenerBusy: return issues::ListenerBusy;
    case NativeFailure::SelectionFailed: return issues::SelectionFailed;
    case NativeFailure::NotQueued: return issues::NotQueued;
    case NativeFailure::AreaChanged: return issues::AreaChanged;
    case NativeFailure::HallChanged: return issues::HallChanged;
    case NativeFailure::Departed: return issues::Departed;
    case NativeFailure::Cancelled: return issues::Cancelled;
    case NativeFailure::ManualSelection: return issues::ManualSelection;
    case NativeFailure::QuestStateChanged: return issues::QuestStateChanged;
    case NativeFailure::SelectionChanged: return issues::SelectionChanged;
    case NativeFailure::DifferentRoom: return issues::DifferentRoom;
    case NativeFailure::ApprovalChanged: return issues::ApprovalChanged;
    case NativeFailure::ApprovalDenied: return issues::ApprovalDenied;
    case NativeFailure::CallbackRejected: return issues::CallbackRejected;
    case NativeFailure::WatchExpired: return issues::WatchExpired;
    case NativeFailure::PanelNotVisible: return issues::PanelNotVisible;
    case NativeFailure::PanelNoCallback: return issues::PanelNoCallback;
    case NativeFailure::PanelPrepareBlocked: return issues::PanelPrepareBlocked;
    case NativeFailure::PanelSelectionChanged: return issues::PanelSelectionChanged;
    case NativeFailure::PanelMenuBlocked: return issues::PanelMenuBlocked;
    case NativeFailure::PanelTransitionFault: return issues::PanelTransitionFault;
    case NativeFailure::PanelUnexpectedStep: return issues::PanelUnexpectedStep;
    }
    return {};
}
} // namespace together::mhw
