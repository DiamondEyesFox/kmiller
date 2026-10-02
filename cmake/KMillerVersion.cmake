# Priority: explicit cache value, environment, tagged Git identity, source fallback.
set(_kmiller_version "")
if(DEFINED KMILLER_VERSION AND NOT "${KMILLER_VERSION}" STREQUAL "")
  set(_kmiller_version "${KMILLER_VERSION}")
elseif(DEFINED ENV{KMILLER_VERSION} AND NOT "$ENV{KMILLER_VERSION}" STREQUAL "")
  set(_kmiller_version "$ENV{KMILLER_VERSION}")
else()
  execute_process(COMMAND git describe --tags --dirty
    WORKING_DIRECTORY "${CMAKE_CURRENT_LIST_DIR}/.."
    OUTPUT_VARIABLE _kmiller_version OUTPUT_STRIP_TRAILING_WHITESPACE
    ERROR_QUIET)
  if(NOT _kmiller_version)
    set(_kmiller_version "5.25.5-rc2")
  endif()
endif()
# Validate the whole identity: never silently truncate a malformed explicit value.
if(NOT _kmiller_version MATCHES "^v?([0-9]+[.][0-9]+[.][0-9]+)(-[A-Za-z0-9]+([.-][A-Za-z0-9]+)*)?$" )
  message(FATAL_ERROR "Invalid KMiller release version: ${_kmiller_version}")
endif()
set(KMILLER_NUMERIC_VERSION "${CMAKE_MATCH_1}")
string(REGEX REPLACE "^v" "" KMILLER_RELEASE_VERSION "${_kmiller_version}")
