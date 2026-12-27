# Executed population check for the engine save-policy inventory.
#
# The compile-time gate can only inspect component types already named in
# AllEngineComponents. This check instead inventories component declarations in
# engine headers, so a never-listed type cannot remain invisible. Source files
# are excluded by construction because their private system-registration anchor
# types do not participate in world snapshots. Render backends are included;
# only vendored third-party headers are outside the census.
#
# Forward declarations count as live component names. There are none today; if
# one appears, its save policy must be decided explicitly rather than silently
# allowlisted here.

cmake_minimum_required(VERSION 3.20)

if(NOT DEFINED PROJECT_ROOT OR PROJECT_ROOT STREQUAL "")
    message(FATAL_ERROR "PROJECT_ROOT is required.")
endif()
string(REPLACE "\"" "" PROJECT_ROOT "${PROJECT_ROOT}")
get_filename_component(PROJECT_ROOT "${PROJECT_ROOT}" ABSOLUTE)

set(inventory_header
    "${PROJECT_ROOT}/engine/world/include/irreden/world/save_component_inventory.hpp")
set(consumer_allowlist_file
    "${PROJECT_ROOT}/cmake/save_inventory_consumer_allowlist.cmake")
if(NOT EXISTS "${inventory_header}")
    message(FATAL_ERROR
        "Save inventory population check: ${inventory_header} not found. "
        "The inventory anchor is required; fix the path rather than trusting "
        "a clean result with no inventory parsed."
    )
endif()
if(NOT EXISTS "${consumer_allowlist_file}")
    message(FATAL_ERROR
        "Save inventory consumer census: ${consumer_allowlist_file} not found. "
        "The shrink-only consumerless baseline is required."
    )
endif()

function(ir_strip_cpp_comments input_text output_var)
    set(stripped "${input_text}")
    string(REGEX REPLACE "/\\*([^*]|\\*+[^*/])*\\*+/" "" stripped "${stripped}")
    string(REGEX REPLACE "//[^\n]*" "" stripped "${stripped}")
    set(${output_var} "${stripped}" PARENT_SCOPE)
endfunction()

function(ir_strip_lua_comments input_text output_var)
    set(stripped "${input_text}")
    string(REGEX REPLACE "--\\[\\[([^]]|\\][^]])*\\]\\]" "" stripped "${stripped}")
    string(REGEX REPLACE "--[^\n]*" "" stripped "${stripped}")
    set(${output_var} "${stripped}" PARENT_SCOPE)
endfunction()

