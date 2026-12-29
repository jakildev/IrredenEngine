function(
    IrredenEngine_setSystemCompileDefinitions
    targetName
)
    # let the preprocessor know about the system name
    if(CMAKE_SYSTEM_NAME STREQUAL "Linux")
        message("IrredenEngine: Linux system detected.")
        set(IR_isLinux TRUE PARENT_SCOPE)
        target_compile_definitions(${targetName} PUBLIC "IS_LINUX")
    endif()
    if(CMAKE_SYSTEM_NAME STREQUAL "Darwin")
        message("IrredenEngine: Darwin system detected.")
        set(IR_isDarwin TRUE PARENT_SCOPE)
        target_compile_definitions(${targetName} PUBLIC "IS_MACOS")
    endif()
    if(CMAKE_SYSTEM_NAME STREQUAL "Windows")
        message("IrredenEngine: Windows system detected.")
        set(IR_isWindows TRUE PARENT_SCOPE)
        target_compile_definitions(${targetName} PUBLIC "IS_WINDOWS")
    endif()
endfunction()
# INTERFACE only: the one caller is the IrredenEnginePlatform INTERFACE target,
# which hands the definition to everything linking it. On a STATIC target this
# would skip the target's own sources.
function(
    IrredenEngine_setGraphicsBackendCompileDefinitions
    targetName
)
    if(IRREDEN_GRAPHICS_BACKEND STREQUAL "OPENGL")
        target_compile_definitions(${targetName} INTERFACE "IR_GRAPHICS_OPENGL")
    elseif(IRREDEN_GRAPHICS_BACKEND STREQUAL "METAL")
        target_compile_definitions(${targetName} INTERFACE "IR_GRAPHICS_METAL")
    else()
        message(FATAL_ERROR "Unsupported IRREDEN_GRAPHICS_BACKEND='${IRREDEN_GRAPHICS_BACKEND}'")
    endif()
endfunction()

