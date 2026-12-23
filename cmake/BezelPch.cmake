# Precompiled headers: the two parts that every PCH in this build shares.
#
#   bezel_pch_per_tree(<owner>)    keeps the PCH of <owner> correct, and its
#                                  consumers cacheable, across worktrees
#   bezel_core_pch(<name> <header> <source regex>)
#                                  a PCH of one compiler header for some
#                                  sources of bezel_core
#
# A PCH has an owner: an OBJECT library with one generated, never-edited source,
# so that nothing else is compiled when the PCH is needed (#3172).

# CMake starts a PCH with "#pragma clang system_header". Clang then shows no
# warning for anything that the PCH includes, and accepts errors such as a
# narrowing conversion. For headers of this repository that must not be.
# CMake reads the variable per directory, at the end of the configure run, so
# this holds for the including directory and those that it adds later.
# tests/CMakeLists.txt takes the default back: its PCH has no header of ours.
set(BEZEL_SYSTEM_PCH_PROLOGUE "${CMAKE_PCH_PROLOGUE}")
set(CMAKE_PCH_PROLOGUE "")

# Call it from the directory that defines <owner>, after its
# target_precompile_headers(). It does nothing without BEZEL_CCACHE_RELOCATABLE.
function(bezel_pch_per_tree owner)
    if(NOT BEZEL_CCACHE_RELOCATABLE)
        return()
    endif()
    # #5073: in relocatable-ccache mode the PCH is compiled per tree, never
    # served from ccache (a clang PCH embeds its tree's absolute input paths,
    # so a PCH cached by tree A breaks every consumer in tree B once A is
    # removed). The launcher also writes a content-derived, tree-independent
    # <pch>.sum that the consumers' ccache hashes instead of the PCH bytes
    # (ccache pch_external_checksum=true, set on the launcher in the top-level
    # CMakeLists.txt), so the consumers still hit across trees. The .sum is
    # deleted before every PCH compile and written only after it succeeds;
    # with no .sum ccache falls back to the PCH bytes. See the script header.
    # BEZEL_BUILD_TOKEN_LAUNCHER (top-level CMakeLists.txt) goes first here
    # too: this property replaces the global launcher for the PCH compile.
    # Unquoted, so an unset launcher adds no empty argument.
    set(launcher ${BEZEL_BUILD_TOKEN_LAUNCHER}
        "${CMAKE_SOURCE_DIR}/tests/pch_sum_launcher.sh" "${CMAKE_SOURCE_DIR}"
        "${BEZEL_SOURCE_DIR_REAL}" ${BEZEL_CCACHE_RELOCATABLE_LAUNCHER} "--")
    set_target_properties(${owner} PROPERTIES CXX_COMPILER_LAUNCHER "${launcher}")
    set(pch CMakeFiles/${owner}.dir/cmake_pch.hxx.pch)
    set_property(TARGET ${owner} APPEND PROPERTY ADDITIONAL_CLEAN_FILES
        ${CMAKE_CURRENT_BINARY_DIR}/${pch}.sum
        ${CMAKE_CURRENT_BINARY_DIR}/${pch}.inputs)
    # #5085: before every build, re-check the content of every PCH input
    # against the hashes the launcher recorded, and delete a PCH whose inputs
    # changed. make alone keys on mtimes, which a package update can leave OLDER
    # than the PCH, and clang does not revalidate system headers from a PCH.
    # Always-run (a SYMBOLIC output); ordered before the PCH rule by the
    # target dependency, and every consumer reaches the PCH through its owner.
    #
    # #5088: under Ninja, deleting the .pch is not enough. Ninja computes its
    # dirty set before the build starts and never re-stats the .pch, so the
    # build would finish rc=0 on stale objects and recover only on the NEXT
    # build. So verify also owns a stamp, declared as a BYPRODUCT (which gives
    # the edge `restat = 1` under Ninja) and as an OBJECT_DEPENDS of the PCH
    # compile. It is touched ONLY when the PCH is deleted. Ninja then keeps the
    # PCH and its consumers dirty, or restat-cleans them when the stamp did not
    # move. make needs no help: it evaluates the PCH rule after verify ran. The
    # stamp is deliberately NOT in the target's DEPENDS, because the Makefile
    # generator has no rule for a byproduct.
    #
    # #5092: pre-create the stamp at configure time with mtime 1 so it is always
    # present when the build starts. Without this, a missing stamp goes 0→1 on
    # first run under Ninja (restat thinks it changed), which forces a full PCH+
    # consumer rebuild even though verify deleted nothing. The configure-time
    # creation also fixes `make <owner>/fast` in a fresh build dir.
    # NOTE: shell `touch -d @1` (GNU coreutils), NOT cmake `-E touch -d`
    # (cmake's -E touch does not support -d and creates three files instead).
    set(stamp ${CMAKE_CURRENT_BINARY_DIR}/${owner}_verify.stamp)
    set(always ${CMAKE_CURRENT_BINARY_DIR}/${owner}_verify.always)
    if(NOT EXISTS ${stamp})
        execute_process(COMMAND touch -d @1 ${stamp})
    endif()
    add_custom_command(OUTPUT ${always}
        BYPRODUCTS ${stamp}
        COMMAND ${CMAKE_SOURCE_DIR}/tests/pch_verify.sh ${pch} ${stamp}
        WORKING_DIRECTORY ${CMAKE_CURRENT_BINARY_DIR}
        COMMENT "Checking the inputs of ${owner} (#5085)"
        VERBATIM)
    set_source_files_properties(${always} PROPERTIES SYMBOLIC TRUE)
    add_custom_target(${owner}_verify DEPENDS ${always})
    set_source_files_properties(
        ${CMAKE_CURRENT_BINARY_DIR}/CMakeFiles/${owner}.dir/cmake_pch.hxx.cxx
        PROPERTIES OBJECT_DEPENDS ${stamp})
    add_dependencies(${owner} ${owner}_verify)