# Remove component declarations without hiding later uses in the same header.
# A character scan is used for definition bodies because CMake regexes cannot
# balance braces in constructors or inline methods.
function(ir_strip_component_declarations input_text component source_path output_var)
    set(remaining "${input_text}")
    set(stripped "")
    string(LENGTH "${component}" component_length)

    while(TRUE)
        string(REGEX MATCH
            "(struct|class)[ \t\r\n]+${component}([^A-Za-z0-9_]|$)"
            declaration_match "${remaining}")
        if(declaration_match STREQUAL "")
            string(APPEND stripped "${remaining}")
            break()
        endif()

        string(FIND "${remaining}" "${declaration_match}" declaration_start)
        string(FIND "${declaration_match}" "${component}" component_offset)
        math(EXPR scan_position
            "${declaration_start} + ${component_offset} + ${component_length}")
        string(SUBSTRING "${remaining}" 0 ${declaration_start} prefix)
        string(APPEND stripped "${prefix}")

        string(LENGTH "${remaining}" remaining_length)
        while(scan_position LESS remaining_length)
            string(SUBSTRING "${remaining}" ${scan_position} 1 character)
            if(NOT character MATCHES "[ \t\r\n]")
                break()
            endif()
            math(EXPR scan_position "${scan_position} + 1")
        endwhile()

        if(scan_position GREATER_EQUAL remaining_length)
            message(FATAL_ERROR
                "Save inventory consumer census could not parse ${component} "
                "declaration in ${source_path}: declaration ends at EOF."
            )
        endif()

        string(SUBSTRING "${remaining}" ${scan_position} -1 declaration_tail)
        if(declaration_tail MATCHES "^final([^A-Za-z0-9_]|$)")
            math(EXPR scan_position "${scan_position} + 5")
            while(scan_position LESS remaining_length)
                string(SUBSTRING "${remaining}" ${scan_position} 1 character)
                if(NOT character MATCHES "[ \t\r\n]")
                    break()
                endif()
                math(EXPR scan_position "${scan_position} + 1")
            endwhile()
        endif()

        string(SUBSTRING "${remaining}" ${scan_position} 1 character)
        if(character STREQUAL "<")
            set(angle_depth 0)
            while(scan_position LESS remaining_length)
                string(SUBSTRING "${remaining}" ${scan_position} 1 character)
                if(character STREQUAL "<")
                    math(EXPR angle_depth "${angle_depth} + 1")
                elseif(character STREQUAL ">")
                    math(EXPR angle_depth "${angle_depth} - 1")
                    if(angle_depth EQUAL 0)
                        math(EXPR scan_position "${scan_position} + 1")
                        break()
                    endif()
                endif()
                math(EXPR scan_position "${scan_position} + 1")
            endwhile()
            if(NOT angle_depth EQUAL 0)
                message(FATAL_ERROR
                    "Save inventory consumer census found unbalanced template "
                    "arguments for ${component} in ${source_path}."
                )
            endif()
            while(scan_position LESS remaining_length)
                string(SUBSTRING "${remaining}" ${scan_position} 1 character)
                if(NOT character MATCHES "[ \t\r\n]")
                    break()
                endif()
                math(EXPR scan_position "${scan_position} + 1")
            endwhile()
            if(scan_position LESS remaining_length)
                string(SUBSTRING "${remaining}" ${scan_position} 1 character)
            endif()
        endif()
        if(NOT character STREQUAL ";" AND
           NOT character STREQUAL "{" AND
           NOT character STREQUAL ":")
            # An elaborated type use (for example, `struct C_Name *value`) is
            # consumer evidence, not a declaration of C_Name.
            math(EXPR keep_length "${component_offset} + ${component_length}")
            string(SUBSTRING "${remaining}" ${declaration_start}
                ${keep_length} declaration_use)
            string(APPEND stripped "${declaration_use}")
            math(EXPR next_position "${declaration_start} + ${keep_length}")
            string(SUBSTRING "${remaining}" ${next_position} -1 remaining)
            continue()
        endif()

        if(character STREQUAL ";")
            math(EXPR declaration_end "${scan_position} + 1")
        else()
            while(scan_position LESS remaining_length)
                string(SUBSTRING "${remaining}" ${scan_position} 1 character)
                if(character STREQUAL "{")
                    break()
                endif()
                if(character STREQUAL ";")
                    message(FATAL_ERROR
                        "Save inventory consumer census could not find the body of "
                        "${component} in ${source_path}."
                    )
                endif()
                math(EXPR scan_position "${scan_position} + 1")
            endwhile()
            if(scan_position GREATER_EQUAL remaining_length)
                message(FATAL_ERROR
                    "Save inventory consumer census could not find the body of "
                    "${component} in ${source_path}."
                )
            endif()

            set(brace_depth 0)
            while(scan_position LESS remaining_length)
                string(SUBSTRING "${remaining}" ${scan_position} 1 character)
                if(character STREQUAL "{")
                    math(EXPR brace_depth "${brace_depth} + 1")
                elseif(character STREQUAL "}")
                    math(EXPR brace_depth "${brace_depth} - 1")
                    if(brace_depth EQUAL 0)
                        math(EXPR scan_position "${scan_position} + 1")
                        break()
                    endif()
                endif()
                math(EXPR scan_position "${scan_position} + 1")
            endwhile()
            if(NOT brace_depth EQUAL 0)
                message(FATAL_ERROR
                    "Save inventory consumer census found an unbalanced ${component} "
                    "declaration in ${source_path}."
                )
            endif()

            while(scan_position LESS remaining_length)
                string(SUBSTRING "${remaining}" ${scan_position} 1 character)
                if(NOT character MATCHES "[ \t\r\n]")
                    break()
                endif()
                math(EXPR scan_position "${scan_position} + 1")
            endwhile()
            if(scan_position LESS remaining_length)
                string(SUBSTRING "${remaining}" ${scan_position} 1 character)
                if(character STREQUAL ";")
                    math(EXPR scan_position "${scan_position} + 1")
                endif()
            endif()
            set(declaration_end ${scan_position})
        endif()

        string(SUBSTRING "${remaining}" ${declaration_end} -1 remaining)
    endwhile()

    set(${output_var} "${stripped}" PARENT_SCOPE)
