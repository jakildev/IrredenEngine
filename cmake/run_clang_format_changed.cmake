include("${CMAKE_CURRENT_LIST_DIR}/ir_clang_format_pin.cmake")
irreden_select_pinned_clang_format(CLANG_FORMAT_BIN "${CLANG_FORMAT_BIN}"
    "${CMAKE_CURRENT_LIST_DIR}/../requirements-dev.txt")

if(NOT DEFINED QUALITY_FILE_LIST OR QUALITY_FILE_LIST STREQUAL "")
    message(FATAL_ERROR "QUALITY_FILE_LIST is required.")
endif()
string(REPLACE "\"" "" QUALITY_FILE_LIST "${QUALITY_FILE_LIST}")

# The source tree whose changes this run formats, and the root every path
# below is relative to. NOT necessarily the CMake project source dir: a
# downstream-creation build configures the engine as the project and attaches
# the creation through IRREDEN_USER_PROJECTS, so the tree being worked on is
# the creation's. _irreden_resolve_format_root in ir_quality_tools.cmake owns
# that choice; this script uses what it is handed.
if(NOT DEFINED FORMAT_ROOT OR FORMAT_ROOT STREQUAL "")
    message(FATAL_ERROR "FORMAT_ROOT is required.")
endif()
string(REPLACE "\"" "" FORMAT_ROOT "${FORMAT_ROOT}")

include("${QUALITY_FILE_LIST}")
if(NOT DEFINED QUALITY_FILES)
    message(FATAL_ERROR
        "QUALITY_FILE_LIST did not define QUALITY_FILES: ${QUALITY_FILE_LIST}")
endif()
if(QUALITY_FILES STREQUAL "")
    # An empty list is a misconfiguration for the engine root (and
    # irreden_add_quality_targets bails before creating any target in that
    # case), but a legitimate answer for a creation that carries no C++ at
    # all. Say which root was swept so the zero is readable either way.
    message(STATUS
        "clang-format (changed): no formattable sources under ${FORMAT_ROOT}; "
        "nothing to format.")
    return()
endif()

# The diff base is the branch's merge target, never its tracking ref: a pushed
# branch tracks itself, which hides its pushed commits and, after a rebase,
# charges it with everything the target gained. In order:
#
#   1. -DFORMAT_DIFF_BASE, then the FORMAT_DIFF_BASE environment variable;
#   2. the base of the open pull request for this branch on a GitHub `origin`;
#   3. the default branch, `origin/HEAD` or else `origin/master`.
#
# A base that cannot be determined is fatal. Guessing one would either look at
# nothing and pass, or rewrite lines this branch never touched.
set(_override_hint "set FORMAT_DIFF_BASE to the ref this branch will merge into")

# Git's answer in the tree being formatted, empty when the command fails.
function(_git_query out_var)
    # ARGN would split an argument at a semicolon, which a ref name may contain.
    cmake_parse_arguments(PARSE_ARGV 1 _git "" "" "")
    execute_process(
        COMMAND git -C "${FORMAT_ROOT}" ${_git_UNPARSED_ARGUMENTS}
        OUTPUT_VARIABLE _out
        RESULT_VARIABLE _rc
        ERROR_QUIET
        OUTPUT_STRIP_TRAILING_WHITESPACE
    )
    if(NOT _rc EQUAL 0)
        set(_out "")
    endif()
    set(${out_var} "${_out}" PARENT_SCOPE)
endfunction()

# <name> percent-encoded for a request path or query value, slashes kept. Every
# other byte is encoded because `gh api` fills in `{owner}`, `{repo}` and
# `{branch}` wherever they appear in a path, and all three are valid in a ref.
function(_url_encode name out_var)
    string(HEX "${name}" _encoded)
    string(REGEX REPLACE "(..)" "%\\1" _encoded "${_encoded}")
    string(REPLACE "%2f" "/" _encoded "${_encoded}")
    set(${out_var} "${_encoded}" PARENT_SCOPE)
endfunction()

