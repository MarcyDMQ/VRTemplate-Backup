# Spirit Manager 开发记录与使用说明

Spirit Manager 是 Golden Fruit 项目的 UE 5.9 编辑器工具。它把已经导入的动画重定向到指定的 Skeletal Mesh，在两个视口中对照源动作与结果，并可将确认后的动画应用为当前 Spirit 的 Idle。

## 开发过程

| 阶段 | 完成的工作 | 项目里的依据 |
| --- | --- | --- |
| Astro 验证 | 先用 Astro 的 Idle 跑通导入、重定向到 `goat0`、预览和写回 Spirit Idle 的流程。面板初版只覆盖这对骨架。 | [Astro 源动画](Content/GoldenFruit/SpiritManager/AstroSource/AS_Astro_Idle.uasset) · [Astro Retargeter](Content/GoldenFruit/SpiritManager/Rigs/RTG_Astro_To_Goat.uasset) · [首版输出](Content/GoldenFruit/SpiritManager/Generated/AS_Goat_Astro_Idle.uasset) |
| 扩展到 Dandy | 通过动画的 Skeleton 查找源模型，再按源、目标网格查找或创建 IK Rig 和 Retargeter，使同一个面板能处理 Dandy 等其他输入。 | [Dandy Retargeter](Content/GoldenFruit/SpiritManager/Rigs/RTG_Dandy_To_goat0.uasset) · [骨架识别与重定向脚本](Content/Python/spirit_retarget.py) |
| 面板内预览和调整 | 加入播放、暂停、逐帧定位和目标骨骼的局部旋转。手臂骨优先显示，实际候选项从目标骨架读取。调整可预览、重置或另存。 | [预览脚本](Content/Python/spirit_preview.py) · [骨骼旋转脚本](Content/Python/spirit_arms.py) |
| 修复预览交互 | 针对切换或重载后出现的模型重影，清理私有预览世界里的遗留 Actor。随后加入鼠标左键左右拖动，让相机以固定高度绕模型转。 | [`PreviewScene` 与视口拖动实现](Content/Python/spirit_preview.py) |
| 中英文切换 | 面板即时更新按钮、状态、预览标题、骨骼选项和帧计数。本机记住语言选择。 | [界面动作和文案](Content/Python/spirit_manager.py) · [语言偏好](Content/Python/spirit_text.py) |
| 双视口和朝向校准 | Dandy 重定向到 goat0 时出现膝盖反弯。把预览改成左右对照，并让源朝向参与 Retarget Pose 的计算。用 180° 校准重新生成后，两侧膝盖在检查帧上恢复前弯。 | [未校准的 Dandy 输出](Content/GoldenFruit/SpiritManager/Generated/AS_Goat_DandyDandy_Dandy_idle.uasset) · [180° 校准输出](Content/GoldenFruit/SpiritManager/Generated/AS_Goat_DandyDandy_Dandy_idle_Yaw180.uasset) |

## 怎样使用