# irreden_lua_codegen — build a C++ header from one or more Lua component
# schemas. Wraps cmake/lua_codegen/main.cpp's CLI as a CMake-friendly helper.
#
# Usage:
#   irreden_lua_codegen(<target>
#       SOURCES <input1.lua> [input2.lua ...]
#       OUTPUT_HPP <path/to/generated.hpp>
#       [DEFAULT_MODE <CODEGEN|EVAL>]      # default CODEGEN
#       [REGISTRY_NAMESPACE <identifier>]  # default: the OUTPUT_HPP stem
#   )
#
# Behaviour:
#   - Adds a custom command that runs `ir_lua_codegen` whenever any of the
#     SOURCES change, regenerating OUTPUT_HPP and its companion claims .cpp
#     (`<OUTPUT_HPP stem>_claims.cpp`, alongside it).
#   - Adds both generated files to <target>'s sources — the header so CMake
#     tracks the dependency, the .cpp because it must actually be compiled.
#   - Adds OUTPUT_HPP's parent directory to <target>'s include path.
#   - The custom command's DEPENDS list already includes ir_lua_codegen, so
#     the codegen binary is built first on a clean tree without a separate
#     explicit target-dependency edge.
#
# DEFAULT_MODE selects how systems without an explicit Lua
# `mode = "..."` field are emitted. CODEGEN (default) emits a typed C++
# `IRSystem::createSystem<...>` per system; EVAL skips C++ emission and
# the system registers at runtime via the existing Lua-driven path. The
# emitted header exports `IRScript::CodegenRegistry::kDefaultEcsMode`
# matching this value so runtime dispatch via
# `LuaScript::setEcsDefaultMode()` agrees with the build-time decision.
# Per-creation override via the `IR_LUA_ECS_DEFAULT_MODE` cache variable
# (set in the creation's CMakeLists.txt or on the cmake command line)
# takes precedence when DEFAULT_MODE is omitted.
#
# REGISTRY_NAMESPACE names the inner namespace the run's registry symbols are
# emitted into (`IRScript::CodegenRegistry::<id>`), which is what keeps N runs
# in one binary from merging. It defaults to the OUTPUT_HPP stem, so
# every in-tree caller is zero-config; pass it explicitly when the stem is not
# usable as an identifier (a C++ keyword) or when two runs on one target would
# otherwise derive the same id — the latter is a configure-time FATAL_ERROR.
# The emitted header re-exports the run via a using-directive, so call sites
# keep the unqualified `IRScript::CodegenRegistry::X` spelling regardless.
#
# The run also emits one external-linkage claim constant per component under
# `IRScript::CodegenClaims`, so a second run declaring the same component name
# fails the link naming the component. The header carries only the `extern`
# declarations and the companion .cpp the single definition, so a target may
# include the generated header from any number of TUs.
#
# All paths are resolved relative to the caller's CMAKE_CURRENT_SOURCE_DIR
# unless absolute. The generated header is regenerated on Lua-source change
# but not on tool-source change (the codegen tool target's link dependency
# already handles tool rebuilds; CMake re-runs the custom command when its
# input checksums shift).
function(
    irreden_lua_codegen target
)
    cmake_parse_arguments(IRLC "" "OUTPUT_HPP;DEFAULT_MODE;REGISTRY_NAMESPACE" "SOURCES" ${ARGN})
    if(NOT IRLC_OUTPUT_HPP)
        message(FATAL_ERROR "irreden_lua_codegen: OUTPUT_HPP is required")
    endif()
    if(NOT IRLC_SOURCES)
        message(FATAL_ERROR "irreden_lua_codegen: SOURCES is required")
    endif()

    # DEFAULT_MODE precedence — explicit param > IR_LUA_ECS_DEFAULT_MODE
    # cache var > CODEGEN. The cache var lets `cmake -DIR_LUA_ECS_DEFAULT_MODE=EVAL`
    # flip a build flavor without editing creation CMakeLists.
    if(NOT IRLC_DEFAULT_MODE)
        if(DEFINED IR_LUA_ECS_DEFAULT_MODE)
            set(IRLC_DEFAULT_MODE "${IR_LUA_ECS_DEFAULT_MODE}")
        else()
            set(IRLC_DEFAULT_MODE "CODEGEN")
        endif()
    endif()
    if(NOT IRLC_DEFAULT_MODE STREQUAL "CODEGEN" AND NOT IRLC_DEFAULT_MODE STREQUAL "EVAL")
        message(FATAL_ERROR
            "irreden_lua_codegen: DEFAULT_MODE must be CODEGEN or EVAL "
            "(got '${IRLC_DEFAULT_MODE}')"
        )
    endif()

    # Resolve OUTPUT_HPP to an absolute path so add_custom_command's OUTPUT
    # is unambiguous regardless of caller cwd.
    if(NOT IS_ABSOLUTE "${IRLC_OUTPUT_HPP}")
        set(IRLC_OUTPUT_HPP "${CMAKE_CURRENT_BINARY_DIR}/${IRLC_OUTPUT_HPP}")
    endif()

    # Resolve sources to absolute paths so the custom command's DEPENDS list
    # is stable across configures.
    set(_resolved_sources "")
    foreach(_src IN LISTS IRLC_SOURCES)
        if(NOT IS_ABSOLUTE "${_src}")
            set(_src "${CMAKE_CURRENT_SOURCE_DIR}/${_src}")
        endif()
        list(APPEND _resolved_sources "${_src}")
    endforeach()

    get_filename_component(_output_dir "${IRLC_OUTPUT_HPP}" DIRECTORY)

    # The companion TU holding this run's claim definitions. Derived from
    # the OUTPUT_HPP *basename* (so a dot in a parent directory never eats the
    # filename) and passed explicitly, for the same reason REGISTRY_NAMESPACE is
    # — add_custom_command has to declare the exact path the tool writes, and two
    # derivations that agree today would drift apart silently.
    # `deriveClaimsCppPath` in cmake/lua_codegen/main.cpp mirrors this.
    get_filename_component(_output_name "${IRLC_OUTPUT_HPP}" NAME)
    string(REGEX REPLACE "\\.[^.]*$" "" _output_stem "${_output_name}")
    set(_output_cpp "${_output_dir}/${_output_stem}_claims.cpp")

    # This run's registry namespace. Derived from the OUTPUT_HPP stem
    # (unique per run for every in-tree caller) unless REGISTRY_NAMESPACE
    # overrides it. Computed here and passed explicitly rather than left to the
    # tool's own stem derivation, so the duplicate check below is guaranteed to
    # be testing the same identifier the header will actually carry — two
    # derivations that agree today would drift apart silently.
    #
    # `deriveRunId` in cmake/lua_codegen/main.cpp mirrors the two REGEX lines
    # below; keep them in step (`.hpp`, a leading-dot-only stem, is the input
    # they diverge on). The checks here are deliberately syntax-only: the tool
    # rejects an id that is a C++ keyword, on the derived and the override path
    # alike, so that list lives in one place rather than in two languages.
    if(IRLC_REGISTRY_NAMESPACE)
        set(_registry_ns "${IRLC_REGISTRY_NAMESPACE}")
        if(NOT _registry_ns MATCHES "^[A-Za-z_][A-Za-z0-9_]*$")
            message(FATAL_ERROR
                "irreden_lua_codegen: REGISTRY_NAMESPACE must be a bare C++ identifier "
                "(got '${_registry_ns}')"
            )
        endif()
    else()
        get_filename_component(_ns_stem "${IRLC_OUTPUT_HPP}" NAME)
        string(REGEX REPLACE "\\.[^.]*$" "" _ns_stem "${_ns_stem}")
        string(REGEX REPLACE "[^A-Za-z0-9_]" "_" _registry_ns "${_ns_stem}")
        if(_registry_ns STREQUAL "")
            set(_registry_ns "run_unnamed")
        elseif(_registry_ns MATCHES "^[0-9]")
            set(_registry_ns "run_${_registry_ns}")
        endif()
    endif()

    # Two runs on one target resolving to the same namespace would silently
    # re-create the collision this scheme exists to remove (two same-stem
    # `codegen.hpp` in different directories is the realistic way in), so it is a
    # configure-time error with REGISTRY_NAMESPACE named as the fix.
    #
    # Scoped to the target, while the collision domain is really the binary: two
    # runs on separate targets that end up in one link slip past this check.
    # Unreachable in-tree today (all four runs attach directly to executables), and
    # the claim constants still catch the component-name half of it at link time.
    # Widen this to the link closure if a codegen run ever moves onto a library.
    get_property(_ir_used_ns TARGET ${target} PROPERTY IR_LUA_CODEGEN_NAMESPACES)
    if(_registry_ns IN_LIST _ir_used_ns)
        message(FATAL_ERROR
            "irreden_lua_codegen: target '${target}' already has a codegen run in namespace "
            "'${_registry_ns}'. Two runs sharing a namespace collide exactly as they did "
            "before #2609 — pass REGISTRY_NAMESPACE <unique-id> to disambiguate."
        )
    endif()
    set_property(TARGET ${target} APPEND PROPERTY IR_LUA_CODEGEN_NAMESPACES "${_registry_ns}")

    # CMake 3.31+ added a CODEGEN positional keyword to add_custom_command;
    # any bare "CODEGEN" token in the call (even after variable expansion
    # inside COMMAND) trips its policy gate and aborts configure. Pass the
    # value lowercased to the CLI tool so the literal "CODEGEN" never
    # appears in the add_custom_command argument list.
    string(TOLOWER "${IRLC_DEFAULT_MODE}" _mode_lower)

    add_custom_command(
        OUTPUT "${IRLC_OUTPUT_HPP}" "${_output_cpp}"
        COMMAND ${CMAKE_COMMAND} -E make_directory "${_output_dir}"
        COMMAND $<TARGET_FILE:ir_lua_codegen>
            --out "${IRLC_OUTPUT_HPP}"
            --out-cpp "${_output_cpp}"
            "--default-mode=${_mode_lower}"
            "--registry-namespace=${_registry_ns}"
            ${_resolved_sources}
        DEPENDS ir_lua_codegen ${_resolved_sources}
        COMMENT "lua_codegen [${_mode_lower}]: ${IRLC_OUTPUT_HPP}"
        VERBATIM
    )

    target_sources(${target} PRIVATE "${IRLC_OUTPUT_HPP}" "${_output_cpp}")
    target_include_directories(${target} PRIVATE "${_output_dir}")
