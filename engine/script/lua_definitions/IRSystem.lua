---@meta

IRSystem = {}

IRSystem.Concurrency = {}

---@type integer
IRSystem.Concurrency.MAIN_THREAD = nil

---@type integer
IRSystem.Concurrency.PARALLEL_FOR = nil

---@type integer
IRSystem.Concurrency.SERIAL = nil

IRSystem.SystemName = {}

---@type integer
IRSystem.SystemName.ACCELERATION_3D = nil

---@type integer
IRSystem.SystemName.ACTIONS_WINDOW = nil

---@type integer
IRSystem.SystemName.ACTION_ANIMATION = nil

---@type integer
IRSystem.SystemName.ANGULAR_VELOCITY_DAMPED = nil

---@type integer
IRSystem.SystemName.ANIMATION_COLOR = nil

---@type integer
IRSystem.SystemName.ANIMATION_MOTION_COLOR_SHIFT = nil

---@type integer
IRSystem.SystemName.AUTO_SPIN_LOCAL_TRANSFORM = nil

---@type integer
IRSystem.SystemName.AUTO_YAW_ROTATE = nil

---@type integer
IRSystem.SystemName.BAKE_SUN_SHADOW_MAP = nil

---@type integer
IRSystem.SystemName.BUILD_LIGHT_OCCLUSION_GRID = nil

---@type integer
IRSystem.SystemName.BUILD_SPATIAL_INDEX = nil

---@type integer
IRSystem.SystemName.CAMERA_KEY_DRAG_PAN = nil

---@type integer
IRSystem.SystemName.CAMERA_KEY_DRAG_ROTATE = nil

---@type integer
IRSystem.SystemName.CAMERA_MOUSE_PAN = nil

---@type integer
IRSystem.SystemName.CAMERA_MOUSE_ROTATE = nil

---@type integer
IRSystem.SystemName.CAMERA_SCROLL_ZOOM = nil

---@type integer
IRSystem.SystemName.CANVAS_DRAW = nil

---@type integer
IRSystem.SystemName.CANVAS_RESIDENCY = nil

---@type integer
IRSystem.SystemName.COLLISION_EVENT_CLEAR = nil

---@type integer
IRSystem.SystemName.COLLISION_NOTE_PLATFORM = nil

---@type integer
IRSystem.SystemName.COLLISION_RESPONSE = nil

---@type integer
IRSystem.SystemName.COMPUTE_DISTANCE_HIZ = nil

---@type integer
IRSystem.SystemName.COMPUTE_LIGHT_VOLUME = nil

---@type integer
IRSystem.SystemName.COMPUTE_SUN_SHADOW = nil

---@type integer
IRSystem.SystemName.COMPUTE_VOXEL_AO = nil

---@type integer
IRSystem.SystemName.CONTACT_MIDI_TRIGGER = nil

---@type integer
IRSystem.SystemName.CONTACT_NOTE_BURST = nil

---@type integer
IRSystem.SystemName.CONTACT_TRIGGER_GLOW = nil

---@type integer
IRSystem.SystemName.CYCLE_BOUNDARY_DETECT = nil

---@type integer
IRSystem.SystemName.DEBUG_CULLING_MINIMAP = nil

---@type integer
IRSystem.SystemName.DEBUG_OVERLAY = nil

---@type integer
IRSystem.SystemName.DISPATCH_LUA_OVERLAP = nil

---@type integer
IRSystem.SystemName.ENTITY_CANVAS_TO_FRAMEBUFFER = nil

---@type integer
IRSystem.SystemName.ENTITY_HOVER_DETECT = nil

---@type integer
IRSystem.SystemName.EXAMPLE = nil

---@type integer
IRSystem.SystemName.FOG_LOS_BUILD = nil

---@type integer
IRSystem.SystemName.FOG_REVEAL_EVAL = nil

---@type integer
IRSystem.SystemName.FOG_REVEAL_EVAL_CANVAS = nil

---@type integer
IRSystem.SystemName.FOG_REVEAL_EVAL_CANVAS_GHOST = nil

---@type integer
IRSystem.SystemName.FOG_REVEAL_EVAL_GHOST = nil

---@type integer
IRSystem.SystemName.FOG_REVEAL_EVAL_SHAPE = nil

---@type integer
IRSystem.SystemName.FOG_REVEAL_EVAL_SHAPE_GHOST = nil

