"""Validation and aggregation tests for Renderer runtime status records."""

import json
import fcntl
import os
from pathlib import Path
import sys
import tempfile
from types import SimpleNamespace
import unittest
from unittest.mock import patch


class _Logger:
    def __getattr__(self, _name):
        return lambda *_args, **_kwargs: None


sys.modules.setdefault("decky", SimpleNamespace(logger=_Logger()))

from py_modules.mako_plugin import runtime_state as runtime_state_module  # noqa: E402
from py_modules.mako_plugin.runtime_state import RuntimeStateService  # noqa: E402


def _profile(name: str, multiplier: int) -> dict[str, object]:
    return {
        "name": name,
        "gpu": None,
        "multiplier": multiplier,
        "frame_generation_provisioned": True,
        "frame_generation_enabled": True,
        "scaling_enabled": True,
        "scaling_method": "ls1",
        "scaling_factor": 1.5,
        "scaling_supersampling": False,
        "scaling_sharpness": 0.5,
        "frame_generation_refresh_threshold": 0,
        "base_fps_cap": 45,
        "adaptive": False,
        "adaptive_auto_base_fps_cap": False,
        "adaptive_fractional_real_frame_priority": "high",
        "target_fps": 90,
        "adaptive_target_refresh_rate": False,
        "adaptive_max_multiplier": multiplier,
        "adaptive_stable_cadence": True,
        "dynamic_cadence_recovery": False,
        "dynamic_cadence_probe_interval_seconds": 2.0,
        "ultra_performance": False,
        "flow_scale": 0.85,
        "effective_flow_scale": 0.85,
        "performance_mode": False,
        "effective_performance_mode": False,
        "pacing": "none",
        "required_generated_capacity": max(1, multiplier - 1),
    }


class SteamFrameLimitTests(unittest.IsolatedAsyncioTestCase):
    def setUp(self):
        temporary = tempfile.TemporaryDirectory()
        self.addCleanup(temporary.cleanup)
        self.service = RuntimeStateService(_Logger())
        self.addCleanup(self.service.release_steam_frame_limit)
        self.service.runtime_state_dir = Path(temporary.name) / "runtime-state"
        self.path = self.service.runtime_state_dir / "steam-frame-limit"

    async def test_only_live_readings_are_locked_and_renewal_does_not_rewrite(self):
        publish = self.service.set_steam_frame_limit
        self.assertTrue(publish(3240220, 60))
        first = self.service._steam_expiry
        with self.path.open("rb") as reader:
            self.assertEqual(reader.read(), b"3240220 60\n")
            with self.assertRaises(BlockingIOError):
                fcntl.flock(reader, fcntl.LOCK_SH | fcntl.LOCK_NB)
            self.assertTrue(publish(3240220, 60))
            self.assertTrue(first.cancelled())
            self.assertEqual(self.path.stat().st_ino, os.fstat(reader.fileno()).st_ino)
            self.assertTrue(publish(3240220, 0))
            fcntl.flock(reader, fcntl.LOCK_SH | fcntl.LOCK_NB)
            self.assertEqual(self.path.read_bytes(), b"3240220 0\n")
        self.assertTrue(publish(730, 90))
        self.assertTrue(publish(3240220, None))
        with self.path.open("rb") as reader:
            self.assertEqual(reader.read(), b"730 90\n")
            with self.assertRaises(BlockingIOError):
                fcntl.flock(reader, fcntl.LOCK_SH | fcntl.LOCK_NB)
            self.assertTrue(publish(730, None))
            fcntl.flock(reader, fcntl.LOCK_SH | fcntl.LOCK_NB)

    async def test_stopped_frontend_expires_and_bad_inputs_are_ignored(self):
        publish = self.service.set_steam_frame_limit
        for invalid in (False, 0, -1, 769, 2**32, "1"):
            self.assertFalse(publish(invalid, 60))
        for invalid in (True, -1, 1001, 60.2, "60"):
            self.assertFalse(publish(730, invalid))
        self.assertFalse(self.path.exists())
        with patch.object(runtime_state_module.asyncio, "get_running_loop") as loop:
            self.assertTrue(publish(0xffffffff, 1000))
            delay, expire = loop.return_value.call_later.call_args.args
            self.assertEqual(delay, 15)
            expire()
        with self.path.open("rb") as reader:
            fcntl.flock(reader, fcntl.LOCK_SH | fcntl.LOCK_NB)
        self.assertIsNone(self.service._steam_limit)


