"""Editor actions for the Spirit idle manager."""

import unreal

import spirit_retarget
from spirit_preview import SpiritPreview
from spirit_text import Message, toggle_language, translate


MANAGER = "/Game/GoldenFruit/SpiritManager"
PANEL = MANAGER + "/EUW_SpiritManager"
SOURCE_IDLE = MANAGER + "/AstroSource/AS_Astro_Idle"
GENERATED = MANAGER + "/Generated"
ASTRO_GOAT_IDLE = GENERATED + "/AS_Goat_Astro_Idle"
GOAT_MESH = "/Game/GoldenFruit/Meshes/goat0"
GOAT_IDLE = "/Game/GoldenFruit/Meshes/AS_Goat_Idle_Loop"
GOAT_BLUEPRINT = "/Game/GoldenFruit/Gameplay/BP_GoatCompanion"

PICKER_LABELS = {
    "TargetPicker": ("目标模型", "Target Mesh"),
    "SourcePicker": ("源动画", "Source Animation"),
    "SourceMeshPicker": ("源模型（可自动识别）", "Source Mesh (Optional)"),
}
BUTTON_LABELS = {
    "PreviewButton": ("重定向并预览", "Retarget & Preview"),
    "SaveAdjustedButton": ("另存调整动画", "Save Adjusted"),
    "ApplyButton": ("应用为 Spirit Idle", "Apply as Spirit Idle"),
    "RestoreButton": ("恢复原 Idle", "Restore Idle"),
    "SourceViewButton": ("目标参考", "Target Reference"),
    "TargetViewButton": ("重定向结果", "Retarget Result"),
    "RotateButton": ("旋转视角", "Rotate View"),
    "ArmResetButton": ("重置旋转", "Reset Rotation"),
    "LanguageButton": ("English", "中文"),
}
INITIAL_STATUS = Message(
    "选择源动作后，点击「重定向并预览」。",
    "Select a source animation, then click Retarget & Preview.",
)

_preview_inputs = None
_status_message = INITIAL_STATUS
previous_preview = globals().get("_inline_preview")
if previous_preview is not None:
    previous_preview.close()
del previous_preview
_inline_preview = None


def _set_status(widget, message):
    global _status_message
    _status_message = message
    widget.get_editor_property("StatusText").set_text(str(message))


def _refresh_language(widget):
    for field, labels in PICKER_LABELS.items():
        widget.get_editor_property(field).set_name_override(translate(*labels))
    for field, labels in BUTTON_LABELS.items():
        widget.get_editor_property(field).get_child_at(0).set_text(translate(*labels))
    arm_title = widget.get_editor_property("ArmControls").get_child_at(0)
    arm_title.set_text(translate("骨骼旋转（局部轴）", "Bone Rotation (Local Axes)"))
    _set_status(widget, _status_message)
    _inline_preview.refresh_language()


def _skeleton(asset):
    return asset.get_editor_property("skeleton")


def _restore_goat_base(clip, original):
    # The retargeter exports a normalized root scale. The goat's descendants
    # rely on the scale in its original idle, so restore the root and pelvis.
    api = unreal.AnimPoseExtensions
    pose = api.get_anim_pose_at_frame(original, 0, unreal.AnimPoseEvaluationOptions())
    controller = clip.get_editor_property("controller")
    count = clip.get_editor_property("number_of_sampled_keys")
    controller.open_bracket("Preserve Spirit root and pelvis")
    try:
        for bone in ("root", "hip01"):
            transform = api.get_bone_pose(pose, bone)
            if not controller.set_bone_track_keys(
                bone,
                [transform.translation] * count,
                [transform.rotation] * count,
                [transform.scale3d] * count,
            ):
                raise RuntimeError(Message("无法恢复山羊的 {bone} 骨骼基准。", "Could not restore the goat's {bone} bone reference.", bone=bone))
    finally:
        controller.close_bracket()
    clip.set_editor_properties({"enable_root_motion": False, "force_root_lock": True})


