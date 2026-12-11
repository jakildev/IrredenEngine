---@meta

IRModifier = {}

IRModifier.Transform = {}

---@type integer
IRModifier.Transform.ADD = nil

---@type integer
IRModifier.Transform.CLAMP_MAX = nil

---@type integer
IRModifier.Transform.CLAMP_MIN = nil

---@type integer
IRModifier.Transform.MULTIPLY = nil

---@type integer
IRModifier.Transform.OVERRIDE = nil

---@type integer
IRModifier.Transform.SET = nil

function IRModifier.add(...) end

function IRModifier.addGlobal(...) end

function IRModifier.addGlobalQuat(...) end

function IRModifier.addGlobalVec3(...) end

function IRModifier.addLambda(...) end

function IRModifier.addQuat(...) end

function IRModifier.addVec3(...) end

function IRModifier.applyToField(...) end

function IRModifier.applyToFieldQuat(...) end

function IRModifier.applyToFieldVec3(...) end

function IRModifier.fieldId(...) end

function IRModifier.fieldName(...) end

---@type integer
IRModifier.kInvalidFieldId = nil

function IRModifier.registerField(...) end

function IRModifier.registerFieldQuat(...) end

function IRModifier.registerFieldVec3(...) end

function IRModifier.removeBySource(...) end

function IRModifier.resolved(...) end

function IRModifier.resolvedQuat(...) end

function IRModifier.resolvedVec3(...) end
