-- Components and systems of the steering demo. The codegen tool turns this file
-- into C++ at build time; main.lua runs it again to read the system ids. Tick
-- bodies cannot read file-scope numbers, so each names its own constants.
--
-- Start a float sum at 0.0: a local declared as 0 is an int32, and assigning a
-- float to it stops the build.

IRComponent.register("Agent", {
    goal = 0, -- id of the flow field being followed; the two fields are 0 and 1
    neighbours = 0,
})

IRComponent.register("SpeedHistory", {
    speeds = { type = "float", count = 8, default = 0 },
    head = 0,
    smoothed = { type = "float", default = 0 },
    wraps = 0,
})

-- Present while an agent rests at its goal. `excludes` takes this handle:
-- IRComponent.Arrived reads nil inside the codegen tool, which drops the filter.
local Arrived = IRComponent.register("Arrived", { rest = 0 })

SteeringSteerSysId = IRSystem.registerSystem({
    name = "SteeringSteer",
    mode = "codegen",
    components = { "Agent", IRComponent.C_Velocity3D },
    reads = { IRComponent.C_WorldTransform },
    excludes = { Arrived },
    concurrency = IRSystem.Concurrency.PARALLEL_FOR,
    tick = function(arch)
        for i = 0, arch.length - 1 do
            local cruiseSpeed = 20.0
            local gatherRadius = 2.0
            local minDistanceSquared = 0.25
            local separationBudget = 6.0
            local separationWeight = 0.3
            local maxSeparation = 0.8
            local stepSeconds = 1.0 / 60.0

            local position = arch.C_WorldTransform:getField(i, "translation")
            local goal = arch.Agent:getField(i, "goal")
            local flowX = IRNav.flowX(goal, position.x, position.y)
            local flowY = IRNav.flowY(goal, position.x, position.y)

            local hits = IRSpatial.gather(position.x, position.y, position.z, gatherRadius, 16)
            local neighbours = 0
            local spent = 0.0
            local pushX = 0.0
            local pushY = 0.0
            for k = 0, math.min(hits - 1, 15) do
                local dx = position.x - IRSpatial.hitX(k)
                local dy = position.y - IRSpatial.hitY(k)
                local distanceSquared = dx * dx + dy * dy
                -- The agent is one of its own hits, at distance zero.
                if distanceSquared > 0.0001 then
                    local weight = 1.0 / math.max(distanceSquared, minDistanceSquared)
                    neighbours = neighbours + 1
                    spent = spent + weight
                    pushX = pushX + dx * weight
                    pushY = pushY + dy * weight
                end
                if spent > separationBudget then
                    break
                end
            end
            arch.Agent:setField(i, "neighbours", neighbours)

            local push = math.sqrt(pushX * pushX + pushY * pushY)
            local scale = separationWeight
            if push * separationWeight > maxSeparation then
                scale = maxSeparation / push
            end
            pushX = pushX * scale
            pushY = pushY * scale
            local velocityX = (flowX + pushX) * cruiseSpeed
            local velocityY = (flowY + pushY) * cruiseSpeed
            -- The flow inside an obstacle is zero, so a step that separation
            -- would carry into one follows the flow alone. An agent already
            -- inside keeps the push, which is its only way out.
            local aheadX = position.x + velocityX * stepSeconds
            local aheadY = position.y + velocityY * stepSeconds
            if IRNav.distance(goal, aheadX, aheadY) < 0.0
                and IRNav.distance(goal, position.x, position.y) >= 0.0
            then
                velocityX = flowX * cruiseSpeed
                velocityY = flowY * cruiseSpeed
            end
            arch.C_Velocity3D:setField(i, "velocity", vec3.new(velocityX, velocityY, 0.0))
        end
    end,
})

-- Caps the steered speed at the mean of the last eight, so an agent accelerates
-- out of a rest. It never lengthens a step: steering has checked for an obstacle
-- only as far as the speed it asked for.
SteeringHistorySysId = IRSystem.registerSystem({
    name = "SteeringHistory",
    mode = "codegen",
    components = { "SpeedHistory", IRComponent.C_Velocity3D },
    concurrency = IRSystem.Concurrency.PARALLEL_FOR,
    tick = function(arch)
        for i = 0, arch.length - 1 do
            local velocity = arch.C_Velocity3D:getField(i, "velocity")
            local speed = math.sqrt(velocity.x * velocity.x + velocity.y * velocity.y)
            local head = arch.SpeedHistory:getField(i, "head")
            arch.SpeedHistory:setElem(i, "speeds", head, speed)
            local sum = 0.0
            for k = 0, 7 do
                sum = sum + arch.SpeedHistory:getElem(i, "speeds", k)
            end
            local smoothed = sum / 8.0
            arch.SpeedHistory:setField(i, "smoothed", smoothed)
            if smoothed < speed then
                local scale = smoothed / speed
                arch.C_Velocity3D:setField(
                    i,
                    "velocity",
                    vec3.new(velocity.x * scale, velocity.y * scale, 0.0)
                )
            end
            local nextHead = (head + 1) % 8
            arch.SpeedHistory:setField(i, "head", nextHead)
            if nextHead == 0 then
                arch.SpeedHistory:setField(i, "wraps", arch.SpeedHistory:getField(i, "wraps") + 1)
            end
        end
    end,
})

-- Arrival and rest stay SERIAL: parallel workers stage deferred changes in an
-- order that varies between runs, which reorders the rows `gather` returns and
-- makes every later path differ.
SteeringArrivalSysId = IRSystem.registerSystem({
    name = "SteeringArrival",
    mode = "codegen",
    components = { IRComponent.C_Velocity3D },
    reads = { "Agent", IRComponent.C_WorldTransform },
    excludes = { Arrived },
    concurrency = IRSystem.Concurrency.SERIAL,
    tick = function(arch)
        for i = 0, arch.length - 1 do
            local arrivalRadius = 12.0
            local position = arch.C_WorldTransform:getField(i, "translation")
            local remaining = IRNav.distance(arch.Agent:getField(i, "goal"), position.x, position.y)
            -- Negative means blocked or outside the field.
            if remaining >= 0.0 and remaining < arrivalRadius then
                arch.C_Velocity3D:setField(i, "velocity", vec3.new(0.0, 0.0, 0.0))
                IREntity.deferredSetComponent(arch.entityAt(i), Arrived, { rest = 30 })
            end
        end
    end,
})

SteeringRestSysId = IRSystem.registerSystem({
    name = "SteeringRest",
    mode = "codegen",
    components = { "Arrived", "Agent" },
    concurrency = IRSystem.Concurrency.SERIAL,
    tick = function(arch)
        for i = 0, arch.length - 1 do
            local rest = arch.Arrived:getField(i, "rest") - 1
            arch.Arrived:setField(i, "rest", rest)
            if rest <= 0 then
                arch.Agent:setField(i, "goal", 1 - arch.Agent:getField(i, "goal"))
                IREntity.deferredRemoveComponent(arch.entityAt(i), Arrived)
            end
        end
    end,
})