def _retarget_idle(assets, source_idle, source_mesh, target_mesh, yaw, outer):
    if not yaw and _skeleton(source_idle) == _skeleton(target_mesh):
        return source_idle

    goat_mesh = assets.load_asset(GOAT_MESH)
    if not yaw and target_mesh == goat_mesh and source_idle == assets.load_asset(SOURCE_IDLE) and assets.does_asset_exist(ASTRO_GOAT_IDLE):
        return assets.load_asset(ASTRO_GOAT_IDLE)

    retargeter = spirit_retarget.retargeter_for(assets, source_mesh, target_mesh)
    retargeter = spirit_retarget.calibrated_retargeter(retargeter, source_mesh, yaw, outer)
    options = unreal.IKRetargetBatchOperationInputs()
    name = source_idle.get_name()
    target_name = "Goat" if target_mesh == goat_mesh else target_mesh.get_name()
    output_name = f"AS_{target_name}_{name.removeprefix('AS_')}"
    if yaw:
        angle_label = f"{abs(yaw):g}".replace(".", "_")
        output_name += f"_Yaw{'N' if yaw < 0 else ''}{angle_label}"
    options.set_editor_properties({
        "assets_to_retarget": [assets.find_asset_data(source_idle.get_path_name())],
        "source_mesh": source_mesh,
        "target_mesh": target_mesh,
        "ik_retarget_asset": retargeter,
        "search": name,
        "replace": output_name,
        "target_path": GENERATED,
        "include_referenced_assets": False,
    })
    outputs = unreal.IKRetargetBatchOperation.run_batch_retarget(options)
    if len(outputs) != 1:
        raise RuntimeError(Message("重定向没有生成一条可预览的动画。", "Retargeting produced no single animation to preview."))
    clip = outputs[0].get_asset()
    if target_mesh == goat_mesh:
        _restore_goat_base(clip, assets.load_asset(GOAT_IDLE))
    if not assets.save_loaded_asset(clip, False):
        raise RuntimeError(Message("生成的 Idle 保存失败。", "Could not save the generated Idle."))
    return clip


def _save_default_idle(assets, clip):
    if _skeleton(clip) != _skeleton(assets.load_asset(GOAT_MESH)):
        raise ValueError(Message("预览动画需要使用当前山羊的骨架。", "The preview animation must use the current goat skeleton."))
    blueprint = assets.load_asset(GOAT_BLUEPRINT)
    default = unreal.get_default_object(unreal.BlueprintEditorLibrary.generated_class(blueprint))
    previous_idle = default.get_editor_property("IdleAnimation")
    if previous_idle == clip:
        return
    transaction = unreal.ScopedEditorTransaction("Set Spirit idle")
    with transaction:
        blueprint.modify()
        default.modify()
        default.set_editor_property("IdleAnimation", clip)
        if not assets.save_loaded_asset(blueprint, False):
            default.set_editor_property("IdleAnimation", previous_idle)
            transaction.cancel()
            raise RuntimeError(Message("Spirit 蓝图保存失败。", "Could not save the Spirit Blueprint."))


def _show_result(assets, preview, source_mesh, target, clip):
    editable = clip.get_editor_property("additive_anim_type") == unreal.AdditiveAnimationType.AAT_NONE
    rig = spirit_retarget.target_rig_for(assets, source_mesh, target) if editable else None
    preview.show_result(clip, editable, rig)


def _result_status(source, target, clip, yaw):
    return Message(
        "{source} → {target}    {duration:.2f} 秒    源朝向 {yaw:g}°",
        "{source} → {target}    {duration:.2f} s    Source yaw {yaw:g}°",
        source=source.get_name(), target=target.get_name(), duration=clip.get_play_length(), yaw=yaw,
    )


