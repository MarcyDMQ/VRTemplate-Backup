# VRTemplate · Golden Fruit

这是 Unreal Engine 5.9 的 Golden Fruit 项目。仓库包含关卡、蓝图、项目配置、插件源码和本地模型运行文件。

## 从备份恢复

1. 安装 Git LFS，再克隆仓库。在项目根目录打开 PowerShell。
2. 下载 Gemma 权重的 LFS 分片并还原原始 GGUF。脚本会校验完整文件的 SHA‑256。

   ```powershell
   git lfs pull
   powershell -NoProfile -ExecutionPolicy Bypass -File .\Restore-LocalLLM.ps1
   ```

3. 使用 UE 5.9 和 C++ 构建工具编译项目的 Win64 Development Editor 目标，然后打开 `VRTemplate.uproject`。在 Golden Fruit 关卡点 **Play**，本地 Gemma 和 Whisper 服务自动启动。按 `V` 进入打字，`Enter` 发送，按 `Esc` 返回；输入期间的 `v` / `V` 是普通文字，不会退出对话。Xbox LT／VR 左扳机仍为按住录音、松开识别并自动发送。

当前使用场景中的 3D 平板：桌面版在左侧模拟手持，VR 版附着左手控制器，屏幕使用 World 空间 WidgetComponent。平板、问答和语音识别默认英语；按 V 打开输入后，点“中文”切换为中文，点“EN”切回英语。语音使用 Windows 默认麦克风，支持中文／英文，单次最长 20 秒。使用和复现步骤见 [Whisper 语音输入记录](Whisper-Voice-Input-UE59.md)。实体手柄真人语音、头显和新版打包实测状态以该记录为准。

编译和 Win64 交付步骤见[本地 LLM 接入复现记录](Unreal-Local-LLM-Reproduction.md)。构建和编辑器缓存、日志、自动保存及已生成的交付包由本机保存。项目使用插件目录中的权重启动服务。

## 开关与闸门联动（UE 5.9）

上到开关平台，在约 2.25 米范围内按 **F** 或 Xbox **RT／右扳机** 激活。开关变绿，闸门的九根栏杆与通路碰撞一起在约 1.6 秒内升高 320 厘米；完全打开后移除通路阻挡，并将平板问答阶段同步为“闸门已开”。同一次 Play 只开一次，重新 Play 恢复关闭。V 打字期间不会因输入 F 误触开关；左扳机继续用于 Whisper 语音。

`BP_SpiritGate` 通过 `ProgressSwitch` 引用监听 `BP_ProgressSwitch.OnActivated`，用 `DialogueStation`、`Blocker`、`StatusText` 引用同步问答、通路碰撞和场景标签。原有栏杆与碰撞 Actor 保留在关卡中，设为 Movable 并附着在 Spirit Gate 下。高度和时长可在 Spirit Gate 实例的 `OpenHeight` / `OpenDuration` 调整。`AGoldenFruitDialogueStation.SetDialogueStage` 更新文字／语音提问共用的 `CurrentStage`。

已验证 Editor / Win64 Development 编译、键盘 F 和模拟手柄 RT、开关范围、重复触发、重新 Play 复位、玩家胶囊关闭时受阻与打开后通过，以及开门后 `tree_hint` 回答的 Grammar 校验。实体 VR 右扳机和重新打包后的运行尚待验证。

**English:** Approach the upper switch and press F or Xbox RT within 225 cm. The switch turns green and the gate rises 320 cm over approximately 1.6 seconds. Completion releases the blocker and sets the dialogue stage to GateOpen. Activation is one-shot per Play session; restarting resets the gate. Typing mode suppresses switch activation. `BP_SpiritGate` listens to the switch dispatcher, moves the attached existing bars/blocker, and calls `SetDialogueStage` on the assigned dialogue station. Editor/Win64 compilation, simulated inputs, capsule collision and stage-specific grammar validation passed; physical VR input and a newly packaged run remain unverified.

## Translation Pad · Widget Blueprint（2026-12-01）

在 Content Browser 打开 `Content/GoldenFruit/UI/WBP_TranslationPad`，切到 **Designer** 即可调整布局、颜色、字号和图标。设计尺寸是 **720 × 1200**，竖版圆角机身约 **20.4 × 34 cm**。三个图标使用已导入的 `send`、`mic`、`loading` 纹理，保留原始透明通道。屏幕仍在 3D 世界中，打字时桌面版将平板移到视野中央；Esc 收回后仍显示最新译文，世界继续运行。

- **V** 进入打字，**Enter** 或发送图标提交，**Esc** 返回；v/V 是普通输入，未发送草稿会保留。
- **按住 Xbox LT／VR 左扳机**录音，松开交给 Whisper 并自动提问。录音显示麦克风条；识别和 LLM 请求显示旋转的 loading 图标及状态文字，回答完成后恢复输入条。
- 默认英语；进入打字后点击右上方的 **中文／EN** 切换后续提问和语音识别语言。已有回答保留原语言，下一条有效回答替换它。
- 页面只显示最新一条精灵回答，没有增加聊天历史或 LLM 记忆。`/v1/chat/completions`、动态 GBNF 与 intent/reply 校验沿用原实现。

`UGoldenFruitTabletWidget` 是蓝图父类，负责控件事件、服务状态、语言和加载旋转；布局实际保存在蓝图的 Widget Tree 中。编辑样式时请保留这些与 C++ 绑定的控件名称和类型：`TitleText`、`ReplyText`、`StatusText`、`HintText`、`LanguageText`（TextBlock），`QuestionInput`（EditableTextBox），`SendButton`、`LanguageButton`（Button），`LoadingImage`（Image），`InputRow`（HorizontalBox），`VoiceBar`（Border），`ReplyScroll`（ScrollBox）。Designer 可能同时显示隐藏状态的控件，可用 Hierarchy 的眼睛图标临时隐藏加载图和 VoiceBar；运行时由状态自动切换。

关卡阶段由开关联动更新；原调试用阶段／态度下拉框已从平板移除，态度可在 Dialogue Station 的 **Dialogue Attitude** 属性调整。平板使用 `Tablet Widget Class` 指向 `WBP_TranslationPad`。尺寸和附着位置在 Station 源码及 Tablet 属性中设置。`/Game/GoldenFruit/UI` 已加入 Always Cook，插件声明 ProceduralMeshComponent 依赖，重新打包时会带上蓝图和引用的图标。

本次验证：Editor 和 Win64 Development 编译、Widget Blueprint 编译、PIE 中英文回答与 Grammar 校验、V/ESC/草稿保留、识别／翻译／录音界面、已保存 WAV → Whisper → Gemma → 校验通过的回答，以及 Stop Play 后本次启动的两个服务退出。尚未验收本次 UI 的重新打包运行、实体 Xbox 按键录音或 VR 佩戴效果。

**English:** Edit `WBP_TranslationPad` in the UMG Designer (720 × 1200). Its real widget tree supplies the portrait layout; `UGoldenFruitTabletWidget` connects named controls to the existing dialogue and speech services. V enters typing, Enter/the send button submits, and Esc returns while retaining the draft. Hold LT to record and release to transcribe and submit. The pad shows one latest reply, an animated loading icon during recognition/translation, and a microphone bar for voice input. English is the default; 中文/EN changes the next request language. Existing grammar validation and model memory behavior are retained. Editor/Win64 and WBP compilation, PIE input, bilingual validated replies, WAV recognition, UI states and owned-process cleanup were checked. Physical controller/headset use and a newly packaged UI run remain unverified.