class RuntimeStateTests(unittest.TestCase):
    def setUp(self):
        self.temporary_directory = tempfile.TemporaryDirectory()
        self.runtime_directory = Path(self.temporary_directory.name)
        self.service = RuntimeStateService(_Logger())
        self.service.runtime_state_dir = self.runtime_directory
        process_start_ticks = self.service._process_start_ticks(os.getpid())
        assert process_start_ticks is not None
        self.process_start_ticks = process_start_ticks

    def tearDown(self):
        self.temporary_directory.cleanup()

    def _record(
            self, *, role: str = "frame-generation",
            phase: str = "active", context: int = 1,
            updated: int = 100, profile: str = "game-profile",
            process_start_ticks: int | None = None,
            error: str | None = None) -> dict[str, object]:
        return {
            "schema_version": 5,
            "pid": os.getpid(),
            "process_start_ticks": (
                self.process_start_ticks
                if process_start_ticks is None
                else process_start_ticks
            ),
            "context": context,
            "role": role,
            "updated_unix_ms": updated,
            "state_revision": 9,
            "phase": phase,
            "reason": "configuration-update",
            "pending": {
                "frame_generation_private": phase != "active",
                "spatial_private": False,
                "swapchain_recreation": False,
                "process_restart": False,
            },
            "applied_generated_capacity": 1,
            "frame_generation_active": role == "frame-generation",
            "frame_generation_unavailable": None,
            "spatial_scaling": {
                "active": role == "spatial-scaling",
                "activation_supported": True,
                "inactive_reason": None,
                "constraint_reason": None,
                "source_width": 960,
                "source_height": 540,
                "presentation_width": 1280,
                "presentation_height": 720,
                "gamescope_target_width": 1280,
                "gamescope_target_height": 800,
                "requested_method": "ls1",
                "active_method": (
                    "ls1" if role == "spatial-scaling" else "native"
                ),
                "effective_factor": 4 / 3,
                "pipeline": (
                    "pre-frame-generation"
                    if role == "spatial-scaling" else "inactive"
                ),
                "supersampling_active": False,
                "fallback_reason": None,
                "non_supersampling_factor_ceiling": 4 / 3,
            },
            "requested": _profile(profile, 5),
            "applied": _profile(profile, 2),
            "error": error,
        }

    def _write(self, name: str, record: dict[str, object]) -> Path:
        path = self.runtime_directory / name
        path.write_text(json.dumps(record), encoding="utf-8")
        return path

    def test_gpu_headroom_status_and_older_renderer_defaults(self):
        record = self._record()
        path = self._write("headroom.json", record)
        context = self.service._read_context(path)
        self.assertIsNotNone(context)
        self.assertEqual(context["gpu_headroom_state"], "unavailable")
        self.assertEqual(context["applied"]["gpu_headroom_percent"], 0)
        record["gpu_headroom_state"] = "frame-rate-floor"
        record["applied"]["gpu_headroom_percent"] = 15
        self._write("headroom.json", record)
        context = self.service._read_context(path)
        self.assertEqual(context["gpu_headroom_state"], "frame-rate-floor")
        self.assertEqual(context["applied"]["gpu_headroom_percent"], 15)
        record["gpu_headroom_state"] = 42
        self._write("headroom.json", record)
        self.assertIsNone(self.service._read_context(path))

    def test_display_refresh_is_optional_and_validated(self):
        record = self._record()
        path = self._write("refresh.json", record)
        self.assertIsNone(self.service._read_context(path)["display_refresh_hz"])
        record["display_refresh_hz"] = 90
        self._write("refresh.json", record)
        self.assertEqual(self.service._read_context(path)["display_refresh_hz"], 90)
        # A compositor's 0 or an implausible rate leaves the refresh unknown
        # without hiding the rest of the context.
        for implausible in (0, 5000):
            record["display_refresh_hz"] = implausible
            self._write("refresh.json", record)
            context = self.service._read_context(path)
            self.assertIsNotNone(context, implausible)
            self.assertIsNone(context["display_refresh_hz"], implausible)
        for invalid in (True, "120"):
            record["display_refresh_hz"] = invalid
            self._write("refresh.json", record)
            self.assertIsNone(self.service._read_context(path), invalid)

    def test_partitioned_output_limit_is_optional_and_validated_separately(self):
        record = self._record()
        record["display_refresh_hz"] = 90
        path = self._write("limit.json", record)
        self.assertIsNone(self.service._read_context(path)["partitioned_output_limit_fps"])
        for value, expected in ((45, 45), (0, None), (None, None), (1001, None)):
            record["partitioned_output_limit_fps"] = value
            context = self.service._read_context(self._write("limit.json", record))
            self.assertEqual(context["display_refresh_hz"], 90)
            self.assertEqual(context["partitioned_output_limit_fps"], expected)
        record["partitioned_output_limit_fps"] = True
        self.assertIsNone(self.service._read_context(self._write("limit.json", record)))

    def test_frame_generation_unavailable_is_nullable_and_validated(self):
        record = self._record()
        path = self._write("offscreen.json", record)
        context = self.service._read_context(path)
        self.assertIsNotNone(context)
        self.assertIsNone(context["frame_generation_unavailable"])
        record["frame_generation_unavailable"] = {"reason": "offscreen-x11-window"}
        self._write("offscreen.json", record)
        context = self.service._read_context(path)
        self.assertEqual(context["frame_generation_unavailable"], {
            "reason": "offscreen-x11-window",
        })
        record["frame_generation_unavailable"]["reason"] = 123
        self._write("offscreen.json", record)
        self.assertIsNone(self.service._read_context(path))
        record["frame_generation_unavailable"] = "offscreen"
        self._write("offscreen.json", record)
        self.assertIsNone(self.service._read_context(path))

    def test_waiting_frame_generation_policy_is_optional_and_validated(self):
        record = self._record()
        path = self._write("waiting.json", record)
        context = self.service._read_context(path)
        self.assertIsNotNone(context)
        self.assertIsNone(context["pending"]["frame_generation_policy"])
        record["pending"]["swapchain_recreation"] = True
        # Renderers before the Partitioned notice omit its Real FPS: Fixed or Adaptive.
        record["pending"]["frame_generation_policy"] = {"adaptive": False, "multiplier": 5}
        self._write("waiting.json", record)
        context = self.service._read_context(path)
        self.assertEqual(
            context["pending"]["frame_generation_policy"],
            {"adaptive": False, "multiplier": 5, "partitioned_real_fps": 0},
        )
        for real_fps in (0, 1, 30, 1000):
            with self.subTest(real_fps=real_fps):
                record["pending"]["frame_generation_policy"] = {
                    "adaptive": False, "multiplier": 4, "partitioned_real_fps": real_fps,
                }
                self._write("waiting.json", record)
                context = self.service._read_context(path)
                self.assertEqual(
                    context["pending"]["frame_generation_policy"],
                    {"adaptive": False, "multiplier": 4, "partitioned_real_fps": real_fps},
                )
        for invalid in (
            {"adaptive": False, "multiplier": 6},
            {"adaptive": "no", "multiplier": 4},
            {"adaptive": False, "multiplier": 4, "partitioned_real_fps": 1001},
            {"adaptive": False, "multiplier": 4, "partitioned_real_fps": -1},
            {"adaptive": False, "multiplier": 4, "partitioned_real_fps": 30.5},
            {"adaptive": False, "multiplier": 4, "partitioned_real_fps": True},
            {"adaptive": False, "multiplier": 4, "partitioned_real_fps": None},
            5,
        ):
            with self.subTest(invalid=invalid):
                record["pending"]["frame_generation_policy"] = invalid
                self._write("waiting.json", record)
                self.assertIsNone(self.service._read_context(path))

    def test_valid_contexts_are_filtered_sorted_and_aggregated(self):
        self._write(
            "fg.json",
            self._record(phase="draining", context=4, updated=200),
        )
        self._write(
            "scaling.json",
            self._record(
                role="spatial-scaling", context=5, updated=100,
            ),
        )

        status = self.service.get_status("game-profile")

        self.assertTrue(status["success"])
        self.assertEqual(status["phase"], "draining")
        self.assertEqual(
            [context["context"] for context in status["contexts"]],
            [4, 5],
        )
        self.assertEqual(
            status["contexts"][0]["requested"]["multiplier"], 5
        )
        self.assertFalse(
            status["contexts"][0]["spatial_scaling"]["active"]
        )
        self.assertTrue(status["contexts"][0]["frame_generation_active"])
        self.assertEqual(
            status["contexts"][1]["spatial_scaling"]["active_method"],
            "ls1",
        )
        self.assertEqual(
            self.service.get_status("another-profile")["phase"], "inactive"
        )

    def test_running_app_context_is_returned_under_another_profile(self):
        self._write("game.json", self._record(profile="other-game"))
        owners: list[tuple[int, str]] = []

        def belongs(process_id: int, app_id: str) -> bool:
            owners.append((process_id, app_id))
            return app_id == "302510"

        with patch.object(runtime_state_module, "process_belongs_to_steam_app", belongs):
            matched = self.service.get_status("mako", "302510")
            other_app = self.service.get_status("mako", "22330")
            without_app = self.service.get_status("mako")

        self.assertEqual(
            [context["applied"]["name"] for context in matched["contexts"]],
            ["other-game"],
        )
        self.assertEqual(other_app["contexts"], [])
        self.assertEqual(without_app["contexts"], [])
        self.assertEqual(owners, [(os.getpid(), "302510"), (os.getpid(), "22330")])

    def test_flatpak_namespace_context_is_not_attributed_to_a_host_app(self):
        path = self._write(
            "flatpak.json",
            self._record(
                profile="other-game",
                process_start_ticks=self.process_start_ticks + 1,
            ),
        )
        lock_path = path.with_name(path.name + ".lock")
        descriptor = os.open(lock_path, os.O_CREAT | os.O_RDWR, 0o600)
        try:
            fcntl.flock(descriptor, fcntl.LOCK_EX | fcntl.LOCK_NB)
            with patch.object(
                    runtime_state_module, "process_belongs_to_steam_app",
                    return_value=True):
                status = self.service.get_status("mako", "302510")
            self.assertEqual(status["contexts"], [])
            self.assertEqual(
                len(self.service.get_status("other-game")["contexts"]), 1
            )
        finally:
            fcntl.flock(descriptor, fcntl.LOCK_UN)
            os.close(descriptor)

    def test_failed_context_has_aggregate_priority(self):
        self._write(
            "restart.json",
            self._record(phase="process-restart", context=6),
        )
        self._write(
            "failed.json",
            self._record(
                phase="failed", context=7, error="replacement failed"
            ),
        )

        status = self.service.get_status()

        self.assertEqual(status["phase"], "failed")
        self.assertEqual(status["contexts"][0]["error"], "replacement failed")

    def test_legacy_menu_suspension_field_is_ignored(self):
        record = self._record()
        record["frame_generation_menu_suspended"] = True
        record["requested"].pop("frame_generation_provisioned")
        record["applied"].pop("frame_generation_provisioned")
        self._write("legacy-menu-status.json", record)

        status = self.service.get_status("game-profile")

        self.assertEqual(len(status["contexts"]), 1)
        self.assertNotIn(
            "frame_generation_menu_suspended", status["contexts"][0]
        )
        self.assertTrue(
            status["contexts"][0]["applied"][
                "frame_generation_provisioned"
            ]
        )

    def test_refresh_target_is_optional_for_older_records_and_strict_when_present(self):
        legacy = self._record(context=1)
        for profile in (legacy["requested"], legacy["applied"]):
            profile.pop("adaptive_target_refresh_rate")
        self._write("old-target.json", legacy)
        automatic = self._record(context=2)
        for profile in (automatic["requested"], automatic["applied"]):
            profile["adaptive_target_refresh_rate"] = True
            profile["adaptive"] = True
        automatic["applied"]["target_fps"] = 60
        self._write("automatic-target.json", automatic)
        invalid = self._record(context=3)
        invalid["applied"]["adaptive_target_refresh_rate"] = "true"
        self._write("invalid-target.json", invalid)

        contexts = {entry["context"]: entry for entry in self.service.get_status()["contexts"]}
        self.assertEqual({1, 2}, contexts.keys())
        self.assertFalse(contexts[1]["applied"]["adaptive_target_refresh_rate"])
        self.assertTrue(contexts[2]["applied"]["adaptive_target_refresh_rate"])
        self.assertEqual(90, contexts[2]["requested"]["target_fps"])
        self.assertEqual(60, contexts[2]["applied"]["target_fps"])

    def test_scaler_anti_aliasing_defaults_for_older_records_and_is_validated(self):
        record = self._record()
        path = self._write("anti-aliasing.json", record)
        context = self.service._read_context(path)
        self.assertIsNotNone(context)
        self.assertFalse(context["applied"]["scaling_anti_aliasing"])
        self.assertFalse(context["spatial_scaling"]["anti_aliasing_active"])
        self.assertIsNone(context["spatial_scaling"]["anti_aliasing_inactive_reason"])

        record["applied"]["scaling_anti_aliasing"] = True
        record["spatial_scaling"]["anti_aliasing_active"] = False
        record["spatial_scaling"]["anti_aliasing_inactive_reason"] = "hdr-output"
        self._write("anti-aliasing.json", record)
        context = self.service._read_context(path)
        self.assertTrue(context["applied"]["scaling_anti_aliasing"])
        self.assertEqual("hdr-output", context["spatial_scaling"]["anti_aliasing_inactive_reason"])

        for field, value in (
            ("anti_aliasing_active", "yes"),
            ("anti_aliasing_inactive_reason", 7),
        ):
            invalid = json.loads(json.dumps(record))
            invalid["spatial_scaling"][field] = value
            self._write("anti-aliasing.json", invalid)
            self.assertIsNone(self.service._read_context(path), field)

    def test_hdr_precision_defaults_for_older_records_and_preserves_pending_choice(self):
        self._write("old-hdr.json", self._record(context=1))
        pending = self._record(context=2)
        pending["requested"]["hdr_quality"] = "balanced"
        pending["applied"]["hdr_quality"] = "quality"
        self._write("pending-hdr.json", pending)
        invalid = self._record(context=3)
        invalid["applied"]["hdr_quality"] = "true"
        self._write("invalid-hdr.json", invalid)
        contexts = {entry["context"]: entry for entry in self.service.get_status()["contexts"]}
        self.assertEqual({1, 2}, contexts.keys())
        self.assertEqual("quality", contexts[1]["applied"]["hdr_quality"])
        self.assertEqual("balanced", contexts[2]["requested"]["hdr_quality"])
        self.assertEqual("quality", contexts[2]["applied"]["hdr_quality"])

    def test_lsfg_model_defaults_for_older_records_and_preserves_next(self):
        self._write("old-lsfg.json", self._record(context=1))
        next_model = self._record(context=2)
        next_model["requested"]["frame_generation_model"] = "lossless-scaling"
        next_model["requested"]["lsfg_model"] = "lsfg-4.0"
        # LSFG 4.0 is unavailable, so the Renderer runs MAKO FG.
        next_model["applied"]["frame_generation_model"] = "mako-fg"
        next_model["applied"]["lsfg_model"] = "lsfg-4.0"
        self._write("next-lsfg.json", next_model)
        invalid = self._record(context=3)
        invalid["applied"]["lsfg_model"] = 31
        self._write("invalid-lsfg.json", invalid)
        # Tester builds before the 5.9.0 release report LSFG 4.0 as "lsfg-4".
        early = self._record(context=4)
        early["requested"]["lsfg_model"] = "lsfg-4"
        early["applied"]["lsfg_model"] = "lsfg-4"
        self._write("early-lsfg.json", early)
        contexts = {entry["context"]: entry for entry in self.service.get_status()["contexts"]}
        self.assertEqual({1, 2, 4}, contexts.keys())
        self.assertEqual("lsfg-4.0", contexts[4]["requested"]["lsfg_model"])
        self.assertEqual("lsfg-4.0", contexts[4]["applied"]["lsfg_model"])
        self.assertEqual("lsfg-3.1", contexts[1]["requested"]["lsfg_model"])
        self.assertEqual("lsfg-3.1", contexts[1]["applied"]["lsfg_model"])
        self.assertEqual("lsfg-4.0", contexts[2]["requested"]["lsfg_model"])
        self.assertEqual("mako-fg", contexts[2]["applied"]["frame_generation_model"])
        self.assertEqual("lsfg-4.0", contexts[2]["applied"]["lsfg_model"])

    def test_stale_pid_identity_is_ignored_without_mutating_files(self):
        path = self._write(
            "stale.json",
            self._record(process_start_ticks=self.process_start_ticks + 1),
        )
        lock_path = path.with_name(path.name + ".lock")
        lock_path.write_text("", encoding="utf-8")

        status = self.service.get_status()

        self.assertEqual(status["contexts"], [])
        self.assertTrue(path.exists())
        self.assertTrue(lock_path.exists())

    def test_status_poll_does_not_clean_orphaned_files(self):
        lock_path = self.runtime_directory / "orphan.json.lock"
        temporary_path = self.runtime_directory / "orphan.json.tmp"
        lock_path.write_text("", encoding="utf-8")
        temporary_path.write_text("incomplete", encoding="utf-8")

        first_status = self.service.get_status()
        second_status = self.service.get_status()

        self.assertTrue(first_status["success"])
        self.assertTrue(second_status["success"])
        self.assertTrue(lock_path.exists())
        self.assertTrue(temporary_path.exists())

    def test_symlinked_runtime_directory_is_not_cleaned(self):
        target_directory = self.runtime_directory / "target-runtime-state"
        target_directory.mkdir()
        path = target_directory / "stale.json"
        path.write_text(
            json.dumps(
                self._record(
                    process_start_ticks=self.process_start_ticks + 1
                )
            ),
            encoding="utf-8",
        )
        lock_path = target_directory / "stale.json.lock"
        lock_path.write_text("", encoding="utf-8")
        linked_directory = self.runtime_directory / "linked-runtime-state"
        linked_directory.symlink_to(target_directory, target_is_directory=True)
        self.service.runtime_state_dir = linked_directory

        status = self.service.get_status()

        self.assertTrue(status["success"])
        self.assertEqual(status["contexts"], [])
        self.assertTrue(path.exists())
        self.assertTrue(lock_path.exists())

    def test_held_liveness_lock_accepts_flatpak_pid_namespace_record(self):
        path = self._write(
            "flatpak.json",
            self._record(process_start_ticks=self.process_start_ticks + 1),
        )
        lock_path = path.with_name(path.name + ".lock")
        descriptor = os.open(lock_path, os.O_CREAT | os.O_RDWR, 0o600)
        try:
            fcntl.flock(descriptor, fcntl.LOCK_EX | fcntl.LOCK_NB)

            status = self.service.get_status("game-profile")

            self.assertEqual(len(status["contexts"]), 1)
            self.assertEqual(status["contexts"][0]["context"], 1)
            self.assertTrue(path.exists())
        finally:
            fcntl.flock(descriptor, fcntl.LOCK_UN)
            os.close(descriptor)

    def test_held_liveness_lock_preserves_unknown_schema_record(self):
        record = self._record(process_start_ticks=self.process_start_ticks + 1)
        record["schema_version"] = 6
        path = self._write("newer.json", record)
        lock_path = path.with_name(path.name + ".lock")
        descriptor = os.open(lock_path, os.O_CREAT | os.O_RDWR, 0o600)
        try:
            fcntl.flock(descriptor, fcntl.LOCK_EX | fcntl.LOCK_NB)

            status = self.service.get_status()

            self.assertTrue(status["success"])
            self.assertEqual(status["contexts"], [])
            self.assertTrue(path.exists())
            self.assertTrue(lock_path.exists())
        finally:
            fcntl.flock(descriptor, fcntl.LOCK_UN)
            os.close(descriptor)

    def test_malformed_oversized_and_linked_records_are_ignored(self):
        (self.runtime_directory / "malformed.json").write_text(
            "{not-json", encoding="utf-8"
        )
        (self.runtime_directory / "oversized.json").write_bytes(
            b"x" * (64 * 1024 + 1)
        )
        target = self.runtime_directory / "target.txt"
        target.write_text(json.dumps(self._record()), encoding="utf-8")
        (self.runtime_directory / "linked.json").symlink_to(target)
        invalid_method = self._record(context=8)
        invalid_method["spatial_scaling"]["active_method"] = "unknown"
        self._write("invalid-method.json", invalid_method)
        invalid_pipeline = self._record(context=9)
        invalid_pipeline["spatial_scaling"]["pipeline"] = "unordered"
        self._write("invalid-pipeline.json", invalid_pipeline)

        status = self.service.get_status()

        self.assertTrue(status["success"])
        self.assertEqual(status["contexts"], [])
        self.assertTrue((self.runtime_directory / "malformed.json").exists())
        self.assertTrue((self.runtime_directory / "oversized.json").exists())
        self.assertTrue((self.runtime_directory / "linked.json").is_symlink())
        self.assertTrue(target.exists())
        self.assertTrue((self.runtime_directory / "invalid-method.json").exists())
        self.assertTrue((self.runtime_directory / "invalid-pipeline.json").exists())


if __name__ == "__main__":
    unittest.main()
