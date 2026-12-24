-- Declares the same shapes the EVAL test
-- (lua_component_register_test.cpp) exercises via inline `safe_script`
-- strings, but as a real .lua schema processed by cmake/lua_codegen.
-- The generated header (lua_component_codegen_fixtures.hpp) is included
-- by lua_component_codegen_test.cpp, which mirrors the EVAL test's
-- expectations against the codegen'd structs.
--
-- Names are prefixed `Codegen` so they don't collide with IRComponents
-- types declared elsewhere in the engine.

IRComponent.register("CodegenHp", {
    current = 100,
    max = 100,
})

-- Non-integer float defaults (e.g. 1.5) are required so the LuaJIT compat
-- shim's lua_isinteger correctly identifies them as float. Whole-number
-- defaults like 0.0 are indistinguishable from 0 at the C level under LuaJIT;
-- use `{ type = "float", default = 0 }` for those instead.
IRComponent.register("CodegenVel", {
    x = 1.5,
    y = 1.5,
    z = 1.5,
})

IRComponent.register("CodegenMixed", {
    tag = "hello",
    alive = true,
    count = 42,
    weight = 3.5,
})

IRComponent.register("CodegenHpForced", {
    current = { type = "float", default = 100 },
})

IRComponent.register("CodegenAliases", {
    enabled = { type = "boolean", default = true },
    count = { type = "integer", default = 17 },
})

IRComponent.register("CodegenScore", {
    value = 0,
})

-- A Lua-defined enum consumed at codegen-capture time. CodegenDevice's
-- `kind` field defaults to CodegenDeviceType.SYNTH (0-based ordinal 1), so the
-- codegen IREnum shim must build the enum table and resolve the member to its
-- ordinal during the capture pass — and to the SAME ordinal the runtime
-- IREnum.register produces (both share detail::buildLuaEnumTable).
local CodegenDeviceType = IREnum.register("CodegenDeviceType", { "EFFECT", "SYNTH", "CONTROLLER" })

IRComponent.register("CodegenDevice", {
    kind = CodegenDeviceType.SYNTH,
})

-- Packed vec3 / ivec3 fields. The codegen tool has no vec3
-- usertype to infer from a short-form value, so packed fields use the
-- explicit-tag form with an { x, y, z } (or positional { 1, 2, 3 }) default.
-- They emit as real IRMath::vec3 / IRMath::ivec3 struct members. Fields sort
-- alphabetically, so the generated ctor order is (cell, position).
IRComponent.register("CodegenTransform", {
    position = { type = "vec3", default = { 1.5, 2.5, 3.5 } },
    cell = { type = "ivec3", default = { x = 4, y = 5, z = 6 } },
})

IRComponent.register("CodegenQuaternion", {
    partialDefault = { type = "vec4", default = { z = 0.625 } },
    rotation = { type = "quaternion" },
})

-- Inline array fields. A scalar on each side of `xs` in the struct (`before`,
-- `zAfter`) shows an element write that lands outside the array.
IRComponent.register("CodegenTrail", {
    before = 5,
    ids = { type = "int32", count = 3, default = -2 },
    xs = { type = "float", count = 8, default = 0.5 },
    zAfter = { type = "float", default = 9 },
})

IRComponent.register("CodegenOnlyArray", {
    hist = { type = "float", count = 4 },
})
