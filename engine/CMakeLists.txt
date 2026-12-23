include(FetchContent)

irreden_use_strict_umbrellas()

include_directories(
    ${CMAKE_CURRENT_SOURCE_DIR}/common/include
)

add_library(IrredenEnginePrefabs INTERFACE)
target_include_directories(IrredenEnginePrefabs INTERFACE
    ${CMAKE_CURRENT_SOURCE_DIR}/prefabs
)

add_library(IrredenEngine STATIC
    engine.cpp
    hand_off_process.cpp
    ir_args.cpp
)

IrredenEngine_setSystemCompileDefinitions(IrredenEngine)
if(NOT DEFINED IRREDEN_GRAPHICS_BACKEND)
    if(IR_isDarwin)
        set(IRREDEN_GRAPHICS_BACKEND "METAL" CACHE STRING "Rendering backend" FORCE)
    else()
        set(IRREDEN_GRAPHICS_BACKEND "OPENGL" CACHE STRING "Rendering backend" FORCE)
    endif()
endif()
set_property(CACHE IRREDEN_GRAPHICS_BACKEND PROPERTY STRINGS OPENGL METAL)

add_subdirectory(${CMAKE_CURRENT_SOURCE_DIR}/platform)
add_subdirectory(${CMAKE_CURRENT_SOURCE_DIR}/audio)
add_subdirectory(${CMAKE_CURRENT_SOURCE_DIR}/input)
add_subdirectory(${CMAKE_CURRENT_SOURCE_DIR}/profile)
add_subdirectory(${CMAKE_CURRENT_SOURCE_DIR}/utility)
add_subdirectory(${CMAKE_CURRENT_SOURCE_DIR}/asset)
add_subdirectory(${CMAKE_CURRENT_SOURCE_DIR}/render)
add_subdirectory(${CMAKE_CURRENT_SOURCE_DIR}/video)
add_subdirectory(${CMAKE_CURRENT_SOURCE_DIR}/math)
add_subdirectory(${CMAKE_CURRENT_SOURCE_DIR}/entity)
add_subdirectory(${CMAKE_CURRENT_SOURCE_DIR}/common)
add_subdirectory(${CMAKE_CURRENT_SOURCE_DIR}/catalog)
add_subdirectory(${CMAKE_CURRENT_SOURCE_DIR}/job)
add_subdirectory(${CMAKE_CURRENT_SOURCE_DIR}/system)
add_subdirectory(${CMAKE_CURRENT_SOURCE_DIR}/time)
add_subdirectory(${CMAKE_CURRENT_SOURCE_DIR}/window)
# command is declared before script + world because both link it
# (T-193: lua_command_bindings.hpp exposes IRCommand into LuaScript's
# public surface).
add_subdirectory(${CMAKE_CURRENT_SOURCE_DIR}/command)
add_subdirectory(${CMAKE_CURRENT_SOURCE_DIR}/script)
add_subdirectory(${CMAKE_CURRENT_SOURCE_DIR}/world)
add_subdirectory(${CMAKE_CURRENT_SOURCE_DIR}/tools/bench)

# ------------------ Dependencies start --------------------

# I built this manually and link here
target_link_libraries(
    IrredenEngine PUBLIC
    IrredenEngineProfile
    IrredenEngineUtility
    IrredenEngineAsset
    IrredenEngineAudio
    IrredenEngineInput
    IrredenEngineScripting
    IrredenEngineRendering
    IrredenEngineVideo
    IrredenEngineMath
    IrredenEngineEntity
    IrredenEngineSystem
    IrredenEngineJob
    # IrredenEngineComponent
    IrredenEngineTime
    IrredenEngineCommand
    IrredenEngineCatalog
    IrredenEngineWorld
    IrredenEngineWindow
    IrredenEnginePrefabs
)

target_include_directories(
    IrredenEngine PUBLIC
    ${CMAKE_CURRENT_SOURCE_DIR}/include
)

# DisableProcessWindowsGhosting (hand_off_process.cpp).
if(IR_isWindows)
    target_link_libraries(IrredenEngine PRIVATE user32)
endif()