endfunction()

# irreden_stage_runtime_dlls — POST_BUILD-copy <target>'s own runtime DLLs
# next to its own executable (inert off-Windows). WIN32 (not IR_isWindows):
# the latter is set PARENT_SCOPE only in scopes that called
# IrredenEngine_setSystemCompileDefinitions, so it is unreliable inside a
# standalone helper. COMMAND_EXPAND_LISTS expands the DLL generator-list.
#
# A group of executables that share one asset-staging target (the lighting
# demos' one-primary/many-consumers shape) still needs its own call: the
# asset directories are staged once via <primary>Assets, but
# $<TARGET_RUNTIME_DLLS:...> is per-executable and never fires for a target
# that never itself builds — only depends on the primary's Assets target.
function(irreden_stage_runtime_dlls target)
    if(WIN32)
        add_custom_command(
            TARGET ${target}
            POST_BUILD
            COMMAND ${CMAKE_COMMAND}
                -DOUT_DIR=$<TARGET_FILE_DIR:${target}>
                "-DDLLS_JOINED=$<JOIN:$<TARGET_RUNTIME_DLLS:${target}>,|>"
                -P ${CMAKE_CURRENT_FUNCTION_LIST_DIR}/stage_runtime_dlls.cmake
            VERBATIM
        )
    endif()
