add_library(IrredenEngineCommand STATIC

    src/ir_command.cpp
    src/command_manager.cpp
    src/action_registry.cpp
    src/keymap_store.cpp
)

target_include_directories(
    IrredenEngineCommand PUBLIC
    ${CMAKE_CURRENT_SOURCE_DIR}/include
    # ${PROJECT_SOURCE_DIR}
)

target_link_libraries(
    IrredenEngineCommand PUBLIC
    IrredenEngineInput
    IrredenEngineEntity
)

target_link_libraries(
    IrredenEngineCommand PRIVATE
    IrredenEngineUtility
    # command_manager.cpp still includes the MIDI input system header.
    IrredenEngineAudio
)
