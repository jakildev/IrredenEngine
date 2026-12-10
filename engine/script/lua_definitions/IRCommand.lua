---@meta

IRCommand = {}

IRCommand.BindStatus = {}

---@type integer
IRCommand.BindStatus.ALREADY_BOUND = nil

---@type integer
IRCommand.BindStatus.BOUND = nil

---@type integer
IRCommand.BindStatus.CONFLICT = nil

---@type integer
IRCommand.BindStatus.INVALID_CHORD = nil

---@type integer
IRCommand.BindStatus.NOT_BOUND = nil

---@type integer
IRCommand.BindStatus.UNKNOWN_ACTION = nil

IRCommand.CommandName = {}

---@type integer
IRCommand.CommandName.BACKGROUND_ZOOM_IN = nil

---@type integer
IRCommand.CommandName.BACKGROUND_ZOOM_OUT = nil

---@type integer
IRCommand.CommandName.CLOSE_WINDOW = nil

---@type integer
IRCommand.CommandName.EXAMPLE = nil

---@type integer
IRCommand.CommandName.GUI_ZOOM_IN = nil

---@type integer
IRCommand.CommandName.GUI_ZOOM_OUT = nil

---@type integer
IRCommand.CommandName.LOCK_VOXEL_SCALE = nil

---@type integer
IRCommand.CommandName.MOVE_CAMERA_DOWN_END = nil

---@type integer
IRCommand.CommandName.MOVE_CAMERA_DOWN_START = nil

---@type integer
IRCommand.CommandName.MOVE_CAMERA_LEFT_END = nil

---@type integer
IRCommand.CommandName.MOVE_CAMERA_LEFT_START = nil

---@type integer
IRCommand.CommandName.MOVE_CAMERA_RIGHT_END = nil

---@type integer
IRCommand.CommandName.MOVE_CAMERA_RIGHT_START = nil

---@type integer
IRCommand.CommandName.MOVE_CAMERA_UP_END = nil

---@type integer
IRCommand.CommandName.MOVE_CAMERA_UP_START = nil

---@type integer
IRCommand.CommandName.NULL_COMMAND = nil

---@type integer
IRCommand.CommandName.RANDOMIZE_VOXELS = nil

---@type integer
IRCommand.CommandName.RECORD_START = nil

---@type integer
IRCommand.CommandName.RECORD_STOP = nil

---@type integer
IRCommand.CommandName.RECORD_TOGGLE = nil

---@type integer
IRCommand.CommandName.RESHAPE_RECTANGULAR_PRISM = nil

---@type integer
IRCommand.CommandName.RESHAPE_SPHERE = nil

---@type integer
IRCommand.CommandName.SCREENSHOT = nil

---@type integer
IRCommand.CommandName.SCREENSHOT_CANVAS = nil

---@type integer
IRCommand.CommandName.SET_TRIXEL_COLOR = nil

---@type integer
IRCommand.CommandName.SPAWN_PARTICLE_MOUSE_POSITION = nil

---@type integer
IRCommand.CommandName.STOP_VELOCITY = nil

---@type integer
IRCommand.CommandName.TOGGLE_CULLING_FREEZE = nil

---@type integer
IRCommand.CommandName.TOGGLE_CULLING_MINIMAP = nil

---@type integer
IRCommand.CommandName.TOGGLE_HELP_OVERLAY = nil

---@type integer
IRCommand.CommandName.TOGGLE_PERF_HUD = nil

---@type integer
IRCommand.CommandName.TOGGLE_PERIODIC_IDLE_PAUSE = nil

---@type integer
IRCommand.CommandName.TOGGLE_SETTINGS_MENU = nil

---@type integer
IRCommand.CommandName.UNLOCK_VOXEL_SCALE = nil

---@type integer
IRCommand.CommandName.ZOOM_IN = nil

---@type integer
IRCommand.CommandName.ZOOM_OUT = nil

IRCommand.Suite = {}

---@type integer
IRCommand.Suite.CAMERA = nil

---@type integer
IRCommand.Suite.CAPTURE = nil

function IRCommand.actionKeys(...) end

function IRCommand.addActionKey(...) end

function IRCommand.bindPrefab(...) end

function IRCommand.clearActionKeys(...) end

function IRCommand.createCommand(...) end

function IRCommand.findAction(...) end

function IRCommand.findActionConflicts(...) end

function IRCommand.fire(...) end

function IRCommand.fireByName(...) end

function IRCommand.getRegisteredBindings(...) end

function IRCommand.invokeAction(...) end

function IRCommand.isButtonBound(...) end

function IRCommand.registerAction(...) end

function IRCommand.registerSuite(...) end

function IRCommand.removeActionKey(...) end

function IRCommand.replaceActionKey(...) end

function IRCommand.restoreActionDefaults(...) end

function IRCommand.searchActions(...) end

function IRCommand.setActionContextActive(...) end

function IRCommand.suiteDefaults(...) end

function IRCommand.unregisterAction(...) end
