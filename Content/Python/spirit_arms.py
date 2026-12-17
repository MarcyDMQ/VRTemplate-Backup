"""Select and adjust joints on the current target animation."""

import math
import re

import unreal

from spirit_text import Message, translate


ZERO = (0.0, 0.0, 0.0)
UPPER_NAMES = ("upperarm", "arm", "arm000", "uparm", "humerus")
FOREARM_NAMES = ("lowerarm", "forearm", "elbow", "arm001", "lowarm", "ulna")


def _match_name(name):
    name = re.sub(r"[^a-z0-9]", "", name.rsplit(":", 1)[-1].casefold())
    return name.removeprefix("mixamorig").removeprefix("def")


def _named_joint(bones, aliases, side):
    names = {_match_name(bone): bone for bone in bones}
    for alias in aliases:
        for label in (side, side[0]):
            match = names.get(label + alias) or names.get(alias + label)
            if match:
                return match
    return None


def _chain_bones(mesh, start, end, available):
    path = []
    child = end
    while child in available and child not in path:
        path.append(child)
        if child == start:
            return list(reversed(path))
        child = str(mesh.get_bone_parent(child))
    return []


def _joint_choices(mesh, component, clip, rig):
    skeleton = clip.get_editor_property("skeleton")
    api = unreal.AnimPoseExtensions
    bones = [str(bone) for bone in api.get_bone_names(api.get_reference_pose(skeleton))
             if component.get_bone_index(bone) >= 0]
    available = set(bones)
    chains = {}
    if rig:
        ctrl = unreal.IKRigController.get_controller(rig)
        for chain in ctrl.get_retarget_chains():
            name = chain.chain_name
            chains[_match_name(str(name))] = (
                str(ctrl.get_retarget_chain_start_bone(name)),
                str(ctrl.get_retarget_chain_end_bone(name)),
            )

    preferred = {}
    for side, label in (("left", "左"), ("right", "右")):
        chain = chains.get(side + "arm") or chains.get("arm" + side) or chains.get(side[0] + "arm")
        path = _chain_bones(mesh, *chain, available) if chain else []
        upper = _named_joint(path or bones, UPPER_NAMES, side)
        forearm = _named_joint(path or bones, FOREARM_NAMES, side)
        main = [bone for bone in path if not any(token in _match_name(bone) for token in ("twist", "roll", "clavicle", "collar"))]
        # A named arm chain with exactly three main joints can supply custom names.
        if len(main) == 3:
            upper = upper or main[0]
            forearm = forearm or main[1]
        for role, english_role, bone in (("上臂", "Upper Arm", upper), ("前臂", "Forearm", forearm)):
            if bone and bone not in preferred:
                preferred[bone] = (f"{label}{role} · {bone}", f"{side.title()} {english_role} · {bone}")

    choices = dict(preferred)
    choices.update((bone, (bone, bone)) for bone in bones if bone not in preferred)
    return choices, next(iter(preferred), None)


