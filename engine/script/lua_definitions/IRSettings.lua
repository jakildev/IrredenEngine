---@meta

IRSettings = {}

IRSettings.Kind = {}

---@type integer
IRSettings.Kind.BOOL = nil

---@type integer
IRSettings.Kind.ENUM = nil

---@type integer
IRSettings.Kind.FLOAT = nil

function IRSettings.get(...) end

function IRSettings.list(...) end

function IRSettings.registerBool(...) end

function IRSettings.registerEnum(...) end

function IRSettings.registerFloat(...) end

function IRSettings.set(...) end
