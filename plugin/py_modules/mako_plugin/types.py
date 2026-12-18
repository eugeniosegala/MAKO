"""
Type definitions for MAKO Decky responses.
"""

from typing import Literal, TypedDict, Optional, List, NotRequired
from .config_schema import ConfigurationData
from .shader_parameters import ShaderEffectParameters


class BaseResponse(TypedDict):
    """Base response structure"""
    success: bool


class ServiceResponse(BaseResponse):
    """Response emitted by :class:`BaseService` response builders."""

    message: str
    error: Optional[str]


class InstallationResponse(ServiceResponse):
    """Response for installation operations"""
    pass


class UninstallationResponse(ServiceResponse):
    """Response for uninstallation operations"""
    removed_files: Optional[List[str]]


class InstallationResult(ServiceResponse, total=False):
    """Unified public install/uninstall RPC payload."""

    removed_files: Optional[List[str]]
    flatpak_extensions_updated: List[str]
    flatpak_refresh_error: str


MakoFgShaderState = Literal["not-prepared", "preparing", "ready", "failed", "unavailable"]


class MakoFgShaderStatusResponse(TypedDict):
    """Whether MAKO FG's GPU shaders are compiled for the installed release and driver."""

    success: bool
    state: MakoFgShaderState
    completed_steps: int
    total_steps: int
    seconds: Optional[float]
    finished_at: Optional[int]
    error: Optional[str]


class MakoFgShaderPreparationResponse(TypedDict):
    """Whether a MAKO FG shader preparation started or was already running."""

    success: bool
    error: Optional[str]


class InstallationCheckResponse(TypedDict):
    """Response for installation check"""
    installed: bool
    lib_exists: bool
    json_exists: bool
    script_exists: bool
    lib_path: str
    json_path: str
    script_path: str
    installed_engine_version: Optional[str]
    expected_engine_version: Optional[str]
    engine_version_known: bool
    engine_update_required: bool
    host_architecture: Optional[str]
    host_architecture_supported: bool
    system_renderer_notice: Optional[str]
    error: Optional[str]


class DllDetectionResponse(TypedDict):
    """Response for DLL detection"""
    detected: bool
    path: Optional[str]
    source: Optional[str]
    message: Optional[str]
    error: Optional[str]


class ModelStatusResponse(TypedDict):
    """Model preflight only; null means the inspector could not establish support.

    ``tested`` is set only for a compatible model: whether MAKO was tested with
    exactly these shaders. ``branch_advice`` names the Lossless Scaling Steam
    branch to suggest, or is null when switching branch would not help.
    """

    compatible: Optional[bool]
    reason: Optional[str]
    tested: Optional[bool]
    branch_advice: Optional[str]


class ConfigurationPathFields(TypedDict, total=False):
    """Optional editor metadata available from profile-read operations."""

    vkbasalt_config_path: str
    separate_power_modes: bool
    power_mode: str
    power_source: str
    custom_shader_effects: List["CustomShaderEffect"]


class CustomShaderEffect(TypedDict):
    """A custom FX assignment in the selected profile's vkBasalt file."""

    id: str
    name: str
    path: str


class ConfigurationResponse(ServiceResponse, ConfigurationPathFields):
    """Response for configuration operations"""
    config: Optional[ConfigurationData]


class LaunchOptionResponse(TypedDict):
    """Resolved wrapper command and its explanatory copy."""

    launch_option: str
    wrapper_path: str
    instructions: str
    explanation: str


class FgmodCheckRequiredResponse(BaseResponse):
    """Fields emitted on every DeckyFG compatibility-directory check."""

    exists: bool


class FgmodCheckResponse(FgmodCheckRequiredResponse, total=False):
    """Presence of the user's DeckyFG compatibility directory."""

    path: str
    error: Optional[str]


class ProfileDetails(TypedDict):
    """Public identity and process matching for one profile."""

    profile_name: str
    display_name: str
    kind: str
    steam_app_id: Optional[str]
    processes: List[str]


class ProfilesResponse(ServiceResponse):
    """Response for profile operations"""
    profiles: Optional[List[str]]
    current_profile: Optional[str]
    profile_details: Optional[List[ProfileDetails]]


class ProfileResponse(ServiceResponse, total=False):
    """Response for single profile operations"""
    profile_name: Optional[str]
    current_profile: Optional[str]
    profile: Optional[ProfileDetails]
    changed: Optional[bool]
    game_running: Optional[bool]
    power_source: str
    remote_play_running: Optional[bool]


