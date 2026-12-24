-- Build-time schema only: SCRIPTS does not stage this file, so main.lua sees
-- `HostFixtureCounter` only through the generated registry.

IRComponent.register("HostFixtureCounter", {
    count = { type = "int32", default = 7 },
})

IRSystem.registerSystem({
    name = "HostFixtureCount",
    mode = "codegen",
    components = { "HostFixtureCounter" },
    tick = function(arch)
        for i = 0, arch.length - 1 do
            local counter = arch.HostFixtureCounter:at(i)
            arch.HostFixtureCounter:setAt(i, HostFixtureCounter.new(counter.count + 1))
        end
    end,
})
