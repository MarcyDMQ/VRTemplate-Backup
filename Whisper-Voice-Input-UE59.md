# Whisper 语音输入 / Whisper voice input — UE 5.9

## 中文

这版在 `E:\UE Projects\VRTemplate 5.9` 实现。5.8 原项目没有改动。语音输入把麦克风音频转为问题文字，再复用原有 Gemma、动态 GBNF 和 UE 的 `intent` / `reply` 校验；没有增加精灵 TTS。

### 操作

1. 使用 UE 5.9 打开本目录的 `VRTemplate.uproject`，在 Golden Fruit 关卡 Play。Gemma 和 Whisper 都由游戏隐藏启动，无需手动打开 cmd。
2. 首次点击游戏视口以取得输入焦点。等待模型就绪。
3. **Xbox LT / VR 左扳机：按住说话，松开后识别并自动发送。** 不用先按 V。单次最长 20 秒，超过上限自动提交。
4. **V：进入打字；Esc：退出打字；Enter：发送文字。** 输入期间的 v / V 是普通文字，不会退出，也不会开启麦克风。
5. 平板依次显示“正在聆听”“正在识别语音”“翻译中”和精灵译文，并保留“你说”的识别文字。
6. 默认英语；切换平板的“中文”后使用中文识别与问答，再点 English 切回英语。每次重新 Play 默认恢复英语。

录音使用 **Windows 默认输入设备**，并非自动选择手柄或头显麦克风。用头显时先把它的麦克风设为 Windows 默认输入。没有设备／权限、录音过短、近乎静音或识别失败，会在平板提示；V 打字仍可使用。不要只轻点扳机，要在说话时持续按住。

本版面向 **Windows Win64 与 PC VR / OpenXR**，不包含 Quest / PICO 的 Android 独立运行移植。

### 实现与复现

- 启用 `GoldenFruitDialogue` 和 `AudioCapture` 插件。模块依赖 `AudioCapture`、`AudioCaptureCore`、`AudioMixer`，以及原有 HTTP / Json / EnhancedInput。
- `UGoldenFruitSpeechSubsystem` 管理 `whisper-server.exe`、`/health`、麦克风、WAV 转码、HTTP 请求与错误；只关闭本游戏创建的进程。
- 服务绑定 `127.0.0.1:8081`，使用 CPU 4 线程、`small` 多语言 Q5_1 模型。Gemma 继续使用原来的 `127.0.0.1:8080`。8081 被其他进程占用时拒绝接管。
- UE 采集默认设备 float PCM，混为单声道，在后台线程转换为 16 kHz / PCM16 WAV，以 multipart POST 到 `/inference`。提交 `file`、`response_format=json`、`language=zh/en`、`translate=false`、`temperature=0.0`、`temperature_inc=0.0` 与领域词汇 prompt。
- 识别完成广播 `OnTranscript`；Station 将文字显示在原有 3D 平板，并通过 `SubmitQuestion` 走已有聊天接口 `/v1/chat/completions`，继续发送动态 `grammar` 字段并校验返回值。
- `IA_SpiritVoice` 是 Axis1D，Down 阈值 0.55。`IMC_SpiritVoice` 包含 Xbox、Oculus、Vive、Valve Index、Mixed Reality、PICO 左扳机轴映射。Started 录音，Completed 发送，Canceled 取消。
- **OpenXR 需要持久资源预注册。** 两个资源在 `/Game/GoldenFruit/Input`；`DefaultInput.ini` 的 `DefaultMappingContexts` 注册 IMC，优先级 100，`bAddImmediately=False`。Station 显示平板时为本地玩家启用它，EndPlay 移除。不可只在 BeginPlay 创建临时 Mapping Context，否则 OpenXR 启动时无法建立该动作。
- `DefaultGame.ini` 的 `DirectoriesToAlwaysCook` 包含 `/Game/GoldenFruit/Input`，保证输入资源被 cook。
- UE 5.9 WASAPI 要求停止前检查 `IsCapturingAudio()`；不要在松开和 EndPlay 重复停止已停的流。
- `TranscribeWavFile` 是可选诊断入口，可重放保存的 WAV，使用同一个识别／问答流程。平时麦克风录音不保存到磁盘。

Whisper 文件位于插件的 `ThirdParty/Whisper`：

```text
Whisper/
  manifest.json
  server/whisper-server.exe
  server/whisper.dll, ggml*.dll
  server/msvcp140.dll, vcruntime140.dll, vcruntime140_1.dll
  server/LICENSE-whisper.cpp.txt
  models/ggml-small-q5_1.bin
  models/LICENSE-Whisper-model.txt
```

