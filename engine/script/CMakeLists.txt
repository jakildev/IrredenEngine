add_library(IrredenEngineScripting STATIC
    src/lua_api_dump.cpp
    src/lua_column_view.cpp
    src/lua_script.cpp
    src/lua_spatial_bindings.cpp
    src/path_grants.cpp
    src/prefab_api.cpp
    src/prefab_component_factory.cpp
    src/lua_bindings_prefab.cpp
)

include("${CMAKE_CURRENT_LIST_DIR}/../../cmake/ir_dependency_pins.cmake")

add_subdirectory(third_party/luajit)

# Use sol2 library for C++ binding. Sol2's main branch supports both
# Lua 5.x and LuaJIT 2.x; it detects LuaJIT via LUAJIT_VERSION in
# lua.h and adapts its bindings automatically.
FetchContent_Declare(
    sol2
    GIT_REPOSITORY ${IR_PIN_SOL2_REPOSITORY}
    GIT_TAG ${IR_PIN_SOL2_TAG}
)
FetchContent_MakeAvailable(sol2)
# sol2 checks the type of a value coming from Lua only where this is set, and
# reads the setting at its first include. Without the check a wrong value is read
# as the bound type: nil written to a vec3 member crashes. The define sits on the
# sol2 target, not on IrredenEngineScripting, so a target that links sol2 alone
# (ir_lua_codegen) compiles the same inline bodies. Never define it in a source file.
target_compile_definitions(sol2 INTERFACE SOL_ALL_SAFETIES_ON=1)
target_link_libraries(
    IrredenEngineScripting PUBLIC
    lua
    sol2
    IrredenEngineEntity
    IrredenEngineSystem
    IrredenEngineAsset
    IrredenEngineCatalog
    IrredenEnginePrefabs
    # The lua_command_bindings.hpp surface exposes IRCommand, so the
    # public scripting interface needs the IRCommand umbrella in scope wherever
    # LuaScript is included.
    IrredenEngineCommand
)
# Prefab headers (component_shape_descriptor, voxel_pool_api) transitively
# include lightweight render headers (active_canvas.hpp, lod_level.hpp,
# ir_render.hpp). The include path is pulled via generator expression so
# it tracks IrredenEngineRendering's INTERFACE_INCLUDE_DIRECTORIES
# automatically — no full library link; symbols resolve at final executable
# link time through IrredenEngineWorld / IrredenEngine.
#
target_include_directories(
    IrredenEngineScripting PRIVATE
    $<TARGET_PROPERTY:IrredenEngineRendering,INTERFACE_INCLUDE_DIRECTORIES>
)
# The lua_audio_bindings.hpp surface includes <irreden/ir_audio.hpp>. The same
# generator-expression include-only pattern as
# the render glue above — IRAudio:: symbols resolve at final exe link time
# through IrredenEngineWorld, no full library link here.
target_include_directories(
    IrredenEngineScripting PRIVATE
    $<TARGET_PROPERTY:IrredenEngineAudio,INTERFACE_INCLUDE_DIRECTORIES>
)
# lua_world_snapshot_bindings.hpp's inline bindWorldSnapshotApi references
# IRWorld::saveWorld / IRWorld::loadWorld, which are defined in IrredenEngineWorld
# (world_default_registry.cpp) — a genuine link-time dependency Scripting ->
# World. World already links Scripting back, so declaring this edge closes a
# static-library cycle; CMake resolves such cycles by REPEATING the archives on
# the final link line, which lets single-pass linkers (mingw / GNU ld) rescan
# World after Scripting's back-reference and pull world_default_registry.obj.
# A real link dependency is required because single-pass linkers cannot resolve
# World symbols through bare INTERFACE_INCLUDE_DIRECTORIES. Apple ld64's
# multi-pass resolution must not be relied upon.
# PUBLIC so consumers that include this header and instantiate the bindings
# resolve the World symbols too. World's include dirs propagate via the link, so
# no separate target_include_directories is needed.
target_link_libraries(
    IrredenEngineScripting PUBLIC
    IrredenEngineWorld
)
# Force sol2 to use its try/catch trampoline rather than letting C++
# exceptions propagate through the LuaJIT VM. With LuaJIT 2.1 sol2's
# default is exception propagation; in practice the exception message
# is lost between the LuaJIT unwind path and pcall's error capture
# (the caller observes the generic "C++ exception" string instead of
# what() text). Forcing SOL_EXCEPTIONS_ALWAYS_UNSAFE means sol2 catches
# the std::exception in-trampoline, extracts what(), and forwards via
# lua_error — preserving the specific message in protected_function
# results. The "unsafe" name is a sol2 convention referring to "no
# native unwind"; it is the safer choice for our tooling.
target_compile_definitions(
    IrredenEngineScripting PUBLIC
    SOL_EXCEPTIONS_ALWAYS_UNSAFE=1
)
target_include_directories(
    IrredenEngineScripting
    PUBLIC
    ${sol2_SOURCE_DIR}/include
    ${CMAKE_CURRENT_SOURCE_DIR}/include
)

# The host behind irreden_lua_creation() (cmake/ir_functions.cmake). A library of
# its own: it pulls in every stage header of the pipeline suites and links the
# whole engine, which IrredenEngineScripting cannot.
add_library(IrredenEngineLuaHost STATIC src/lua_creation_host.cpp)
target_link_libraries(IrredenEngineLuaHost PUBLIC IrredenEngine)

add_executable(IRLuaApiDump src/lua_api_dump_main.cpp)
target_link_libraries(IRLuaApiDump PRIVATE IrredenEngineLuaHost)
irreden_bundle_assets(IRLuaApiDump)
