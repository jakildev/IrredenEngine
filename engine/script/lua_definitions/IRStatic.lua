---@meta

IRStatic = {}

IRStatic.FreezeResult = {}

---@type integer
IRStatic.FreezeResult.ALREADY_STATIC = nil

---@type integer
IRStatic.FreezeResult.FROZEN = nil

---@type integer
IRStatic.FreezeResult.GPU_TRANSFORM = nil

---@type integer
IRStatic.FreezeResult.MISSING = nil

---@type integer
IRStatic.FreezeResult.NOT_GRID = nil

---@type integer
IRStatic.FreezeResult.PARENT_NOT_STATIC = nil

---@type integer
IRStatic.FreezeResult.SKELETAL = nil

function IRStatic.freeze(...) end

function IRStatic.isSettled(...) end

function IRStatic.isStatic(...) end

function IRStatic.resettle(...) end

function IRStatic.stats(...) end

function IRStatic.thaw(...) end
