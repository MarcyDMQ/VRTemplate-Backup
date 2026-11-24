# VRTemplate · Golden Fruit

这是 Unreal Engine 5.9 的 Golden Fruit 项目。仓库包含关卡、蓝图、项目配置、插件源码和本地模型运行文件。

## 从备份恢复

1. 安装 Git LFS，再克隆仓库。在项目根目录打开 PowerShell。
2. 下载 Gemma 权重的 LFS 分片并还原原始 GGUF。脚本会校验完整文件的 SHA‑256。

   ```powershell
   git lfs pull
   powershell -NoProfile -ExecutionPolicy Bypass -File .\Restore-LocalLLM.ps1
   ```

3. 使用 UE 5.9 和 C++ 构建工具编译项目的 Win64 Development Editor 目标，然后打开 `VRTemplate.uproject`。在 Golden Fruit 关卡点 **Play**，本地 Gemma 和 Whisper 服务自动启动。按 `V` 进入打字，`Enter` 发送，再按 `V` 返回；Xbox LT／VR 左扳机改为按住录音、松开识别并自动发送。

当前使用场景中的 3D 平板：桌面版在左下方模拟手持，VR 版附着左手控制器，屏幕使用 World 空间 WidgetComponent。语音使用 Windows 默认麦克风，支持中文／英文，单次最长 20 秒。使用和复现步骤见 [Whisper 语音输入记录](Whisper-Voice-Input-UE59.md)。实体手柄真人语音、头显和新版打包实测状态以该记录为准。

编译和 Win64 交付步骤见[本地 LLM 接入复现记录](Unreal-Local-LLM-Reproduction.md)。构建和编辑器缓存、日志、自动保存及已生成的交付包由本机保存。项目使用插件目录中的权重启动服务。
