# VRTemplate · Golden Fruit

这是 Unreal Engine 5.8 的 Golden Fruit 项目备份。仓库包含关卡、蓝图、项目配置、插件源码和本地 LLM 运行文件。

## 从备份恢复

1. 安装 Git LFS，再克隆仓库。在项目根目录打开 PowerShell。
2. 下载 Gemma 权重的 LFS 分片并还原原始 GGUF。脚本会校验完整文件的 SHA‑256。

   ```powershell
   git lfs pull
   powershell -NoProfile -ExecutionPolicy Bypass -File .\Restore-LocalLLM.ps1
   ```

3. 使用 UE 5.8 和 C++ 构建工具编译项目的 Win64 Development Editor 目标，然后打开 `VRTemplate.uproject`。在 Golden Fruit 关卡点 **Play**，平板会显示最近的精灵译文。按 `V` 或左扳机进入输入，`Enter` 发送，再按 `V` 或左扳机恢复游戏操作。

当前使用场景中的 3D 平板：桌面版在左下方模拟手持，VR 版附着左手控制器，屏幕使用 World 空间 WidgetComponent。VR 目前仍使用实体键盘输入，头显实测和新版重新打包尚待完成。

编译和 Win64 交付步骤见[本地 LLM 接入复现记录](Unreal-Local-LLM-Reproduction.md)。构建和编辑器缓存、日志、自动保存及已生成的交付包由本机保存。项目使用插件目录中的权重启动服务。
