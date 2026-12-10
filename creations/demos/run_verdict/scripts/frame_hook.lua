local C_RunVerdictMarker = IRComponent.register("RunVerdictMarker", { seen = false })
IREntity.singleton(C_RunVerdictMarker)

local markerSystem = IRSystem.registerSystem({
    name = "RunVerdictMarker",
    components = { C_RunVerdictMarker },
    tick = function(arch)
        for index = 0, arch.length - 1 do
            if not arch.RunVerdictMarker:getField(index, "seen") then
                arch.RunVerdictMarker:setField(index, "seen", true)
                print("[run-verdict-demo] first-frame")
                runVerdictOnFirstFrame()
            end
        end
    end,
})

IRSystem.registerPipeline(IRTime.UPDATE, { markerSystem })