endfunction()

# irreden_args_descriptor — POST_BUILD-write <target>.irargs.json, the
# target's IRArgs launch descriptor (`<exe> --describe-args`), next to its
# executable. The launcher catalog trusts the file only while it is at least as
# new as the executable. Every target a creation.json lists calls it:
# scripts/lint_creation_manifests.py --build-dir fails a listed target that
# does not. irreden_lua_creation calls it for its target.
#
# Call it AFTER the target's irreden_bundle_assets / irreden_stage_runtime_dlls
# so it is the last POST_BUILD step: on Windows the executable cannot start
# before its DLLs are copied, and nothing may touch the executable after the
# descriptor is written. A run that fails only warns, and removes any old
# descriptor; it never fails the build (cmake/run_args_descriptor.cmake).
#
# Each call also records its target. When the top-level directory finishes
# configuring, irreden_write_args_descriptor_targets writes the sorted names,
# one per line, to <build dir>/irargs_descriptor_targets.txt for the lint.
function(irreden_args_descriptor target)
    set_property(GLOBAL APPEND PROPERTY IRREDEN_ARGS_DESCRIPTOR_TARGETS ${target})
    get_property(_list_scheduled GLOBAL PROPERTY IRREDEN_ARGS_DESCRIPTOR_LIST_SCHEDULED)
    if(NOT _list_scheduled)
        set_property(GLOBAL PROPERTY IRREDEN_ARGS_DESCRIPTOR_LIST_SCHEDULED TRUE)
        cmake_language(DEFER DIRECTORY ${CMAKE_SOURCE_DIR}
            CALL irreden_write_args_descriptor_targets)
    endif()

    add_custom_command(
        TARGET ${target}
        POST_BUILD
        COMMAND ${CMAKE_COMMAND}
            -DEXE=$<TARGET_FILE:${target}>
            -DOUT=$<TARGET_FILE_DIR:${target}>/${target}.irargs.json
            -P ${CMAKE_CURRENT_FUNCTION_LIST_DIR}/run_args_descriptor.cmake
        WORKING_DIRECTORY $<TARGET_FILE_DIR:${target}>
        VERBATIM
    )
endfunction()

function(irreden_write_args_descriptor_targets)
    get_property(_targets GLOBAL PROPERTY IRREDEN_ARGS_DESCRIPTOR_TARGETS)
    list(SORT _targets)
    list(JOIN _targets "\n" _lines)
    file(WRITE ${CMAKE_BINARY_DIR}/irargs_descriptor_targets.txt "${_lines}\n")
endfunction()

# irreden_add_generated_metal — generate the Metal source of every program in
# engine/render/src/shaders/generated_metal.json from its GLSL, at build time.
# A migrated program has no hand-written Metal file: ir_glsl_to_msl writes
# <name>.metal into one build-tree directory, and irreden_stage_generated_metal
# mirrors that directory into <exedir>/shaders/metal/generated/, where the Metal
# loader prefers it. Generated text is build output and is never committed.
#
# Called once, from engine/render, on a Metal configure. Defines the
# IrredenEngineGeneratedMetal target, whose IRREDEN_GENERATED_METAL_DIR
# property names the directory.
#
# The directory holds exactly the manifest's programs: each output regenerates
# when the manifest, the tool, or a GLSL file the tool read last time changes
# (its depfile lists the include closure), a manifest edit re-runs configure,
# and configure deletes any file the manifest no longer names.
function(irreden_add_generated_metal)
    set(_shader_dir "${PROJECT_SOURCE_DIR}/engine/render/src/shaders")
    set(_manifest "${_shader_dir}/generated_metal.json")
    set(_out_dir "${CMAKE_CURRENT_BINARY_DIR}/generated_metal")
    set(_dep_dir "${CMAKE_CURRENT_BINARY_DIR}/generated_metal_deps")
    file(MAKE_DIRECTORY "${_out_dir}" "${_dep_dir}")

    set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${_manifest}")
    file(READ "${_manifest}" _json)
    string(JSON _program_count LENGTH "${_json}" programs)

    set(_outputs "")
    set(_index 0)
    while(_index LESS _program_count)
        string(JSON _name GET "${_json}" programs ${_index} name)
        string(JSON _stage_count LENGTH "${_json}" programs ${_index} stages)
        if(NOT _stage_count EQUAL 1)
            message(FATAL_ERROR
                "${_manifest}: program ${_name} names ${_stage_count} stages; "
                "bundling more than one stage into a Metal file is not implemented.")
        endif()
        string(JSON _glsl GET "${_json}" programs ${_index} stages 0 glsl)
        string(JSON _arg_count LENGTH "${_json}" programs ${_index} stages 0 args)
        set(_args "")
        set(_arg_index 0)
        while(_arg_index LESS _arg_count)
            string(JSON _arg GET "${_json}" programs ${_index} stages 0 args ${_arg_index})
            list(APPEND _args "${_arg}")
            math(EXPR _arg_index "${_arg_index} + 1")
        endwhile()

        set(_out "${_out_dir}/${_name}.metal")
        set(_depfile "${_dep_dir}/${_name}.d")
        add_custom_command(
            OUTPUT "${_out}"
            COMMAND ir_glsl_to_msl --out "${_out}" --depfile "${_depfile}" ${_args}
                "${_shader_dir}/${_glsl}"
            DEPENDS ir_glsl_to_msl "${_shader_dir}/${_glsl}" "${_manifest}"
            DEPFILE "${_depfile}"
            COMMENT "Generating Metal source ${_name}.metal from ${_glsl}"
            VERBATIM
        )
        list(APPEND _outputs "${_out}")
        math(EXPR _index "${_index} + 1")
    endwhile()

    file(GLOB _present "${_out_dir}/*")
    foreach(_file IN LISTS _present)
        if(NOT _file IN_LIST _outputs)
            file(REMOVE_RECURSE "${_file}")
        endif()
    endforeach()

    add_custom_target(IrredenEngineGeneratedMetal DEPENDS ${_outputs})
    set_target_properties(IrredenEngineGeneratedMetal PROPERTIES
        IRREDEN_GENERATED_METAL_DIR "${_out_dir}")
