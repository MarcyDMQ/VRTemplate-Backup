"""Find the source mesh and prepare reusable UE IK retargeters."""

import unreal

from spirit_text import Message


RIGS = "/Game/GoldenFruit/SpiritManager/Rigs"
CORE_CHAINS = ("Spine", "Head", "LeftArm", "RightArm", "LeftLeg", "RightLeg")
GOAT_CHAINS = (
    ("Spine", "hip02", "body"),
    ("Head", "head", "head"),
    ("LeftArm", "arm_000_L", "arm_002_L"),
    ("RightArm", "arm_000_R", "arm_002_R"),
    ("LeftLeg", "thigh_L", "foot_L"),
    ("RightLeg", "thigh_R", "foot_R"),
)


def skeleton(asset):
    return asset.get_editor_property("skeleton")


def source_mesh_for(animation, explicit_mesh=None):
    source_skeleton = skeleton(animation)
    if not source_skeleton:
        raise ValueError(Message("源动画需要关联一套 Skeleton。", "The source animation must have a Skeleton."))
    if explicit_mesh:
        if skeleton(explicit_mesh) != source_skeleton:
            raise ValueError(Message(
                "指定的源模型和源动画使用了不同的骨架。",
                "The selected source mesh and animation use different skeletons.",
            ))
        return explicit_mesh

    registry = unreal.AssetRegistryHelpers.get_asset_registry()
    source_folder = animation.get_path_name().rsplit("/", 1)[0]
    local = []
    for data in registry.get_assets_by_path(source_folder) or []:
        if str(data.asset_class_path.asset_name) == "SkeletalMesh":
            mesh = data.get_asset()
            if mesh and skeleton(mesh) == source_skeleton:
                local.append(mesh)
    if len(local) == 1:
        return local[0]

    if not local:
        mesh_class = unreal.TopLevelAssetPath(package_name="/Script/Engine", asset_name="SkeletalMesh")
        reference = source_skeleton.get_path_name()
        for data in registry.get_assets_by_class(mesh_class) or []:
            tag = data.get_tag_value("Skeleton")
            if tag and tag.split("'")[-2 if "'" in tag else -1] == reference:
                local.append(data.get_asset())
        if len(local) == 1 and local[0]:
            return local[0]
    raise ValueError(Message(
        "请在「源模型」里选择与源动画共用骨架的 Skeletal Mesh。",
        "In Source Mesh, select a Skeletal Mesh that shares the source animation's skeleton.",
    ))


def _chains_on_rig(rig):
    controller = unreal.IKRigController.get_controller(rig)
    return {str(chain.chain_name) for chain in controller.get_retarget_chains()}


def _find_rig(assets, mesh):
    for path in assets.list_assets(RIGS):
        if not path.rsplit("/", 1)[-1].startswith("IK_"):
            continue
        obj = assets.load_asset(path)
        if isinstance(obj, unreal.IKRigDefinition):
            ctrl = unreal.IKRigController.get_controller(obj)
            if ctrl.get_skeletal_mesh() == mesh and set(CORE_CHAINS) <= _chains_on_rig(obj):
                return obj
    return None


def _rig_definition(mesh):
    api = unreal.AnimPoseExtensions
    pose = api.get_reference_pose(skeleton(mesh))
    names = {str(name) for name in api.get_bone_names(pose)}
    if "hip01" in names and all(start in names and end in names for _, start, end in GOAT_CHAINS):
        return "hip01", GOAT_CHAINS

    # A Roblox export can attach its deforming skeleton alongside locator roots.
    # Use the parent of the torso and require full limb endpoints.
    torso = next((candidate for candidate in ("torso", "torso1") if candidate in names), None)
    if torso:
        chains = (
            ("Spine", torso, "chest"), ("Head", "head", "head"),
            ("LeftArm", "L_arm", "L_hand"), ("RightArm", "R_arm", "R_hand"),
            ("LeftLeg", "L_leg", "L_foot"), ("RightLeg", "R_leg", "R_foot"),
        )
        pelvis = str(mesh.get_bone_parent(torso))
        if pelvis in names and all(start in names and end in names for _, start, end in chains):
            return pelvis, chains

    temporary = unreal.new_object(unreal.IKRigDefinition)
    ctrl = unreal.IKRigController.get_controller(temporary)
    ctrl.set_skeletal_mesh(mesh)
    definition = ctrl.get_characterization_report().retarget_definition
    viable = set()
    for chain in definition.bone_chains:
        name = str(chain.chain_name)
        start = str(chain.get_editor_property("start_bone").get_editor_property("bone_name"))
        end = str(chain.get_editor_property("end_bone").get_editor_property("bone_name"))
        if start in names and end in names and (start != end or name in ("Head", "Spine")):
            viable.add(name)
    missing = set(CORE_CHAINS) - viable
    if str(definition.pelvis_bone) not in names:
        missing.add("Pelvis")
    if missing:
        raise ValueError(Message(
            "请检查 {mesh} 的骨骼链：{chains}。",
            "Check the following bone chains for {mesh}: {chains}.",
            mesh=mesh.get_name(), chains=", ".join(sorted(missing)),
        ))
    return definition, None