---@type integer
IRSystem.SystemName.FOG_SUBJECT_ADOPT = nil

---@type integer
IRSystem.SystemName.FOG_SUBJECT_ADOPT_CANVAS = nil

---@type integer
IRSystem.SystemName.FOG_SUBJECT_ADOPT_SHAPE = nil

---@type integer
IRSystem.SystemName.FOG_SUBJECT_EXEMPT = nil

---@type integer
IRSystem.SystemName.FOG_SUBJECT_EXEMPT_CANVAS = nil

---@type integer
IRSystem.SystemName.FOG_SUBJECT_EXEMPT_SHAPE = nil

---@type integer
IRSystem.SystemName.FOG_TO_TRIXEL = nil

---@type integer
IRSystem.SystemName.FRAMEBUFFER_GLITCH = nil

---@type integer
IRSystem.SystemName.FRAMEBUFFER_POST_EFFECTS = nil

---@type integer
IRSystem.SystemName.FRAMEBUFFER_TO_SCREEN = nil

---@type integer
IRSystem.SystemName.GATE_VOXEL_SETS_BY_LOD = nil

---@type integer
IRSystem.SystemName.GIZMO_DRAG = nil

---@type integer
IRSystem.SystemName.GIZMO_HOVER = nil

---@type integer
IRSystem.SystemName.GIZMO_SCREEN_SPACE_SIZE = nil

---@type integer
IRSystem.SystemName.GLOBAL_MODIFIER_DECAY = nil

---@type integer
IRSystem.SystemName.GOTO_3D = nil

---@type integer
IRSystem.SystemName.GRAVITY_3D = nil

---@type integer
IRSystem.SystemName.GUI_CANVAS_TO_SCREEN = nil

---@type integer
IRSystem.SystemName.GUI_TEXT_RENDER = nil

---@type integer
IRSystem.SystemName.HELP_OVERLAY = nil

---@type integer
IRSystem.SystemName.HITBOX_MOUSE_TEST = nil

---@type integer
IRSystem.SystemName.HITBOX_MOUSE_TEST_GUI = nil

---@type integer
IRSystem.SystemName.IMAGE_TO_FRAMEBUFFER = nil

---@type integer
IRSystem.SystemName.INPUT_GAMEPAD = nil

---@type integer
IRSystem.SystemName.INPUT_KEY_MOUSE = nil

---@type integer
IRSystem.SystemName.INPUT_MIDI_MESSAGE_IN = nil

---@type integer
IRSystem.SystemName.LAMBDA_MODIFIER_DECAY = nil

---@type integer
IRSystem.SystemName.LAYOUT_COMPUTE = nil

---@type integer
IRSystem.SystemName.LIFETIME = nil

---@type integer
IRSystem.SystemName.LIGHTING_TO_TRIXEL = nil

---@type integer
IRSystem.SystemName.LOD_UPDATE = nil

---@type integer
IRSystem.SystemName.MIDI_DELAY_PROCESS = nil

---@type integer
IRSystem.SystemName.MIDI_LUA_DISPATCH = nil

---@type integer
IRSystem.SystemName.MIDI_NOTE_SPACING = nil

---@type integer
IRSystem.SystemName.MIDI_SEQUENCE_OUT = nil

---@type integer
IRSystem.SystemName.MODIFIER_DECAY = nil

---@type integer
IRSystem.SystemName.MODIFIER_RESOLVE_EXEMPT = nil

---@type integer
IRSystem.SystemName.MODIFIER_RESOLVE_GLOBAL = nil

---@type integer
IRSystem.SystemName.MODIFIER_RESOLVE_LAMBDA = nil

---@type integer
IRSystem.SystemName.NULL_SYSTEM = nil

---@type integer
IRSystem.SystemName.OUTPUT_MIDI_MESSAGE_OUT = nil

---@type integer
IRSystem.SystemName.PERF_HUD = nil

---@type integer
IRSystem.SystemName.PERF_STATS_OVERLAY = nil

---@type integer
IRSystem.SystemName.PERIODIC_IDLE = nil

---@type integer
IRSystem.SystemName.PERIODIC_IDLE_MIDI_TRIGGER = nil

---@type integer
IRSystem.SystemName.PERIODIC_IDLE_NOTE_BURST = nil

