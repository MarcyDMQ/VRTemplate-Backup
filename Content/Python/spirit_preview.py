"""Synchronized source and target viewports for Spirit Manager."""

from functools import partial
import math

import unreal

from spirit_arms import ArmAdjustments
from spirit_text import Message, translate


HOME_AZIMUTH = 85.0
DEGREES_PER_PIXEL = 0.35
YAW_PRESETS = {"YawZero": 0, "YawRight": 90, "YawBack": 180, "YawLeft": -90}


class PreviewScene:
    def __init__(self, viewport):
        self.viewport = viewport
        self.world = None
        self.actor = None
        self.mesh = None
        self.light = None
        self.model = None

    def set_model(self, model):
        if model == self.model and unreal.SystemLibrary.is_valid(self.actor):
            return
        self.close()
        if not model:
            return
        self.world = self.viewport.get_viewport_world()
        if not self.world:
            raise RuntimeError(Message("预览视口尚未就绪，请再试一次。", "The preview viewport is still loading. Try again."))

        # Each UViewport owns its scene. Remove actors left by any prior controller.
        for kind in (unreal.SkeletalMeshActor, unreal.PointLight):
            for actor in unreal.GameplayStatics.get_all_actors_of_class(self.world, kind):
                if actor.get_world() == self.world:
                    actor.destroy_actor()
        self.actor = self.viewport.spawn(unreal.SkeletalMeshActor)
        if not self.actor:
            raise RuntimeError(Message("无法创建预览角色。", "Could not create the preview character."))
        self.actor.set_actor_enable_collision(False)
        self.mesh = self.actor.get_component_by_class(unreal.SkeletalMeshComponent)
        self.mesh.set_update_animation_in_editor(True)
        self.mesh.set_skeletal_mesh_asset(model)
        self.model = model
        self.bounds = model.get_bounds()
        self.distance = max(24.0, self.bounds.sphere_radius * 1.7)
        self.viewport.set_light_intensity(1.7)
        self.viewport.set_sky_intensity(1.4)
        self.light = self.viewport.spawn(unreal.PointLight)
        if self.light:
            self.light_component = self.light.get_component_by_class(unreal.PointLightComponent)
            self.light_component.set_cast_shadows(False)
            self.light_component.set_use_inverse_squared_falloff(False)
            self.light_component.set_intensity(3.0)
        self.face(0)

    def face(self, yaw):
        if not self.actor:
            return
        facing = unreal.Rotator(yaw=yaw)
        center = unreal.MathLibrary.quat_rotate_vector(facing.quaternion(), self.bounds.origin)
        self.actor.set_actor_rotation(facing, True)
        self.actor.set_actor_location(unreal.Vector() - center, False, True)

    def view(self, azimuth):
        if not self.actor:
            return
        angle = math.radians(azimuth)
        location = unreal.Vector(
            math.cos(angle) * self.distance,
            math.sin(angle) * self.distance,
            self.distance * 0.11,
        )
        self.viewport.set_view_location(location)
        self.viewport.set_view_rotation(unreal.Rotator(pitch=-6.3, yaw=azimuth + 180.0))
        if self.light:
            self.light_component.set_attenuation_radius(self.distance * 2.8)
            self.light.set_actor_location(location * 0.8 + unreal.Vector(0.0, 0.0, self.distance * 0.22), False, True)

    def close(self):
        for actor in (self.actor, self.light):
            if unreal.SystemLibrary.is_valid(actor) and actor.get_world() == self.world:
                actor.destroy_actor()
        self.actor = self.mesh = self.light = self.world = self.model = None