# GitHub's JSON answer to a GET of <path>, whose top level must be <json_type>;
# fatal when there is no such answer. <what> names the thing being looked up.
function(_github_get what json_type path out_var)
    find_program(_gh_bin NAMES gh)
    if(NOT _gh_bin)
        message(FATAL_ERROR
            "cannot look up ${what}: gh is not on PATH. "
            "Install it, or ${_override_hint}.")
    endif()
    execute_process(
        COMMAND "${_gh_bin}" api --hostname github.com --method GET "${path}"
        OUTPUT_VARIABLE _json
        RESULT_VARIABLE _rc
        ERROR_VARIABLE _err
        TIMEOUT 60
    )
    set(_type "")
    if(_rc EQUAL 0)
        string(JSON _type ERROR_VARIABLE _json_err TYPE "${_json}")
    endif()
    if(NOT _type STREQUAL json_type)
        message(FATAL_ERROR
            "cannot look up ${what} (gh: ${_rc}) ${_err}\n"
            "Retry, or ${_override_hint}.")
    endif()
    set(${out_var} "${_json}" PARENT_SCOPE)
endfunction()

# Sets <number_var> and <ref_var>, the base branch, from the open pull request
# whose head is <owner>/<repo>:<branch>, or leaves both empty when there is none.
function(_find_pull_request owner repo branch number_var ref_var)
    set(${number_var} "" PARENT_SCOPE)
    set(${ref_var} "" PARENT_SCOPE)

    _url_encode("${owner}:${branch}" _head)
    _github_get("the pull request for ${owner}/${repo}:${branch}" ARRAY
        "repos/${owner}/${repo}/pulls?state=open&head=${_head}" _json)

    string(TOLOWER "${owner}/${repo}" _repo_lower)
    set(_numbers "")
    string(JSON _length LENGTH "${_json}")
    set(_index 0)
    while(_index LESS _length)
        string(JSON _head_ref ERROR_VARIABLE _json_err GET "${_json}" ${_index} head ref)
        string(JSON _head_repo ERROR_VARIABLE _json_err
            GET "${_json}" ${_index} head repo full_name)
        string(TOLOWER "${_head_repo}" _head_repo)
        if(_head_ref STREQUAL branch AND _head_repo STREQUAL _repo_lower)
            string(JSON _number GET "${_json}" ${_index} number)
            string(JSON _ref GET "${_json}" ${_index} base ref)
            list(APPEND _numbers "#${_number}")
        endif()
        math(EXPR _index "${_index} + 1")
    endwhile()

    list(LENGTH _numbers _match_count)
    if(_match_count GREATER 1)
        list(JOIN _numbers ", " _numbers)
        message(FATAL_ERROR
            "${branch} has more than one open pull request (${_numbers}); "
            "${_override_hint}.")
    endif()
    if(_match_count EQUAL 1)
        set(${number_var} "${_numbers}" PARENT_SCOPE)
        set(${ref_var} "${_ref}" PARENT_SCOPE)
    endif()
endfunction()

# The commit <branch> points at on GitHub now. Neither local source can stand in
# for it: `origin/<branch>` dates from the last fetch and a pull request's
# `base.sha` can lag the branch, and once the branch is rewritten either one can
# name a history the pull request no longer merges into.
function(_find_branch_tip owner repo branch out_var)
    _url_encode("${branch}" _path)
    _github_get("the base branch ${owner}/${repo}:${branch}" OBJECT
        "repos/${owner}/${repo}/git/ref/heads/${_path}" _json)
    string(JSON _found ERROR_VARIABLE _json_err GET "${_json}" ref)
    if(NOT _found STREQUAL "refs/heads/${branch}")
        message(FATAL_ERROR
            "GitHub answered for ${_found}, not the base branch "
            "${owner}/${repo}:${branch}. Retry, or ${_override_hint}.")
    endif()
    string(JSON _sha ERROR_VARIABLE _json_err GET "${_json}" object sha)
    if(NOT _sha MATCHES "^[0-9a-f]+$")
        message(FATAL_ERROR
            "GitHub named no commit for the base branch ${owner}/${repo}:${branch}. "
            "Retry, or ${_override_hint}.")
    endif()
    set(${out_var} "${_sha}" PARENT_SCOPE)
endfunction()

