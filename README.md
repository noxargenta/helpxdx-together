<p align="center">
  <img src="docs/images/hood-cat-avatar.png" width="144" height="144" alt="helpxdx-together 浅紫底呆猫头像">
</p>

<h1 align="center">helpxdx-together</h1>

<p align="center"><strong>所长选一场救援，队友一起接取，各自确认出发。</strong></p>

<p align="center">《怪物猎人：世界／冰原》 · Steam PC · 15.23.00</p>

<p align="center">
  <a href="docs/errors.md"><strong>V1.0.3 Beta Fix 1 错误码</strong></a> ·
  <a href="#安装">安装</a> ·
  <a href="#聊天指令">聊天指令</a> ·
  <a href="#常见问题">常见问题</a> ·
  <a href="https://github.com/noxargenta/helpxdx-together/issues">反馈问题</a>
</p>

和朋友一起打黑龙时，三个人刷新救难列表，看到的场次可能都不一样。装好 **helpxdx-together** 后，只需集会所所长搜索一次。所长获准加入后，同一集会所里空闲的队友就会自动尝试加入同一场 SOS。

<p align="center">
  <img src="docs/images/follow.png" alt="右侧紫色提示已跟随所长接取日本环球影城·无限的闪耀，请自行确认出发"><br>
  <img src="docs/images/standby.png" alt="原版任务名单中一人正在任务中，两人准备中，任务参加成员共三人">
</p>

<p align="center"><sub>实机画面 · 一人已在任务中，两名队友正在据点待命。</sub></p>

> [!WARNING]
> ⚠️ **关于虚空任务**
>
> 当救援任务人数已满、网络连接异常或任务接取失败时，游戏可能仍显示已有任务，却没有正常出现等待出发面板。
>
> 此时请前往任务板或接待员（Aibo）处查看当前任务，并尝试手动取消。
>
> 恢复空闲后，如果所长仍在等待出发，插件将自动尝试继续跟随。**如果不想再次接取该任务，请先输入 `/helpxdx off`，然后取消任务。** 若提示聊天指令不可用，请勿发送插件指令。

## <img src="docs/icons/install.svg" width="28" height="24" align="top" alt="">安装

> [!IMPORTANT]
> **所长和队员都请升级到 V1.0.3 Beta Fix 1。** 所长端会在待命时校正场次标记，队员端修复了取消任务后把已关闭的任务选择界面当作活动菜单的问题。双方可用 `/helpxdx status` 确认显示 `V1.0.3-Beta-Fix1`。
>
> 发出救难信号的猎人和不参与跟随的队员无需安装。