endfunction()

# Precompiles <header> (its path below src/) for those sources of bezel_core
# that match <source regex> and not the optional <exclude regex>. Choose sources
# that all include the header: they are then recompiled exactly when they would
# be without the PCH.
#
# The sources stay sources of bezel_core, so their object paths, which the
# gate's staleness check reads, do not change. Their compile commands name the
# PCH; a tool that runs a command of build/compile_commands.json by itself must
# take the PCH arguments out (scripts/check_dangling_capture.py): the PCH exists
# only after a build, and a warning in a header that it contains appears only
# where the PCH is compiled, not in its users.
function(bezel_core_pch name header source_regex)
    if(CMAKE_PCH_PROLOGUE)
        message(FATAL_ERROR "bezel_core_pch(${name}): CMAKE_PCH_PROLOGUE is set in this directory, so clang would hide the warnings and some errors of ${header}")
    endif()
    set(owner bezel_${name}_pch)
    set(owner_source ${CMAKE_CURRENT_BINARY_DIR}/${owner}_owner.cpp)
    file(WRITE ${owner_source} "// PCH owner (cmake/BezelPch.cmake)\n")
    add_library(${owner} OBJECT ${owner_source})
    # What bezel_core compiles with. Clang refuses a PCH made with other language
    # or target options, but it says nothing about a define that only the users
    # have: the header would be compiled without it.
    target_compile_definitions(${owner} PRIVATE
        $<TARGET_PROPERTY:bezel_core,COMPILE_DEFINITIONS>)
    target_include_directories(${owner} PRIVATE src)
    target_include_directories(${owner} SYSTEM PRIVATE ${LLVM_INCLUDE_DIRS})
    target_compile_options(${owner} PRIVATE
        $<TARGET_PROPERTY:bezel_core,COMPILE_OPTIONS>
        "SHELL:-Xclang -fno-pch-timestamp")
    target_link_libraries(${owner} PRIVATE bezel_warnings)
    # In angle brackets: of any other spelling CMake writes the absolute path
    # into cmake_pch.hxx, and the content sum would differ in every tree.
    target_precompile_headers(${owner} PRIVATE <${header}>)
    bezel_pch_per_tree(${owner})

    get_target_property(sources bezel_core SOURCES)
    list(FILTER sources INCLUDE REGEX "${source_regex}")
    if(ARGC GREATER 3)
        list(FILTER sources EXCLUDE REGEX "${ARGV3}")
    endif()
    set(pch ${CMAKE_CURRENT_BINARY_DIR}/CMakeFiles/${owner}.dir/cmake_pch.hxx)
    set_property(SOURCE ${sources} APPEND PROPERTY OBJECT_DEPENDS ${pch}.pch)
    set_property(SOURCE ${sources} APPEND_STRING PROPERTY COMPILE_FLAGS
        " -Xclang -fno-pch-timestamp -Winvalid-pch -Xclang -include-pch -Xclang ${pch}.pch -Xclang -include -Xclang ${pch}")
    add_dependencies(bezel_core ${owner})
    list(LENGTH sources count)
    message(STATUS "Bezel: ${count} sources of bezel_core use a PCH of ${header}")
endfunction()