endfunction()

# irreden_stage_generated_metal — mirror the build's generated Metal source into
# <shaders_dir>/metal/generated/ each time <asset_target> builds, and do nothing
# off the Metal backend. irreden_bundle_assets calls it. A target that stages
# engine/render/src/shaders with its own copy_directory calls it too, on the
# custom target that does the copy and with that copy's destination; without it
# a generated program has no Metal source beside the executable.
#
# copy_directory only adds, so the directory is removed first: a program dropped
# from the manifest must not stay staged, where the loader would still prefer it
# over a restored hand-written file.
function(irreden_stage_generated_metal asset_target shaders_dir)
    if(NOT IRREDEN_GRAPHICS_BACKEND STREQUAL "METAL")
        return()
    endif()
    add_custom_command(TARGET ${asset_target} POST_BUILD
        COMMAND ${CMAKE_COMMAND} -E rm -rf ${shaders_dir}/metal/generated
        COMMAND ${CMAKE_COMMAND} -E copy_directory
            $<TARGET_PROPERTY:IrredenEngineGeneratedMetal,IRREDEN_GENERATED_METAL_DIR>
            ${shaders_dir}/metal/generated
    )
    add_dependencies(${asset_target} IrredenEngineGeneratedMetal)
endfunction()

# irreden_bundle_assets — populate the exe-relative runtime asset layout that
# every creation needs (the engine resolves data/, shaders/, scripts/ from the
# executable's directory; see IREngine::init). Factors the per-demo asset-copy
# boilerplate (DLL copy + data/shaders/scripts) into one call so it is defined
# once instead of hand-copied across every creation's CMakeLists.
#
# Usage:
#   irreden_bundle_assets(<target>
#       [SCRIPTS f1.lua f2.lua ...]      # copied into <exedir>/scripts/
#       [EXTRA_DIRS <src1> <dst1> ...]   # copy dir <src> -> <exedir>/<dst>
#   )
#
# Produces, next to the executable ($<TARGET_FILE_DIR:target>):
#   data/    <- engine/render/data + engine/data   (merged)
#   shaders/ <- engine/render/src/shaders          (.metal/.glsl source the
#               runtime path actually loads)
#   shaders/metal/generated/ <- the build's generated Metal source, replaced
#               whole each build so it holds exactly the current manifest's
#               programs (Metal backend only; see irreden_add_generated_metal)
#   scripts/<f> for each SCRIPTS file (resolved from the caller's source dir)
#   creation.json when one exists in the caller's source directory
#   <dst>/   for each EXTRA_DIRS (src dst) pair
# On Windows it also POST_BUILD-copies $<TARGET_RUNTIME_DLLS:target> next to the
# exe via irreden_stage_runtime_dlls (inert off-Windows). Defines a
# `<target>Assets` custom target carrying the directory/script copies and wires
# the <target> -> <target>Assets dependency; the layout matches the
# hand-written per-demo blocks byte-for-byte.
function(irreden_bundle_assets target)
    cmake_parse_arguments(IRBA "" "" "SCRIPTS;EXTRA_DIRS" ${ARGN})

    set(_exedir "$<TARGET_FILE_DIR:${target}>")

    irreden_stage_runtime_dlls(${target})

    # Two sequential copy_directory calls merge engine/render/data and
    # engine/data into one data/ directory. Shaders are a source mirror, so
    # clear their target-local staging directory before copying it again.
    set(_asset_cmds
        COMMAND ${CMAKE_COMMAND} -E copy_directory
            ${PROJECT_SOURCE_DIR}/engine/render/data ${_exedir}/data
        COMMAND ${CMAKE_COMMAND} -E copy_directory
            ${PROJECT_SOURCE_DIR}/engine/data ${_exedir}/data
        COMMAND ${CMAKE_COMMAND} -E rm -rf ${_exedir}/shaders
        COMMAND ${CMAKE_COMMAND} -E copy_directory
            ${PROJECT_SOURCE_DIR}/engine/render/src/shaders ${_exedir}/shaders
    )

    # Scripts -> <exedir>/scripts/<basename>. copy_if_different keeps the
    # per-script copy cheap on incremental builds.
    list(APPEND _asset_cmds
        COMMAND ${CMAKE_COMMAND} -E make_directory ${_exedir}/scripts)
    if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/creation.json")
        list(APPEND _asset_cmds
            COMMAND ${CMAKE_COMMAND} -E copy_if_different
                ${CMAKE_CURRENT_SOURCE_DIR}/creation.json ${_exedir}/creation.json)
    endif()
    if(IRBA_SCRIPTS)
        foreach(_s IN LISTS IRBA_SCRIPTS)
            if(IS_ABSOLUTE "${_s}")
                set(_src "${_s}")
            else()
                set(_src "${CMAKE_CURRENT_SOURCE_DIR}/${_s}")
            endif()
            get_filename_component(_name "${_s}" NAME)
            list(APPEND _asset_cmds
                COMMAND ${CMAKE_COMMAND} -E copy_if_different
                    ${_src} ${_exedir}/scripts/${_name})
        endforeach()
    endif()

    # EXTRA_DIRS: (src dst) pairs; dst is relative to the exe directory.
    if(IRBA_EXTRA_DIRS)
        list(LENGTH IRBA_EXTRA_DIRS _ed_len)
        math(EXPR _ed_mod "${_ed_len} % 2")
        if(NOT _ed_mod EQUAL 0)
            message(FATAL_ERROR
                "irreden_bundle_assets(${target}): EXTRA_DIRS needs <src> <dst> pairs")
        endif()
        math(EXPR _ed_last "${_ed_len} - 1")
        foreach(_i RANGE 0 ${_ed_last} 2)
            list(GET IRBA_EXTRA_DIRS ${_i} _ed_src)
            math(EXPR _j "${_i} + 1")
            list(GET IRBA_EXTRA_DIRS ${_j} _ed_dst)
            list(APPEND _asset_cmds
                COMMAND ${CMAKE_COMMAND} -E copy_directory
                    ${_ed_src} ${_exedir}/${_ed_dst})
        endforeach()
    endif()

    add_custom_target(${target}Assets ${_asset_cmds})
    add_dependencies(${target} ${target}Assets)
    irreden_stage_generated_metal(${target}Assets ${_exedir}/shaders)
