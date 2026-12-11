---@meta

IRDialog = {}

IRDialog.Mode = {}

---@type integer
IRDialog.Mode.OPEN_FILE = nil

---@type integer
IRDialog.Mode.OPEN_FILES = nil

---@type integer
IRDialog.Mode.OPEN_FOLDER = nil

IRDialog.Status = {}

---@type integer
IRDialog.Status.ACCEPTED = nil

---@type integer
IRDialog.Status.CANCELLED = nil

---@type integer
IRDialog.Status.FAILED = nil

---@type integer
IRDialog.Status.REFUSED = nil

---@type integer
IRDialog.Status.UNSUPPORTED = nil

function IRDialog.open(...) end
