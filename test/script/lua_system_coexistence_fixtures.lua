-- Coexistence regression coverage: one .lua file declaring, per pair, one CODEGEN system
-- (no `mode` field, so it follows the codegen tool's --default-mode=codegen)
-- and one EVAL system (explicit `mode = "eval"`). Exercises the per-system
-- mode override path: at build time the codegen tool emits
-- `createSystem_CoexistAddOneCodegen()` for the CODEGEN system and skips
-- C++ emission for the EVAL system. At runtime, the same .lua file is
-- loaded again — IRComponent.register returns the existing C++-bound handle
-- (no duplicate-registration error), the unmarked IRSystem.registerSystem
-- call no-ops because the LuaScript runtime default matches the build-time
-- default (CODEGEN), and the `mode = "eval"` call registers via the
-- existing T-101 dynamic path.
--
-- Component names use a `Coexist` prefix to keep them distinct from the
-- T-106/T-107 fixtures so all three test binaries can coexist in one
-- IrredenEngineTest run without colliding on Lua name registration.

IRComponent.register('CoexistPos', {
    x = { type = 'float', default = 0 },
})

-- CODEGEN system (mode absent → uses creation default CODEGEN).
-- Adds 1 to pos.x per tick. The codegen tool emits this as a typed
-- `IRSystem::createSystem<C_CoexistPos>` specialisation.
CoexistCodegenSysId = IRSystem.registerSystem({
    name = 'CoexistAddOneCodegen',
    components = { 'CoexistPos' },
    tick = function(arch)
        for i = 0, arch.length - 1 do
            local p = arch.CoexistPos:at(i)
            arch.CoexistPos:setAt(i, CoexistPos.new(p.x + 1.0))
        end
    end,
})

-- EVAL system (explicit mode override). Adds 10 to pos.x per tick. The
-- codegen tool skips C++ emission; the runtime LuaScript registers it via
-- the existing IComponentDataLuaTyped / createSystemDynamic path. The
-- captured SystemId is parked in a global so the C++ test side can pluck
-- it for `replaceSystemBody` exercise without relying on lookup-by-name
-- (which SystemManager does not expose).
CoexistEvalSysId = IRSystem.registerSystem({
    name = 'CoexistAddTenEval',
    mode = 'eval',
    components = { 'CoexistPos' },
    tick = function(arch)
        for i = 0, arch.length - 1 do
            local p = arch.CoexistPos:at(i)
            arch.CoexistPos:setAt(i, CoexistPos.new(p.x + 10.0))
        end
    end,
})

-- ---- One deferred-component body, registered in both modes ----------------
--
-- `coexistTagTick` attaches or replaces `CoexistTagged` on rows at or above
-- the threshold and removes it from the rest. `CoexistEvalRow` splits the
-- entities: the CODEGEN system skips its rows, the EVAL system runs on only
-- those.

IRComponent.register('CoexistTagSource', {
    value = { type = 'float', default = 0 },
})
IRComponent.register('CoexistTagged', {
    kept  = 7,
    stamp = { type = 'float', default = 0 },
})
IRComponent.register('CoexistEvalRow', {})

local function coexistTagTick(arch)
    for i = 0, arch.length - 1 do
        local s = arch.CoexistTagSource:at(i)
        local e = arch.entityAt(i)
        if s.value >= 10.0 then
            IREntity.deferredSetComponent(e, IRComponent.CoexistTagged, { stamp = s.value })
        else
            IREntity.deferredRemoveComponent(e, IRComponent.CoexistTagged)
        end
    end
end

IRSystem.registerSystem({
    name = 'CoexistTagCodegen',
    components = { 'CoexistTagSource' },
    excludes = { 'CoexistEvalRow' },
    tick = coexistTagTick,
})

CoexistTagEvalSysId = IRSystem.registerSystem({
    name = 'CoexistTagEval',
    mode = 'eval',
    components = { 'CoexistTagSource', 'CoexistEvalRow' },
    tick = coexistTagTick,
})

-- ---- Row and field access: one body each, registered in both modes --------
--
-- `coexistRowTick` rebuilds whole rows with `:at` / `.new` / `:setAt`;
-- `coexistFieldTick` reads and writes single fields over two components, a
-- `reads` column, a vector field and an engine transform. `pos` is read before
-- the write to it and used after, so both modes must hand out a copy.

IRComponent.register('CoexistMover', {
    hits  = 0,
    live  = false,
    pos   = { type = 'vec3' },
    speed = { type = 'float', default = 0 },
})
IRComponent.register('CoexistScale', {
    factor = { type = 'float', default = 1 },
})

local function coexistRowTick(arch)
    for i = 0, arch.length - 1 do
        local m = arch.CoexistMover:at(i)
        arch.CoexistMover:setAt(i, CoexistMover.new(
            m.hits + 1, m.speed > 1.0, m.pos, m.speed * 2.0))
    end
end

local function coexistFieldTick(arch)
    for i = 0, arch.length - 1 do
        local step = arch.CoexistMover:getField(i, 'speed') *
                     arch.CoexistScale:getField(i, 'factor')
        local pos = arch.CoexistMover:getField(i, 'pos')
        local translation = arch.C_LocalTransform:getField(i, 'translation')
        arch.CoexistMover:setField(i, 'pos', vec3.new(pos.x + step, pos.y, translation.z))
        arch.CoexistMover:setField(i, 'hits', arch.CoexistMover:getField(i, 'hits') + 1)
        arch.CoexistMover:setField(i, 'live', step > 1.0)
        arch.C_LocalTransform:setField(i, 'translation',
            vec3.new(translation.x + step, translation.y + pos.x, translation.z))
    end
end

IRSystem.registerSystem({
    name = 'CoexistRowCodegen',
    components = { 'CoexistMover' },
    excludes = { 'CoexistEvalRow' },
    tick = coexistRowTick,
})

CoexistRowEvalSysId = IRSystem.registerSystem({
    name = 'CoexistRowEval',
    mode = 'eval',
    components = { 'CoexistMover', 'CoexistEvalRow' },
    tick = coexistRowTick,
})

IRSystem.registerSystem({
    name = 'CoexistFieldCodegen',
    components = { 'CoexistMover', IRComponent.C_LocalTransform },
    reads = { 'CoexistScale' },
    excludes = { 'CoexistEvalRow' },
    tick = coexistFieldTick,
})

CoexistFieldEvalSysId = IRSystem.registerSystem({
    name = 'CoexistFieldEval',
    mode = 'eval',
    components = { 'CoexistMover', IRComponent.C_LocalTransform, 'CoexistEvalRow' },
    reads = { 'CoexistScale' },
    tick = coexistFieldTick,
})