endfunction()

# irreden_lua_creation — a creation written only in Lua. Builds <target> from
# the shared entry source (engine/script/src/lua_creation_main.cpp), stages its
# assets, writes its args descriptor and adds <target>Run.
#
# Usage:
#   irreden_lua_creation(<target>
#       SCRIPTS main.lua config.lua [more.lua ...]  # copied into <exedir>/scripts/
#       [CODEGEN_SOURCES schema.lua ...]            # irreden_lua_codegen SOURCES
#       [EXTRA_DIRS <src1> <dst1> ...]              # irreden_bundle_assets pairs
#   )
#
# The entry runs scripts/main.lua after init reads scripts/config.lua, so
# SCRIPTS must name both. The script composes its pipelines with `IRPipeline`
# and declares its screenshot table with `IRCapture`; the contract is in
# engine/script/include/irreden/script/lua_creation_host.hpp. CODEGEN_SOURCES
# run in the build's default ECS mode; a codegen source the script also reads at
# run time is listed in SCRIPTS too.
function(irreden_lua_creation target)
    cmake_parse_arguments(IRLUA "" "" "SCRIPTS;CODEGEN_SOURCES;EXTRA_DIRS" ${ARGN})
    if(IRLUA_UNPARSED_ARGUMENTS)
        message(FATAL_ERROR
            "irreden_lua_creation(${target}): unknown arguments: ${IRLUA_UNPARSED_ARGUMENTS}")
    endif()
    set(_script_names "")
    foreach(_script IN LISTS IRLUA_SCRIPTS)
        get_filename_component(_script_name "${_script}" NAME)
        list(APPEND _script_names "${_script_name}")
    endforeach()
    foreach(_required main.lua config.lua)
        if(NOT _required IN_LIST _script_names)
            message(FATAL_ERROR
                "irreden_lua_creation(${target}): SCRIPTS must name ${_required}")
        endif()
    endforeach()

    add_executable(${target}
        ${CMAKE_CURRENT_FUNCTION_LIST_DIR}/../engine/script/src/lua_creation_main.cpp)
    set_target_properties(${target} PROPERTIES
        RUNTIME_OUTPUT_DIRECTORY ${CMAKE_CURRENT_BINARY_DIR})
    target_link_libraries(${target} PUBLIC IrredenEngineLuaHost)

    if(IRLUA_CODEGEN_SOURCES)
        # The entry source spells this header name and registry namespace.
        irreden_lua_codegen(${target}
            SOURCES ${IRLUA_CODEGEN_SOURCES}
            OUTPUT_HPP ${CMAKE_CURRENT_BINARY_DIR}/${target}_codegen/lua_creation_codegen.hpp
            REGISTRY_NAMESPACE lua_creation
        )
        target_compile_definitions(${target} PRIVATE IR_LUA_CREATION_CODEGEN)
    endif()

    irreden_bundle_assets(${target}
        SCRIPTS ${IRLUA_SCRIPTS}
        EXTRA_DIRS ${IRLUA_EXTRA_DIRS}
    )
    irreden_args_descriptor(${target})

    add_custom_target(${target}Run
        COMMAND $<TARGET_FILE:${target}>
        DEPENDS ${target} ${target}Assets
        WORKING_DIRECTORY ${CMAKE_CURRENT_BINARY_DIR}
        USES_TERMINAL
    )