class RemotePlayResponse(ServiceResponse):
    """Native Steam Remote Play override and exact-client runtime status."""
    installed: bool
    managed: bool
    available: bool
    running: bool
    frame_generation_active: bool
    profile_name: str
    pids: List[int]
    conflict: bool
    steam_updated: bool


RuntimeApplicationPhase = Literal[
    "inactive",
    "active",
    "debouncing",
    "preparing",
    "draining",
    "failed",
    "swapchain-recreation",
    "process-restart",
]


class RuntimeProfileSnapshot(TypedDict):
    """Renderer-owned requested or applied profile state."""

    name: str
    gpu: Optional[str]
    multiplier: int
    frame_generation_provisioned: bool
    frame_generation_model: NotRequired[str]
    lsfg_model: NotRequired[str]
    frame_generation_enabled: bool
    scaling_enabled: bool
    scaling_method: str
    scaling_factor: float
    scaling_supersampling: bool
    scaling_sharpness: float
    scaling_anti_aliasing: bool
    hdr_quality: str
    frame_generation_refresh_threshold: int
    base_fps_cap: int
    partitioned_real_fps: int
    gpu_headroom_percent: int
    adaptive: bool
    adaptive_auto_base_fps_cap: bool
    adaptive_fractional_real_frame_priority: str
    target_fps: int
    adaptive_target_refresh_rate: bool
    adaptive_max_multiplier: int
    adaptive_stable_cadence: bool
    dynamic_cadence_recovery: bool
    dynamic_cadence_probe_interval_seconds: float
    ultra_performance: bool
    flow_scale: float
    effective_flow_scale: float
    performance_mode: bool
    effective_performance_mode: bool
    pacing: str
    required_generated_capacity: int


class RuntimePendingFrameGenerationPolicy(TypedDict):
    """A Fixed or Partitioned multiplier, or Adaptive ceiling, waiting for room in the game's swapchain.

    ``partitioned_real_fps`` is the requested Partitioned Real FPS, or 0 when
    the waiting policy is Fixed or Adaptive or the Renderer predates the field.
    """

    adaptive: bool
    multiplier: int
    partitioned_real_fps: int


class RuntimePendingState(TypedDict):
    """Outstanding runtime boundaries for one Renderer context."""

    frame_generation_private: bool
    spatial_private: bool
    swapchain_recreation: bool
    process_restart: bool
    frame_generation_policy: Optional[RuntimePendingFrameGenerationPolicy]


RuntimeScalingMethod = Literal["native", "mako", "ls1", "ls1-performance"]
RuntimeScalingPipeline = Literal[
    "inactive", "pre-frame-generation", "post-frame-generation"
]


class RuntimeSpatialScalingState(TypedDict):
    """Effective scaling state for one Renderer context."""

    active: bool
    activation_supported: bool
    inactive_reason: Optional[str]
    constraint_reason: Optional[str]
    source_width: int
    source_height: int
    presentation_width: int
    presentation_height: int
    gamescope_target_width: int
    gamescope_target_height: int
    requested_method: RuntimeScalingMethod
    active_method: RuntimeScalingMethod
    effective_factor: float
    pipeline: RuntimeScalingPipeline
    supersampling_active: bool
    fallback_reason: Optional[str]
    anti_aliasing_active: bool
    anti_aliasing_inactive_reason: Optional[str]
    non_supersampling_factor_ceiling: Optional[float]


class RuntimeFrameGenerationUnavailable(TypedDict):
    """Why Frame Generation cannot run for a context."""

    reason: str


class RuntimeContextState(TypedDict):
    """One validated active Renderer context status record."""

    pid: int
    process_start_ticks: int
    context: int
    role: str
    updated_unix_ms: int
    state_revision: int
    phase: RuntimeApplicationPhase
    reason: str
    pending: RuntimePendingState
    applied_generated_capacity: int
    frame_generation_active: bool
    frame_generation_unavailable: Optional[RuntimeFrameGenerationUnavailable]
    gpu_headroom_state: str
    display_refresh_hz: Optional[int]
    partitioned_output_limit_fps: Optional[int]
    spatial_scaling: RuntimeSpatialScalingState
    requested: RuntimeProfileSnapshot
    applied: RuntimeProfileSnapshot
    error: Optional[str]


class RuntimeStatusResponse(ServiceResponse):
    """Aggregate requested-versus-applied state for active contexts."""

    phase: RuntimeApplicationPhase
    contexts: List[RuntimeContextState]


class ShaderParametersResponse(ServiceResponse):
    effects: list[ShaderEffectParameters]
