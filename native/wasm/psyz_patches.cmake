# native/wasm/psyz_patches.cmake — apply patches/psyz/*.patch to PsyZ.
#
# PsyZ stays an unmodified submodule. Each patch (git diff / format-patch
# against the psyz repo root, applied in name order) is applied at configure
# time to copies of the files it touches under ${CMAKE_BINARY_DIR}/psyz-patched,
# and psyz_patch_sources() swaps those copies into a source list. The patches
# apply in a staging directory and only changed results replace the copies,
# so a reconfigure does not rebuild them. A patch is a
# fix meant for upstream: once PsyZ has it, a submodule bump makes the patch
# apply in reverse and configure fails, telling you to delete it.
#
# In:  ROOT, PSYZ_REPO (external/psyz).
# Out: PSYZ_PATCHED (repo-relative paths of the patched files).

set(PSYZ_PATCH_DIR ${ROOT}/patches/psyz)
set(PSYZ_PATCHED_ROOT ${CMAKE_BINARY_DIR}/psyz-patched)
set(psyz_stage ${CMAKE_BINARY_DIR}/psyz-patched.stage)

find_program(PATCH_EXE patch REQUIRED)
file(GLOB psyz_patches CONFIGURE_DEPENDS ${PSYZ_PATCH_DIR}/*.patch)
list(SORT psyz_patches)

file(REMOVE_RECURSE ${psyz_stage})
set(PSYZ_PATCHED)
foreach(p ${psyz_patches})
  set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS ${p})
  file(STRINGS ${p} targets REGEX "^\\+\\+\\+ b/")
  foreach(t ${targets})
    string(REGEX REPLACE "^\\+\\+\\+ b/([^\t]*).*" "\\1" t "${t}")
    # A file the patch creates has no original to copy; patch makes it.
    if(NOT t IN_LIST PSYZ_PATCHED)
      list(APPEND PSYZ_PATCHED ${t})
      if(EXISTS ${PSYZ_REPO}/${t})
        set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS ${PSYZ_REPO}/${t})
        cmake_path(GET t PARENT_PATH dir)
        file(COPY ${PSYZ_REPO}/${t} DESTINATION ${psyz_stage}/${dir})
      endif()
    endif()
  endforeach()

  cmake_path(GET p FILENAME name)
  execute_process(
      COMMAND ${PATCH_EXE} -p1 -N -t -s -d ${psyz_stage} -i ${p}
      RESULT_VARIABLE rc OUTPUT_VARIABLE out ERROR_VARIABLE out)
  if(NOT rc EQUAL 0)
    execute_process(
        COMMAND ${PATCH_EXE} -p1 -R -t -s --dry-run -d ${PSYZ_REPO} -i ${p}
        RESULT_VARIABLE upstream OUTPUT_QUIET ERROR_QUIET)
    if(upstream EQUAL 0)
      message(FATAL_ERROR "patches/psyz/${name} is already in external/psyz "
                          "(upstreamed): delete the patch")
    endif()
    message(FATAL_ERROR "patches/psyz/${name} no longer applies to "
                        "external/psyz; rebase it:\n${out}")
  endif()
  message(STATUS "PsyZ patch: ${name}")
endforeach()

# The directories of patched headers: psyz_patch_sources copies the sources
# next to one there too, so their quoted includes find the patched copy.
set(psyz_patched_header_dirs)
foreach(t ${PSYZ_PATCHED})
  if(t MATCHES "\\.h$")
    cmake_path(GET t PARENT_PATH dir)
    list(APPEND psyz_patched_header_dirs ${dir})
  endif()
endforeach()

# Publish the staged results, dropping copies no patch touches any more.
file(GLOB_RECURSE stale RELATIVE ${PSYZ_PATCHED_ROOT} ${PSYZ_PATCHED_ROOT}/*)
foreach(t ${stale})
  cmake_path(GET t PARENT_PATH dir)
  if(NOT t IN_LIST PSYZ_PATCHED AND
     NOT (t MATCHES "\\.c$" AND dir IN_LIST psyz_patched_header_dirs))
    file(REMOVE ${PSYZ_PATCHED_ROOT}/${t})
  endif()
endforeach()
foreach(t ${PSYZ_PATCHED})
  cmake_path(GET t PARENT_PATH dir)
  file(MAKE_DIRECTORY ${PSYZ_PATCHED_ROOT}/${dir})
  file(COPY_FILE ${psyz_stage}/${t} ${PSYZ_PATCHED_ROOT}/${t} ONLY_IF_DIFFERENT)
endforeach()
file(REMOVE_RECURSE ${psyz_stage})

# Replace each patched file in the source list LIST_VAR (normalized) with its
# copy. The copy's directory differs from the original's, so the original's
# directory is added as an include path for its quoted relative includes. A
# source in the directory of a patched header is copied there unpatched, so
# its own directory (searched first for quoted includes) has that header.
function(psyz_patch_sources list_var)
  set(srcs)
  set(patched ${PSYZ_PATCHED})
  set(repo ${PSYZ_REPO})
  cmake_path(NORMAL_PATH repo)
  foreach(s ${${list_var}})
    cmake_path(NORMAL_PATH s)
    list(APPEND srcs ${s})
    cmake_path(RELATIVE_PATH s BASE_DIRECTORY ${repo} OUTPUT_VARIABLE t)
    cmake_path(GET t PARENT_PATH dir)
    if(dir IN_LIST psyz_patched_header_dirs AND NOT t IN_LIST patched)
      set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS ${s})
      file(COPY_FILE ${s} ${PSYZ_PATCHED_ROOT}/${t} ONLY_IF_DIFFERENT)
      list(APPEND patched ${t})
    endif()
  endforeach()
  foreach(t ${patched})
    set(orig ${PSYZ_REPO}/${t})
    cmake_path(NORMAL_PATH orig)
    list(FIND srcs ${orig} i)
    if(i GREATER_EQUAL 0)
      list(REMOVE_AT srcs ${i})
      list(INSERT srcs ${i} ${PSYZ_PATCHED_ROOT}/${t})
      cmake_path(GET t PARENT_PATH dir)
      set_property(SOURCE ${PSYZ_PATCHED_ROOT}/${t} APPEND PROPERTY
          INCLUDE_DIRECTORIES ${PSYZ_REPO}/${dir})
    endif()
  endforeach()
  set(${list_var} ${srcs} PARENT_SCOPE)
endfunction()
