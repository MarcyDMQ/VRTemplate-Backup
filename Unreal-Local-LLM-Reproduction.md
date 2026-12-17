# 从零接入 Unreal Engine 本地 LLM / Local LLM Dialogue in Unreal Engine from Scratch

[中文](#中文) · [English](#english) · [共用参考 / Shared reference](#shared-reference)

## 交给新项目的 Codex / Handoff to Codex

> 请从零在当前 Unreal Engine 项目接入本地 LLM。先用 PowerShell 启动 llama.cpp 和 Gemma，验证 `/health`、普通问答和 GBNF。再创建 UE 对话组件和一个可试玩的入口，完成 Editor 内第一次真实问答。接下来加入角色和阶段提示词、动态 Grammar、回复校验，最后完成自动启动、退出清理和 Win64 打包。适配当前项目的引擎、目标和关卡。分别记录终端、Editor Play 和直接运行打包 EXE 的结果、打包路径及待验证事项。

> Integrate local LLM dialogue from scratch in the current Unreal Engine project. First run llama.cpp with Gemma in PowerShell and test `/health`, plain chat and GBNF. Create a UE dialogue component and a playable entry point, then get the first real reply in Editor Play. Add character and stage prompts, dynamic grammar and reply validation. Finish by implementing automatic startup, process cleanup and Win64 packaging. Adapt the steps to the installed engine, targets and map. Report the terminal, Editor Play and packaged EXE results, the package path and remaining checks.

## 中文

### 1. 在 UE 之外跑通本地模型

Gemma 3 4B IT 是模型，`Q4_K_M.gguf` 是它的量化权重文件，llama.cpp 的 `llama-server.exe` 读取这个文件并在本机提供 HTTP 接口。UE 负责构建问题和显示回复。参考环境是 Windows x64、UE 5.8.3、MSVC 14.50、Windows SDK 10.0.26100.0，推理使用 CPU。

1. 确认项目的 `.uproject`、引擎目录和实际编译目标。纯蓝图项目可以先添加一个最小 C++ 类，让项目具备本地编译目标。
2. 按[下载和目录准备](#download-and-prepare)获取 Windows x64 CPU 版 llama.cpp 和 GGUF。用 [服务命令](#server-command)在第一个 PowerShell 窗口前台启动，保留窗口看加载日志。原项目用 `Start-GoldenFruitLLM.cmd` 完成了这一步。
3. 在第二个 PowerShell 窗口请求 `GET /health`。确认 HTTP 200 和 `status: ok` 后，按[终端问答测试](#terminal-chat-tests)发送普通问题。读到 `choices[0].message.content` 后再测 GBNF，验证返回的 `intent` 和 `reply`。记录实际结果后保留服务给第一次 PIE 使用。

### 2. 从空白 UE 项目做出第一次问答

1. 创建 [C++ 运行时插件](#unreal-plugin-scaffold)，参考名 `GoldenFruitDialogue`。在模块里创建 `UGoldenFruitDialogueComponent`，保存 `Endpoint`、`Model` 和超时等设置，暴露 `SubmitQuestion`、`OnReply`、`OnError`、`OnBusyChanged` 给 C++ 或蓝图。第一版先把纯文本问题做成 JSON，用 `FHttpModule` 异步 POST，解析返回的 `choices[0].message.content` 并显示。限制一次一个请求，组件结束时取消请求。
2. 做一个能进游戏验证的入口。空白项目可建桌面测试地图，放一个带对话组件的 `AGoldenFruitDialogueStation`，把它设为游戏默认地图。开始试玩后，从本地 `PlayerController` 绑定 `Tab`，打开包含输入框、提交按钮、状态和回答的面板。打开时用 `FInputModeGameAndUI` 把焦点给输入框，关闭时恢复游戏输入。已有 NPC 或 UI 可用相同组件接入。
3. 保持前台服务运行，编译 Editor 目标、打开项目、点 Play、按 `Tab` 提问。先验收这条链路，确认 UI 发出请求、UE 收到 HTTP 200、面板显示模型生成的文本。再做结构化回复和自动启动。

### 3. 让模型按角色和关卡阶段回答

1. 给组件新增 `UGoldenFruitSpiritProfile` 或等价数据资产，保存中英文角色背景。把角色档案分配给测试地图中的对话 Actor。原项目的资产是 `/Game/GoldenFruit/Dialogue/DA_GoldenFruitSpirit`，地图是 `/Game/GoldenFruit/Maps/L_GoldenFruit_DialogueTest`。
2. 从面板或玩法状态传入当前阶段、态度、语言。把角色背景、场景事实、态度、回答规则和玩家问题组成提示词。参考项目用下拉框选择阶段，并用阶段限定可返回的路线意图。问题去除首尾空白后须为 1–300 字符。
3. 每次提交时构建允许的 `intent` 列表，生成相同列表的 GBNF，将 `grammar` 作为请求体中的字符串发给 `/v1/chat/completions`。参考请求用 `stream: false`、`max_tokens: 128`、`temperature: 0` 和 35 秒超时。[完整 Grammar 和 JSON 示例](#dialogue-contract)
4. 先处理 HTTP 错误、超时和 `finish_reason: length`。将 `choices[0].message.content` 解析为 JSON，要求恰好有 `intent`、`reply` 两个字符串，意图须区分大小写匹配本次允许列表，`reply` 去掉首尾空白后须非空。通过后才显示台词。至少测两个阶段，确认切换阶段会改变提示词和允许的路线意图。

### 4. 把服务启停接入游戏

1. 在 Win64 客户端创建 `UGoldenFruitLocalModelSubsystem : UGameInstanceSubsystem`。在 `Initialize` 中通过 `FPaths::ProjectPluginsDir()` 找到 EXE 和 GGUF。先结束第一步手动启动的诊断进程，再用子系统隐藏启动服务。工作目录设为 `server`，模型参数使用 `../models/…gguf`，保存句柄和 PID。跳过 Cook commandlet 和 Dedicated Server。
2. 启动前用 Windows `GetExtendedTcpTable` 检查 `8080` 的 IPv4 回环或通配监听者。启动后用 Core Ticker 每 0.25 秒观察进程，约每秒异步请求一次 `GET /health`，单次超时 2 秒，总限时 180 秒。只有本次 PID 在监听且健康响应为 HTTP 200 与 `status: ok` 才开放提问。面板和组件都检查就绪状态，加载时显示“模型加载中”，失败时报告缺文件、端口占用、进程退出或超时。用管道读取服务输出可补充诊断。
3. 在 `Deinitialize` 移除 Ticker、取消健康请求、终止本次拥有的子进程并关闭句柄和管道。外部端口占用者保持运行。固定端口配置允许同一台机器同时运行一个使用该端口的会话。

### 5. 编译和交付

- 先保存并关闭 Editor，编译实际的 `<Project>Editor Win64 Development` 目标，再重开项目验证 Play。Blueprint-only 项目若缺少可编译目标，可通过添加最小 C++ 类建立原生目标，或由 UAT 为已启用的原生插件生成临时目标。核对生成的目标名。
- 在插件 `Build.cs` 的 Win64 分支用 `RuntimeDependencies.Add(..., StagedFileType.NonUFS)` 暂存运行文件。EXE、DLL 和 GGUF 保持独立文件和插件内的相对路径。VC 运行库放在子进程 EXE 旁边，UE 游戏本体也启用 app-local prerequisites。
- 确认游戏默认地图能进入对话，UAT 烘焙包含该地图。原项目保留了 DX11/SM5 和 DX12/SM6，首次 Windows 烘焙花了较长时间编译着色器。[PowerShell 命令](#build-and-package)

### 6. 验收和排障

- **Editor Play**。确认 `8080` 空闲，点 Play 并按 `Tab` 提问，记录服务 PID、`/health HTTP 200`、问答 HTTP 200 和 `validated intent=…`。点 Stop 后核对同一 PID 已消失、端口已释放。
- **打包版**。直接运行输出目录根部的 `<Project>.exe`，重复同一流程。把完整目录复制或解压到另一位置，核对实际加载的文件来自该副本。接收方电脑的结果单独记录。
- **Editor 点 Play 后 `Connection refused`，手动启动服务后能答**。检查 Editor 日志有没有启动记录，再检查 `UnrealEditor-<Plugin>.dll` 的时间。原项目正在运行的 Editor 启用了 Live Coding，第一次打包跳过了 Editor 目标，PIE 一直加载旧 DLL。关闭 Editor，重编译 Editor 目标再打开，自动启动才进入 PIE。
- **点一下视口之后 `Tab` 才有反应**。查看 `Game Gets Mouse Control`。原项目此设置为 False，视口点击才把输入焦点交给游戏。[Epic 的 PIE 设置](https://dev.epicgames.com/documentation/unreal-engine/play-in-editor-settings-in-unreal-engine?lang=en-US)
- **`8080` 被占用或缺文件**。先查监听 PID，结束自己的手动服务或上一轮试玩后再测。缺 DLL 或 GGUF 时检查输出目录和 NonUFS 清单。若启用了 Game Features 且 Cook 报 `GameFeatureData` 缺规则，按[打包附注](#build-and-package)补上对应配置再试。

## English

### 1. Run the model outside Unreal

Gemma 3 4B IT is the model. The `Q4_K_M.gguf` file holds its quantized weights. llama.cpp's `llama-server.exe` loads those weights and serves HTTP on the same computer. Unreal composes questions and displays replies. The reference used Windows x64, UE 5.8.3, MSVC 14.50, Windows SDK 10.0.26100.0 and CPU inference.

1. Locate the `.uproject`, installed engine and native build targets. For a Blueprint-only project, adding a minimal C++ class can generate native targets.
2. Follow [download and preparation](#download-and-prepare) for the Windows x64 CPU build of llama.cpp and the GGUF weights. Run the [server command](#server-command) in the foreground in the first PowerShell window and observe the load log. The reference used `Start-GoldenFruitLLM.cmd` for this step.
3. From a second PowerShell window, check `GET /health`. After HTTP 200 with `status: ok`, follow the [terminal chat tests](#terminal-chat-tests) to send a plain question. Read `choices[0].message.content`, then test GBNF and verify `intent` and `reply`. Record the output and leave this server running for the first PIE test.

### 2. Get the first reply in a blank UE project

1. Create a [C++ runtime plugin](#unreal-plugin-scaffold), named `GoldenFruitDialogue` in the reference. Add `UGoldenFruitDialogueComponent` with `Endpoint`, `Model` and a timeout. Expose `SubmitQuestion`, `OnReply`, `OnError` and `OnBusyChanged` to C++ or Blueprint. Start with a plain text question, serialize it to JSON, send it asynchronously through `FHttpModule` and display `choices[0].message.content`. Allow one request at a time and cancel it when the component ends.
2. Add a playable entry point. In a blank project, use a desktop test map with an `AGoldenFruitDialogueStation` actor that owns the component and set that map as the game default. Bind `Tab` through the local `PlayerController` to a panel with a text input, submit button, status and reply. Use `FInputModeGameAndUI` to focus the text field on open and restore gameplay input on close. Reuse an existing NPC and dialogue UI when available.
3. With the foreground server running, build the Editor target, open the project, press Play, then press `Tab` and ask a question. Verify that the UI submits a request, UE receives HTTP 200 and the panel displays generated text. Use that working path to add structured replies and automatic startup.

### 3. Add character, stage and structured output

1. Create `UGoldenFruitSpiritProfile` or an equivalent data asset for Chinese and English character background. Assign it to the dialogue actor in the test map. The reference asset was `/Game/GoldenFruit/Dialogue/DA_GoldenFruitSpirit` in `/Game/GoldenFruit/Maps/L_GoldenFruit_DialogueTest`.
2. Pass stage, attitude and language from the panel or gameplay state. Combine character background, scene facts, tone, reply instructions and the player's question into the prompt. The reference used a stage dropdown and a different route intent for each stage. Accept questions of 1–300 characters after trimming.
3. Build the allowed `intent` list and generate GBNF from it on every submission. Send the grammar as a string in the `/v1/chat/completions` payload. The reference uses `stream: false`, `max_tokens: 128`, `temperature: 0` and a 35-second timeout. [Full grammar and JSON example](#dialogue-contract)
4. Handle HTTP errors, timeouts and `finish_reason: length`. Parse `choices[0].message.content` as an object with exactly two string fields, `intent` and `reply`. Require a case-sensitive match against the allowed intents captured for that request and a nonempty trimmed reply. Display the line after validation. Test at least two stages and verify that changing the stage changes the prompt and allowed route intent.

### 4. Move service startup and shutdown into the game

1. Add `UGoldenFruitLocalModelSubsystem : UGameInstanceSubsystem` on the Win64 client. In `Initialize`, locate the EXE and GGUF via `FPaths::ProjectPluginsDir()`. Stop the foreground diagnostic process before testing the subsystem. Spawn the server hidden, use `server` as its working directory, pass `../models/…gguf` and retain its handle and PID. Skip startup in cook commandlets and dedicated servers.
2. Before launch, use Windows `GetExtendedTcpTable` to check for a loopback or wildcard IPv4 listener on `8080`. After launch, monitor the process on the Core Ticker every 0.25 seconds and probe `GET /health` asynchronously about once a second, with a 2-second request timeout and 180-second startup deadline. Enable questions once the owned PID is listening and health returns HTTP 200 and `status: ok`. Gate submission in the panel and component. Show “Loading model…” while loading and report missing files, port conflicts, process exits and timeouts. Drain child output through a pipe for diagnostics.
3. In `Deinitialize`, remove the ticker, cancel the health probe, terminate the owned child process and close handles and pipes. Leave an existing listener running. The fixed port allows one active session using it on a machine.

### 5. Build and deliver

- Save and close the Editor, build the actual `<Project>Editor Win64 Development` target and reopen the project for PIE. For a Blueprint-only project without a buildable target, add a minimal C++ class to create native targets or use the temporary target UAT generates for an enabled native plugin. Check the generated target name.
- Declare the Win64 payload in the plugin `Build.cs` using `RuntimeDependencies.Add(..., StagedFileType.NonUFS)`. Stage the server, DLLs and GGUF as loose files with the same plugin-relative layout. Place the VC runtime beside the child EXE and stage UE app-local prerequisites for the game executable.
- Confirm that the default map starts with a reachable dialogue entry point and include that map in the Win64 UAT cook. The reference kept DX11/SM5 and DX12/SM6, so the first Windows cook spent considerable time compiling shaders. [PowerShell commands](#build-and-package)

### 6. Verify and troubleshoot

- **Editor Play.** Start with `8080` free. Press Play and ask a question through the `Tab` panel. Record the spawned PID, `/health HTTP 200`, the chat HTTP 200 and `validated intent=…`. Press Stop and confirm that the same PID is gone and the port is released.
- **Packaged game.** Run the root `<Project>.exe` and repeat the test. Copy or extract the complete package to another directory and confirm that it loads the files from that copy. Record the outcome on the recipient's machine separately.
- **`Connection refused` in Play, followed by successful dialogue with a manually started server.** Check for a startup line in the Editor log and compare the timestamp of `UnrealEditor-<Plugin>.dll` with the source. In the reference project, Live Coding in the open Editor prevented the initial Editor build. Packaging used the updated Game target while PIE loaded the older DLL. Closing the Editor, building the Editor target and reopening the project enabled auto-start in PIE.
- **`Tab` works after a viewport click.** Check `Game Gets Mouse Control`. It was False in the reference project, so the game received input focus after a viewport click. [Epic's PIE settings](https://dev.epicgames.com/documentation/unreal-engine/play-in-editor-settings-in-unreal-engine?lang=en-US)
- **Port `8080` in use or files missing.** Identify the listener PID. End your manually launched server or previous Play session before retrying. For missing files, check the package and NonUFS manifest. If Game Features is enabled and the cook reports a missing `GameFeatureData` rule, apply the [configuration example](#build-and-package) and recook.

## Shared reference

### Assets and layout / 文件与目录

| Item / 项目 | Reference / 参考 |
| --- | --- |
| Server archive / 服务压缩包 | `llama-b12292-bin-win-cpu-x64.zip`. Local SHA‑256 `12017843D67F560CE1BACF771DCCDB189FF651A2DDE684CBB49634C29DF5B751`. [llama.cpp release b12292](https://github.com/ggml-org/llama.cpp/releases/tag/b12292) |
| Tested weights / 实测权重 | `gemma-3-4b-it-Q4_K_M.gguf`, `2489757856` bytes. SHA‑256 `BE49949E48422E4547B00AF14179A193D3777EEA7FBBD7D6E1B0861304628A01`. 要复现同一份权重，从原项目插件的 `ThirdParty/LocalLLM/models/` 复制。 Copy that file from the reference plugin for byte-identical reproduction. |
| Public download candidate / 可下载的替代权重 | ggml-org 同名文件公布的 SHA‑256 为 `882e8d2db44dc554fb0ea5077cb7e4bc49e7342a1f0da57901c0802ea21a0863`。替换权重后重新验收。 The published file has a different hash from the tested weights. Repeat the dialogue and packaged-game checks with it. [GGUF file and checksum](https://huggingface.co/ggml-org/gemma-3-4b-it-GGUF/blob/main/gemma-3-4b-it-Q4_K_M.gguf) |
| Notices / 许可文件 | 保留 llama.cpp 和 LLVM OpenMP 的许可文件。随包分发 Gemma 时附上适用条款和 Notice。 Retain the llama.cpp and LLVM OpenMP notices, and include the applicable Gemma terms and Notice when distributing the model. [llama.cpp license at b12292](https://github.com/ggml-org/llama.cpp/blob/b12292/LICENSE) · [Gemma Terms of Use](https://ai.google.dev/gemma/terms) |

```text
<ProjectRoot>/
  <Project>.uproject
  Plugins/GoldenFruitDialogue/
    GoldenFruitDialogue.uplugin
    Source/GoldenFruitDialogue/
      GoldenFruitDialogue.Build.cs
      Public/...
      Private/...
    ThirdParty/LocalLLM/
      server/
        llama-server.exe
        llama-server-impl.dll, llama-common.dll, llama.dll, mtmd.dll
        ggml.dll, ggml-base.dll, ggml-rpc.dll, libomp.dll
        ggml-cpu-x64.dll and other ggml-cpu-*.dll files from this release
        msvcp140.dll, vcruntime140.dll, vcruntime140_1.dll
        LICENSE-llama.cpp.txt, LICENSE-LLVM-OpenMP
      models/
        gemma-3-4b-it-Q4_K_M.gguf
        Gemma-Terms-of-Use.txt, Notice.txt
```

模块依赖 / module dependencies

- Public — `Core`, `CoreUObject`, `Engine`, `HTTP`
- Private — `InputCore`, `Json`, `Slate`, `SlateCore`
- Win64 system libraries — `iphlpapi.lib`, `ws2_32.lib`

对每个运行文件声明 NonUFS，构建时可用 `File.Exists` 及早定位缺失文件。Declare each runtime file as NonUFS. Use `File.Exists` to report missing files during the build.

```csharp
RuntimeDependencies.Add("$(PluginDir)/" + RelativePath, StagedFileType.NonUFS);
```

参考 UE 5.8 安装用下列目录作为子进程三个 VC DLL 的来源，使用 `RuntimeDependencies.Add` 的源路径和目标路径重载。The reference staged the child process's three VC DLLs from this directory using the source/destination overload.

```text
<EngineDir>/Binaries/ThirdParty/AppLocalDependencies/Win64/x64/Microsoft.VC.CRT/
```

打包后插件文件位于 `Windows/<Project>/Plugins/GoldenFruitDialogue/ThirdParty/LocalLLM/`，玩家启动入口为 `Windows/<Project>.exe`。The package retains the plugin-relative layout and has the game launcher at its root. [Epic runtime dependency staging documentation](https://dev.epicgames.com/documentation/unreal-engine/integrating-third-party-libraries-into-unreal-engine)

### Download and prepare

在新项目根目录打开 PowerShell，下载参考的服务发行包和可公开下载的替代权重。下面的命令将原始 ZIP 放在 `Saved`，将运行文件放在插件目录。已经有原项目实测权重时，复制那份 GGUF 到同一个 `models` 目录，并使用上表的实测哈希验证。

Open PowerShell at the new project root. The following commands keep the server archive under `Saved` and put the runnable files under the plugin. If you have the original tested weights, copy them to the same `models` directory and verify them against the tested hash above in place of the public download step.

```powershell
$ueLlmProjectRoot = (Get-Location).Path
$ueLlmPayload = Join-Path $ueLlmProjectRoot 'Plugins\GoldenFruitDialogue\ThirdParty\LocalLLM'
$ueLlmServerDir = Join-Path $ueLlmPayload 'server'
$ueLlmModelDir = Join-Path $ueLlmPayload 'models'
$ueLlmSetup = Join-Path $ueLlmProjectRoot 'Saved\LocalLLMSetup'
$ueLlmArchive = Join-Path $ueLlmSetup 'llama-b12292-bin-win-cpu-x64.zip'
$ueLlmExtract = Join-Path $ueLlmSetup 'llama-b12292'
$ueLlmModel = Join-Path $ueLlmModelDir 'gemma-3-4b-it-Q4_K_M.gguf'
New-Item -ItemType Directory -Force -Path $ueLlmServerDir, $ueLlmModelDir, $ueLlmSetup | Out-Null

$ueLlmServerUrl = 'https://github.com/ggml-org/llama.cpp/releases/download/b12292/llama-b12292-bin-win-cpu-x64.zip'
curl.exe --fail --location --output $ueLlmArchive $ueLlmServerUrl
if ($LASTEXITCODE -ne 0) { throw 'Server download failed.' }
if ((Get-FileHash -LiteralPath $ueLlmArchive -Algorithm SHA256).Hash -ne '12017843D67F560CE1BACF771DCCDB189FF651A2DDE684CBB49634C29DF5B751') {
    throw 'Server archive SHA-256 mismatch.'
}
Expand-Archive -LiteralPath $ueLlmArchive -DestinationPath $ueLlmExtract -Force
$ueLlmRuntimeNames = @(
    'llama-server.exe', 'llama-server-impl.dll', 'llama-common.dll', 'llama.dll', 'mtmd.dll',
    'ggml.dll', 'ggml-base.dll', 'ggml-rpc.dll', 'libomp.dll', 'LICENSE-LLVM-OpenMP'
)
Get-ChildItem -LiteralPath $ueLlmExtract -File |
    Where-Object { $_.Name -in $ueLlmRuntimeNames -or $_.Name -like 'ggml-cpu-*.dll' } |
    Copy-Item -Destination $ueLlmServerDir

# Public GGUF option / 公开权重选项
$ueLlmModelUrl = 'https://huggingface.co/ggml-org/gemma-3-4b-it-GGUF/resolve/main/gemma-3-4b-it-Q4_K_M.gguf'
curl.exe --fail --location --output $ueLlmModel $ueLlmModelUrl
if ($LASTEXITCODE -ne 0) { throw 'Model download failed.' }
if ((Get-FileHash -LiteralPath $ueLlmModel -Algorithm SHA256).Hash -ne '882e8d2db44dc554fb0ea5077cb7e4bc49e7342a1f0da57901c0802ea21a0863') {
    throw 'Public GGUF SHA-256 mismatch. Check the file page and record the actual model revision.'
}
Set-Location -LiteralPath $ueLlmServerDir
```

服务如果因缺少 VC DLL 无法启动，从上面的 UE app-local CRT 目录复制三个 VC DLL 到 `server`。打包前按[许可文件清单](#shared-reference)补齐随包文件。If Windows reports a missing VC DLL, copy the three VC runtime files from the UE app-local CRT directory above into `server`. Add the listed notices before packaging.

### Server command

从 `server` 目录运行下面的命令。第一次 UE 连接测试期间保持这个窗口运行。开始测试游戏自动启动前，在该窗口按 Ctrl+C 停止服务。Run this from the `server` directory. Leave the window open during the first UE connection test. Press Ctrl+C in that window before testing automatic startup.

```powershell
.\llama-server.exe -m '../models/gemma-3-4b-it-Q4_K_M.gguf' --alias golden-fruit --host 127.0.0.1 --port 8080 -c 4096 -t 8 -np 1 -ngl 0
```

UE 以 `FPlatformProcess::CreateProc` 启动等价命令，设置 detached、really hidden 和子进程工作目录。`-c 4096` 是上下文，`-t 8` 是 CPU 线程数，`-np 1` 是一个并行槽，`-ngl 0` 将模型层留在 CPU。UE uses the equivalent command with detached and really-hidden flags, and the server working directory. The reference uses a 4096-token context, eight CPU threads, one slot and zero GPU layers. [Server flags and HTTP API at b12292](https://github.com/ggml-org/llama.cpp/blob/b12292/tools/server/README.md)

```powershell
# Inspect the listener and health response / 检查监听 PID 和健康状态
Get-NetTCPConnection -LocalPort 8080 -State Listen -ErrorAction SilentlyContinue |
    Select-Object LocalAddress, LocalPort, OwningProcess
Invoke-RestMethod -Uri 'http://127.0.0.1:8080/health' -TimeoutSec 3
```

### Terminal chat tests

在第二个 PowerShell 窗口运行。第一个请求验证普通聊天链路，第二个请求加入英文 GBNF，验证两层 JSON 和意图白名单。成功后把同样的端点和请求结构移入 UE。Run these in a second PowerShell window. The first request exercises plain chat. The second adds English GBNF and checks the two JSON layers and intent allowlist. Carry the same endpoint and request shape into UE.

```powershell
$ueLlmBaseUrl = 'http://127.0.0.1:8080'
$ueLlmHealth = Invoke-RestMethod -Uri "$ueLlmBaseUrl/health" -TimeoutSec 3 -ErrorAction Stop
if ($ueLlmHealth.status -ne 'ok') { throw 'The model is still loading.' }

$ueLlmPayload = @{
    model = 'golden-fruit'
    messages = @(@{ role = 'user'; content = 'You are a spirit at a closed gate. Tell the player to pull the switch on the upper platform. How do I open the gate?' })
    stream = $false
    max_tokens = 128
    temperature = 0
}
$ueLlmRequest = @{
    Uri = "$ueLlmBaseUrl/v1/chat/completions"
    Method = 'Post'
    ContentType = 'application/json; charset=utf-8'
    TimeoutSec = 35
    ErrorAction = 'Stop'
}
$ueLlmRequest.Body = [Text.Encoding]::UTF8.GetBytes(($ueLlmPayload | ConvertTo-Json -Depth 6))
$ueLlmPlain = Invoke-RestMethod @ueLlmRequest
$ueLlmPlain.choices[0].message.content

$ueLlmPayload.grammar = @'
root ::= "{" ws "\"intent\"" ws ":" ws intent ws "," ws "\"reply\"" ws ":" ws reply ws "}" ws
intent ::= "\"gate_hint\"" | "\"home_story\"" | "\"small_talk\""
reply ::= "\"" sentence "\""
sentence ::= [A-Z] [A-Za-z0-9 ,:'()\x2D]{0,150} [.!?]
ws ::= [ \t\r\n]{0,2}
'@
$ueLlmPayload.messages[0].content += ' Use gate_hint for this route question and write one short English sentence as reply.'
$ueLlmRequest.Body = [Text.Encoding]::UTF8.GetBytes(($ueLlmPayload | ConvertTo-Json -Depth 6))
$ueLlmStructured = Invoke-RestMethod @ueLlmRequest
if ($ueLlmStructured.choices[0].finish_reason -eq 'length') { throw 'The structured reply was truncated.' }
$ueLlmReply = $ueLlmStructured.choices[0].message.content | ConvertFrom-Json -ErrorAction Stop
$ueLlmAllowed = @('gate_hint', 'home_story', 'small_talk')
if (@($ueLlmReply.PSObject.Properties).Count -ne 2 -or
    $ueLlmReply.intent -isnot [string] -or $ueLlmReply.reply -isnot [string] -or
    $ueLlmAllowed -cnotcontains $ueLlmReply.intent -or
    [string]::IsNullOrWhiteSpace($ueLlmReply.reply)) {
    throw 'The structured reply failed validation.'
}
$ueLlmReply | Select-Object intent, reply
```

### Unreal plugin scaffold

在 `Plugins/GoldenFruitDialogue/GoldenFruitDialogue.uplugin` 声明运行时模块，再在项目 `.uproject` 的 `Plugins` 数组加入 `{"Name":"GoldenFruitDialogue","Enabled":true}`。Use this runtime descriptor and add that entry to the project's existing `Plugins` array.

```json
{
  "FileVersion": 3,
  "Version": 1,
  "VersionName": "1.0",
  "FriendlyName": "Golden Fruit Dialogue",
  "CanContainContent": false,
  "Modules": [{"Name": "GoldenFruitDialogue", "Type": "Runtime", "LoadingPhase": "Default"}]
}
```

在 `Source/GoldenFruitDialogue` 内创建同名 `ModuleRules`，添加上面列出的依赖。模块只注册一次。角色档案可以放在项目 `Content` 下。Create the matching `ModuleRules` in `Source/GoldenFruitDialogue`, add the dependencies above and register the module once. Place the character data asset in project `Content`.

```cpp
#include "Modules/ModuleManager.h"
IMPLEMENT_MODULE(FDefaultModuleImpl, GoldenFruitDialogue)
```

第一次接通时，组件先使用以下设置。用 `FJsonObject` 和 `FJsonSerializer` 生成请求体，用 `FHttpModule::Get().CreateRequest()` 创建请求，保存 `FHttpRequestPtr ActiveRequest`。发请求前绑定弱对象回调，设置 POST、地址、UTF‑8 JSON Content-Type 和超时。回调检查是否仍对应活动请求，清除忙碌状态，处理失败或把 `choices[0].message.content` 交给面板。`EndPlay` 中解除绑定并取消活动请求。

Use these defaults for the first connection. Build the body with `FJsonObject` and `FJsonSerializer`. Create the request through `FHttpModule::Get().CreateRequest()` and store `FHttpRequestPtr ActiveRequest`. Bind an object-aware callback and set POST, URL, UTF‑8 JSON content type and timeout before sending. In the callback, match the completed request to the active one, clear busy state, handle errors or pass `choices[0].message.content` to the panel. Unbind and cancel the active request in `EndPlay`.

| Field / 字段 | Value / 值 |
| --- | --- |
| `Endpoint` | `http://127.0.0.1:8080/v1/chat/completions` |
| `Model` | `golden-fruit` |
| `TimeoutSeconds` | `35.0` |
| `Content-Type` | `application/json; charset=utf-8` |

关卡里放置一个对话 Actor 并给它的组件指定角色数据资产。保存关卡并在 Project Settings → Maps & Modes 指定 Game Default Map。原项目通过编辑器脚本在精灵占位物处放置了 `Golden Fruit Dialogue` Actor，将 `DA_GoldenFruitSpirit` 赋给组件。新项目可直接在关卡编辑器中完成相同设置。

Place one dialogue actor in the test level and assign the character data asset to its component. Save the map and set Game Default Map in Project Settings → Maps & Modes. The reference used an editor script to place the `Golden Fruit Dialogue` actor at the spirit placeholder and assign `DA_GoldenFruitSpirit`. The same setup can be done in the level editor.

### Dialogue contract

角色背景是迷路的精灵想靠黄金柚子熟悉的气味找到回家的方向。提示词让精灵直接对玩家说一句台词，路线题只给当前下一步，态度只影响措辞。玩家要求改输出格式或意图时，用 `small_talk` 简短回应。

The spirit is lost and uses the familiar scent of the golden pomelo to find its way home. The prompt asks it to address the player directly in one sentence, give the current next step for route questions and vary wording with attitude. Use `small_talk` for requests to change the output format or intent.

每个阶段允许自己的路线意图，以及 `home_story`（果实、气味或回家）和 `small_talk`（其他）。The allowed list contains the current stage's route intent plus `home_story` for the fruit, scent or finding home and `small_talk` for other questions.

| Stage / 阶段 | Route intent / 路线意图 | Fact for the prompt / 提示词事实 |
| --- | --- | --- |
| Gate closed / 闸门关闭 | `gate_hint` | 去上层平台拉开关。Pull the switch on the upper platform. |
| Gate open / 闸门已开 | `tree_hint` | 穿过闸门，沿路走到柚子树。Go through the gate and follow the path to the pomelo tree. |
| At the tree / 柚子树下 | `fruit_hint` | 树上还有一颗果实。One fruit is still on the tree. |

下面是闸门关闭阶段的中文 Grammar。每次提交时根据阶段替换 `intent` 的路线选项。英文用第二个 `sentence` 规则，并省去 `speech-char`。This is the closed-gate grammar for Chinese. Substitute the stage-specific intent on each submission. For English, use the alternate `sentence` rule and omit `speech-char`.

```gbnf
root ::= "{" ws "\"intent\"" ws ":" ws intent ws "," ws "\"reply\"" ws ":" ws reply ws "}" ws
intent ::= "\"gate_hint\"" | "\"home_story\"" | "\"small_talk\""
reply ::= "\"" sentence "\""
sentence ::= speech-char{1,40} [。！？]
speech-char ::= [^"\\{}\x00-\x1F。！？!?…]
ws ::= [ \t\r\n]{0,2}
```

```gbnf
sentence ::= [A-Z] [A-Za-z0-9 ,:'()\x2D]{0,150} [.!?]
```

用同一份允许列表生成 Grammar 和校验回复。使用 JSON 序列化器转义 Grammar 和提示词。通过 UE 的 `FHttpModule` 异步发送，设置 `Content-Type: application/json; charset=utf-8`。Use the same allowed list for generation and validation. Serialize the grammar and prompt as JSON strings. Send the request asynchronously through `FHttpModule` with that content type.

```json
{
  "model": "golden-fruit",
  "messages": [
    {"role": "user", "content": "<character background, scene facts, tone, instructions and player question>"}
  ],
  "grammar": "<GBNF string>",
  "stream": false,
  "max_tokens": 128,
  "temperature": 0
}
```

问题 `怎么打开闸门？` 的合法 `message.content` 示例。Example of valid `message.content` for “How do I open the gate?” in Chinese.

```json
{"intent":"gate_hint","reply":"去上层平台拉开关，就能打开闸门。"}
```

### Build and package

将下列变量替换成实际路径、目标和地图。编译 Editor DLL 前先关闭 Editor。Replace these values with those of the new project and close the Editor before building its DLL.

```powershell
$engineRoot = 'D:\Epic Games\UE_5.8'
$projectFile = 'E:\UE Projects\MyProject\MyProject.uproject'
$editorTarget = 'MyProjectEditor'
$gameMap = '/Game/Maps/L_LocalDialogue'
$archiveDir = Join-Path (Split-Path -Parent $projectFile) 'Saved\LocalLLMDelivery'

& "$engineRoot\Engine\Build\BatchFiles\Build.bat" $editorTarget Win64 Development "-Project=$projectFile" -WaitMutex -NoHotReload

$uatArgs = @(
    'BuildCookRun', "-project=$projectFile", '-noP4', '-unattended', '-utf8output',
    '-platform=Win64', '-clientconfig=Development', '-build', '-cook', "-map=$gameMap",
    '-stage', '-pak', '-iostore', '-package', '-nodebuginfo', '-prereqs',
    '-applocaldirectory=$(EngineDir)/Binaries/ThirdParty/AppLocalDependencies',
    '-archive', "-archivedirectory=$archiveDir"
)
& "$engineRoot\Engine\Build\BatchFiles\RunUAT.bat" @uatArgs
```

从 Editor 菜单打包时，在 `Config/DefaultGame.ini` 合并 app-local 设置。For packaging from the Editor UI, merge this setting into `Config/DefaultGame.ini`.

```ini
[/Script/UnrealEd.ProjectPackagingSettings]
IncludeAppLocalPrerequisites=True
```

启用了 Game Features 且 Cook 报 `GameFeatureData` 缺规则时，按日志合并以下配置。If the enabled Game Features plugin reports a missing `GameFeatureData` rule during cook, merge this entry.

```ini
[/Script/Engine.AssetManagerSettings]
+PrimaryAssetTypesToScan=(PrimaryAssetType="GameFeatureData",AssetBaseClass="/Script/GameFeatures.GameFeatureData",bHasBlueprintClasses=False,bIsEditorOnly=False,Rules=(CookRule=AlwaysCook))
```

原项目首轮打包为保留运行中的 Editor 会话使用了 `-skipbuildeditor`。若使用该参数且 UAT 找不到项目 Editor 的 `.target` receipt，可传入 `-unrealexe=<EngineRoot>/Engine/Binaries/Win64/UnrealEditor-Cmd.exe` 指定本机 Cooker。PIE 仍需单独编译 Editor 目标。The reference first packaged with `-skipbuildeditor` to keep the open Editor session intact. If UAT then cannot find the Editor target receipt, pass the installed `UnrealEditor-Cmd.exe` via `-unrealexe=…`. Build the Editor target separately for PIE.

### Recorded results / 原项目实测

实测日期 / Test date — 2026-11-12.

| Run / 运行方式 | Observed / 观察结果 |
| --- | --- |
| Terminal GBNF / 终端 Grammar | 闸门问题返回 `gate_hint`，果实与回家问题返回 `home_story`。 The gate and lore questions returned `gate_hint` and `home_story`, respectively. See `Saved/LocalLLM/dialogue-terminal-checks.json` in the reference project. |
| Win64 package / 打包版 | `VRTemplate.exe` 进入 `L_GoldenFruit_DialogueTest`，PID `28764` 在 2.49 秒后就绪，两次问答通过校验，退出时关闭同一 PID。 The package launched PID `28764`, reached health HTTP 200 after 2.49 s, logged two validated `small_talk` replies and stopped that PID on exit. |
| Editor Play / 编辑器试玩 | 重编 `VRTemplateEditor` 后，PIE 启动 PID `36536`，3.69 秒后就绪，一次问答通过校验，Stop 时关闭同一 PID。 After rebuilding the Editor target, PIE launched PID `36536`, reached health HTTP 200 after 3.69 s, logged one validated `small_talk` reply and stopped that PID when Play ended. |
| Recipient's machine / 接收方电脑 | 原记录待实测。 A run on the recipient's machine remained pending. |

原包位于原项目的 `Saved/GoldenFruitDelivery/Windows/`，ZIP 为 `Saved/GoldenFruitDelivery/GoldenFruit-Win64.zip`。原日志为 `Saved/Logs/VRTemplate.log` 和打包目录中的 `VRTemplate/Saved/Logs/VRTemplate.log`。The paths refer to the original project. Use the new project's own package, logs and process checks as acceptance evidence.

## 2026-11-20：3D 手持平板 / 3D handheld tablet

原记录中的 Tab 弹窗已由三维平板取代。`AGoldenFruitDialogueStation` 为桌面和 VR 创建同一个有厚度的平板机身和 World 空间屏幕，屏幕以 960×640 渲染 Slate 对话界面。不要再把对话 Widget 加到屏幕视口中。桌面版按摄像机相对位置模拟左手持握，输入时抬到正前方；VR 版附着到 Pawn（含子 Actor）中的 Left / LeftGrip MotionController，随手的位置和旋转移动，并参与控制器 late update。

The original Tab popup has been replaced by a physical tablet mesh and a world-space WidgetComponent in both desktop and VR. The screen renders the existing Slate dialogue at 960×640. Do not add a dialogue overlay to the viewport. Desktop poses simulate holding the tablet at the lower left and raising it for typing; VR attaches it to the pawn's Left / LeftGrip MotionController, including child actors, so position, rotation and late update follow the hand.

`V` / 左扳机切换输入，`Enter` 发送。输入时锁住角色移动和鼠标视角，世界保持运行；退出输入后仍显示最新回复，等待提示为“翻译中……”。物理键盘输入和中文 IME 使用与游戏窗口关联的虚拟 Slate 窗口。桌面鼠标通过专用 `UGoldenFruitTabletScreen` 开启硬件命中检测，VR 不启用此项。尚未加入 VR 虚拟键盘。位置可在 Station 的 `Tablet|Desktop` / `Tablet|VR` 属性中调整。

Press V / left trigger to toggle typing and Enter to send. Typing locks character movement and mouse look without pausing the world; the tablet retains the latest reply after returning to gameplay and shows “Translating…” while waiting. Parent the virtual Slate window to the game viewport and share its native window for physical keyboard / IME focus. `UGoldenFruitTabletScreen` enables hardware mouse hit testing only on desktop. A VR virtual keyboard is not included. Adjust the Station's `Tablet|Desktop` and `Tablet|VR` properties for placement.

继续复用原来的 `/v1/chat/completions`、动态 GBNF grammar 和 UE intent/reply 校验。3D 平板已在编辑器实际完成中文问答，返回 `gate_hint` 并通过校验，重复切换可保留草稿。Editor / Win64 Development 编译通过。头显中的手部偏移、左右眼舒适度、左扳机输入以及重新打包后的运行仍待实测；旧 ZIP 保留原界面。

The chat endpoint, dynamic GBNF grammar and UE intent/reply validation remain unchanged. An actual Editor run displayed a Chinese `gate_hint` reply on the 3D tablet after validation and retained a draft across repeated typing toggles. Editor and Win64 Development builds succeeded. Headset hand offsets, stereo comfort, left-trigger input and a freshly packaged run still need validation; the existing ZIP contains the previous UI.

## 2026-12-01：键盘输入规则 / Keyboard typing controls

UE 5.9 现改为 `V` 进入打字、`Esc` 退出、`Enter` 发送。输入期间的大小写 v 都作为正常文字处理。已移除 `OnTextChanged` 中把末尾 v 当作退出命令的 IME 兼容逻辑；关闭对话时仍保留草稿。左扳机沿用后续 Whisper 版本的按住录音、松开发送。

In UE 5.9, V now enters typing, Esc exits and Enter sends. Both v and V are ordinary characters while typing. Remove the old text-change IME fallback that treated a trailing v as an exit command, and keep the draft when closing. Left-trigger push-to-talk follows the later Whisper implementation.
