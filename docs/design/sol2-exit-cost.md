# Leaving sol2: what it would cost, and whether to leave

**Status:** investigation record for #7050 (epic #7046), measured 2027-01-01.
**The rule recommends "replace".** Neither veto fires, sol2 is the largest
compile-time share among the pinned dependencies, and in a quiet-guarded
capture the prototype unit compiled faster than its sol2 twin in every round.
Two things to weigh beside that: counting the C++ standard library as
"third-party" would turn the result into "keep and patch", and the rule does
not ask what leaving costs. [Decision](#decision) covers both. The repository
owner makes the call; no production binding has moved and the pin is unchanged.

The question:

> Keep sol2 and patch the pinned copy when a compiler breaks it, or replace it
> with an engine-owned thin layer over the Lua C API?

Why it is asked now. The engine pins sol2 at commit `c1f95a7`, dated
2025-03-07 (`cmake/ir_dependency_pins.cmake`). On 2027-01-01
`git ls-remote https://github.com/ThePhD/sol2.git HEAD` still returns that
commit: upstream has not moved in 22 months. Its newest stable tag is
`v3.5.0`, which the pin is already past, and the issue records that its
releases page stops at v3.3.0 from 2022-06-25. sol2 is a header-only template
library that every file binding Lua includes, so it is the dependency most
exposed to a new compiler.

Basis for every count: master `90d68a4de` plus this change, over tracked
`.cpp`, `.hpp`, `.h` and `.tpp` files, with the prototype's own directory left
out.

## The decision rule

Fixed in the plan before anything was measured:

1. **Veto: safety.** If the owned layer cannot reproduce one of sol2's checks
   for the operations the prototype uses, recommend "keep and patch".
2. **Veto: operations.** If one thing the engine uses from sol2 has no owned
   equivalent, recommend "keep and patch".
3. **Build payoff, only when neither veto fires.** Recommend "replace" only if
   sol2's headers are the largest third-party share of compile time in the
   script module's translation units **and** the prototype unit compiles
   faster than its twin. Otherwise "keep and patch".

No number below is a threshold. Each is a recorded reading with its command,
host, configuration and commit.

## Census

```bash
census()     { git grep "$@" -- '*.cpp' '*.hpp' '*.h' '*.tpp' ':!test/script/sol2_exit_prototype'; }
production() { git grep "$@" -- '*.cpp' '*.hpp' '*.h' '*.tpp' ':!test'; }

census -o 'sol::' | wc -l                 # tokens
census -l 'sol::' | wc -l                 # files
production -ohE 'sol::[A-Za-z_]+' | sort | uniq -c | sort -rn   # names
census -lE '#include [<"]sol/' | wc -l    # files that include a sol2 header
production -o 'registerType<' | wc -l     # types registered through the wrapper
production -oE '\] = \[' | wc -l          # callables assigned to a table field
production -ohE '(^|[^A-Za-z0-9_.>:])luaL?_[a-z]+\(' | wc -l    # direct Lua C API calls
```

| What | Count |
|---|---|
| `sol::` tokens | 3,913 in 180 files |
| of those, production | 2,869 in 97 files |
| of those, tests | 1,044 in 83 files |
| Files including a sol2 header | 80 (46 production) |
| Distinct `sol::` names in production | 37 |
| `new_usertype` | 12 in 5 files (7 in `lua_script.hpp`) |
| `registerType<`, the engine's wrapper around it | 71 in 53 files |
| `*_lua.hpp` binding files | 47 |
| C++ callables bound to Lua | 439 assigned to a table field, 39 `set_function`, 38 through `statefulLuaFunction` |
| Direct Lua C API calls in production | 46 in 8 files (30 in `lua_api_dump.cpp`) |

The direct-call pattern also matches a local variable named `lua_view` seven
times; those are not counted. Five of the 46 calls are to `lua_absindex`,
`luaL_requiref` and `lua_isinteger`, which LuaJIT does not declare. They come
from the compatibility header sol2 bundles, so they are part of what leaving
sol2 removes.

The plan's sweep,
`fleet-rules-sweep --pattern 'sol::[A-Za-z_]+' --glob '*.{cpp,hpp,h,tpp}' engine creations test cmake`,
reports 3,499 matching lines in 182 files on this change, and 3,481 in 180 with
`--glob '!test/script/sol2_exit_prototype/**'` added. It counts lines, so it
reads lower than the token count.

By area, with the two counts that size a migration step:

| Area | `sol::` tokens | Files | `registerType<` | Bound callables |
|---|---|---|---|---|
| `engine/script` binding files (`lua_*_bindings`) | 1,286 | 28 | 0 | 300 |
| `engine/script`, everything else | 703 | 16 | 11 | 43 |
| `engine/prefabs` | 210 | 24 | 58 | 23 |
| Other engine modules (`world`, `audio`, `entity`, `engine.cpp`) | 84 | 11 | 0 | 12 |
| `cmake/lua_codegen` (the tool and the code it emits) | 101 | 1 | 1 | 25 |
| `creations` | 485 | 17 | 1 | 75 |
| `test` | 1,044 | 83 | 29 | 21 |

The 37 names, most used first: `object` 648, `table` 640, `type` 341, `error`
300, `optional` 250, `protected_function` 117, `state_view` 91, `this_state`
87, `state` 66, `variadic_args` 64, `make_object` 44,
`protected_function_result` 35, `property` 29, `nullopt` 29, `lua_nil` 25,
`function` 18, `usertype` 13, `lib` 12, `readonly` 8, `script_pass_on_error`
7, `in_place` 6, `stack` 5, `no_constructor` 4, `u_detail` 3, `type_name` 3,
`overload` 3, `nil` 3, `constructors` 3, `as_table` 3, `variadic_results` 2,
`protected_functions` 2, `meta_function` 2, `lightuserdata_value` 2,
`usertype_container` 1, `metatable_key` 1, `factories` 1, `call_constructor`
1. `protected_functions` and `usertype_container` occur only in comments.

## The prototype

`test/script/sol2_exit_prototype/`, compiled into `IrredenEngineTest`. The
production header `lua_hierarchy_bindings.hpp` is not edited.

| File | What it is |
|---|---|
| `owned_lua.hpp`, `owned_lua.cpp` | The owned layer: 18 operations over the Lua C API |
| `hierarchy_bindings.hpp`, `.cpp` | The seven hierarchy verbs written on the layer, bound on the table `IRProtoEntity`. No sol2 include |
| `sol2_bridge.cpp` | Reads a `LuaEntity` that sol2 registered. The one prototype source that includes sol2 |
| `sol2_twin.hpp`, `.cpp` | The production binding compiled as one source file, for the compile-time comparison |
| `sol2_exit_prototype_test.cpp` | 32 cases in a Lua state that sol2 also binds |
| `sol2_exit_prototype_layer_first_test.cpp` | 12 cases on a plain `lua_State`, with no sol2 header in the file |
| `time_trace_share.py` | The measurement script for the section below |

How the layer is built, where it differs from sol2 by design:

- **Checks are compiled once.** Every check is an ordinary function in
  `owned_lua.cpp`. The header reads no configuration macro, so no includer can
  turn a check off and two source files cannot disagree.
- **There is no unchecked read.** A bound function reads each argument through
  a `require…` call that raises, or tests `lua_type` itself.
- **A bound function never calls `lua_error`.** It throws. The call boundary
  catches `std::exception`, returns, and only then raises the Lua error with
  `what()`, so no C++ object is alive in the frame that unwinds.
- **A type is found by an address, not by its name.** `registerType<T>` keys
  the metatable by the address of a per-type constant. sol2 keys by the
  compiler's spelling of the type name.
- **Each stored callable has its own collector.** `setClosure` gives every
  closure a metatable of its own. It checks the destination before it moves
  the callable into Lua, and attaches the collector before any call that can
  raise, so a refused registration still releases what the callable holds.
- **Lua cannot reach a destroyed object.** A script cannot reach a type's
  metatable, because `getmetatable` returns false for an owned object. The
  collector takes the object's metatable away and then runs the destructor, so
  an object is destroyed once, and a later read of it or call to it raises. That
  matters inside one collection: an older object's finalizer runs later and can
  still hold the destroyed one. The `debug` library can still clear a
  collector. The engine does not open it for scripts.
- **The layer records what it registers.** `isRegistered<T>` and
  `memberNames<T>` read the layer's own metatable for `T` and change nothing.

### Do the two layers coexist in one Lua state?

Yes, in both directions, so a migration could go one binding file at a time.

| Question | Result | Case |
|---|---|---|
| An owned verb is called from a script sol2 runs, and its error reaches the script | works | every `Sol2ExitPrototypeSafety` case |
| sol2 calls an owned function from C++ and reads its error | works; sol2 appends its traceback | `Sol2CallsAnOwnedFunctionAndReadsItsError` |
| An owned verb calls a sol2-bound function and reads its error | works | `OwnedVerbCallsASol2FunctionAndReadsItsError` |
| An owned verb reads a `LuaEntity` that sol2 registered | works, through the bridge | `OwnedVerbReadsASol2LuaEntity` |
| sol2 refuses an owned object where it expects its own type | works | `Sol2RejectsAnOwnedObject` |
| The owned layer refuses sol2 userdata where it expects its own type | works | `UsertypeCheckRejectsUserdataOfAnotherType` |
| Registry keys | disjoint: sol2 uses strings and `luaL_ref` integers, the layer uses light userdata | by construction |

**How the prototype recognises sol2's `LuaEntity`.** Through one out-of-line
function, `readSol2LuaEntity`, declared in a header without sol2 and defined in
`sol2_bridge.cpp` with `sol::stack::check` and `sol::stack::get`. The binding
source stays free of sol2, and the answer is sol2's own. Rejected: comparing
the value's metatable with the registry entry `sol.IRScript::LuaEntity`. That
name is built from the compiler's spelling of the type and is private to sol2.
During a migration, every type sol2 still registers needs a bridge function
like this one until its registration moves.

## Safety

`SOL_ALL_SAFETIES_ON=1` sits on the `sol2` CMake target, and
`SOL_EXCEPTIONS_ALWAYS_UNSAFE=1` on `IrredenEngineScripting`. At the pinned
commit the first one turns on ten settings (`sol/version.hpp`). The table has
one row per check that applies to the hierarchy verbs, then the five rows the
plan names. Every case is in `Sol2ExitPrototypeSafety` and asserts the Lua
error text.

| Row | What sol2 does | Owned layer | Case | Result |
|---|---|---|---|---|
| Usertype check (`SOL_SAFE_USERTYPE`) | rejects userdata of the wrong type | `requireObject<T>` compares metatables | `UsertypeCheckRejectsUserdataOfAnotherType` | reproduced |
| Reference check (`SOL_SAFE_REFERENCES`) | a `sol::function` must hold a callable | `requireCallable` | `ReferenceCheckRejectsAValueThatIsNotCallable`, `ReferenceCheckHoldsWithNoChildToVisit` | reproduced, stricter (note 2) |
| Function objects (`SOL_SAFE_FUNCTION_OBJECTS`) | `sol::function` is a protected call | `callProtected` is the only call | `FunctionObjectCallIsProtected` | reproduced |
| Numerics (`SOL_SAFE_NUMERICS`, `SOL_NUMBER_PRECISION_CHECKS`) | an integer must survive the trip through a Lua number | `pushInteger` raises on an inexact value | `NumericCheckRejectsAnIntegerWithNoExactLuaNumber` | reproduced |
| Getter check (`SOL_SAFE_GETTER`) | a read of the wrong Lua type raises | every `require…` names what it received | `GetterCheckRejectsAValueOfTheWrongLuaType` | reproduced |
| Function calls (`SOL_SAFE_FUNCTION_CALLS`) | arguments are checked before the body runs | the body's own reads raise on a missing argument | `FunctionCallCheckRejectsAMissingArgument` | reproduced |
| A C++ exception reaches Lua with its `what()` text | `SOL_EXCEPTIONS_ALWAYS_UNSAFE` | the call boundary | `CppExceptionReachesLuaWithItsWhatText` | reproduced |
| nil for a required argument | raises | raises | `NilForARequiredArgumentRaises` | reproduced, stricter (note 1) |
| Userdata where a table or `LuaEntity` is expected | `is<sol::table>()` accepts userdata | `isTable` is `lua_type == LUA_TTABLE` | `UserdataWhereATableOrLuaEntityIsExpectedRaises` | reproduced, stricter |
| A non-integer number for an entity id | raises | raises, same text | `NonIntegerNumberForAnEntityIdRaises` | reproduced |
| An error inside a Lua callback returns to the caller with its message | raises with the message | raises with the message | `ErrorInsideALuaCallbackComesBackWithItsMessage` | reproduced |

The other settings the define turns on:

| Setting | Owned layer | Case |
|---|---|---|
| `SOL_SAFE_STACK_CHECK` | `requireStack` before a run of pushes; a stack that cannot grow is an `Error` | `StackCheckRaisesWhenTheStackCannotGrow` |
| `SOL_SAFE_PROXIES` | not applicable: the layer has no lazy proxy object; a global is read by `pushGlobalTable`, which checks | `UserdataWhereATableOrLuaEntityIsExpectedRaises` |
| `SOL_PRINT_ERRORS` | not reproduced: sol2 also prints each error to stderr. It is a diagnostic, not a check | none |

**No safety row failed.** Each of these cases was also run against a layer with
its check removed, and failed:

| Check removed | Cases that then fail |
|---|---|
| `requireNumber` accepts numeric strings | `GetterCheckRejectsAValueOfTheWrongLuaType` |
| `requireObject` skips the metatable comparison | `UsertypeCheckRejectsUserdataOfAnotherType` and 3 others |
| `requireObject` reads a relative index after its own push | `ObjectIsReadAtAbsoluteAndRelativeIndices` |
| `requireObject` reads the value's type after its own push | `FunctionCallCheckRejectsAMissingArgument`, `MissingObjectArgumentIsNamedAsNoValue` |
| `pushInteger` pushes an inexact integer | `NumericCheckRejectsAnIntegerWithNoExactLuaNumber` |
| `requireCallable` accepts any value | `ReferenceCheckRejectsAValueThatIsNotCallable` and 3 others |
| `requireCallable` accepts any `__call` | `ReferenceCheckHoldsWithNoChildToVisit` |
| The boundary drops `what()` | `CppExceptionReachesLuaWithItsWhatText` and 19 others |
| The entity id keeps a fraction | `NonIntegerNumberForAnEntityIdRaises` |
| `callProtected` drops the Lua message | `FunctionObjectCallIsProtected`, `ErrorInsideALuaCallbackComesBackWithItsMessage`, `OwnedVerbCallsASol2FunctionAndReadsItsError` |
| `isTable` accepts userdata | `UserdataWhereATableOrLuaEntityIsExpectedRaises`, `TableCheckIsFalseForUserdata` |
| A second registration replaces the first | `SecondRegistrationIsRefusedAndMethodsSurviveCollection` |
| A closure gets no collector | `EachClosureRunsItsOwnDestructor`, `ClosureRefusedByTheTableIsCollected` |
| A closure's destination is checked after the callable moves in | `RefusedClosureReleasesItsCapture` |
| `requireStack` never raises | `StackCheckRaisesWhenTheStackCannotGrow` |
| The bridge never matches | `OwnedVerbReadsASol2LuaEntity` |
| `getParent` returns no value for a root | `SetGetClearParent` |
| `addMethod` adds nothing | `MemberAddedAfterRegistrationIsListedAndCallable` |
| `memberNames` gives an empty list for an unregistered type | `MemberNamesComeFromTheLayersOwnRecord`, `RegistrationQueryChangesNothing` |
| `isRegistered` is always true | `ObjectOfAnUnregisteredTypeIsRefused` and most others; the run then crashes |
| A type's metatable has no `__metatable` | `ScriptCannotReachTheCollectorOfAType`, `TypeCollectorIsOutOfReach` |
| The collector leaves the object its metatable | `CollectorCalledByHandDestroysOnce`, `FinalizerCannotReadADestroyedObject`, `FinalizerCannotCallADestroyedClosure` |
| The collector accepts an object of any type | `CollectorCalledByHandDestroysOnce` |
| A closure runs without checking that its state is live | `FinalizerCannotCallADestroyedClosure` |
| `pushObject` leaves its storage when a constructor throws | `ObjectWhoseConstructorThrowsLeavesTheStackAlone` |

### Defects traced to sol2 behaviour

| Defect | sol2 behaviour | Owned layer | Case |
|---|---|---|---|
| #6690 | type checks exist only where the macro precedes the first sol2 include; nil written to a `vec3` member crashed | no switch; the check is one compiled function | `ChecksHoldWhereSol2IsIncludedFirst`, `ChecksHoldWhereTheLayerIsIncludedFirst` |
| #2673, #3178 | `is<sol::table>()` is true for userdata (15 sites were fixed) | `isTable` | `TableCheckIsFalseForUserdata`, which also asserts sol2's answer at the pin |
| `engine/script/CLAUDE.md`, usertype ownership | a second `new_usertype<T>` strips `__index` at the next collection | a second `registerType<T>` returns false and changes nothing | `SecondRegistrationIsRefusedAndMethodsSurviveCollection` |
| `engine/script/CLAUDE.md`, gotchas | `__gc` of a stored callable is keyed by type name, and two lambda names can collide | one collector per closure | `EachClosureRunsItsOwnDestructor` |

### Differences recorded

1. **A nil callback.** sol2 accepts nil, or no argument, for a
   `sol::protected_function` parameter. `IREntity.forEachChild(root, nil)`
   then fails at the first child with `attempt to call a nil value`, and
   succeeds when the entity has no children. The owned verb raises before it
   walks.
2. **A `__call` that is not a function.** sol2 accepts a table or userdata
   whose metatable has any `__call` other than nil. Lua calls through `__call`
   only when it is a function, so a value with `__call = false` passes sol2's
   check and fails at the call, or never fails if no call is made. The owned
   check refuses it.
3. **Error text.** A `sol::error` thrown by a binding reaches Lua as
   `lua: error: <text>`; the owned text has no prefix. sol2's argument errors
   name the stack index and the C++ signature
   (`stack index 2, expected function, received number: …`); the owned ones
   name the parameter
   (`IRProtoEntity.forEachChild: fn must be a function, received number`).
4. **A callback that raises a table.** sol2 reports
   `An unknown error has triggered the default error handler`; the owned layer
   reports `(error value is a table)`.
5. **Exceptions that are not `std::exception`.** The boundary has no
   `catch (...)`. LuaJIT is built with `LUAJIT_UNWIND_EXTERNAL`, so a Lua
   error raised under a bound function travels as a foreign exception, and a
   catch-all would take it and lose its message
   (`LuaErrorRaisedInABoundFunctionKeepsItsMessage`). sol2 also catches a
   thrown `const char *` and `std::string`; the owned boundary does not. By
   LuaJIT's documented behaviour an exception of any other type reaches Lua as
   `C++ exception`; no case here throws one.
6. **Out of memory while reporting.** `lua_pushstring` of the `what()` text
   runs inside the `catch` block. If it fails, the Lua error unwinds through
   the handler. sol2 pushes its message inside the handler too
   (`sol/trampoline.hpp`).
7. **A script that reaches a collector.** `getmetatable` on a sol2 object
   returns the real metatable, `__gc` included (`TypeCollectorIsOutOfReach`
   asserts it at the pin). A probe with the engine's two sol2 defines showed
   three results: clearing `__gc` left the object undestroyed after the state
   closed, calling `__gc` by hand destroyed it twice, and an older object's
   finalizer read a destroyed object and called a destroyed closure. The owned
   layer refuses all of these. No engine defect has been traced to this.

## Operations

Every production name, `new_usertype`, and the member calls the census finds,
mapped to an owned operation. "Prototype" means the prototype's sources do it
and a test drives it. "Raw C API" means the owned form is a direct call with
nothing to wrap. "Designed" means the Lua 5.1 C API has the calls it needs and
the check is stated here, but nothing was built.

| sol2 surface (production count) | Owned operation | Status |
|---|---|---|
| A callable bound to a table: `t["f"] = lambda` (439), `set_function` (39) | `setFunction<&f>(state, table, "f")`; the body reads its arguments by index | prototype |
| A bound callable with state: `statefulLuaFunction` (38) | `setClosure` | prototype |
| `this_state` (87), `state_view` (91) | the `lua_State *` every body receives | prototype |
| `state` (66), `lib` (12), `open_libraries` (2) | `luaL_newstate`, `luaL_openlibs`, `lua_close` | raw C API (the layer-first fixture does it) |
| `variadic_args` (64), `variadic_results` (2), `in_place` (6) | `lua_gettop`, indexed reads, the returned count | prototype |
| `type` (341), `get_type()` (333), `type_name` (3) | `lua_type`, `typeNameAt` | prototype |
| `error` (300) | `OwnedLua::Error` | prototype |
| `protected_function` (117), `function` (18), `protected_function_result` (35) as a call | `requireCallable`, `callProtected` | prototype |
| `lua_nil` (25), `nil` (3), `nullopt` (29), `optional` (250) as a return | `lua_pushnil`; `std::optional` in C++ | prototype |
| `is<sol::table>()`, a table argument | `isTable`, `requireTable` | prototype |
| A global table read: `lua["IREntity"]` | `pushGlobalTable` | prototype |
| An integer result | `pushInteger` | prototype |
| `is<T>()` and `as<T>()` on a usertype (part of `.is<` 60, `.as<` 290) | `requireObject<T>` | prototype |
| `new_usertype` (12), `usertype` (13), `registerType<` (71): a type with methods, and methods added to it later | `registerType<T>`, `method<&f>`, `addMethod<T>` | prototype |
| `u_detail::maybe_get_usertype_storage` (4 calls): is a type registered, which members has it | `isRegistered<T>`; `memberNames<T>`, which gives no value for an unregistered type and an empty list for a type with no members | prototype |
| `script_pass_on_error` (7), `safe_script`, `script`, `script_file` (33 in all) | `luaL_loadbuffer` or `luaL_loadfile`, then `lua_pcall` | raw C API (the layer-first fixture does it) |
| `stack` (5), `lightuserdata_value` (2), `metatable_key` (1) | `lua_push…`, `lua_pushlightuserdata`, `lua_setmetatable` | raw C API |
| `object` (648), `table` (640), `make_object` (44) held past the call; a stored `protected_function` | a reference class over `luaL_ref` and `luaL_unref` that checks the type when read | designed |
| `.get<T>` (42), `.get_or` (44), `.as<T>` for strings, booleans, enums, vectors | one `require` and one `push` function per C++ type | designed (number, integer, object, callable and table exist) |
| `create_table` and field writes (253) | `lua_createtable`, `lua_setfield`, and the `push` functions | designed |
| Member pointers given to `registerType` (58 calls in prefabs; emitted by `ir_lua_codegen`) | a field row built from a member pointer and the `require`/`push` pair of its type | designed |
| `property` (29), `readonly` (8) | a field row with a getter and an optional setter | designed |
| `constructors` (3), `no_constructor` (4), `call_constructor` (1), `factories` (1) | a `new` method that reads its arguments | designed |
| `meta_function` (2) | a metatable field | designed |
| `overload` (3) | one function that branches on argument count and type | designed |
| `as_table` (3); a `std::vector` returned as container userdata | a push that builds a table; a sequence view type with `__len` and `__index` | designed |
| `lua_absindex`, `luaL_requiref`, `lua_isinteger` (5 calls, from sol2's compatibility header) | the layer's `absoluteIndex`; `package.loaded` written directly; no integer subtype exists in Lua 5.1 | designed |

**No row is "no owned equivalent".** sol2 is built on the same C API, so the
question was never whether an operation can be written, only how much there is
to write. Fourteen rows are exercised by the prototype, three are the raw C
API, and ten are designed only. The largest designed row is the typed field:
58 `registerType<` calls in `engine/prefabs` and every component
`ir_lua_codegen` emits pass member pointers, and sol2 derives the getter, the
setter and the check from the member's type.

**The API dump (plan correction A1).** `recordUsertypeMetadata` reads member
names out of sol2's private storage for `IRLuaApiDump`, and a CI check reads
creation Lua against the dumped definitions. The owned layer answers from the
table its methods live in, so the list is always the live one:

| What production needs | Owned operation | Case |
|---|---|---|
| Is `T` registered, asked without registering it | `isRegistered<T>` | `RegistrationQueryChangesNothing` |
| The members of `T`, told apart from "not registered" | `memberNames<T>` | `MemberNamesComeFromTheLayersOwnRecord` |
| A member added after registration is listed and callable | `addMethod<T>` | `MemberAddedAfterRegistrationIsListedAndCallable` |

All three cover methods. A typed field is a designed row, and it has to enter
the same record when it is built.

**What `cmake/lua_codegen` uses and emits.** The tool links sol2 to load each
schema: its 101 tokens are stub tables, `set_function` calls and the text it
emits. The four headers it generates for the test fixtures hold `sol::optional`
165 times, `sol::table` 33, `sol::object` 20 and `sol::type` 8, with
`fields->get<…>` reads and one `registerType<…>` with member pointers per
component. A migration changes the emitter once and every generated file
follows.

**The per-row hot path does not depend on this decision.** A CODEGEN tick is
native C++ and runs no Lua per row. In an EVAL tick, `getField` and `setField`
on a `float`, `int32` or `bool` member are LuaJIT FFI loads and stores
(`engine/script/src/lua_column_view.cpp`, `kColumnViewSource`), not sol2
calls. Neither is migration surface, and neither would get faster. The other
fields and `at` / `setAt` go through `column.readField` / `writeField`, which
sol2 binds.

## Measurements

The method is the one `docs/perf/build-time.md` records: a scratch worktree of
one commit, preset `macos-debug`, `-DCMAKE_CXX_FLAGS=-ftime-trace`, the target
`IrredenEngineTest`, built the way `scripts/perf/build_time.py --ranking`
builds it. `time_trace_share.py` imports that script for the tree, the
configure and the build, and reads every unit's trace before the tree is
removed. It adds no second way of timing. It does read more from the same
traces than the ranking keeps, because the ranking's top-40 list cannot answer
"which package".

Two kinds of reading come from it. The shares are unguarded diagnostics:

```bash
python3 test/script/sol2_exit_prototype/time_trace_share.py \
    --ref <commit> --output <file.json> --rounds 5
```

The prototype against its twin is a timing, so it was taken again in one
quiet-guarded hold, after `fleet-build --target IrredenEngineTest`:

```bash
D=docs/perf/build-time/darwin-arm64-m4-max-m4-max/sol2-exit-twin
ir-acquire --quiet-guard --quiet-report $D/quiet.report benchmark -- \
    python3 test/script/sol2_exit_prototype/time_trace_share.py \
    --build-dir build --turn-only --rounds 5 --output $D/manifest.json
python3 scripts/perf/capture_evidence.py $D
```

| | Shares | Prototype against twin |
|---|---|---|
| Host | `darwin-arm64-m4-max-m4-max`: Apple M4 Max, 14 cores, 36 GB | the same |
| Build | preset `macos-debug`, Unix Makefiles, `-j6`, `IRREDEN_DEBUG_INFO=LINES`, no compiler launcher | preset `macos-debug`, full debug info (`-g`); each unit compiled alone with its own command from `compile_commands.json`, with `-ftime-trace` added. The record holds the twin unit's command, without that flag |
| Tools | Apple clang version 21.0.0 (clang-2100.1.1.101), cmake version 4.3.1 | the same compiler |
| Commit | `6455bb648` and `50d27acd3`. The C++ sources are the same in both; the second changes only the script, which gained the "in its files" column | `a02f57746`. The two compared units are unchanged since; `owned_lua.cpp` gained the collector guards later |
| Runs | one clean build of each commit, then five compile-in-turn rounds | one hold, five rounds, the units in turn |
| Records | [`share-6455bb648.json`](assets/sol2-exit-cost/share-6455bb648.json), [`share-50d27acd3.json`](assets/sol2-exit-cost/share-50d27acd3.json) | [`sol2-exit-twin/manifest.json`](../perf/build-time/darwin-arm64-m4-max-m4-max/sol2-exit-twin/manifest.json) |
| Kind | unguarded diagnostics, like the ranking. Other builds ran on the host during both, so read the shares, not the seconds | `GUARDED`, and accepted by `capture_evidence.py` |

The three commits were on this change's branch until it was rebased onto
`master` on 2027-01-02. Neither the branch nor `master` contains them now.
Each record carries its commit's full id, and fetching the branch's head from
before the rebase, `098a1d1fedcca9a96c8b77050865dbf6f3860434`, brings all
three for as long as GitHub keeps it. It fetched on 2027-01-02. The share
builds are older than the layer's present form: the checks on relative
indices, missing arguments, closures and `__call`, and `addMethod` and
`isRegistered`, came later. Those are in the prototype's own files, so they do
not touch the script module's shares.

The twin comparison does not rest on that commit. The six files the two units
are made of had the git blob ids below at `a02f57746`, and
`git rev-parse <commit>:<path>` prints the same id on every commit where a
file is unchanged. The capture is taken again only if one of the six differs.

| File | Blob id at `a02f57746` |
|---|---|
| `test/script/sol2_exit_prototype/hierarchy_bindings.cpp` | `9255f11d920f5025773a835dd98fdcd8bf84a09e` |
| `test/script/sol2_exit_prototype/hierarchy_bindings.hpp` | `13f62204e9fc463dfd3a962888ff70ffc2ca2311` |
| `test/script/sol2_exit_prototype/owned_lua.hpp` | `7d00f0c49f15598e4ed2cb98fd8c0de1c59234ef` |
| `test/script/sol2_exit_prototype/sol2_twin.cpp` | `b5240f2705a22f89386544011b65d82744c76637` |
| `test/script/sol2_exit_prototype/sol2_twin.hpp` | `2961fd2ecff978c8c0cafca7917dcfe09a4aad48` |
| `engine/script/include/irreden/script/lua_hierarchy_bindings.hpp` | `913a7224b23183294e89683fcdaaff3d3c9dcfa8` |

### How a unit's time is split

A unit's total is its `ExecuteCompiler` event. An included file owns the time
its `Source` event covers, less the files it includes. A template
instantiation or a generated function whose name starts with `sol::`, `glm::`,
`fmt::`, `spdlog::`, `testing::` or `std::` owns its time and belongs to that
package, wherever it was triggered. No second is counted twice. "In its files"
is the part spent while one of the package's own files was the innermost file
being read, which is the plan's "time inside sol2 headers". What no such event
covers is "unit body and backend": the source file's own text, first-party
templates instantiated outside a header, and code generation.

The split understates sol2 three ways, and the reading below holds anyway:

- A standard-library header or template that sol2 pulls in counts as the
  toolchain's. The twin unit spends 1.26 s in the toolchain where the
  prototype unit spends 0.50 s.
- Code generation for sol2's instantiated templates is in "unit body and
  backend" unless one function takes 500 microseconds or more. That bucket is
  45.1 of the script module's 82.7 s.
- Clang drops events shorter than 500 microseconds; their time stays with the
  parent.

### Whole build

623 units. Seconds of compiler time summed over units, second run, with the
first run's total for comparison.

| Package | Seconds | Share | In its files |
|---|---|---|---|
| Unit body and backend | 696.3 | 42.0% | — |
| Toolchain (C++ standard library and SDK) | 676.7 | 40.8% | 265.8 |
| **sol2** | **92.6** | **5.6%** | **23.9** |
| First-party headers | 75.7 | 4.6% | 75.7 |
| glm | 45.2 | 2.7% | 44.4 |
| googletest | 31.5 | 1.9% | 19.9 |
| fmt | 28.5 | 1.7% | 15.3 |
| spdlog | 5.9 | 0.4% | 3.5 |
| Eleven more fetched or vendored packages | 4.3 | 0.3% | — |
| **Total** | **1,656.8** | | |

First run: 1,670.3 s in all, sol2 92.3 s (5.5%). The ranking committed by
#7034 reads 1,891.4 s over 616 units at `d86505ca1`, on another day and load.

133 units read a sol2 header. They take 753.9 s, 45.5% of the build's compiler
time, and sol2 owns 92.6 s of that (12.3%). The other 490 units take 902.9 s.

### The script module's source files

The nine sources under `engine/script/src/`.

| Package | Seconds | Share | In its files |
|---|---|---|---|
| Unit body and backend | 45.1 | 54.5% | — |
| Toolchain | 21.9 | 26.5% | 4.6 |
| **sol2** | **11.0** | **13.3%** | **1.5** |
| First-party headers | 2.9 | 3.5% | 2.9 |
| glm | 0.8 | 1.0% | 0.8 |
| fmt | 0.8 | 1.0% | 0.3 |
| spdlog | 0.1 | 0.1% | 0.1 |
| **Total** | **82.7** | | |

First run: 84.2 s in all, sol2 11.3 s (13.4%), glm 0.9 s, fmt 0.8 s. Two
units are most of the module: `lua_script.cpp` 35.5 s (sol2 5.4 s) and
`lua_creation_host.cpp` 23.2 s (sol2 2.1 s).

### The prototype against its twin

Each unit compiled alone, one after another, five rounds in one guarded hold.
Seconds are the unit's `ExecuteCompiler` event.

| Unit | What it holds | Seconds, rounds 1 to 5 |
|---|---|---|
| `sol2_twin.cpp` | the seven verbs through sol2 | 2.84 2.44 2.51 2.34 2.29 |
| `hierarchy_bindings.cpp` | the seven verbs on the owned layer | 0.88 0.86 0.86 0.85 0.81 |
| `owned_lua.cpp` | the layer, compiled once for the whole engine | 0.43 0.38 0.37 0.39 0.37 |
| `sol2_bridge.cpp` | the bridge, needed only while sol2 remains | 1.42 1.20 1.21 1.20 1.22 |

Every prototype round (0.81 to 0.88 s) is below every twin round (2.29 to
2.84 s). The ten unguarded rounds in the share records agree: 0.73 to 0.81 s
against 2.07 to 2.26 s. Those were built with less debug information, so the
two sets do not compare with each other.

Both units include `ir_entity.hpp`, which is most of what is left: in the last
unguarded round the prototype unit spent 0.50 s of its 0.73 s in the toolchain.

This is one unit. It binds functions on a table and registers no type, so it
says nothing about a unit that binds typed fields, and nothing about
`lua_script.cpp`.

## Decision

Applying the rule to the tables above.

| Test | Reading | Result |
|---|---|---|
| 1. Safety veto | 11 of 11 rows reproduced; no failed row. Three rows are stricter than sol2. `SOL_PRINT_ERRORS` is not reproduced and is a diagnostic | does not fire |
| 2. Operations veto | 27 rows: 14 exercised by the prototype, 3 the raw C API, 10 designed only, none without an owned equivalent | does not fire |
| 3a. sol2 is the largest third-party share in the script module's sources | sol2 11.0 s; the next fetched dependencies are glm and fmt at 0.8 s each. Counting only time inside each package's own files, sol2 1.5 s, glm 0.8 s | holds |
| 3b. The prototype unit compiles faster than its twin | guarded, five rounds: 0.81 to 0.88 s against 2.29 to 2.84 s, every prototype round below every twin round | holds |

**The rule's recommendation is "replace".** Neither veto fires, and 3a and 3b
both hold.

Test 3a reads shares inside one traced build. The plan names that attribution
for it, and it is not a before-and-after timing, so it is applied as read.

One reading decides test 3a, and the owner should see it. "Third-party" is
read here as the dependencies the engine pins in
`cmake/ir_dependency_pins.cmake`, which are the ones a decision can remove. The
toolchain's standard library takes 21.9 s in the same sources, twice sol2's
share. Read as "third-party", it would make test 3a fail, and the rule would
produce "keep and patch" although 3b holds.

### What the rule does not weigh

The rule asks whether leaving is safe, possible and faster to compile. It does
not ask what leaving costs. These readings are for that.

- **The measured payoff has a floor and no ceiling.** 92.6 s of 1,656.8 s
  (5.6%) is the compiler time the traces attribute to sol2 by name. The true
  figure is higher by an unmeasured amount: the split counts the
  standard-library work sol2 causes as the toolchain's and its generated code
  as the unit's. Only one unit was measured both ways. It read 0.86 s against
  2.44 s, the medians of its five guarded rounds.
- **The size is the census.** 2,869 tokens in 97 production files, 1,044 in 83
  test files, 478 bound callables that each need their argument reads written
  out, and 71 `registerType<` calls.
- **The prototype covers the easy shape.** Its seven verbs take entity ids and
  one callback. The ten designed rows were not built. The largest is the typed
  field: sol2 derives a getter, a setter and a check from a member pointer,
  and the owned layer would need a `require` and `push` pair per C++ type to
  do the same. That code is templates, and how fast it compiles is not known.
- **Every defect in the table above is already fixed or guarded** in the
  engine with sol2 in place. Leaving removes the cause; it does not fix an open
  defect.
- **Nothing forces the decision today.** sol2 at the pin compiles on every
  supported preset. The revisit triggers under "keep" name what would force
  it.
- **The two layers coexist**, so "replace" can stop after any step of the
  order below and leave a working engine with both.

## What happens next

### If the owner keeps sol2

- **Where a patch lives.** `cmake/patches/sol2/NNNN-<what>.patch`, one file per
  fix, made with `git format-patch` against the pinned commit.
- **How the fetch applies it.** A `PATCH_COMMAND` on the
  `FetchContent_Declare(sol2 …)` in `engine/script/CMakeLists.txt` that runs
  `git apply` for each file. CMake can run the patch step again on a tree that
  already has the patch, so the command first tests `git apply --reverse
  --check` and skips a patch that is already in.
  `scripts/lint_dependency_pins.py` rejects `UPDATE_DISCONNECTED`, so the guard
  has to be in the command. No dependency is patched today; the first patch
  adds this mechanism.
- **What records it.** `docs/text/dependencies/sol2.md` lists each patch and
  the compiler or defect that required it. The pin does not move.
- **Revisit this document when** a supported preset's compiler rejects the
  pinned copy, or a sol2 defect costs a second fix of the same kind as one in
  the defects table above.
- **The prototype goes.** A follow-up issue deletes
  `test/script/sol2_exit_prototype/` and its `test/CMakeLists.txt` rows. This
  document keeps the results.

### If the owner replaces sol2

The two layers coexist, so each step is one or a few pull requests and the
engine builds and passes its tests between them. Sizes are from the census.

| Step | What moves | Size |
|---|---|---|
| 1 | The layer becomes `engine/script` code with its tests: the prototype's 18 operations plus the ten designed rows | new code; no binding moves |
| 2 | `engine/script` binding files that only bind functions on tables | 28 files, 1,286 tokens, 300 callables |
| 3 | Other engine modules | 11 files, 84 tokens |
| 4 | Typed fields: `engine/prefabs` and the `ir_lua_codegen` emitter together, since both call `registerType` | 25 files, 311 tokens, 59 `registerType<` |
| 5 | The rest of `engine/script`: `LuaScript`, the column views, the schema reader, the API dump | 16 files, 703 tokens |
| 6 | Creations, including any private creation built on the engine | 17 public files, 485 tokens |
| 7 | Tests | 83 files, 1,044 tokens |
| 8 | Remove the pin, the `sol2` target and `docs/text/dependencies/sol2.md` | — |

Step 5 is the one with no partial form: `LuaScript::lua()` returns
`sol::state &`, and steps 6 and 7 call it. It needs a design of its own before
it is sized.

## Considered and not evaluated

Another binding library. LuaBridge3 (https://github.com/kunitoki/LuaBridge3) is
the alternative upstream issue 1754 names. It has release-candidate tags only,
the newest `3.0-rc16`. The decision rule covers the two options above; a third
would need its own census of what it lacks.