endfunction()

function(ir_strip_component_out_of_line_special_members
         input_text component source_path output_var)
    set(remaining "${input_text}")
    set(stripped "")

    while(TRUE)
        string(REGEX MATCH
            "${component}[ \t\r\n]*::[ \t\r\n]*~?${component}[ \t\r\n]*\\("
            definition_match "${remaining}")
        if(definition_match STREQUAL "")
            string(APPEND stripped "${remaining}")
            break()
        endif()

        string(FIND "${remaining}" "${definition_match}" definition_start)
        string(SUBSTRING "${remaining}" 0 ${definition_start} prefix)
        string(APPEND stripped "${prefix}")
        string(LENGTH "${definition_match}" definition_match_length)
        math(EXPR scan_position
            "${definition_start} + ${definition_match_length}")
        string(LENGTH "${remaining}" remaining_length)
        set(paren_depth 1)
        while(scan_position LESS remaining_length)
            string(SUBSTRING "${remaining}" ${scan_position} 1 character)
            if(character STREQUAL "(")
                math(EXPR paren_depth "${paren_depth} + 1")
            elseif(character STREQUAL ")")
                math(EXPR paren_depth "${paren_depth} - 1")
                if(paren_depth EQUAL 0)
                    math(EXPR scan_position "${scan_position} + 1")
                    break()
                endif()
            endif()
            math(EXPR scan_position "${scan_position} + 1")
        endwhile()
        if(NOT paren_depth EQUAL 0)
            message(FATAL_ERROR
                "Save inventory consumer census found an unbalanced out-of-line "
                "special-member definition for ${component} in ${source_path}."
            )
        endif()

        set(found_definition_end FALSE)
        while(scan_position LESS remaining_length)
            string(SUBSTRING "${remaining}" ${scan_position} 1 character)
            if(character STREQUAL ";")
                math(EXPR scan_position "${scan_position} + 1")
                set(found_definition_end TRUE)
                break()
            elseif(character STREQUAL "{")
                set(brace_depth 1)
                math(EXPR scan_position "${scan_position} + 1")
                while(scan_position LESS remaining_length AND brace_depth GREATER 0)
                    string(SUBSTRING "${remaining}" ${scan_position} 1 character)
                    if(character STREQUAL "{")
                        math(EXPR brace_depth "${brace_depth} + 1")
                    elseif(character STREQUAL "}")
                        math(EXPR brace_depth "${brace_depth} - 1")
                    endif()
                    math(EXPR scan_position "${scan_position} + 1")
                endwhile()
                if(NOT brace_depth EQUAL 0)
                    message(FATAL_ERROR
                        "Save inventory consumer census found an unbalanced "
                        "out-of-line definition for ${component} in ${source_path}."
                    )
                endif()
                set(found_definition_end TRUE)
                break()
            endif()
            math(EXPR scan_position "${scan_position} + 1")
        endwhile()
        if(NOT found_definition_end)
            message(FATAL_ERROR
                "Save inventory consumer census could not find the end of an "
                "out-of-line definition for ${component} in ${source_path}."
            )
        endif()

        string(SUBSTRING "${remaining}" ${scan_position} -1 remaining)
    endwhile()

    set(${output_var} "${stripped}" PARENT_SCOPE)
endfunction()

file(GLOB_RECURSE component_headers
    "${PROJECT_ROOT}/engine/*.h"
    "${PROJECT_ROOT}/engine/*.hpp"
)
list(FILTER component_headers EXCLUDE REGEX "/engine/render/third_party/")