# The commit HEAD forked from <base> at; fatal when there is none.
function(_fork_point base description out_var)
    _git_query(_commit rev-parse --verify --quiet "${base}^{commit}")
    if(_commit STREQUAL "")
        message(FATAL_ERROR
            "${description} does not resolve to a commit in ${FORMAT_ROOT}: ${base}\n"
            "Fetch it, or ${_override_hint}.")
    endif()
    _git_query(_fork merge-base "${_commit}" HEAD)
    if(_fork STREQUAL "")
        message(FATAL_ERROR
            "no merge base between HEAD and ${description} ${base} in ${FORMAT_ROOT}. "
            "A shallow clone needs `git fetch --unshallow`; otherwise ${_override_hint}.")
    endif()
    set(${out_var} "${_fork}" PARENT_SCOPE)
endfunction()

# Sets _range_base, the commit the changed files and lines are measured from,
# and _base_label, which names that base and how it was chosen.
function(_resolve_diff_base)
    set(_override "${FORMAT_DIFF_BASE}")
    if(_override STREQUAL "")
        set(_override "$ENV{FORMAT_DIFF_BASE}")
    endif()
    string(REPLACE "\"" "" _override "${_override}")

    set(_number "")
    set(_branch "")
    if(_override STREQUAL "")
        _git_query(_head symbolic-ref --quiet HEAD)
        string(REGEX REPLACE "^refs/heads/" "" _branch "${_head}")
        _git_query(_url remote get-url origin)
        string(REGEX REPLACE "/+$" "" _url "${_url}")
        string(REGEX REPLACE "\\.git$" "" _url "${_url}")
        if(_url MATCHES
                "^([A-Za-z+]+://)?([^/@]*@)?(ssh\\.)?github\\.com(:[0-9]*)?[:/]+([^/]+)/([^/]+)$")
            set(_owner "${CMAKE_MATCH_5}")
            set(_repo "${CMAKE_MATCH_6}")
            if(_branch STREQUAL "")
                message(STATUS
                    "clang-format (changed): detached HEAD, so no pull request lookup; "
                    "for a stacked branch, ${_override_hint}.")
            else()
                _find_pull_request("${_owner}" "${_repo}" "${_branch}" _number _ref)
            endif()
        endif()
    endif()

    if(NOT _override STREQUAL "")
        set(_name "${_override}")
        set(_source "override")
        _fork_point("${_override}" "FORMAT_DIFF_BASE" _fork)
    elseif(NOT _number STREQUAL "")
        set(_name "${_ref}")
        set(_source "base of pull request ${_number}")
        _find_branch_tip("${_owner}" "${_repo}" "${_ref}" _tip)
        _git_query(_have_tip rev-parse --verify --quiet "${_tip}^{commit}")
        if(_have_tip STREQUAL "")
            message(FATAL_ERROR
                "${_ref}, the base of pull request ${_number}, is at ${_tip} on "
                "GitHub, which is not in ${FORMAT_ROOT}.\n"
                "Run `git fetch origin ${_ref}`, or ${_override_hint}.")
        endif()
        _fork_point("${_tip}" "the base of pull request ${_number} (${_ref})" _fork)
    else()
        _git_query(_default symbolic-ref --quiet refs/remotes/origin/HEAD)
        if(_default STREQUAL "")
            set(_default "refs/remotes/origin/master")
        endif()
        string(REGEX REPLACE "^refs/remotes/" "" _name "${_default}")
        set(_source "default")
        _fork_point("${_default}" "the default base" _fork)
    endif()

    string(SUBSTRING "${_fork}" 0 12 _short)
    set(_range_base "${_fork}" PARENT_SCOPE)
    set(_base_label "${_name} (${_source}, from ${_short})" PARENT_SCOPE)
endfunction()

_resolve_diff_base()

function(_collect_git_diff range out_var)
    # `range` is passed as a CMake unquoted variable below; any
    # semicolons in it expand into separate git arguments. Current
    # call sites pass a single-string git range ("base...HEAD" or
    # "HEAD"), but multi-token ranges would also work.
    #
    # `--relative` reports paths relative to FORMAT_ROOT instead of the
    # repository toplevel, so the reconstruction below holds even when the
    # format root is a subdirectory of its repo. `ls-files --others` below is
    # already cwd-relative and needs no equivalent. For a root that IS the
    # toplevel — both real configurations — the flag is a no-op.
    execute_process(
        COMMAND git -C "${FORMAT_ROOT}" diff --name-only --relative ${range}
        OUTPUT_VARIABLE _out
        RESULT_VARIABLE _rc
        ERROR_QUIET
        OUTPUT_STRIP_TRAILING_WHITESPACE
    )
    if(NOT _rc EQUAL 0 OR _out STREQUAL "")
        set(${out_var} "" PARENT_SCOPE)
        return()
    endif()
    string(REPLACE "\n" ";" _list "${_out}")
    set(${out_var} "${_list}" PARENT_SCOPE)