endfunction()

# irreden_package_target — assemble a self-contained, per-platform,
# double-clickable bundle (exe + data/ + shaders/ + scripts/ + runtime libs)
# and zip it to <target>-<platform>-<arch>.zip in the build dir. Consumes the
# exe-relative layout irreden_bundle_assets() already produced, so call that
# first. One-command invocation:
#   cmake --build <build-dir> --target <target>Package
#
# Relocatability is already handled by IREngine::init (cwd -> exe dir), so the
# unzipped folder runs by double-click on a clean box. Uses `cmake -E tar
# --format=zip`, NOT CPack: CPack's install()-prefix model fights the
# per-platform dep bundling and the exe-relative asset layout, and a custom
# target gives full control for a time-boxed packaging deliverable.
#
# Platform runtime-dep bundling (next to the exe in the staging dir):
#   Windows: cmake/windows_bundle_dlls.cmake copies the exe's complete
#            transitive non-system DLL closure (CMake-built DLLs, the MinGW
#            runtime, FFmpeg and its codec libraries — ~100 DLLs) next to it,
#            searching the exe dir, IRREDEN_FFMPEG_ROOT/bin, then the
#            compiler's bin dir. An unresolved import or a DLL name claimed by
#            two files fails the target before the zip is written.
#   Linux:   cmake/linux_bundle_so.cmake copies every library the exe needs,
#            directly or not, that cmake/linux_system_library_allowlist.txt does
#            not leave to the host (FFmpeg and its codec libraries, mostly),
#            gives each ELF RUNPATH $ORIGIN, and stages the license notices.
#            Needs patchelf and a Debian-family host. An unresolved or
#            conflicting dependency or a missing notice fails the target before
#            the zip is written.
#   macOS:   cmake/macos_bundle_dylibs.cmake resolves the complete non-system
#            Mach-O dependency closure, copies it next to the executable,
#            rewrites every local load edge and install ID to @loader_path,
#            removes package-manager rpaths, then ad-hoc signs every Mach-O.
#            An unresolved dependency or conflicting leaf name fails before
#            the archive is written.
function(irreden_package_target target)
    set(_exedir "$<TARGET_FILE_DIR:${target}>")
    set(_pkg_root "${CMAKE_BINARY_DIR}/package")
    set(_stage "${_pkg_root}/${target}")
    set(_staged_exe "${_stage}/$<TARGET_FILE_NAME:${target}>")

    # platform-arch tag for the archive name (e.g. macos-arm64, linux-x86_64).
    string(TOLOWER "${CMAKE_SYSTEM_NAME}" _os)
    if(_os STREQUAL "darwin")
        set(_os "macos")
    endif()
    string(TOLOWER "${CMAKE_SYSTEM_PROCESSOR}" _arch)
    set(_zip "${CMAKE_BINARY_DIR}/${target}-${_os}-${_arch}.zip")

    # Clean staging dir + the exe-relative asset layout, already built by
    # <target>Assets (this target's DEPENDS list names it). The old archive
    # goes first so a failed run cannot leave a previous build's zip looking
    # like this build's output.
    set(_pkg_cmds
        COMMAND ${CMAKE_COMMAND} -E rm -f ${_zip}
        COMMAND ${CMAKE_COMMAND} -E rm -rf ${_stage}
        COMMAND ${CMAKE_COMMAND} -E make_directory ${_stage}
        COMMAND ${CMAKE_COMMAND} -E copy $<TARGET_FILE:${target}> ${_stage}/
        COMMAND ${CMAKE_COMMAND} -E copy_directory ${_exedir}/data ${_stage}/data
        COMMAND ${CMAKE_COMMAND} -E copy_directory ${_exedir}/shaders ${_stage}/shaders
        COMMAND ${CMAKE_COMMAND} -E copy_directory ${_exedir}/scripts ${_stage}/scripts
    )
    if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/creation.json")
        list(APPEND _pkg_cmds
            COMMAND ${CMAKE_COMMAND} -E copy_if_different
                ${_exedir}/creation.json ${_stage}/creation.json)
    endif()

    if(WIN32)
        if(NOT CMAKE_OBJDUMP)
            message(FATAL_ERROR
                "irreden_package_target(${target}): CMAKE_OBJDUMP is not set; "
                "the Windows DLL walk needs the toolchain's objdump")
        endif()
        get_filename_component(_compiler_bin "${CMAKE_CXX_COMPILER}" DIRECTORY)
        # A custom IRREDEN_FFMPEG_ROOT build must win over a same-named DLL in
        # the compiler's bin dir, so its bin/ is searched first.
        set(_ffmpeg_bin_arg "")
        if(IRREDEN_FFMPEG_ROOT)
            set(_ffmpeg_bin_arg "-DFFMPEG_BIN=${IRREDEN_FFMPEG_ROOT}/bin")
        endif()
        list(APPEND _pkg_cmds
            COMMAND ${CMAKE_COMMAND}
                -DEXE=${_staged_exe} -DDEST=${_stage}
                -DOBJDUMP=${CMAKE_OBJDUMP}
                -DRUNTIME_DIR=${_exedir}
                ${_ffmpeg_bin_arg}
                -DCOMPILER_BIN=${_compiler_bin}
                -P ${PROJECT_SOURCE_DIR}/cmake/windows_bundle_dlls.cmake)
    elseif(APPLE)
        list(APPEND _pkg_cmds
            COMMAND ${CMAKE_COMMAND}
                -DEXE=${_staged_exe} -DDEST=${_stage}
                -DINSTALL_NAME_TOOL=${CMAKE_INSTALL_NAME_TOOL}
                -P ${PROJECT_SOURCE_DIR}/cmake/macos_bundle_dylibs.cmake)
    elseif(CMAKE_SYSTEM_NAME STREQUAL "Linux")
        list(APPEND _pkg_cmds
            COMMAND ${CMAKE_COMMAND}
                -DEXE=${_staged_exe} -DDEST=${_stage}
                -DOBJDUMP=${CMAKE_OBJDUMP}
                -DLICENSE_FILE=${PROJECT_SOURCE_DIR}/LICENSE
                -P ${PROJECT_SOURCE_DIR}/cmake/linux_bundle_so.cmake)
    endif()

    # Zip from the package root so the archive holds a single top-level
    # <target>/ folder (unzip -> double-clickable bundle dir). `cmake -E chdir`
    # avoids a WORKING_DIRECTORY on the target itself, which make would cd into
    # before the staging dir exists. tar --format=zip needs CMake >= 3.18;
    # project min is 3.28, so no version bump.
    list(APPEND _pkg_cmds
        COMMAND ${CMAKE_COMMAND} -E chdir ${_pkg_root}
            ${CMAKE_COMMAND} -E tar cf ${_zip} --format=zip ${target})

    add_custom_target(${target}Package
        ${_pkg_cmds}
        DEPENDS ${target} ${target}Assets
        COMMENT "Packaging ${target} -> ${target}-${_os}-${_arch}.zip"
        COMMAND_EXPAND_LISTS
        VERBATIM)
endfunction()