set(live_components "")
foreach(header IN LISTS component_headers)
    file(READ "${header}" header_text)
    ir_strip_cpp_comments("${header_text}" header_text)
    string(REGEX MATCHALL
        "(struct|class)[ \\t\\r\\n]+C_[A-Za-z0-9_]+"
        declarations "${header_text}")
    foreach(declaration IN LISTS declarations)
        string(REGEX MATCH "C_[A-Za-z0-9_]+" component "${declaration}")
        list(APPEND live_components "${component}")
        file(RELATIVE_PATH relative_header "${PROJECT_ROOT}" "${header}")
        set("declaring_header_${component}" "${relative_header}")
    endforeach()
endforeach()
list(REMOVE_DUPLICATES live_components)
list(SORT live_components)

list(LENGTH live_components live_count)
if(live_count EQUAL 0)
    message(FATAL_ERROR
        "Save inventory population check collected 0 component declarations "
        "from ${PROJECT_ROOT}/engine -- the glob or declaration matcher is "
        "mis-scoped. Fix it rather than trusting a clean result."
    )
endif()

file(READ "${inventory_header}" inventory_text)
ir_strip_cpp_comments("${inventory_text}" inventory_text)

string(REGEX MATCHALL
    "IR_SAVE_OPT_(IN(_HAND_WRITTEN)?|OUT)\\([^)]*(IRComponents|IRSystem)::C_[A-Za-z0-9_]+"
    decision_matches "${inventory_text}")
set(decision_components "")
foreach(decision IN LISTS decision_matches)
    string(REGEX MATCH "C_[A-Za-z0-9_]+" component "${decision}")
    list(APPEND decision_components "${component}")
endforeach()
list(REMOVE_DUPLICATES decision_components)

string(REGEX MATCH
    "using[ \\t\\r\\n]+AllEngineComponents[ \\t\\r\\n]*=[ \\t\\r\\n]*std::tuple<[^;]*>;"
    tuple_block "${inventory_text}")
if(tuple_block STREQUAL "")
    message(FATAL_ERROR
        "Save inventory population check could not parse AllEngineComponents "
        "in ${inventory_header}; update the checker anchor rather than "
        "letting the scan pass without the inventory tuple."
    )
endif()

string(REGEX MATCHALL
    "(IRComponents|IRSystem)::C_[A-Za-z0-9_]+"
    tuple_matches "${tuple_block}")
set(tuple_components "")
foreach(tuple_entry IN LISTS tuple_matches)
    string(REGEX MATCH "C_[A-Za-z0-9_]+" component "${tuple_entry}")
    list(APPEND tuple_components "${component}")
endforeach()
list(REMOVE_DUPLICATES tuple_components)

list(LENGTH decision_components decision_count)
list(LENGTH tuple_components tuple_count)
if(decision_count EQUAL 0 OR tuple_count EQUAL 0)
    message(FATAL_ERROR
        "Save inventory population check parsed an empty decision or tuple "
        "set from ${inventory_header}; update the checker anchors rather than "
        "trusting a clean result."
    )
endif()

# The text is matched rather than the variable: set() with no values, an empty
# list, leaves the variable undefined.
file(READ "${consumer_allowlist_file}" consumer_allowlist_text)
include("${consumer_allowlist_file}")
if(NOT consumer_allowlist_text MATCHES
   "(^|\n)[ \t]*set\\([ \t\r\n]*IR_SAVE_INVENTORY_CONSUMER_ALLOWLIST[ \t\r\n)]")
    message(FATAL_ERROR
        "Save inventory consumer census: ${consumer_allowlist_file} must set "
        "IR_SAVE_INVENTORY_CONSUMER_ALLOWLIST."
    )
endif()