class ArmAdjustments:
    def __init__(self, widget):
        self.row = widget.get_editor_property("ArmControls")
        self.selector = widget.get_editor_property("ArmJointPicker")
        self.boxes = [widget.get_editor_property(f"ArmAngle{axis}") for axis in "XYZ"]
        self.base = None
        self.target = None
        self.rig = None
        self.joint_choices = {}
        self.default_bone = None
        self.joints = {}
        self.draft = None
        self.original_keys = {}
        self.angles = {}
        self.saved_angles = None
        self.saved_clip = None
        self.syncing = False
        self.row.set_is_enabled(False)

    @property
    def preview_clip(self):
        return self.draft if self.angles else self.base

    def bind(self, clip, mesh, component, rig):
        changed = (clip, mesh) != (self.base, self.target)
        if changed or rig != self.rig:
            self.joint_choices, self.default_bone = _joint_choices(mesh, component, clip, rig)
            if changed:
                self.base = clip
                self.target = mesh
                self.original_keys.clear()
                self.reset()
            self.refresh_language()
            self.rig = rig
        self.row.set_is_enabled(bool(self.joints))

    def refresh_language(self):
        previous_bone = self.joints.get(self.selector.get_selected_option())
        self.joints = {translate(*labels): bone for bone, labels in self.joint_choices.items()}
        selected = next((label for label, bone in self.joints.items() if bone == previous_bone), None)
        default = translate(*self.joint_choices[self.default_bone]) if self.default_bone else None
        prompt = translate("选择目标骨骼", "Select Target Bone")
        self.syncing = True
        try:
            self.selector.clear_options()
            if not default:
                self.selector.add_option(prompt)
            for label in self.joints:
                self.selector.add_option(label)
            self.selector.set_selected_option(selected or default or prompt)
        finally:
            self.syncing = False
        self.sync_fields()

    def matches(self, mesh, clip):
        return self.target == mesh and self.base == clip

    def sync_fields(self):
        joint = self.joints.get(self.selector.get_selected_option())
        self.syncing = True
        try:
            for box, value in zip(self.boxes, self.angles.get(joint, ZERO)):
                box.set_value(value)
        finally:
            self.syncing = False

    def update(self, outer):
        if self.syncing or not self.base:
            return False
        joint = self.joints.get(self.selector.get_selected_option())
        values = tuple(round(box.get_value(), 1) for box in self.boxes)
        if not joint or not all(math.isfinite(value) and abs(value) <= 180.0 for value in values):
            raise ValueError(Message(
                "请选择目标骨骼，角度范围为 −180° 到 180°。",
                "Select a target bone and keep its angles between −180° and 180°.",
            ))
        if values == self.angles.get(joint, ZERO):
            return False

        if not self.draft:
            self.draft = unreal.SystemLibrary.duplicate_object(self.base, outer)
            if not self.draft:
                raise RuntimeError(Message("无法创建临时的手臂调整预览。", "Could not create the arm adjustment preview."))
        self._write_offsets(self.draft, {joint: values})
        if values == ZERO:
            self.angles.pop(joint, None)
        else:
            self.angles[joint] = values
        return True

    def reset(self):
        self.angles.clear()
        self.draft = None
        self.saved_angles = None
        self.saved_clip = None
        self.sync_fields()

    def save_clip(self, assets, folder):
        if not self.angles:
            return self.base
        revision = tuple(sorted(self.angles.items()))
        if revision == self.saved_angles and self.saved_clip:
            return self.saved_clip
        tools = unreal.AssetToolsHelpers.get_asset_tools()
        path, _ = tools.create_unique_asset_name(f"{folder}/{self.base.get_name()}_Arms", "")
        clip = assets.duplicate_loaded_asset(self.base, path)
        if not clip:
            raise RuntimeError(Message("无法创建调整手臂后的动画资产。", "Could not create the adjusted animation asset."))
        self._write_offsets(clip, self.angles)
        if not assets.save_loaded_asset(clip, False):
            raise RuntimeError(Message("调整手臂后的动画保存失败。", "Could not save the adjusted animation."))
        self.saved_angles = revision
        self.saved_clip = clip
        return clip

    def _keys_for(self, joint):
        if joint not in self.original_keys:
            api = unreal.AnimPoseExtensions
            options = unreal.AnimPoseEvaluationOptions(
                evaluation_type=unreal.AnimDataEvalType.RAW,
                evaluate_curves=False,
                should_retarget=False,
            )
            count = self.base.get_editor_property("number_of_sampled_keys")
            self.original_keys[joint] = [
                api.get_bone_pose(api.get_anim_pose_at_frame(self.base, frame, options), joint)
                for frame in range(count)
            ]
        return self.original_keys[joint]

    def _write_offsets(self, clip, offsets):
        controller = clip.get_editor_property("controller")
        model = clip.get_editor_property("data_model_interface")
        controller.open_bracket("Set Spirit arm offsets", False)
        try:
            for joint, (x, y, z) in offsets.items():
                keys = self._keys_for(joint)
                delta = unreal.Rotator(roll=x, pitch=y, yaw=z).quaternion()
                # Post-multiply so the offset follows the joint's own axes throughout the clip.
                rotations = [unreal.MathLibrary.multiply_quat_quat(key.rotation, delta).normalized() for key in keys]
                if not model.is_valid_bone_track_name(joint) and not controller.add_bone_curve(joint, False):
                    raise RuntimeError(Message(
                        "无法为 {joint} 创建骨骼动画轨道。", "Could not create an animation track for {joint}.", joint=joint,
                    ))
                if not controller.set_bone_track_keys(
                    joint, [key.translation for key in keys], rotations, [key.scale3d for key in keys], False,
                ):
                    raise RuntimeError(Message("无法更新 {joint} 的旋转。", "Could not update the rotation of {joint}.", joint=joint))
        finally:
            controller.close_bracket(False)
