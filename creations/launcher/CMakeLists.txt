set(IR_LAUNCHER_RUNTIME_DIR ${CMAKE_CURRENT_BINARY_DIR})
set(CMAKE_RUNTIME_OUTPUT_DIRECTORY ${IR_LAUNCHER_RUNTIME_DIR})
add_executable(IRLauncher main_lua.cpp)
target_link_libraries(IRLauncher PUBLIC IrredenEngine)
# The tool root: the checkout this launcher builds and runs. Trusted state,
# never a runtime argument.
if(CMAKE_SYSTEM_NAME STREQUAL "Darwin")
    set(IR_LAUNCHER_PRESET macos-debug)
elseif(CMAKE_SYSTEM_NAME STREQUAL "Windows")
    set(IR_LAUNCHER_PRESET windows-debug)
else()
    set(IR_LAUNCHER_PRESET linux-debug)
endif()
target_compile_definitions(IRLauncher PRIVATE
    IR_LAUNCHER_ROOT="${CMAKE_SOURCE_DIR}"
    IR_LAUNCHER_PRESET="${IR_LAUNCHER_PRESET}"
)

# GLFW names the app menu from the main bundle's CFBundleName. The installed
# copy runs outside any bundle, so the executable carries its own. It sets no
# CFBundleIdentifier: the Dock app owns that identity.
if(CMAKE_SYSTEM_NAME STREQUAL "Darwin")
    set(IR_LAUNCHER_PLIST ${CMAKE_CURRENT_SOURCE_DIR}/Info.plist)
    target_link_options(IRLauncher PRIVATE
        "LINKER:-sectcreate,__TEXT,__info_plist,${IR_LAUNCHER_PLIST}"
    )
    set_property(TARGET IRLauncher APPEND PROPERTY LINK_DEPENDS ${IR_LAUNCHER_PLIST})
endif()

# The executable's icon. The resource script has its own OBJECT library because
# the resource compiler cannot take IRLauncher's quoted compile definitions.
if(CMAKE_SYSTEM_NAME STREQUAL "Windows")
    add_library(IRLauncherIcon OBJECT launcher.rc)
    target_include_directories(IRLauncherIcon PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})
    set_property(SOURCE launcher.rc APPEND PROPERTY
        OBJECT_DEPENDS ${CMAKE_CURRENT_SOURCE_DIR}/irreden.ico
    )
    target_sources(IRLauncher PRIVATE $<TARGET_OBJECTS:IRLauncherIcon>)
endif()

irreden_bundle_assets(IRLauncher SCRIPTS
    main.lua
    config.lua
    scripts/launcher_layout.lua
    scripts/catalog_view.lua
    scripts/details.lua
    scripts/project.lua
    scripts/options.lua
    scripts/scroll.lua
    scripts/log_panel.lua
    scripts/settings.lua
    scripts/assets.lua
    scripts/widget_list.lua
    scripts/update_status.lua
    scripts/checkouts.lua
    scripts/checkout_page.lua
    EXTRA_DIRS ${CMAKE_CURRENT_SOURCE_DIR}/test/presets test/presets
)
irreden_args_descriptor(IRLauncher)