set(allowlisted_components "")
foreach(entry IN LISTS IR_SAVE_INVENTORY_CONSUMER_ALLOWLIST)
    if(NOT entry MATCHES "^(C_[A-Za-z0-9_]+)\\|([^|]+)$")
        message(FATAL_ERROR
            "Save inventory consumer census: malformed or reasonless baseline "
            "entry '${entry}'. Expected C_Name|one-line reason."
        )
    endif()
    set(component "${CMAKE_MATCH_1}")
    list(FIND allowlisted_components "${component}" duplicate_index)
    if(NOT duplicate_index EQUAL -1)
        message(FATAL_ERROR
            "Save inventory consumer census: duplicate baseline entry for ${component}."
        )
    endif()
    list(APPEND allowlisted_components "${component}")

    # Tightening deletes a row by this pattern, so every row must match it.
    set(allowlist_row_${component}
        "\n[ \t]*\"${component}\\|[^\";\n]*\"[ \t\r]*(#[^\n]*)?\n")
    if(NOT consumer_allowlist_text MATCHES "${allowlist_row_${component}}")
        message(FATAL_ERROR
            "Save inventory consumer census: the entry for ${component} is not a "
            "quoted row on a line of its own in ${consumer_allowlist_file}. Only a "
            "comment may follow it on that line."
        )
    endif()
endforeach()

set(consumer_source_globs
    "*.c" "*.cc" "*.cpp" "*.cxx" "*.h" "*.hpp" "*.hxx" "*.ipp"
    "*.inl" "*.tpp" "*.inc" "*.ixx" "*.m" "*.mm" "*.lua")
execute_process(
    COMMAND git -C "${PROJECT_ROOT}" ls-files -- ${consumer_source_globs}
    RESULT_VARIABLE git_ls_files_result
    OUTPUT_VARIABLE tracked_source_output
    ERROR_VARIABLE git_ls_files_error
    OUTPUT_STRIP_TRAILING_WHITESPACE
)
if(NOT git_ls_files_result EQUAL 0)
    message(FATAL_ERROR
        "Save inventory consumer census could not enumerate git-tracked sources: "
        "${git_ls_files_error}"
    )
endif()
string(REPLACE "\r" "" tracked_source_output "${tracked_source_output}")
string(REPLACE "\n" ";" tracked_source_files "${tracked_source_output}")
list(FILTER tracked_source_files EXCLUDE REGEX "^$")
if(NOT tracked_source_files)
    message(FATAL_ERROR
        "Save inventory consumer census collected 0 git-tracked C++/Lua files."
    )
endif()

set(eligible_source_files "")
foreach(relative_source IN LISTS tracked_source_files)
    if(relative_source STREQUAL
       "engine/world/include/irreden/world/save_component_inventory.hpp" OR
       relative_source MATCHES "_lua\\.hpp$" OR
       relative_source MATCHES "(^|/)save_serializers_[^/]*\\.hpp$")
        continue()
    endif()

    list(APPEND eligible_source_files "${relative_source}")
endforeach()
list(LENGTH eligible_source_files consumer_source_count)
if(consumer_source_count EQUAL 0)
    message(FATAL_ERROR
        "Save inventory consumer census collected 0 eligible tracked sources "
        "after applying its exclusions."
    )
endif()

# One search for every component; -a keeps a source file git takes for binary.
set(component_patterns "")
foreach(component IN LISTS live_components)
    list(APPEND component_patterns -e "${component}")
endforeach()
execute_process(
    COMMAND git -C "${PROJECT_ROOT}" grep -o -w -F -a
        --no-color --no-line-number --no-column
        ${component_patterns} -- ${consumer_source_globs}
    RESULT_VARIABLE git_grep_result
    OUTPUT_VARIABLE component_use_output
    ERROR_VARIABLE git_grep_error
    OUTPUT_STRIP_TRAILING_WHITESPACE
)
if(NOT git_grep_result EQUAL 0 AND NOT git_grep_result EQUAL 1)
    message(FATAL_ERROR
        "Save inventory consumer census could not search for component names: "
        "${git_grep_error}"
    )
endif()
string(REPLACE "\r" "" component_use_output "${component_use_output}")
string(REPLACE "\n" ";" component_uses "${component_use_output}")
list(REMOVE_DUPLICATES component_uses)
foreach(component_use IN LISTS component_uses)
    if(component_use MATCHES "^(.*):(C_[A-Za-z0-9_]+)$")
        list(APPEND "candidate_source_files_${CMAKE_MATCH_2}" "${CMAKE_MATCH_1}")
    endif()
endforeach()