endfunction()

set(_changed_files "")
_collect_git_diff("${_range_base}...HEAD" _committed)
list(APPEND _changed_files ${_committed})
# `git diff --name-only HEAD` covers both staged and unstaged
# working-tree edits in a single call.
_collect_git_diff("HEAD" _working)
list(APPEND _changed_files ${_working})
# Neither diff form reports brand-new untracked files, so without this a
# never-`git add`-ed source file silently skips formatting ("no diff").
execute_process(
    COMMAND git -C "${FORMAT_ROOT}" ls-files --others --exclude-standard
    OUTPUT_VARIABLE _untracked_out
    RESULT_VARIABLE _untracked_rc
    ERROR_QUIET
    OUTPUT_STRIP_TRAILING_WHITESPACE
)
set(_untracked "")
if(_untracked_rc EQUAL 0 AND NOT _untracked_out STREQUAL "")
    string(REPLACE "\n" ";" _untracked "${_untracked_out}")
    list(APPEND _changed_files ${_untracked})
endif()

if(NOT _changed_files)
    # The count is always zero here, and that is the point: "no diff vs
    # <base>" alone reads as "clean" whether the run looked at the right
    # tree or at no tree at all. Stating the examined count in the same shape
    # as the other zero-result line below keeps the two distinguishable.
    message(STATUS
        "clang-format (changed): no diff vs ${_base_label} in ${FORMAT_ROOT} "
        "(0 changed file(s) examined); nothing to format.")
    return()
endif()

list(REMOVE_DUPLICATES _changed_files)

# Intersect against the project's quality file list so generated,
# vendored, and out-of-tree files stay excluded — same filter the
# bare `format` target applies via irreden_collect_quality_files.
set(_targets "")
foreach(_rel IN LISTS _changed_files)
    if(NOT _rel STREQUAL "")
        set(_abs "${FORMAT_ROOT}/${_rel}")
        if(EXISTS "${_abs}")
            list(FIND QUALITY_FILES "${_abs}" _idx)
            if(NOT _idx EQUAL -1)
                list(APPEND _targets "${_abs}")
            endif()
        endif()
    endif()
endforeach()

# Absolute form of the untracked set, so the formatting loop below can
# tell "brand-new file" (format it whole — all of it is new) from
# "existing file with a few edited lines" (format only those lines).
set(_untracked_abs "")
foreach(_rel IN LISTS _untracked)
    if(NOT _rel STREQUAL "")
        list(APPEND _untracked_abs "${FORMAT_ROOT}/${_rel}")
    endif()
endforeach()

if(NOT _targets)
    list(LENGTH _changed_files _changed_count)
    message(STATUS
        "clang-format (changed): diff vs ${_base_label} touches no formattable "
        "sources (${_changed_count} changed file(s) examined, 0 on the "
        "quality list).")
    return()
endif()

# Line ranges must be expressed in WORKING-TREE coordinates, because that
# is the text clang-format rewrites. So the diff that produces them needs
# the working tree as its post-image: `git diff <merge-base>` (two-dot,
# commit vs working tree) covers committed AND uncommitted edits in one pass.

# Keep rename detection outside the per-file loop: a changed branch may have
# many format targets, but all of their old-to-new mappings come from this
# one diff.
_git_query(_rename_status diff --name-status -M "${_range_base}")