1. 退出游戏，按 [Stracker's Loader 的说明](https://www.nexusmods.com/monsterhunterworld/mods/1982) 安装加载器及其依赖。无需另装 SafetyHook、Lua 或 QuestLoader。
2. 下载 [helpxdx-together-V1.0.3-beta-fix1.zip](https://github.com/noxargenta/helpxdx-together/releases/download/v1.0.3-beta-fix1/helpxdx-together-V1.0.3-beta-fix1.zip)。带 `-source` 的文件供开发者使用。
3. 在 Steam 库中右键游戏，选择「管理」→「浏览本地文件」。打开安装包，将顶层的 **`nativePC`** 文件夹合并到有 `MonsterHunterWorld.exe` 的游戏根目录。升级时覆盖同名 DLL。
4. 进入据点后稍等几秒，右侧聊天栏应出现紫色开启提示。聊天指令可用时，输入 `/helpxdx status` 可以确认版本和集会所身份。没有提示时，先按下方常见问题查看日志。

安装包目录如下。

```text
nativePC/
└── plugins/
    └── helpxdx-together.dll
```

## <img src="docs/icons/party.svg" width="28" height="24" align="top" alt="">一起响应救援

1. **所长** 在「响应救难信号」里选择一场有空位的任务。获准加入后留在据点等待出发，插件会持续广播，直到出发、取消或切换任务。
2. **队员** 可以稍后进入集会所，已有任务的队员也可以先处理自己的任务。保持插件开启，恢复空闲后就会自动尝试加入当前救援。
3. **每位猎人** 核对任务名和参加成员，然后自行确认出发。

> [!TIP]
> **三个人一起去救援时，优先选人数显示为 `1/4` 的任务。** 所长和两名队员各需一个空位。插件无法预留名额，其他猎人也可能先加入。

等待补接没有总时限。单轮查房、退出菜单和等待任务选择窗口共用 10 秒。临时失败或单轮超时后，通常间隔 4.5 秒再试。原版明确拒绝参加时，本轮停止重试，请检查 HR、MR、剧情进度和解锁条件。

普通集会所任务不会触发跟随。两人任务会提示人数上限和当前人数，最终能否加入由游戏决定。网络延迟时，所长取消后队员仍可能接到之前的任务，可自行取消。

## <img src="docs/icons/chat.svg" width="28" height="24" align="top" alt="">聊天指令

**每次启动游戏默认开启。** 指令在本人聊天栏输入，紫色回复仅自己可见。

> [!IMPORTANT]
> **调整配装前，先输入 `/helpxdx off`。** 跟随时插件会尝试退出用餐、道具箱和装备等菜单，尚未确认的修改可能丢失。准备好后输入 `/helpxdx on` 恢复跟随。

| 指令 | 作用 |
| --- | --- |
| `/helpxdx status` | 查看版本、开关、集会所身份和当前状态 |
| `/helpxdx off` | 所长停止带队，队员停止自动跟随。已经提交的请求仍可完成 |
| `/helpxdx on` | 开启自动跟随，允许接取当前正在广播的救援 |

**取消后还会再次接取吗？** 会。若想退出这场任务，请在待命时先输入 `/helpxdx off`，再通过游戏原版菜单取消。想继续跟随时，输入 `/helpxdx on`。

## <img src="docs/icons/help.svg" width="28" height="24" align="top" alt="">常见问题

**所长已经接取，我没有跟上？**

双方输入 `/helpxdx status`，确认在同一集会所，身份分别为所长和队员，且功能已开启。

新队员入场、重新开启跟随或处理完旧任务时，只要所长仍在待命，就能继续尝试。已提交的请求会继续等待进房结果。

取消后即使任务栏已清空，游戏也可能仍显示你在任务房里（`HX109`）。请先等游戏退出原房间。若仍显示已有任务，可到任务板或接待员处查看。遇到 `HX208` 时请让所长继续待命，队员会自动重新核验场次。

**右侧出现 HX 错误码怎么办？**

在[错误码表](docs/errors.md)里搜索编号。`HX301` 表示本轮未能找到任务选择界面，可以打开任务板再退出，等待自动重试。出现 `HX60x` 时请先查看原版名单，必要时前往任务板或接待员处取消。

**显示接取成功，接下来做什么？**

![已跟随所长接取「传说中的黑龙」，请自行确认出发](docs/images/fatalis.png)

<sub>黑龙任务的早期实机截图。V1.0 的插件提示统一为紫色。</sub>

查看左侧名单，按原版流程确认出发。正常待命时也可以用游戏菜单取消。

> [!WARNING]
> **进房延迟时仍有可能加入成功。** 可以继续等，超时不会自动退队。若显示已有任务却没有面板，请按上方「关于虚空任务」处理。

**没有紫色提示，或仍无法加入？**

先核对 DLL 路径和前置，再打开同目录下的 `helpxdx-together.log` 查看本次启动记录。即使没能显示紫色提示，跟随也可能正常工作。查看 `capabilities` 一行，`host=1` 表示带队所需的回调已安装，`follow=1` 表示跟随所需的回调已安装。**如果 `commands=0`，请勿输入聊天指令，游戏可能将其公开发送。** 确认 `commands=1` 后可输入 `/helpxdx status` 检查状态。

如需[反馈问题](https://github.com/noxargenta/helpxdx-together/issues/new)，请注明出错时间、双方身份、错误码和画面提示，附上双方 `nativePC\plugins\helpxdx-together.log` 中对应时段的记录。公开提交前请隐去个人信息，无需提供存档。

**如何卸载？**

退出游戏后删除 `nativePC\plugins\helpxdx-together.dll` 即可。同名日志可自行删除，保留其他模组和加载器。

## 开源许可

**欢迎二次开发和创作。** 本项目的原创代码和文档采用 [MIT License](LICENSE)，允许修改、合并和再发布。

> [!IMPORTANT]
> 分发本项目或包含其重要部分的衍生作品时，请保留原版权声明和许可声明。最简单的做法是随作品附上完整的 `LICENSE` 文件。

第三方依赖沿用各自的许可证。游戏画面及素材的权利归各自权利人所有。

---

[发行记录](https://github.com/noxargenta/helpxdx-together/releases) · [实现原理、构建方法与第三方许可](docs/implementation.md)