set(consumerless_components "")
set(components_with_consumers 0)
foreach(component IN LISTS live_components)
    set(has_consumer FALSE)
    foreach(source_path IN LISTS "candidate_source_files_${component}")
        list(FIND eligible_source_files "${source_path}" eligible_source_index)
        if(eligible_source_index EQUAL -1)
            continue()
        endif()

        file(READ "${PROJECT_ROOT}/${source_path}" source_text)
        if(source_path MATCHES "\\.lua$")
            ir_strip_lua_comments("${source_text}" source_text)
        else()
            ir_strip_cpp_comments("${source_text}" source_text)
        endif()
        ir_strip_component_declarations(
            "${source_text}" "${component}" "${source_path}" source_without_declarations)
        ir_strip_component_out_of_line_special_members(
            "${source_without_declarations}" "${component}" "${source_path}"
            source_without_declarations)
        if(source_without_declarations MATCHES
           "(^|[^A-Za-z0-9_])${component}([^A-Za-z0-9_]|$)")
            set(has_consumer TRUE)
            break()
        endif()
    endforeach()

    if(has_consumer)
        math(EXPR components_with_consumers "${components_with_consumers} + 1")
    else()
        list(APPEND consumerless_components "${component}")
    endif()
endforeach()

set(failures "")
foreach(component IN LISTS live_components)
    list(FIND decision_components "${component}" decision_index)
    if(decision_index EQUAL -1)
        string(APPEND failures
            "\n${component}: missing decision"
            "\n  declared in: ${declaring_header_${component}}"
            "\n  remedy: add an IR_SAVE_OPT_IN* or IR_SAVE_OPT_OUT decision + AllEngineComponents "
            "entry in save_component_inventory.hpp.")
    endif()

    list(FIND tuple_components "${component}" tuple_index)
    if(tuple_index EQUAL -1)
        string(APPEND failures
            "\n${component}: missing tuple entry"
            "\n  declared in: ${declaring_header_${component}}"
            "\n  remedy: add an IR_SAVE_OPT_IN* or IR_SAVE_OPT_OUT decision + AllEngineComponents "
            "entry in save_component_inventory.hpp.")
    endif()

    list(FIND consumerless_components "${component}" consumerless_index)
    list(FIND allowlisted_components "${component}" allowlist_index)
    if(NOT consumerless_index EQUAL -1 AND allowlist_index EQUAL -1)
        string(APPEND failures
            "\n${component}: no tracked C++ or Lua consumer"
            "\n  declared in: ${declaring_header_${component}}"
            "\n  remedy: add a real consumer or obtain an owner decision before "
            "adding it to the shrink-only baseline.")
    endif()
endforeach()

set(outgrown_components "")
foreach(component IN LISTS allowlisted_components)
    if(NOT component IN_LIST live_components)
        set(outgrown_reason "component was deleted")
    elseif(NOT component IN_LIST consumerless_components)
        set(outgrown_reason "component now has a consumer")
    else()
        continue()
    endif()
    list(APPEND outgrown_components "${component}")
    message(STATUS
        "${component}: stale consumerless baseline entry; ${outgrown_reason}; "
        "master tightening will delete its line")
endforeach()

list(LENGTH consumerless_components consumerless_count)

message(STATUS
    "Save inventory population check scanned ${live_count} component name(s) "
    "against ${decision_count} decision(s) and ${tuple_count} tuple entry name(s); "
    "consumer census found ${components_with_consumers} with tracked consumers and "
    "${consumerless_count} in the consumerless baseline across "
    "${consumer_source_count} eligible tracked source file(s)."
)

if(NOT failures STREQUAL "")
    message(FATAL_ERROR "Save inventory population check failed:${failures}")
endif()

if(UPDATE_RATCHET_BASELINES AND outgrown_components)
    set(tightened_text "${consumer_allowlist_text}")
    foreach(component IN LISTS outgrown_components)
        string(REGEX REPLACE "${allowlist_row_${component}}" "\n"
            tightened_text "${tightened_text}")
    endforeach()
    file(WRITE "${consumer_allowlist_file}" "${tightened_text}")
endif()