class SpiritPreview:
    def __init__(self, widget, panel, on_action):
        self.widget = widget
        self.panel = panel
        self.on_action = on_action
        self.source = PreviewScene(widget.get_editor_property("SourceViewport"))
        self.target = PreviewScene(widget.get_editor_property("PreviewViewport"))
        self.slider = widget.get_editor_property("TimelineSlider")
        self.counter = widget.get_editor_property("FrameText")
        self.heading = widget.get_editor_property("PreviewTitle")
        self.play_label = widget.get_editor_property("PlayPauseLabel")
        self.yaw_input = widget.get_editor_property("SourceYawInput")
        self.arms = ArmAdjustments(widget)
        self.source_clip = None
        self.result = None
        self.selection = None
        self.angle = HOME_AZIMUTH
        self.source_yaw = 0.0
        self.syncing_yaw = False
        self.syncing_slider = False
        self.editing_arms = False
        self.orbit_button = None
        self.orbit_x = 0.0
        self.elapsed = 0.0
        self.bindings = []

        self._bind(self.yaw_input.on_value_changed, self.set_source_yaw)
        for name, yaw in YAW_PRESETS.items():
            button = widget.get_editor_property(name)
            self._bind(button.on_clicked, partial(self.set_source_yaw, yaw))
        for name in ("SourceOrbitButton", "PreviewOrbitButton"):
            button = widget.get_editor_property(name)
            self._bind(button.on_pressed, partial(self._begin_orbit, button))
            self._bind(button.on_released, partial(self._end_orbit, button))
        self.tick_handle = unreal.register_slate_post_tick_callback(self._tick)

    def _bind(self, delegate, callback):
        delegate.add_callable_unique(callback)
        self.bindings.append((delegate, callback))

    def read_selection(self):
        return tuple(self.widget.get_editor_property(name) for name in ("TargetMesh", "SourceIdle", "SourceMesh"))

    def show_inputs(self, target, source_mesh, clip):
        if self.target.model != target:
            self.target.set_model(target)
            self.show_reference()
        if self.source.model != source_mesh or self.source_clip != clip:
            self.source.set_model(source_mesh)
            self.source_clip = clip
            if self.source.mesh:
                self.source.face(self.source_yaw)
                self.source.mesh.play_animation(clip, True)
        self.update_cameras()
        self._update_transport()

    def show_reference(self):
        if self.target.mesh:
            self.target.mesh.set_animation(None)
            self.target.mesh.stop()
        self.result = None
        self.editing_arms = False
        self.arms.row.set_is_enabled(False)
        self._update_heading()

    def show_result(self, clip, editable, target_rig):
        if editable:
            if self.arms.draft and self.arms.draft.get_outer() != self.target.world:
                self.arms.reset()
            self.arms.bind(clip, self.target.model, self.target.mesh, target_rig)
            self.editing_arms = bool(self.arms.joints)
            clip = self.arms.preview_clip
        else:
            self.editing_arms = False
            self.arms.row.set_is_enabled(False)
        self.result = clip
        self.target.mesh.play_animation(clip, False)
        self.target.mesh.stop()
        self._sync_target()
        self._update_heading()

    def set_source_yaw(self, value):
        if self.syncing_yaw or not math.isfinite(value):
            return
        yaw = round(math.remainder(value, 360.0), 1)
        if yaw == -180.0:
            yaw = 180.0
        if abs(self.yaw_input.get_value() - yaw) > 0.0001:
            self.syncing_yaw = True
            try:
                self.yaw_input.set_value(yaw)
            finally:
                self.syncing_yaw = False
        if yaw != self.source_yaw:
            self.source_yaw = yaw
            self.source.face(yaw)
            self.on_action("yaw_changed")

    def _update_heading(self):
        if not self.target.model:
            heading = translate("目标模型", "Target Mesh")
        elif self.result:
            heading = translate("重定向结果", "Retarget Result") + "  ·  " + self.target.model.get_name()
        else:
            heading = translate("目标参考姿势", "Target Reference Pose") + "  ·  " + self.target.model.get_name()
        self.heading.set_text(heading)

    def refresh_language(self):
        self.widget.get_editor_property("SourceHeading").set_text(translate("源动作", "Source Animation"))
        self.widget.get_editor_property("SourceYawLabel").set_text(translate("源朝向 °", "Source Yaw °"))
        self._update_heading()
        self.arms.refresh_language()
        self._update_transport()

    def _begin_orbit(self, button):
        self.orbit_button = button
        self.orbit_x = unreal.WidgetLayoutLibrary.get_mouse_position_on_platform().x
        button.set_cursor(unreal.MouseCursor.GRAB_HAND_CLOSED)

    def _drag_orbit(self):
        button = self.orbit_button
        if not button or not button.has_mouse_capture():
            return
        cursor_x = unreal.WidgetLayoutLibrary.get_mouse_position_on_platform().x
        delta = cursor_x - self.orbit_x
        self.orbit_x = cursor_x
        if delta:
            self.angle = (self.angle - delta * DEGREES_PER_PIXEL) % 360.0
            self.update_cameras()

    def _end_orbit(self, button):
        if self.orbit_button == button:
            self._drag_orbit()
            self.orbit_button = None
        button.set_cursor(unreal.MouseCursor.GRAB_HAND)

    def update_cameras(self):
        self.source.view(self.angle)
        self.target.view(self.angle)

    def toggle_playback(self):
        if self.source_clip:
            if self.source.mesh.is_playing():
                self.source.mesh.stop()
            else:
                self.source.mesh.play(True)
            self._update_transport()

    def scrub(self):
        if self.source_clip and not self.syncing_slider:
            last = self.source_clip.get_editor_property("number_of_sampled_keys") - 1
            frame = round(self.slider.get_value() * last)
            self.source.mesh.stop()
            self.source.mesh.set_position(self.source_clip.get_play_length() * frame / max(1, last), False)
            self._sync_target()
            self._update_transport()

    def rotate(self):
        self.angle = (self.angle + 45.0) % 360.0
        self.update_cameras()

    def edit_arm_angles(self, action):
        if not self.editing_arms or self.arms.syncing:
            return
        if action == "arm_joint":
            self.arms.sync_fields()
            return
        if action == "arm_reset":
            self.arms.reset()
        elif not self.arms.update(self.target.world):
            return
        self.result = self.arms.preview_clip
        self.target.mesh.play_animation(self.result, False)
        self.target.mesh.stop()
        self._sync_target()

    def close(self):
        if self.tick_handle is not None:
            unreal.unregister_slate_post_tick_callback(self.tick_handle)
            self.tick_handle = None
        for delegate, callback in self.bindings:
            delegate.remove_callable(callback)
        self.bindings.clear()
        self.orbit_button = None
        self.source.close()
        self.target.close()

    def _sync_target(self):
        if self.result and self.source_clip:
            position = min(self.source.mesh.get_position(), self.result.get_play_length())
            if abs(self.target.mesh.get_position() - position) > 0.0001:
                self.target.mesh.set_position(position, False)

    def _update_transport(self):
        if not self.source_clip:
            self.counter.set_text(translate("帧 0 / 0", "Frame 0 / 0"))
            self.play_label.set_text(translate("播放", "Play"))
            return
        position = self.source.mesh.get_position()
        length = self.source_clip.get_play_length()
        fraction = max(0.0, min(1.0, position / length)) if length else 0.0
        last = self.source_clip.get_editor_property("number_of_sampled_keys") - 1
        self.syncing_slider = True
        try:
            self.slider.set_value(fraction)
        finally:
            self.syncing_slider = False
        fps = last / length if length else 0.0
        frame_label = translate("帧", "Frame")
        seconds = translate("秒", "s")
        self.counter.set_text(f"{frame_label} {round(fraction * last)} / {last}    {fps:g} fps    {position:.2f} / {length:.2f} {seconds}")
        self.play_label.set_text(translate("暂停", "Pause") if self.source.mesh.is_playing() else translate("播放", "Play"))

    def _tick(self, delta):
        self.elapsed += delta
        if self.elapsed >= 0.075:
            self.elapsed = 0.0
            utility = unreal.get_editor_subsystem(unreal.EditorUtilitySubsystem)
            if utility.find_utility_widget_from_blueprint(self.panel) != self.widget:
                self.close()
                return
            if self.selection != self.read_selection():
                self.on_action("selection")
            self._update_transport()
        self._drag_orbit()
        self._sync_target()
