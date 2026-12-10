---@meta

IRCanvas = {}

IRCanvas.AlignH = {}

---@type integer
IRCanvas.AlignH.CENTER = nil

---@type integer
IRCanvas.AlignH.LEFT = nil

---@type integer
IRCanvas.AlignH.RIGHT = nil

IRCanvas.AlignV = {}

---@type integer
IRCanvas.AlignV.BOTTOM = nil

---@type integer
IRCanvas.AlignV.CENTER = nil

---@type integer
IRCanvas.AlignV.TOP = nil

IRCanvas.Axis = {}

---@type integer
IRCanvas.Axis.SCREEN = nil

---@type integer
IRCanvas.Axis.X = nil

---@type integer
IRCanvas.Axis.Y = nil

IRCanvas.Depth = {}

---@type integer
IRCanvas.Depth.BEHIND = nil

---@type integer
IRCanvas.Depth.FRONT = nil

---@type integer
IRCanvas.Depth.WORLD_FAR = nil

---@type integer
IRCanvas.Depth.WORLD_NEAR = nil

function IRCanvas.createLayer(...) end

function IRCanvas.drawBorder(...) end

function IRCanvas.fillRect(...) end

function IRCanvas.framebufferImage(...) end

function IRCanvas.framebufferSize(...) end

function IRCanvas.image(...) end

function IRCanvas.imageSize(...) end

function IRCanvas.loadImage(...) end

function IRCanvas.measureVoxelRun(...) end

function IRCanvas.measureVoxelText(...) end

function IRCanvas.releaseImage(...) end

function IRCanvas.size(...) end

function IRCanvas.text(...) end

function IRCanvas.voxelRun(...) end

function IRCanvas.voxelRunCell(...) end

function IRCanvas.voxelText(...) end
