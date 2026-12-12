# gtirb suite superbuild: souffle -> gtirb -> gtirb-pprinter -> ddisasm, plus gtirb-compare.
#
# Every component is built by its own CMake project (Visual Studio generator, Release) in build/<name>;
# each has its own solution there (e.g. build/ddisasm/DDISASM.slnx) for source-level work in the IDE.
# This top-level solution (build/gtirb.slnx, copied to ./gtirb.slnx) builds all of them in order and finally
# copies the executables + needed DLLs into bin/release.
#
# Third-party dependencies (Boost, protobuf, capstone, LIEF, libehp, mcpp ...) come from .deps, see scripts/setup_deps.ps1.
cmake_minimum_required(VERSION 3.25)
project(gtirb NONE)
include(ExternalProject)

set(GTIRB_DEPS_DIR "${CMAKE_SOURCE_DIR}/.deps" CACHE PATH "Third-party dependency folder (scripts/setup_deps.ps1)")
option(GTIRB_SUITE_ENABLE_TESTS "Also build the ddisasm unit tests (TestDdisasm.exe)" OFF)

set(DEPS_PREFIX   "${GTIRB_DEPS_DIR}/prefix")
set(VCPKG_ROOT    "${GTIRB_DEPS_DIR}/vcpkg")
set(VCPKG_INST    "${GTIRB_DEPS_DIR}/vcpkg_installed")
set(VCPKG_BIN     "${VCPKG_INST}/x64-windows/bin")
set(TOOLS_DIR     "${GTIRB_DEPS_DIR}/tools/winflexbison")
set(SUITE_INSTALL "${CMAKE_BINARY_DIR}/install")
set(SUITE_CONFIG  Release)

if(NOT EXISTS "${GTIRB_DEPS_DIR}/deps.ok")
  message(FATAL_ERROR "Third-party dependencies are not set up. Run setup_deps.cmd first (or build.cmd, which does it).")
endif()

# Search path for tools/DLLs while a component builds (souffle.exe, mcpp.exe, cstool.exe, gtirb.dll, boost/protobuf DLLs).
set(_PATHS "${SUITE_INSTALL}/bin" "${DEPS_PREFIX}/bin" "${VCPKG_BIN}")
set(ENV_RUN ${CMAKE_COMMAND} -E env)
foreach(_p IN LISTS _PATHS)
  file(TO_NATIVE_PATH "${_p}" _np)
  list(APPEND ENV_RUN "--modify" "PATH=path_list_prepend:${_np}")
endforeach()
list(APPEND ENV_RUN "CMAKE_POLICY_VERSION_MINIMUM=3.5")

# Arguments common to all components. ';' inside values is written as '|' (LIST_SEPARATOR).
set(COMMON_ARGS
  "-DCMAKE_INSTALL_PREFIX=${SUITE_INSTALL}"
  "-DCMAKE_PREFIX_PATH=${SUITE_INSTALL}|${DEPS_PREFIX}"
  "-DCMAKE_TOOLCHAIN_FILE=${VCPKG_ROOT}/scripts/buildsystems/vcpkg.cmake"
  "-DVCPKG_MANIFEST_MODE=OFF"
  "-DVCPKG_INSTALLED_DIR=${VCPKG_INST}"
  "-DVCPKG_TARGET_TRIPLET=x64-windows"
  "-DCMAKE_POLICY_DEFAULT_CMP0090=NEW"
  "-DCMAKE_POLICY_VERSION_MINIMUM=3.5")
set(CONSUMER_ARGS ${COMMON_ARGS}
  "-DCMAKE_PROJECT_INCLUDE=${CMAKE_SOURCE_DIR}/cmake/preload_protobuf.cmake")

# suite_component(<name> <source dir> DEPENDS ... ARGS ... [INSTALL_COMMAND ...] [PATCH])
function(suite_component NAME SRC)
  cmake_parse_arguments(C "PATCH" "" "DEPENDS;ARGS;INSTALL_CMD" ${ARGN})
  set(BIN "${CMAKE_BINARY_DIR}/${NAME}")
  if(C_INSTALL_CMD)
    set(_install ${C_INSTALL_CMD})
  else()
    set(_install ${ENV_RUN} ${CMAKE_COMMAND} --install "${BIN}" --config ${SUITE_CONFIG})
  endif()
  set(_patch "")
  if(C_PATCH)
    set(_patch PATCH_COMMAND powershell -NoProfile -ExecutionPolicy Bypass -File "${CMAKE_SOURCE_DIR}/scripts/apply_patches.ps1")
  endif()
  ExternalProject_Add(${NAME}
    SOURCE_DIR "${SRC}"
    BINARY_DIR "${BIN}"
    STAMP_DIR  "${CMAKE_BINARY_DIR}/stamp/${NAME}"
    DOWNLOAD_COMMAND ""
    UPDATE_COMMAND ""
    ${_patch}
    CONFIGURE_COMMAND ${ENV_RUN} ${CMAKE_COMMAND} -S "${SRC}" -B "${BIN}"
                      -G "${CMAKE_GENERATOR}" -A x64 ${C_ARGS}
    BUILD_COMMAND     ${ENV_RUN} ${CMAKE_COMMAND} --build "${BIN}" --config ${SUITE_CONFIG} --parallel
    INSTALL_COMMAND   ${_install}
    BUILD_ALWAYS ON
    LIST_SEPARATOR "|"
    DEPENDS ${C_DEPENDS}
    USES_TERMINAL_BUILD OFF)