---@type integer
IRSystem.SystemName.PERIODIC_IDLE_POSITION_OFFSET = nil

---@type integer
IRSystem.SystemName.PLANT_GROW = nil

---@type integer
IRSystem.SystemName.PREFAB_LOD_PARTS = nil

---@type integer
IRSystem.SystemName.PROPAGATE_CANVAS_PARTS = nil

---@type integer
IRSystem.SystemName.PROPAGATE_CANVAS_ROTATION = nil

---@type integer
IRSystem.SystemName.PROPAGATE_CHUNK_MEMBERSHIP = nil

---@type integer
IRSystem.SystemName.PROPAGATE_TRANSFORM = nil

---@type integer
IRSystem.SystemName.REACTIVE_RETURN_3D = nil

---@type integer
IRSystem.SystemName.REBUILD_DETACHED_VOXELS = nil

---@type integer
IRSystem.SystemName.REBUILD_GRID_VOXELS = nil

---@type integer
IRSystem.SystemName.REBUILD_GRID_VOXELS_IMPLICIT = nil

---@type integer
IRSystem.SystemName.RENDERING_SCREEN_VIEW = nil

---@type integer
IRSystem.SystemName.RENDERING_TILE_SELECTOR = nil

---@type integer
IRSystem.SystemName.RENDERING_VELOCITY_2D_ISO = nil

---@type integer
IRSystem.SystemName.RENDER_GPU_PARTICLES_TO_TRIXEL = nil

---@type integer
IRSystem.SystemName.RENDER_STATELESS_PARTICLES_TO_TRIXEL = nil

---@type integer
IRSystem.SystemName.RESOLVE_PER_AXIS_SCREEN_DEPTH = nil

---@type integer
IRSystem.SystemName.RESOLVE_SUN_DIRECTION = nil

---@type integer
IRSystem.SystemName.RHYTHMIC_LAUNCH = nil

---@type integer
IRSystem.SystemName.ROTATION_TARGET_LOCAL_TRANSFORM = nil

---@type integer
IRSystem.SystemName.SCENE_APPLY = nil

---@type integer
IRSystem.SystemName.SCREEN_TEXT = nil

---@type integer
IRSystem.SystemName.SCREEN_TEXT_TO_FRAMEBUFFER = nil

---@type integer
IRSystem.SystemName.SCREEN_VIEW = nil

---@type integer
IRSystem.SystemName.SEED_STAGED_VOXELS = nil

---@type integer
IRSystem.SystemName.SETTINGS_MENU = nil

---@type integer
IRSystem.SystemName.SHAPES_TO_TRIXEL = nil

---@type integer
IRSystem.SystemName.SIM_CLOCK_ADVANCE = nil

---@type integer
IRSystem.SystemName.SPAWN_GLOW = nil

---@type integer
IRSystem.SystemName.SPRING_COLOR = nil

---@type integer
IRSystem.SystemName.SPRING_PLATFORM = nil

---@type integer
IRSystem.SystemName.SPRITE_ANIMATION_ADVANCE = nil

---@type integer
IRSystem.SystemName.SPRITE_TO_SCREEN = nil

---@type integer
IRSystem.SystemName.SYNC_VIEWPORT_SUBJECTS = nil

---@type integer
IRSystem.SystemName.TEXTURE_SCROLL = nil

---@type integer
IRSystem.SystemName.TEXT_TO_TRIXEL = nil

---@type integer
IRSystem.SystemName.TIMER_FIRE = nil

---@type integer
IRSystem.SystemName.TRIXEL_GLITCH = nil

---@type integer
IRSystem.SystemName.TRIXEL_TO_FRAMEBUFFER = nil

---@type integer
IRSystem.SystemName.TRIXEL_TO_FRAMEBUFFER_FRAME_DATA = nil

---@type integer
IRSystem.SystemName.TRIXEL_TO_TRIXEL = nil

---@type integer
IRSystem.SystemName.UPDATE_GPU_PARTICLES = nil

---@type integer
IRSystem.SystemName.UPDATE_JOINT_MATRICES = nil

---@type integer
IRSystem.SystemName.UPDATE_VOXEL_POSITIONS_GPU = nil

---@type integer
IRSystem.SystemName.UPDATE_VOXEL_SET_CHILDREN = nil

---@type integer
IRSystem.SystemName.VELOCITY_3D = nil