def _make_rig(assets, mesh, spec):
    tools = unreal.AssetToolsHelpers.get_asset_tools()
    name = skeleton(mesh).get_name().removesuffix("_Skeleton")
    _, asset_name = tools.create_unique_asset_name(f"{RIGS}/IK_{name}_Spirit", "")
    rig = unreal.IKRigDefinitionFactory.create_new_ik_rig_asset(RIGS, asset_name)
    ctrl = unreal.IKRigController.get_controller(rig)
    if not ctrl.set_skeletal_mesh(mesh):
        raise RuntimeError(Message("无法为 {mesh} 绑定源网格体。", "Could not bind the source mesh for {mesh}.", mesh=mesh.get_name()))
    pelvis_or_definition, chains = spec
    if chains:
        if not ctrl.set_retarget_root(pelvis_or_definition):
            raise RuntimeError(Message("无法为 {mesh} 设置骨盆。", "Could not set the pelvis for {mesh}.", mesh=mesh.get_name()))
        for name, start, end in chains:
            if str(ctrl.add_retarget_chain(name, start, end, "")) != name:
                raise RuntimeError(Message(
                    "无法为 {mesh} 创建 {chain} 骨骼链。",
                    "Could not create the {chain} bone chain for {mesh}.",
                    mesh=mesh.get_name(), chain=name,
                ))
    else:
        ctrl.apply_retarget_definition(pelvis_or_definition)
    if not assets.save_loaded_asset(rig, False):
        raise RuntimeError(Message("IK Rig 保存失败。", "Could not save the IK Rig."))
    return rig


def find_retargeter(assets, source, target):
    sides = unreal.RetargetSourceOrTarget
    get_controller = unreal.IKRetargeterController.get_controller
    for path in assets.list_assets(RIGS):
        if not path.rsplit("/", 1)[-1].startswith("RTG_"):
            continue
        asset = assets.load_asset(path)
        if isinstance(asset, unreal.IKRetargeter):
            ctrl = get_controller(asset)
            actual = []
            for side in (sides.SOURCE, sides.TARGET):
                rig = ctrl.get_ik_rig(side)
                mesh = ctrl.get_preview_mesh(side)
                actual.append(mesh or (unreal.IKRigController.get_controller(rig).get_skeletal_mesh() if rig else None))
            if actual == [source, target] and ctrl.validate_retargeter(source, target).is_ready:
                return asset
    return None


def target_rig_for(assets, source, target):
    retargeter = find_retargeter(assets, source, target) if source != target else None
    if retargeter:
        controller = unreal.IKRetargeterController.get_controller(retargeter)
        return controller.get_ik_rig(unreal.RetargetSourceOrTarget.TARGET)
    return _find_rig(assets, target)


def retargeter_for(assets, source, target):
    existing = find_retargeter(assets, source, target)
    if existing:
        return existing

    sides = unreal.RetargetSourceOrTarget
    source_rig = _find_rig(assets, source)
    target_rig = _find_rig(assets, target)
    source_spec = _rig_definition(source) if not source_rig else None
    target_spec = _rig_definition(target) if not target_rig else None
    source_rig = source_rig or _make_rig(assets, source, source_spec)
    target_rig = target_rig or _make_rig(assets, target, target_spec)
    tools = unreal.AssetToolsHelpers.get_asset_tools()
    label = skeleton(source).get_name().removesuffix("_Skeleton")
    _, name = tools.create_unique_asset_name(f"{RIGS}/RTG_{label}_To_{target.get_name()}", "")
    asset = tools.create_asset(name, RIGS, unreal.IKRetargeter, unreal.IKRetargetFactory())
    ctrl = unreal.IKRetargeterController.get_controller(asset)
    ctrl.set_ik_rig(sides.SOURCE, source_rig)
    ctrl.set_ik_rig(sides.TARGET, target_rig)
    ctrl.add_default_ops()
    ctrl.auto_map_chains(unreal.AutoMapChainType.EXACT, True)
    for index in range(ctrl.get_num_retarget_ops()):
        op = ctrl.get_op_controller(index)
        if op and op.get_class().get_name() in (
            "IKRetargetRunIKRigController", "IKRetargetRootMotionController", "IKRetargetPelvisMotionController",
        ):
            ctrl.set_retarget_op_enabled(index, False)
    ctrl.auto_align_all_bones(sides.TARGET)
    result = ctrl.validate_retargeter(source, target)
    if not result.is_ready or not set(CORE_CHAINS) <= {str(name) for name, mapped in ctrl.get_chain_map().items() if str(mapped) != "None"}:
        raise ValueError(Message(
            "关键骨骼链还未正确配对。{details}",
            "Some required bone chains are still unmapped. {details}",
            details=" ".join(result.errors),
        ))
    if not assets.save_loaded_asset(asset, False):
        raise RuntimeError(Message("IK Retargeter 保存失败。", "Could not save the IK Retargeter."))
    return asset


def calibrated_retargeter(asset, source, yaw, outer):
    if not yaw:
        return asset

    # Work on a transient copy so trying another angle preserves the saved setup.
    working = unreal.SystemLibrary.duplicate_object(asset, outer)
    if not working:
        raise RuntimeError(Message("无法创建朝向校准预览。", "Could not create a working retargeter for source yaw."))
    controller = unreal.IKRetargeterController.get_controller(working)
    sides = unreal.RetargetSourceOrTarget
    api = unreal.AnimPoseExtensions
    ref = api.get_reference_pose(skeleton(source))
    root = api.get_bone_names(ref)[0]
    local_ref = api.get_bone_pose(ref, root).rotation
    baseline = controller.get_rotation_offset_for_retarget_pose_bone(root, sides.SOURCE)
    rotation = unreal.Rotator(yaw=yaw).quaternion()
    multiply = unreal.MathLibrary.multiply_quat_quat
    # UE post-multiplies retarget pose offsets. Convert the component-space yaw to the root's local basis.
    local_yaw = multiply(multiply(unreal.MathLibrary.quat_inversed(local_ref), rotation), local_ref)
    controller.set_rotation_offset_for_retarget_pose_bone(root, multiply(local_yaw, baseline).normalized(), sides.SOURCE)
    controller.auto_align_all_bones(sides.TARGET)
    return working