运行程序来自 [whisper.cpp 官方 b5907 Windows CPU 发布包](https://github.com/ggml-org/whisper.cpp/releases/tag/b5907) 的 `whisper-bin-x64.zip`。模型来自 [ggml-small-q5_1.bin](https://huggingface.co/ggerganov/whisper.cpp/resolve/main/ggml-small-q5_1.bin)，190,085,487 字节，SHA-256：

```text
AE85E4A935D7A567BD102FE55AFC16BB595BDB618E11B2FC7591BC08120411BB
```

模型对应的 `.gitattributes` 已配置 Git LFS；备份到 Git 时需一起保存代码、两个输入资源、Config 和 Whisper 运行文件。恢复仓库后执行 `git lfs pull`。Gemma 的大文件恢复仍按原有 `Restore-LocalLLM.ps1`。

重新编译（先关闭编辑器；把引擎安装路径替换为实际位置）：

```powershell
& 'D:\Epic Games\UE_5.9\Engine\Build\BatchFiles\Build.bat' VRTemplateEditor Win64 Development '-Project=E:\UE Projects\VRTemplate 5.9\VRTemplate.uproject' -WaitMutex -NoHotReload
```

`GoldenFruitDialogue.Build.cs` 将 Whisper exe、DLL、模型和许可证作为 NonUFS RuntimeDependencies 自动加入 Win64 打包。运行时使用项目插件目录的相对路径；不要将模型放入 pak。复制打包游戏时保留完整输出目录结构。

### 验证记录（2026-11-24）

- UE 5.9 Editor 与 Win64 Development 编译通过（后续最终复核结果见交付说明）。
- 游戏自动启动 Whisper（约 0.8 秒 ready）与 Gemma（约 3.7 秒 ready）。
- 合成中文测试录音经 UE 内的 Whisper 请求、自动提交、Gemma 回答到平板全链路通过。ASR 约 2.3 秒，回答约 3.1 秒，`intent=gate_hint` 通过 UE 校验；回复“上层平台拉开关。”。识别文字存在个别用字错误，仍需真人测试准确率。
- 模拟左扳机动作触发默认 Realtek 麦克风，录音约 0.9 秒，成功转码、识别并收到通过校验的回答。此项证明事件／音频通路，不代表真人内容正确。
- V 中文打字、Enter 发送、V 返回已通过，日志 `world paused=no`，没有启动录音。
- Win64 构建 receipt 已包含全部 Whisper payload。
- 发现并修复了重复停止 WASAPI 录音的问题，需复核连续录音及结束 Play。
- 仍需实测：实体 Xbox LT + 真人语音、真实 VR 头显／左扳机、更新后的打包游戏和另一台电脑。现有历史打包目录不会因编辑源项目而自动更新。

## English

This prototype targets **Unreal Engine 5.9 / Windows Win64**, including PC VR through OpenXR. It adds local speech-to-text in front of the existing Gemma dialogue pipeline. Dynamic GBNF generation and UE `intent` / `reply` validation remain in use; no NPC TTS was added.

**Controls:** hold Xbox LT or the VR left trigger while speaking, then release to recognize and automatically submit. A recording is limited to 20 seconds. **V enters typing, Esc returns to gameplay**, and Enter sends typed text. While typing, v / V are ordinary letters and do not close the tablet. The world continues running. Click the game viewport first to focus it.

Audio comes from the **Windows default recording device**. Select the headset microphone as the default Windows input when using VR. The tablet reports loading, recording, recognition, translation and failure states. English is the default; the tablet's 中文 button selects Chinese recognition and dialogue, and its English button switches back. A new Play session starts in English. Keyboard input remains available when voice input fails.

`UGoldenFruitSpeechSubsystem` starts a hidden, owned CPU `whisper-server.exe` on `127.0.0.1:8081`, asynchronously checks `/health`, captures the microphone with UE AudioCapture, converts to 16 kHz mono PCM16 WAV on a worker thread, and posts multipart audio to `/inference`. The transcript feeds the original `/v1/chat/completions` request and grammar validation. Shutdown stops only the owned service. Port 8080 remains Gemma's endpoint.

Persistent assets `IA_SpiritVoice` (Axis1D, Down threshold 0.55) and `IMC_SpiritVoice` live under `/Game/GoldenFruit/Input`. Register the IMC in Enhanced Input `DefaultMappingContexts` **before OpenXR builds its action sets**, then enable it for the local player at priority 100 in the Station. A context created only at BeginPlay can work on Xbox yet fail in OpenXR. The packaging config explicitly cooks the input directory.

The plugin's `ThirdParty/Whisper` directory contains the official b5907 CPU distribution, its DLLs and app-local VC runtime, multilingual `ggml-small-q5_1.bin`, licenses and a source/hash manifest. Sources and the exact model SHA-256 are listed above. The model uses Git LFS. `Build.cs` stages these files as NonUFS runtime dependencies for Win64; the game resolves them relative to its project plugin directory. Copy the entire packaged folder when moving computers. Android standalone headset deployment is outside this prototype.

Build the `VRTemplateEditor Win64 Development` target using UE 5.9 after closing the editor. The command above uses this machine's engine and project paths. Restore Gemma as described in the existing LLM reproduction guide.

Validation used a synthetic Chinese WAV through the full UE recognition-to-dialogue pipeline, simulated trigger events with the real default microphone, and keyboard Chinese typing. Actual speech with the physical Xbox controller, a real VR headset, and a newly packaged build on another computer still require validation. Earlier packaged executables do not update automatically.
