-- Components are codegen'd as `C_CodegenSys*` structs; systems are
-- codegen'd as `IRScript::CodegenRegistry::
-- createSystem_*()` functions whose tick body translates the Lua DSL into
-- typed C++. The sibling test file `lua_system_codegen_test.cpp` drives
-- both paths and asserts behavioral parity with the EVAL register surface.
--
-- The component names use a `CodegenSys` prefix to keep them distinct from
-- the component-only fixture (`CodegenHp` / `CodegenVel` /...) so both
-- fixtures can coexist in the same test binary without colliding on Lua
-- name registration.

local CodegenSysPosHandle = IRComponent.register('CodegenSysPos', {
    x = { type = 'float', default = 0 },
    y = { type = 'float', default = 0 },
})

IRComponent.register('CodegenSysVel', {
    x = { type = 'float', default = 0 },
    y = { type = 'float', default = 0 },
})

IRComponent.register('CodegenSysHp', {
    current = 100,
    max = 100,
})

IRComponent.register('CodegenSysSkip', { dummy = 0 })

-- Packed vec3 / ivec3 fields consumed inside a CODEGEN tick.
IRComponent.register('CodegenSysBody', {
    pos = { type = 'vec3', default = { 0, 0, 0 } },
    cell = { type = 'ivec3', default = { 0, 0, 0 } },
})

IRComponent.register('CodegenSysQuat', {
    rotation = { type = 'quat' },
})

-- Canonical loop + column at/setAt with constructed value: the smallest
-- "real" CODEGEN system. Translates to a `IRSystem::createSystem<...>` with
-- a per-archetype tick body that walks the column vectors directly.
IRSystem.registerSystem({
    name = 'CodegenMove',
    components = { CodegenSysPosHandle, 'CodegenSysVel' },
    tick = function(arch)
        for i = 0, arch.length - 1 do
            local pos = arch.CodegenSysPos:at(i)
            local vel = arch.CodegenSysVel:at(i)
            arch.CodegenSysPos:setAt(i,
                CodegenSysPos.new(pos.x + vel.x, pos.y + vel.y))
        end
    end,
})

IRSystem.registerSystem({
    name = 'CodegenQuatStep',
    components = { 'CodegenSysQuat' },
    tick = function(arch)
        for i = 0, arch.length - 1 do
            local q = arch.CodegenSysQuat:getField(i, 'rotation')
            arch.CodegenSysQuat:setField(i, 'rotation', vec4.new(q.x + 1.0, q.y + 2.0, q.z + 3.0, q.w + 4.0))
            local updated = arch.CodegenSysQuat:getField(i, 'rotation')
            arch.CodegenSysQuat:setField(i, 'rotation', vec4.new(updated.w, updated.x, updated.y, updated.z))
        end
    end,
})

-- Math intrinsic exercised through the whitelist: `math.sin` maps to
-- `IRMath::sin`. Asserts the codegen tool routes math.* calls through the
-- IRMath wrapper (per the engine's no-`std::sin`-outside-engine/math/ rule).
IRSystem.registerSystem({
    name = 'CodegenWobble',
    components = { 'CodegenSysPos' },
    tick = function(arch)
        for i = 0, arch.length - 1 do
            local pos = arch.CodegenSysPos:at(i)
            arch.CodegenSysPos:setAt(i,
                CodegenSysPos.new(pos.x + math.sin(pos.y), pos.y))
        end
    end,
})

-- Branches: `if`/`else` translates straight to the C++ equivalent. Used to
-- check that the parser tracks block scope (the `local pos` inside the
-- branch must not leak out, which the symbols-snapshot logic in the
-- emitter enforces).
IRSystem.registerSystem({
    name = 'CodegenClampPositive',
    components = { 'CodegenSysPos' },
    tick = function(arch)
        for i = 0, arch.length - 1 do
            local pos = arch.CodegenSysPos:at(i)
            if pos.x < 0.0 then
                arch.CodegenSysPos:setAt(i, CodegenSysPos.new(0.0, pos.y))
            end
        end
    end,
})

-- Excludes filter: skip archetypes that include `CodegenSysSkip`. The
-- emitter materialises this as `IRSystem::Exclude<C_CodegenSysSkip>` in
-- the createSystem<> template parameter list.
IRSystem.registerSystem({
    name = 'CodegenAddOne',
    components = { 'CodegenSysPos' },
    excludes = { 'CodegenSysSkip' },
    tick = function(arch)
        for i = 0, arch.length - 1 do
            local pos = arch.CodegenSysPos:at(i)
            arch.CodegenSysPos:setAt(i, CodegenSysPos.new(pos.x + 1.0, pos.y))
        end
    end,
})

-- The exclude named as `IRComponent.<name>` for a component this run declares.
IRSystem.registerSystem({
    name = 'CodegenAddOneExcludeByKey',
    components = { 'CodegenSysPos' },
    excludes = { IRComponent.CodegenSysSkip },
    tick = function(arch)
        for i = 0, arch.length - 1 do
            local pos = arch.CodegenSysPos:at(i)
            arch.CodegenSysPos:setAt(i, CodegenSysPos.new(pos.x + 1.0, pos.y))
        end
    end,
})

-- getField / setField column ops on a Lua-defined component. Field name
-- must be a string literal — `setField(i, fieldName, ...)` with a variable
-- name would be a codegen-time error.
IRSystem.registerSystem({
    name = 'CodegenDamage',
    components = { 'CodegenSysHp' },
    tick = function(arch)
        for i = 0, arch.length - 1 do
            local cur = arch.CodegenSysHp:getField(i, 'current')
            arch.CodegenSysHp:setField(i, 'current', cur - 10)
        end
    end,
})

-- PARALLEL_FOR: verifies registration succeeds and the body runs on every row.
IRSystem.registerSystem({
    name = 'CodegenParallelInc',
    components = { 'CodegenSysPos' },
    concurrency = IRSystem.Concurrency.PARALLEL_FOR,
    tick = function(arch)
        for i = 0, arch.length - 1 do
            local pos = arch.CodegenSysPos:at(i)
            arch.CodegenSysPos:setAt(i,
                CodegenSysPos.new(pos.x + 1.0, pos.y + 2.0))
        end
    end,
})

-- Row-alias safety: bind the row, write field x through the column,
-- then read x AGAIN (after the write) to set y. The binding must stay a
-- by-value copy — an alias would observe the just-written x and emit y == 99
-- instead of the original x. Pins the analysis that blocks aliasing when a
-- read is sequenced after a same-column write.
IRSystem.registerSystem({
    name = 'CodegenReadAfterWrite',
    components = { 'CodegenSysPos' },
    tick = function(arch)
        for i = 0, arch.length - 1 do
            local r = arch.CodegenSysPos:at(i)
            arch.CodegenSysPos:setField(i, 'x', 99.0)
            arch.CodegenSysPos:setField(i, 'y', r.x)
        end
    end,
})

-- Packed vec3 / ivec3 fields in a CODEGEN tick. Reads a packed field
-- via getField (typed VEC3 / IVEC3), accesses its components (`.x/.y/.z`),
-- builds a fresh value with the `vec3.new` / `ivec3.new` built-in constructors,
-- and writes it back via setField — the full DSL round-trip for packed fields.
IRSystem.registerSystem({
    name = 'CodegenVecStep',
    components = { 'CodegenSysBody' },
    tick = function(arch)
        for i = 0, arch.length - 1 do
            local p = arch.CodegenSysBody:getField(i, 'pos')
            arch.CodegenSysBody:setField(i, 'pos', vec3.new(p.x + 1.0, p.y + 2.0, p.z + 3.0))
            local c = arch.CodegenSysBody:getField(i, 'cell')
            arch.CodegenSysBody:setField(i, 'cell', ivec3.new(c.x + 1, c.y, c.z))
        end
    end,
})

-- FOR_NUMERIC back-edge: bind the row before a nested for_numeric loop
-- that writes the same component. Across the loop back-edge, iteration j+1
-- reads `a.x` after iteration j already wrote it — the binding must stay a
-- by-value copy. With initial x=1.0 and 3 iterations (j=0,1,2), copy
-- semantics produce x=2.0 each write (reads unchanged 1.0); an alias would
-- accumulate: 1→2→3→4.
IRSystem.registerSystem({
    name = 'CodegenForNumericBackEdge',
    components = { 'CodegenSysPos' },
    tick = function(arch)
        for i = 0, arch.length - 1 do
            local a = arch.CodegenSysPos:at(i)
            for j = 0, 2 do
                local tmp = a.x
                arch.CodegenSysPos:setField(i, 'x', tmp + 1.0)
            end
        end
    end,
})

-- The back-edge body with a `break` between the read of `a` and the write to
-- its column.
IRSystem.registerSystem({
    name = 'CodegenBreakBackEdge',
    components = { 'CodegenSysPos' },
    tick = function(arch)
        for i = 0, arch.length - 1 do
            local a = arch.CodegenSysPos:at(i)
            for j = 0, 9 do
                local tmp = a.x
                if j >= 3 then break end
                arch.CodegenSysPos:setField(i, 'x', tmp + 1.0)
            end
        end
    end,
})

-- `a` is read only after the loop, which writes its column and leaves early.
IRSystem.registerSystem({
    name = 'CodegenBreakExitEdge',
    components = { 'CodegenSysPos' },
    tick = function(arch)
        for i = 0, arch.length - 1 do
            local a = arch.CodegenSysPos:at(i)
            for j = 0, 9 do
                arch.CodegenSysPos:setField(i, 'x', 5.0 + j)
                if j >= 1 then break end
            end
            arch.CodegenSysPos:setField(i, 'y', a.x)
        end
    end,
})

IRComponent.register('CodegenSysScan', {
    count = 0,
    limit = { type = 'float', default = 0 },
    step = { type = 'float', default = 0 },
    total = { type = 'float', default = 0 },
    trips = 0,
})

IRComponent.register('CodegenSysNavMover', {
    count = 0,
    x = { type = 'float', default = 0 },
    y = { type = 'float', default = 0 },
    z = { type = 'float', default = 0 },
})

CodegenNavGatherEvalId = IRSystem.registerSystem({
    name = 'CodegenNavGather',
    components = { 'CodegenSysNavMover' },
    tick = function(arch)
        for i = 0, arch.length - 1 do
            local mover = arch.CodegenSysNavMover:at(i)
            local dx = IRNav.flowX(0, mover.x, mover.y)
            local dy = IRNav.flowY(0, mover.x, mover.y)
            local count = IRSpatial.gather(mover.x, mover.y, mover.z, 4.0, 64)
            arch.CodegenSysNavMover:setAt(i,
                CodegenSysNavMover.new(count, mover.x + dx, mover.y + dy, mover.z))
        end
    end,
})

-- Accumulates until the running total reaches `limit` or the row's own count,
-- capped at 16, runs out. The global holds the SystemId when the runtime loads
-- this file under EVAL.
CodegenBoundedBreakEvalId = IRSystem.registerSystem({
    name = 'CodegenBoundedBreak',
    components = { 'CodegenSysScan' },
    tick = function(arch)
        for i = 0, arch.length - 1 do
            local s = arch.CodegenSysScan:at(i)
            local n = s.count
            local total = 0.0
            local trips = 0
            for k = 0, math.min(n - 1, 15) do
                total = total + s.step * (k + 1)
                trips = trips + 1
                if total >= s.limit then break end
            end
            arch.CodegenSysScan:setAt(i,
                CodegenSysScan.new(s.count, s.limit, s.step, total, trips))
        end
    end,
})

-- `break` leaves only the innermost loop, a negative literal is a valid lower
-- bound, and the upper bound is read once: growing `n` in the body does not
-- extend the loop.
CodegenNestedBreakEvalId = IRSystem.registerSystem({
    name = 'CodegenNestedBreak',
    components = { 'CodegenSysScan' },
    tick = function(arch)
        for i = 0, arch.length - 1 do
            local s = arch.CodegenSysScan:at(i)
            local n = s.count
            local trips = 0
            for j = -1, math.min(n, 15) do
                n = n + 1
                for k = 0, 7 do
                    if k > j then break end
                    trips = trips + 1
                end
            end
            arch.CodegenSysScan:setAt(i,
                CodegenSysScan.new(s.count, s.limit, s.step, s.total, trips))
        end
    end,
})

-- Whitelisted side-effecting engine binding in a CODEGEN tick body.
-- `IRRender.setSunIntensity(x)` is a void render-glue setter — allowed as a
-- bare statement (NOT inside an expression) and lowered to the C++ free
-- function `IRRender::setSunIntensity(...)`. The generated header compiling +
-- linking against the real symbol is the proof the bare-call lowering is valid
-- C++; the sibling test registers the system but does not execute its tick
-- against a matching entity (the render setter asserts on an absent
-- RenderManager in the headless test harness, engine/render/src/ir_render.cpp).
IRSystem.registerSystem({
    name = 'CodegenRenderGlue',
    components = { 'CodegenSysPos' },
    tick = function(arch)
        for i = 0, arch.length - 1 do
            local pos = arch.CodegenSysPos:at(i)
            IRRender.setSunIntensity(pos.x)
        end
    end,
})

-- `reads` declares a component the tick only reads. The emitter lists it
-- `const` in the createSystem<> pack, so the system declares no write to it.
IRSystem.registerSystem({
    name = 'CodegenReadVel',
    components = { 'CodegenSysPos' },
    reads = { 'CodegenSysVel' },
    tick = function(arch)
        for i = 0, arch.length - 1 do
            local pos = arch.CodegenSysPos:at(i)
            local vel = arch.CodegenSysVel:at(i)
            arch.CodegenSysPos:setAt(i,
                CodegenSysPos.new(pos.x + vel.x, pos.y))
        end
    end,
})

IRSystem.registerSystem({
    name = 'CodegenEngineTransformStep',
    components = { IRComponent.C_LocalTransform, 'CodegenSysPos' },
    tick = function(arch)
        for i = 0, arch.length - 1 do
            local translation = arch.C_LocalTransform:getField(i, 'translation')
            local mover = arch.CodegenSysPos:at(i)
            arch.C_LocalTransform:setField(i, 'translation',
                vec3.new(translation.x + mover.x, translation.y, translation.z))
        end
    end,
})

IRSystem.registerSystem({
    name = 'CodegenEngineWorldRead',
    components = { 'CodegenSysPos' },
    reads = { IRComponent.C_WorldTransform },
    tick = function(arch)
        for i = 0, arch.length - 1 do
            local world = arch.C_WorldTransform:getField(i, 'translation')
            arch.CodegenSysPos:setField(i, 'y', world.z)
        end
    end,
})

IRSystem.registerSystem({
    name = 'CodegenEngineVelocityStep',
    components = { IRComponent.C_Velocity3D },
    tick = function(arch)
        for i = 0, arch.length - 1 do
            local velocity = arch.C_Velocity3D:getField(i, 'velocity')
            arch.C_Velocity3D:setField(i, 'velocity',
                vec3.new(velocity.x + 1.0, velocity.y + 2.0, velocity.z + 3.0))
        end
    end,
})

IRSystem.registerSystem({
    name = 'CodegenEngineVelocityExcluded',
    components = { 'CodegenSysPos' },
    excludes = { IRComponent.C_Velocity3D },
    tick = function(arch)
        for i = 0, arch.length - 1 do
            local position = arch.CodegenSysPos:at(i)
            arch.CodegenSysPos:setField(i, 'x', position.x + 1.0)
        end
    end,
})

IRSystem.registerSystem({
    name = 'CodegenEngineParallelTransformStep',
    components = { IRComponent.C_LocalTransform, 'CodegenSysPos' },
    concurrency = IRSystem.Concurrency.PARALLEL_FOR,
    tick = function(arch)
        for i = 0, arch.length - 1 do
            local translation = arch.C_LocalTransform:getField(i, 'translation')
            local mover = arch.CodegenSysPos:at(i)
            arch.C_LocalTransform:setField(i, 'translation',
                vec3.new(translation.x, translation.y + mover.y, translation.z))
        end
    end,
})

-- An empty write set is valid: reads may supply the entire matched archetype.
IRSystem.registerSystem({
    name = 'CodegenReadsOnly',
    components = {},
    reads = { CodegenSysPosHandle },
    tick = function(arch)
        for i = 0, arch.length - 1 do
            local pos = arch.CodegenSysPos:at(i)
            local observed = pos.x
            observed = observed + 1
        end
    end,
})

-- ---- Arithmetic that C++ operators do not match ---------------------------

IRComponent.register('CodegenSysArith', {
    a = 0,
    b = 1,
    halfAbs = { type = 'float', default = 0 },
    quotient = { type = 'float', default = 0 },
    remEight = 0,
    remMinusThree = 0,
    sum = { type = 'float', default = 0 },
})

CodegenArithmeticEvalId = IRSystem.registerSystem({
    name = 'CodegenArithmetic',
    components = { 'CodegenSysArith' },
    tick = function(arch)
        for i = 0, arch.length - 1 do
            local r = arch.CodegenSysArith:at(i)
            local sum = 0.0
            for k = 0, 7 do
                sum = sum + 0.5
            end
            arch.CodegenSysArith:setAt(i, CodegenSysArith.new(
                r.a, r.b, math.abs(r.a) / 2, r.a / r.b, r.a % 8, r.a % -3, sum))
        end
    end,
})

-- Separate because an int32 remainder overflows for the int32 minimum.
CodegenRemainderMinusOneEvalId = IRSystem.registerSystem({
    name = 'CodegenRemainderMinusOne',
    components = { 'CodegenSysArith' },
    tick = function(arch)
        for i = 0, arch.length - 1 do
            local r = arch.CodegenSysArith:at(i)
            arch.CodegenSysArith:setAt(i, CodegenSysArith.new(
                r.a, r.b, 0.0, 0.0, r.a % -1, 0, 0.0))
        end
    end,
})

IRComponent.register('CodegenSysMixed', {
    clamped = { type = 'float', default = 0 },
    f = { type = 'float', default = 0 },
    halfLow = { type = 'float', default = 0 },
    high = { type = 'float', default = 0 },
    low = { type = 'float', default = 0 },
    n = 0,
})

CodegenMixedIntrinsicsEvalId = IRSystem.registerSystem({
    name = 'CodegenMixedIntrinsics',
    components = { 'CodegenSysMixed' },
    tick = function(arch)
        for i = 0, arch.length - 1 do
            local r = arch.CodegenSysMixed:at(i)
            arch.CodegenSysMixed:setAt(i, CodegenSysMixed.new(
                IRMath.clamp(r.n, 0, r.f), r.f, math.min(r.n / 2, 3),
                math.max(r.f, r.n), math.min(r.n, r.f), r.n))
        end
    end,
})

IRComponent.register('CodegenSysInt32', { a = 0, b = 0, sum = 0 })

IRSystem.registerSystem({
    name = 'CodegenWrappingSum',
    components = { 'CodegenSysInt32' },
    tick = function(arch)
        for i = 0, arch.length - 1 do
            local r = arch.CodegenSysInt32:at(i)
            arch.CodegenSysInt32:setField(i, 'sum', r.a + r.b)
        end
    end,
})

CodegenInt32LiteralsEvalId = IRSystem.registerSystem({
    name = 'CodegenInt32Literals',
    components = { 'CodegenSysInt32' },
    tick = function(arch)
        for i = 0, arch.length - 1 do
            arch.CodegenSysInt32:setAt(i,
                CodegenSysInt32.new(-2147483648, 2147483647, 0))
        end
    end,
})

-- ---- Row entity + deferred component statements ---------------------------

local CodegenSysStamp = IRComponent.register('CodegenSysStamp', {
    count = 5,
    label = 'unset',
    x = { type = 'float', default = 0 },
})
local CodegenSysMark = IRComponent.register('CodegenSysMark', { level = 3 })

-- Stages one set and one removal per row from worker threads. The bare names
-- are handles, `IRComponent.C` the other accepted spelling.
IRSystem.registerSystem({
    name = 'CodegenParallelStamp',
    components = { 'CodegenSysPos' },
    excludes = { 'CodegenSysSkip' },
    concurrency = IRSystem.Concurrency.PARALLEL_FOR,
    tick = function(arch)
        for i = 0, arch.length - 1 do
            local pos = arch.CodegenSysPos:at(i)
            IREntity.deferredSetComponent(arch.entityAt(i), CodegenSysStamp, { x = pos.x })
            IREntity.deferredRemoveComponent(arch.entityAt(i), IRComponent.CodegenSysMark)
        end
    end,
})

-- `pos` was read before the write, so the stamp carries the old x.
IRSystem.registerSystem({
    name = 'CodegenStampAfterWrite',
    components = { 'CodegenSysPos' },
    tick = function(arch)
        for i = 0, arch.length - 1 do
            local pos = arch.CodegenSysPos:at(i)
            local row = arch.entityAt(i)
            local e = row
            arch.CodegenSysPos:setField(i, 'x', pos.x + 100.0)
            IREntity.deferredSetComponent(e, CodegenSysMark)
            IREntity.deferredSetComponent(e, CodegenSysStamp, {
                x = pos.x,
                label = 'staged';
                count = 1 + 1,
            })
        end
    end,
})

-- `reads` limits column writes only: a one-shot row may be read, then removed.
IRSystem.registerSystem({
    name = 'CodegenConsumeStamp',
    components = { 'CodegenSysPos' },
    reads = { CodegenSysStamp },
    tick = function(arch)
        for i = 0, arch.length - 1 do
            local stamp = arch.CodegenSysStamp:at(i)
            arch.CodegenSysPos:setField(i, 'y', stamp.x)
            IREntity.deferredRemoveComponent(arch.entityAt(i), CodegenSysStamp)
        end
    end,
})

-- With no included component the row's entity is the tick's only parameter.
-- Removals, because an empty include set also matches the engine's own entities.
IRSystem.registerSystem({
    name = 'CodegenExcludeOnlyUnmark',
    components = {},
    excludes = { 'CodegenSysSkip' },
    concurrency = IRSystem.Concurrency.PARALLEL_FOR,
    tick = function(arch)
        for i = 0, arch.length - 1 do
            IREntity.deferredRemoveComponent(arch.entityAt(i), CodegenSysMark)
        end
    end,
})

IRSystem.registerSystem({
    name = 'CodegenUnmarkEverything',
    components = {},
    tick = function(arch)
        for i = 0, arch.length - 1 do
            IREntity.deferredRemoveComponent(arch.entityAt(i), CodegenSysMark)
        end
    end,
})

-- ---- Inline array fields -------------------------------------------------

local CodegenSysTrail = IRComponent.register('CodegenSysTrail', {
    before = 5,
    total = { type = 'float', default = 0 },
    xs = { type = 'float', count = 8, default = 0.5 },
    zAfter = { type = 'float', default = 9 },
})
IRComponent.register('CodegenSysTrailCursor', {
    head = 0,
    sample = { type = 'float', default = 1 },
})

IRSystem.registerSystem({
    name = 'CodegenTrailRecord',
    mode = 'codegen',
    components = { 'CodegenSysTrail', 'CodegenSysTrailCursor' },
    tick = function(arch)
        for i = 0, arch.length - 1 do
            local c = arch.CodegenSysTrailCursor:at(i)
            arch.CodegenSysTrail:setElem(i, 'xs', c.head, c.sample)
            arch.CodegenSysTrailCursor:setField(i, 'head', (c.head + 1) % 8)
            arch.CodegenSysTrailCursor:setField(i, 'sample', c.sample + 1.0)
        end
    end,
})

IRSystem.registerSystem({
    name = 'CodegenTrailSum',
    mode = 'codegen',
    components = { 'CodegenSysTrail' },
    concurrency = IRSystem.Concurrency.PARALLEL_FOR,
    tick = function(arch)
        for i = 0, arch.length - 1 do
            local sum = 0.0
            for k = 0, 7 do
                sum = sum + arch.CodegenSysTrail:getElem(i, 'xs', k)
            end
            arch.CodegenSysTrail:setField(i, 'total', sum)
        end
    end,
})

-- `c` was read before the cursor moved, so both accesses use the old head.
IRSystem.registerSystem({
    name = 'CodegenTrailIndexAfterMove',
    mode = 'codegen',
    components = { 'CodegenSysTrail', 'CodegenSysTrailCursor' },
    tick = function(arch)
        for i = 0, arch.length - 1 do
            local c = arch.CodegenSysTrailCursor:at(i)
            arch.CodegenSysTrailCursor:setField(i, 'head', c.head + 1)
            arch.CodegenSysTrail:setField(i, 'total', arch.CodegenSysTrail:getElem(i, 'xs', c.head))
            arch.CodegenSysTrail:setElem(i, 'xs', c.head, -1)
        end
    end,
})

-- `c` was read before `sample` changed, so the element takes the old value.
IRSystem.registerSystem({
    name = 'CodegenTrailValueAfterMove',
    mode = 'codegen',
    components = { 'CodegenSysTrail', 'CodegenSysTrailCursor' },
    tick = function(arch)
        for i = 0, arch.length - 1 do
            local c = arch.CodegenSysTrailCursor:at(i)
            arch.CodegenSysTrailCursor:setField(i, 'sample', 100.0)
            arch.CodegenSysTrail:setElem(i, 'xs', 7, c.sample)
        end
    end,
})

IRSystem.registerSystem({
    name = 'CodegenTrailReadHead',
    mode = 'codegen',
    components = { 'CodegenSysTrail' },
    reads = { 'CodegenSysTrailCursor' },
    tick = function(arch)
        for i = 0, arch.length - 1 do
            local head = arch.CodegenSysTrailCursor:getField(i, 'head')
            arch.CodegenSysTrail:setField(i, 'total', arch.CodegenSysTrail:getElem(i, 'xs', head))
        end
    end,
})

IRSystem.registerSystem({
    name = 'CodegenTrailWriteHead',
    mode = 'codegen',
    components = { 'CodegenSysTrail' },
    reads = { 'CodegenSysTrailCursor' },
    tick = function(arch)
        for i = 0, arch.length - 1 do
            local head = arch.CodegenSysTrailCursor:getField(i, 'head')
            arch.CodegenSysTrail:setElem(i, 'xs', head, 99.0)
        end
    end,
})

IRSystem.registerSystem({
    name = 'CodegenTrailReplaceRow',
    mode = 'codegen',
    components = { 'CodegenSysTrail' },
    tick = function(arch)
        for i = 0, arch.length - 1 do
            arch.CodegenSysTrail:setAt(i, CodegenSysTrail.new(6, 1.5, 2.5))
        end
    end,
})