---@type integer
IRSystem.SystemName.VELOCITY_DRAG = nil

---@type integer
IRSystem.SystemName.VIDEO_ENCODER = nil

---@type integer
IRSystem.SystemName.VIEWPORT_TO_FRAMEBUFFER = nil

---@type integer
IRSystem.SystemName.VOXEL_PICKING = nil

---@type integer
IRSystem.SystemName.VOXEL_POOL = nil

---@type integer
IRSystem.SystemName.VOXEL_SET_RESHAPER = nil

---@type integer
IRSystem.SystemName.VOXEL_SQUASH_STRETCH = nil

---@type integer
IRSystem.SystemName.VOXEL_TO_TRIXEL_STAGE_1 = nil

---@type integer
IRSystem.SystemName.WIDGET_APPLY_CHECKBOX = nil

---@type integer
IRSystem.SystemName.WIDGET_APPLY_DROPDOWN = nil

---@type integer
IRSystem.SystemName.WIDGET_APPLY_LIST = nil

---@type integer
IRSystem.SystemName.WIDGET_APPLY_NUMBER_FIELD = nil

---@type integer
IRSystem.SystemName.WIDGET_APPLY_RADIO = nil

---@type integer
IRSystem.SystemName.WIDGET_APPLY_SCROLL = nil

---@type integer
IRSystem.SystemName.WIDGET_APPLY_SLIDER = nil

---@type integer
IRSystem.SystemName.WIDGET_APPLY_TEXT_INPUT = nil

---@type integer
IRSystem.SystemName.WIDGET_INPUT = nil

---@type integer
IRSystem.SystemName.WIDGET_INPUT_PANEL_DRAG = nil

---@type integer
IRSystem.SystemName.WIDGET_INPUT_SPLITTER = nil

---@type integer
IRSystem.SystemName.WIDGET_LUA_DISPATCH = nil

---@type integer
IRSystem.SystemName.WIDGET_RENDER_BUTTON = nil

---@type integer
IRSystem.SystemName.WIDGET_RENDER_CHECKBOX = nil

---@type integer
IRSystem.SystemName.WIDGET_RENDER_COLOR_SWATCH = nil

---@type integer
IRSystem.SystemName.WIDGET_RENDER_DOCK_PREVIEW = nil

---@type integer
IRSystem.SystemName.WIDGET_RENDER_DROPDOWN = nil

---@type integer
IRSystem.SystemName.WIDGET_RENDER_HINTS = nil

---@type integer
IRSystem.SystemName.WIDGET_RENDER_IMAGE = nil

---@type integer
IRSystem.SystemName.WIDGET_RENDER_LABEL = nil

---@type integer
IRSystem.SystemName.WIDGET_RENDER_LIST = nil

---@type integer
IRSystem.SystemName.WIDGET_RENDER_NUMBER_FIELD = nil

---@type integer
IRSystem.SystemName.WIDGET_RENDER_PANEL = nil

---@type integer
IRSystem.SystemName.WIDGET_RENDER_RADIO = nil

---@type integer
IRSystem.SystemName.WIDGET_RENDER_SCROLL = nil

---@type integer
IRSystem.SystemName.WIDGET_RENDER_SLIDER = nil

---@type integer
IRSystem.SystemName.WIDGET_RENDER_SPLITTER = nil

---@type integer
IRSystem.SystemName.WIDGET_RENDER_TEXT_INPUT = nil

---@type integer
IRSystem.SystemName.WIDGET_SYNC_ACTION_HINTS = nil

function IRSystem.accumulatedDeltaTime(...) end

function IRSystem.appendSystem(...) end

function IRSystem.clearPipeline(...) end

function IRSystem.findSystem(...) end

function IRSystem.getAccumulatedTicks(...) end

function IRSystem.getSystemCadence(...) end

function IRSystem.getSystemCadenceOffset(...) end

function IRSystem.insertSystemAfter(...) end

function IRSystem.insertSystemBefore(...) end

function IRSystem.registerPipeline(...) end

function IRSystem.registerPipelineGroups(...) end

function IRSystem.registerSystem(...) end

function IRSystem.replaceSystemBody(...) end

function IRSystem.setSystemCadence(...) end

function IRSystem.setSystemCadenceOffset(...) end

function IRSystem.systemId(...) end