def run(action):
    global _preview_inputs, _inline_preview

    assets = unreal.get_editor_subsystem(unreal.EditorAssetSubsystem)
    utility = unreal.get_editor_subsystem(unreal.EditorUtilitySubsystem)
    panel = assets.load_asset(PANEL)
    widget = utility.find_utility_widget_from_blueprint(panel)
    if not widget:
        raise RuntimeError(Message("请先打开 Spirit Manager 面板。", "Open the Spirit Manager panel first."))

    try:
        if _inline_preview is None or _inline_preview.widget != widget:
            if _inline_preview is not None:
                _inline_preview.close()
            _inline_preview = SpiritPreview(widget, panel, run)
            _preview_inputs = None
            _set_status(widget, INITIAL_STATUS)
            _refresh_language(widget)

        if action == "initialize":
            return
        if action == "toggle_language":
            toggle_language()
            _refresh_language(widget)
            return

        if unreal.get_editor_subsystem(unreal.LevelEditorSubsystem).is_in_play_in_editor():
            if action == "selection":
                return
            raise ValueError(Message("请先退出关卡预览。", "Stop Play In Editor first."))

        preview = _inline_preview
        if action == "yaw_changed":
            _preview_inputs = None
            widget.set_editor_property("PreviewIdle", None)
            preview.show_reference()
            if preview.source_clip:
                _set_status(widget, Message(
                    "源朝向已设为 {yaw:g}°。点击「重定向并预览」生成结果。",
                    "Source yaw set to {yaw:g}°. Click Retarget & Preview to generate a result.",
                    yaw=preview.source_yaw,
                ))
            return

        if action in ("play", "rotate", "scrub"):
            {
                "play": _inline_preview.toggle_playback,
                "rotate": _inline_preview.rotate,
                "scrub": _inline_preview.scrub,
            }[action]()
            return

        if action in ("arm_joint", "arm_angle", "arm_reset"):
            _inline_preview.edit_arm_angles(action)
            return

        if action == "restore":
            _save_default_idle(assets, assets.load_asset(GOAT_IDLE))
            _set_status(widget, Message(
                "已恢复山羊原来的 Idle。下次进入关卡预览即可看到。",
                "The original goat Idle is restored. It will play the next time you preview the level.",
            ))
            return

        selection = preview.read_selection()
        target, source, explicit_source = selection
        if preview.selection != selection:
            preview.selection = selection
            _preview_inputs = None
            widget.set_editor_property("PreviewIdle", None)
            preview.show_reference()
            preview.show_inputs(target, None, None)
            _set_status(widget, INITIAL_STATUS)

        if not target or not source:
            if action == "selection":
                source_mesh = spirit_retarget.source_mesh_for(source, explicit_source) if source else None
                preview.show_inputs(target, source_mesh, source)
                return
            raise ValueError(Message(
                "请选择目标模型，并拖入一条 Animation Sequence。",
                "Select a target mesh and a source Animation Sequence.",
            ))
        is_goat = target == assets.load_asset(GOAT_MESH)
        # Draw the target reference even when source mesh resolution needs user input.
        if preview.target.model != target:
            preview.show_inputs(target, None, None)
        if explicit_source or _skeleton(source) != _skeleton(target):
            source_mesh = spirit_retarget.source_mesh_for(source, explicit_source)
        else:
            source_mesh = target
        preview.show_inputs(target, source_mesh, source)
        yaw = preview.source_yaw
        inputs = (target.get_path_name(), source.get_path_name(), source_mesh.get_path_name(), yaw)

        if action == "selection":
            return
        if action == "source_view":
            preview.show_reference()
            _set_status(widget, Message(
                "右侧显示目标参考姿势。",
                "The target reference pose is shown on the right.",
            ))
        elif action == "preview":
            existing = widget.get_editor_property("PreviewIdle") if _preview_inputs == inputs else None
            _preview_inputs = None
            clip = existing or _retarget_idle(assets, source, source_mesh, target, yaw, preview.target.world)
            _show_result(assets, _inline_preview, source_mesh, target, clip)
            widget.set_editor_property("PreviewIdle", clip)
            _preview_inputs = inputs
            _set_status(widget, _result_status(source_mesh, target, clip, yaw))
        elif action in ("target_view", "apply", "save_adjusted"):
            clip = widget.get_editor_property("PreviewIdle")
            if _preview_inputs != inputs or not clip:
                raise ValueError(Message("请先重定向当前选择的动作。", "Retarget the selected animation first."))
            arms = _inline_preview.arms
            if action == "target_view":
                _show_result(assets, _inline_preview, source_mesh, target, clip)
                _set_status(widget, _result_status(source_mesh, target, clip, yaw))
            elif action == "save_adjusted":
                if not arms.matches(target, clip) or not arms.angles:
                    raise ValueError(Message(
                        "请先在目标预览里调整一个骨骼的旋转。",
                        "Adjust a bone rotation in the target preview first.",
                    ))
                saved = arms.save_clip(assets, GENERATED)
                _set_status(widget, Message(
                    "已另存 {clip} · {skeleton}", "Saved {clip} · {skeleton}",
                    clip=saved.get_name(), skeleton=_skeleton(saved).get_name(),
                ))
            else:
                if not is_goat:
                    raise ValueError(Message(
                        "要应用到当前 Spirit，请选择 goat0 为目标模型。",
                        "Select goat0 as the target mesh to apply this animation to Spirit.",
                    ))
                if arms.matches(target, clip):
                    clip = arms.save_clip(assets, GENERATED)
                _save_default_idle(assets, clip)
                _set_status(widget, Message(
                    "已应用 {clip}。进入关卡预览查看效果。",
                    "Applied {clip}. Preview the level to see it in use.",
                    clip=clip.get_name(),
                ))
    except Exception as error:
        message = error.args[0] if error.args and isinstance(error.args[0], Message) else str(error)
        _set_status(widget, message)
        unreal.log_warning(f"Spirit Manager: {error}")