endfunction()

# --- souffle: datalog compiler used while building ddisasm -------------------------------------------------------
suite_component(souffle "${CMAKE_SOURCE_DIR}/souffle"
  ARGS ${COMMON_ARGS}
    -DSOUFFLE_DOMAIN_64BIT=ON -DSOUFFLE_USE_CURSES=OFF -DSOUFFLE_USE_ZLIB=OFF -DSOUFFLE_USE_SQLITE=OFF
    -DSOUFFLE_USE_LIBFFI=OFF -DSOUFFLE_ENABLE_TESTING=OFF -DSOUFFLE_BASH_COMPLETION=OFF
    "-DFLEX_EXECUTABLE=${TOOLS_DIR}/win_flex.exe" "-DBISON_EXECUTABLE=${TOOLS_DIR}/win_bison.exe"
    "-DCMAKE_CXX_FLAGS=/DWIN32 /D_WINDOWS /GR /EHsc /bigobj")

# --- gtirb ------------------------------------------------------------------------------------------------------
suite_component(gtirb "${CMAKE_SOURCE_DIR}/gtirb"
  ARGS ${COMMON_ARGS}
    -DGTIRB_BUILD_SHARED_LIBS=ON -DGTIRB_CXX_API=ON -DGTIRB_PY_API=OFF -DGTIRB_CL_API=OFF -DGTIRB_JAVA_API=OFF
    -DGTIRB_ENABLE_TESTS=OFF -DGTIRB_DOCUMENTATION=OFF -DGTIRB_RUN_CLANG_TIDY=OFF -DGTIRB_ENABLE_MYPY=OFF)

# --- gtirb-pprinter ---------------------------------------------------------------------------------------------
suite_component(pprinter "${CMAKE_SOURCE_DIR}/pprinter" PATCH DEPENDS gtirb
  ARGS ${CONSUMER_ARGS}
    -DGTIRB_PPRINTER_BUILD_SHARED_LIBS=ON -DGTIRB_PPRINTER_ENABLE_TESTS=OFF
    "-DCMAKE_CXX_FLAGS=/DWIN32 /D_WINDOWS /GR /EHsc /DBOOST_PROCESS_VERSION=1")

# --- ddisasm ----------------------------------------------------------------------------------------------------
if(GTIRB_SUITE_ENABLE_TESTS)
  set(_ddisasm_tests ON)
else()
  set(_ddisasm_tests OFF)
endif()
suite_component(ddisasm "${CMAKE_SOURCE_DIR}/ddisasm" DEPENDS souffle gtirb pprinter
  ARGS ${CONSUMER_ARGS}
    "-Dehp_ROOT=${DEPS_PREFIX}" "-DSOUFFLE=${SUITE_INSTALL}/bin/souffle.exe"
    -DDDISASM_ENABLE_TESTS=${_ddisasm_tests}
    # ARM32/ARM64/MIPS32 datalog does not compile with this fork (souffle ".plan" hints tuned for x86); x86 only.
    -DDDISASM_ARM_32=OFF -DDDISASM_ARM_64=OFF -DDDISASM_MIPS_32=OFF)

# --- gtirb-compare ----------------------------------------------------------------------------------------------
# Its CMakeLists expects GTIRB_SOURCE_DIR/include and GTIRB_BUILD_DIR/{include,lib/gtirb.lib,bin/gtirb.dll};
# the installed gtirb package has exactly that layout, so point both at the install prefix.
suite_component(compare "${CMAKE_SOURCE_DIR}/compare" DEPENDS gtirb
  ARGS ${CONSUMER_ARGS}
    "-DGTIRB_SOURCE_DIR=${SUITE_INSTALL}" "-DGTIRB_BUILD_DIR=${SUITE_INSTALL}"
  INSTALL_CMD ${CMAKE_COMMAND} -E copy_if_different
    "${CMAKE_BINARY_DIR}/compare/${SUITE_CONFIG}/gtirb-compare.exe" "${SUITE_INSTALL}/bin/gtirb-compare.exe")

# --- final step: bin/release --------------------------------------------------------------------------------------
add_custom_target(collect ALL
  COMMAND powershell -NoProfile -ExecutionPolicy Bypass -File "${CMAKE_SOURCE_DIR}/scripts/collect.ps1"
          -Install "${SUITE_INSTALL}" -Out "${CMAKE_SOURCE_DIR}/bin/release"
  COMMENT "Collecting executables and DLLs into bin/release"
  VERBATIM)
add_dependencies(collect souffle gtirb pprinter ddisasm compare)
