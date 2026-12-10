---@meta

IRFog = {}

IRFog.Channel = {}

---@type integer
IRFog.Channel.DEFAULT = nil

IRFog.ExploredPolicy = {}

---@type integer
IRFog.ExploredPolicy.DECAY = nil

---@type integer
IRFog.ExploredPolicy.PERSISTENT = nil

IRFog.Face = {}

---@type integer
IRFog.Face.X_NEG = nil

---@type integer
IRFog.Face.X_POS = nil

---@type integer
IRFog.Face.Y_NEG = nil

---@type integer
IRFog.Face.Y_POS = nil

---@type integer
IRFog.Face.Z_NEG = nil

---@type integer
IRFog.Face.Z_POS = nil

IRFog.State = {}

---@type integer
IRFog.State.EXPLORED = nil

---@type integer
IRFog.State.UNEXPLORED = nil

---@type integer
IRFog.State.VISIBLE = nil

function IRFog.addVision(...) end

function IRFog.captureLineOfSight(...) end

function IRFog.clear(...) end

function IRFog.clearRevealSurfaceTreatment(...) end

function IRFog.clearVisions(...) end

function IRFog.evalReveal(...) end

function IRFog.evalRevealFace(...) end

function IRFog.evalRevealSurface(...) end

function IRFog.exploreRadius(...) end

function IRFog.getCell(...) end

function IRFog.getCellChannels(...) end

function IRFog.getEntityReveal(...) end

function IRFog.getExploredPolicy(...) end

function IRFog.getExploredTimeMs(...) end

function IRFog.getRevealSurfacePhase(...) end

function IRFog.getRevealSurfaceTreatment(...) end

function IRFog.getVisionCeiling(...) end

function IRFog.hiddenPolicy(...) end

function IRFog.lineOfSight(...) end

function IRFog.lineOfSightCaptured(...) end

function IRFog.revealRadius(...) end

function IRFog.setCell(...) end

function IRFog.setCellChannels(...) end

function IRFog.setEntityGoverned(...) end

function IRFog.setExploredPolicy(...) end

function IRFog.setExploredTimeMs(...) end

function IRFog.setHiddenPolicy(...) end

function IRFog.setRevealSurfacePhase(...) end

function IRFog.setRevealSurfaceTreatment(...) end

function IRFog.setVision(...) end

function IRFog.setVisionCeiling(...) end

function IRFog.setVisionLineOfSight(...) end
