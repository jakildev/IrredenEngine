---@meta

IRCollision = {}

IRCollision.Layer = {}

---@type integer
IRCollision.Layer.COLLISION_LAYER_DEFAULT = nil

---@type integer
IRCollision.Layer.COLLISION_LAYER_NOTE_BLOCK = nil

---@type integer
IRCollision.Layer.COLLISION_LAYER_NOTE_PLATFORM = nil

---@type integer
IRCollision.Layer.COLLISION_LAYER_PARTICLE = nil

function IRCollision.contacts(...) end

function IRCollision.onOverlapEnter(...) end

function IRCollision.onOverlapExit(...) end
