---@meta

IRRender = {}

IRRender.BloomBlend = {}

---@type integer
IRRender.BloomBlend.ADD = nil

---@type integer
IRRender.BloomBlend.SCREEN = nil

IRRender.LodLevel = {}

---@type integer
IRRender.LodLevel.LOD_0 = nil

---@type integer
IRRender.LodLevel.LOD_1 = nil

---@type integer
IRRender.LodLevel.LOD_2 = nil

---@type integer
IRRender.LodLevel.LOD_3 = nil

---@type integer
IRRender.LodLevel.LOD_4 = nil

function IRRender.canAllocateVoxels(...) end

function IRRender.clearGlitchSubject(...) end

function IRRender.createViewport(...) end

function IRRender.destroyViewport(...) end

function IRRender.entityCanvasCount(...) end

function IRRender.getActiveLodTier(...) end

function IRRender.getCameraZoom(...) end

function IRRender.getGuiCanvasSize(...) end

function IRRender.getViewportSubject(...) end

function IRRender.glitch(...) end

function IRRender.glitchSubject(...) end

function IRRender.isCameraZoomContinuous(...) end

function IRRender.postEffects(...) end

function IRRender.setCameraZoom(...) end

function IRRender.setCameraZoomContinuous(...) end

function IRRender.setExposure(...) end

function IRRender.setGlitch(...) end

function IRRender.setGlitchSubject(...) end

function IRRender.setPostEffects(...) end

function IRRender.setSkyColor(...) end

function IRRender.setSkyIntensity(...) end

function IRRender.setSunAmbient(...) end

function IRRender.setSunDirection(...) end

function IRRender.setSunIntensity(...) end

function IRRender.setViewportCamera(...) end

function IRRender.setViewportFocus(...) end

function IRRender.setViewportRect(...) end

function IRRender.setViewportSubject(...) end

function IRRender.setViewportVisible(...) end

function IRRender.viewportSubjectOversize(...) end