1. 停止 Play In Editor。在 Content Browser 找到 **`/Game/GoldenFruit/SpiritManager/EUW_SpiritManager`**，右键选择 **Run Editor Utility Widget**。运行过一次后，也可以从关卡编辑器的 **Tools → Editor Utility Widgets** 打开。 [面板资产](Content/GoldenFruit/SpiritManager/EUW_SpiritManager.uasset) · [UE 的 Editor Utility Widget 文档](https://dev.epicgames.com/documentation/en-us/unreal-engine/editor-utility-widgets-in-unreal-engine)
2. 将 FBX 导入 UE，准备好 Skeletal Mesh、Skeleton 和 Animation Sequence。选好 **目标模型**、**源动画**。如果同一套 Skeleton 有多个网格，或面板提示无法识别，手动选 **源模型**。如需从一条长动画提取 Idle 或 Run，先在导入或动画编辑阶段准备独立的 Animation Sequence，再把它选到面板里。
3. 左侧播放源动画，右侧显示目标参考姿势。在 **源朝向** 试 `0°`、`+90°`、`180°`、`−90°`，也可以输入自定义角度。拖动任一视口会同步旋转两侧相机，方便从正面和侧面检查。
4. 点 **重定向并预览**。右侧播放生成的结果，左侧继续播放源动作。用同一条时间轴暂停和定位到要检查的帧。**目标参考** 和 **重定向结果** 可以来回查看右侧的两种状态。
5. 有需要时，在目标结果里选择骨骼，调整局部轴 `X/Y/Z`。点 **另存调整动画** 会保存一条独立资产。目标是 `goat0` 时，也可以点 **应用为 Spirit Idle**，下次进入关卡预览查看效果。**恢复原 Idle** 会把蓝图默认值设回 `AS_Goat_Idle_Loop`。

操作栏右侧的 **English / 中文** 按钮切换这个面板的语言。偏好保存在项目本机的 `Saved/SpiritManager/language.txt`，新开面板时会读取。

## 当前运作方式

### 面板与脚本

面板使用 UMG 和 Editor Utility Widget。蓝图的 Construct 先绑定三个资产选择器，再调用 `spirit_manager.run("initialize")`。主要按钮通过 **Execute Python Command** 调用 `run(action)`。朝向输入及预设按钮、视口拖动等控件由 Python 绑定事件。

| 文件 | 职责 |
| --- | --- |
| [`EUW_SpiritManager.uasset`](Content/GoldenFruit/SpiritManager/EUW_SpiritManager.uasset) | 控件树、两个 UViewport、资产选择器和主要蓝图事件。 |
| [`spirit_manager.py`](Content/Python/spirit_manager.py) | 操作入口 `run`、输入校验、生成并保存动画、写入或恢复 Spirit Idle。 |
| [`spirit_retarget.py`](Content/Python/spirit_retarget.py) | 查找源网格，识别骨骼链，复用或创建 Rig 和 Retargeter，应用朝向校准。 |
| [`spirit_preview.py`](Content/Python/spirit_preview.py) | 创建和清理预览场景，同步相机和播放时间，绑定朝向与拖动控件。 |
| [`spirit_arms.py`](Content/Python/spirit_arms.py) | 枚举可选骨骼，把局部旋转偏移写到临时预览或另存后的动画。 |
| [`spirit_text.py`](Content/Python/spirit_text.py) | 中英文文案格式化和本机语言偏好读写。 |

### 从源动画生成结果

1. **确定源模型。** `source_mesh_for()` 优先使用手动指定且 Skeleton 匹配的网格，否则先查找源动画所在目录，再查项目资产注册表。找到唯一匹配项时自动填充预览。有歧义时由用户选择。
2. **准备骨架映射。** 首先复用 `Rigs/` 中能通过校验的 Retargeter。新建时，goat0 和 Dandy 类骨架有已知的骨链规则，其他骨架尝试 UE 的自动识别。当前校验需要骨盆以及脊柱、头、左右臂、左右腿六条核心链。新建配置按链名配对，执行 `auto_align_all_bones(TARGET)`。新建的 Idle 配置以 FK 传递骨骼动作，并关闭 Run IK Rig、Root Motion 和 Pelvis Motion 对应操作。 [引擎侧的 Retarget Pose 与骨骼链说明](https://dev.epicgames.com/documentation/en-us/unreal-engine/ik-rig-animation-retargeting-in-unreal-engine)
3. **应用源朝向。** 左侧预览绕模型包围盒中心转动。生成动画时，非零角度在临时 Retargeter 副本上转换为源根骨的局部旋转偏移，然后重新对齐目标 Retarget Pose。批处理同时读取这份副本和选中的源 Animation Sequence。
4. **执行批处理并保存。** `IKRetargetBatchOperation.run_batch_retarget()` 生成目标骨架上的 Animation Sequence，输出到 `/Game/GoldenFruit/SpiritManager/Generated`。非零朝向的名称带 `_Yaw...`，如 `_Yaw180` 或 `_YawN90`。当角度为 0° 且两边共用 Skeleton 时，直接使用源序列。Astro → goat0 的 0° 情况可复用已有的 `AS_Goat_Astro_Idle`。
5. **还原 goat0 的 Idle 基准。** 针对批处理生成的 goat0 动画，从原 Idle 第 0 帧取出 `root` 和 `hip01`，将其平移、旋转和缩放写入输出的每个采样键，保留山羊所需的根骨尺度和基准。输出关闭 Root Motion，并启用强制根骨锁定。 [生成入口和 goat0 后处理](Content/Python/spirit_manager.py)

面板以目标网格、源动画、源网格和源朝向作为当前结果的匹配条件。修改选项或角度后，右侧回到参考姿势，需重新生成才能另存或应用。

### 双视口和局部骨骼旋转

- 两个 `UViewport` 各自拥有私有预览世界，各放一个 Skeletal Mesh Actor。相机共用方位角，取景距离分别按模型大小计算。源动画提供播放时间，目标结果按相同秒数定位。时间轴的帧数来自源 Animation Sequence。
- 局部旋转在普通非 Additive 的目标结果中启用。下拉框优先从目标 IK Rig 或骨名识别左右上臂、前臂，随后列出其余可用骨骼。脚本读取每帧的原始局部变换，把选定骨骼的旋转四元数按 `原旋转 × 局部偏移` 写回，平移和缩放取原采样值。
- 第一次编辑旋转时创建临时动画副本。**另存调整动画** 将同一组偏移写入 `Generated/` 下的新序列，名称后缀为 `_Arms`。**应用为 Spirit Idle** 也会先处理当前的旋转调整，再更新蓝图默认值。

### 与关卡中的 Spirit 对接

应用按钮的目标是 `goat0`。脚本会检查结果 Skeleton，再使用编辑器事务更新 [`BP_GoatCompanion`](Content/GoldenFruit/Gameplay/BP_GoatCompanion.uasset) 类默认对象的 `IdleAnimation`，并保存蓝图。这份文档编写时，读取到的蓝图默认 Idle 是 `AS_Goat_Astro_Idle_Arms1`。Dandy 的校准结果是单独保存的动画资产，可在面板中选用。

面板的目标模型选择决定预览和导出的骨架。关卡中的 Spirit 网格由游戏蓝图配置。当前接入的动作槽位是 Idle，后续的互动动作可沿用同一套动画生成流程，再由运行时蓝图或动画系统负责调用。

## Dandy → goat0 回归验证

Dandy 源动画为 **`DandyDandy_Dandy_idle`**。以自身正面为基准，goat0 在原参考姿势下本来略微屈膝向前。Dandy 与 goat0 的导入朝向近似相反，未校准的 Retarget Pose 对齐把目标膝盖带向后方，播放时又放大了这个弯曲。给源朝向设置 **180°**，重新对齐并导出后，三个抽样帧的左右膝盖均由向后改为向前。

下表以髋到踝连线为基准，记录膝盖沿身体正面的偏移，占大腿和小腿总长的百分比。正数为向前，负数为向后。左右数值按左膝／右膝排列。

| 采样帧 | 原结果 | 180° 校准结果 |
| --- | ---: | ---: |
| 0 | −3.1% / −3.1% | +3.1% / +3.1% |
| 10，约 0.42 秒 | −19.2% / −17.6% | +19.2% / +17.6% |
| 30，约 1.25 秒 | −17.4% / −18.9% | +17.4% / +18.9% |

验证资产为 [`AS_Goat_DandyDandy_Dandy_idle_Yaw180`](Content/GoldenFruit/SpiritManager/Generated/AS_Goat_DandyDandy_Dandy_idle_Yaw180.uasset)，长度约 **1.67 秒**，含 **41 个采样键**，面板显示帧 0 到 40、24 fps。编辑器内还实测了四个角度预设、手动输入 45°、双视口同步绕转、同一时间定位和中英文切换。其他模型的朝向和膝盖效果按各自的参考姿势与骨骼链验证。