# Changed line ranges for one file, as repeated `--lines=<start>:<end>`
# arguments — clang-format's own scoping mechanism, and how upstream
# git-clang-format restricts its rewrites.
function(_collect_line_ranges file out_var)
    set(${out_var} "" PARENT_SCOPE)

    # A new-path-only pathspec prevents Git from pairing a rename, turning a
    # rename-plus-edit into a whole-file addition. Ask for the paired old path
    # when this file is a rename destination so the diff retains only its
    # content hunks.
    file(RELATIVE_PATH _relative_file "${FORMAT_ROOT}" "${file}")
    set(_rename_source "")
    if(NOT _rename_status STREQUAL "")
        string(REPLACE "\n" ";" _status_lines "${_rename_status}")
        foreach(_status_line IN LISTS _status_lines)
            string(REPLACE "\t" ";" _status_fields "${_status_line}")
            list(LENGTH _status_fields _status_field_count)
            if(_status_field_count LESS 3)
                continue()
            endif()
            list(GET _status_fields 0 _status)
            list(GET _status_fields 1 _old_path)
            list(GET _status_fields 2 _new_path)
            if(_status MATCHES "^R[0-9]+$" AND _new_path STREQUAL _relative_file)
                set(_rename_source "${_old_path}")
                break()
            endif()
        endforeach()
    endif()

    set(_pathspec "${_relative_file}")
    if(NOT _rename_source STREQUAL "")
        list(PREPEND _pathspec "${_rename_source}")
    endif()
    execute_process(
        COMMAND git -C "${FORMAT_ROOT}" diff -U0 -M "${_range_base}" -- ${_pathspec}
        OUTPUT_VARIABLE _diff_out
        RESULT_VARIABLE _diff_rc
        ERROR_QUIET
    )
    if(NOT _diff_rc EQUAL 0 OR _diff_out STREQUAL "")
        return()
    endif()
    # Every content line in a unified diff carries a '+'/'-'/' ' prefix and
    # -U0 emits no context lines, so "@@" at column 0 is unambiguously a
    # hunk header. Matching against the whole blob (rather than splitting
    # it into a CMake list) keeps ';' inside source lines from corrupting
    # the parse.
    string(REGEX MATCHALL "(^|\n)@@ -[0-9]+(,[0-9]+)? \\+[0-9]+(,[0-9]+)? @@"
        _hunks "${_diff_out}")
    set(_ranges "")
    foreach(_hunk IN LISTS _hunks)
        string(REGEX MATCH "\\+([0-9]+)(,([0-9]+))?" _matched "${_hunk}")
        if(NOT _matched)
            continue()
        endif()
        set(_start "${CMAKE_MATCH_1}")
        set(_len "${CMAKE_MATCH_3}")
        if(_len STREQUAL "")
            set(_len 1)
        endif()
        # '+N,0' is a pure deletion — no post-image lines to format, and
        # clang-format rejects a zero-length range.
        if(_len GREATER 0)
            math(EXPR _end "${_start} + ${_len} - 1")
            list(APPEND _ranges "--lines=${_start}:${_end}")
        endif()
    endforeach()
    set(${out_var} "${_ranges}" PARENT_SCOPE)
endfunction()

set(_failed "")
set(_count 0)
set(_skipped 0)
foreach(_file IN LISTS _targets)
    set(_line_args "")
    list(FIND _untracked_abs "${_file}" _untracked_idx)
    if(_untracked_idx EQUAL -1)
        _collect_line_ranges("${_file}" _line_args)
        if(NOT _line_args)
            # Tracked, but no post-image line ranges: a mode-only or
            # rename-only change. Nothing to format — and formatting it
            # whole would drag the file's pre-existing drift into the diff.
            math(EXPR _skipped "${_skipped} + 1")
            continue()
        endif()
    endif()
    math(EXPR _count "${_count} + 1")
    execute_process(
        COMMAND "${CLANG_FORMAT_BIN}" -i --style=file ${_line_args} "${_file}"
        RESULT_VARIABLE _rc
        ERROR_VARIABLE _err
    )
    if(NOT _rc EQUAL 0)
        list(APPEND _failed "${_file}")
        if(NOT _err STREQUAL "")
            message(STATUS "${_err}")
        endif()
    endif()
endforeach()

message(STATUS "clang-format (changed) formatted ${_count} file(s) vs ${_base_label}, "
    "scoped to changed lines (${_skipped} skipped: no changed lines).")

if(_failed)
    list(JOIN _failed "\n  - " _failed_joined)
    message(FATAL_ERROR
        "clang-format failed for file(s):\n"
        "  - ${_failed_joined}"
    )
endif()
