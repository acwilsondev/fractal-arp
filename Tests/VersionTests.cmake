# Tests for cmake/FractalVersion.cmake. Run: cmake -P Tests/VersionTests.cmake
cmake_minimum_required(VERSION 3.22)
include("${CMAKE_CURRENT_LIST_DIR}/../cmake/FractalVersion.cmake")

# Each good tag, in release order, with the version and AU integer it must produce.
set(previous 256)   # 0.1.0, the dev default and what releases so far reported
foreach(case IN ITEMS
    "v2026.1.1|2026.1.1|132776200"
    "v2026.12.28|2026.12.28|132779232"
    "v2026.12.28.1|2026.12.28.1|132779233"
    "v2026.12.28.7|2026.12.28.7|132779239"
    "v2026.12.29|2026.12.29|132779240"
    "v2026.12.31.7|2026.12.31.7|132779263"
    "v2027.1.1|2027.1.1|132841736"
    "v2028.2.29|2028.2.29|132907752")
  string(REPLACE "|" ";" case "${case}")
  list(GET case 0 tag)
  list(GET case 1 want_version)
  list(GET case 2 want_au)
  fractal_parse_tag("${tag}" version au error)
  if(error)
    message(SEND_ERROR "${tag}: unexpected error: ${error}")
  elseif(NOT version STREQUAL want_version OR NOT au EQUAL want_au)
    message(SEND_ERROR "${tag}: got ${version} / ${au}, want ${want_version} / ${want_au}")
  elseif(NOT au GREATER previous)
    message(SEND_ERROR "${tag}: AU version ${au} does not increase past ${previous}")
  endif()
  set(previous "${au}")
endforeach()

foreach(tag IN ITEMS
    "2026.12.28" "v2026.12" "v2026.12.28.1.2" "v1.0.0" "v26.12.28" "v2026.012.28" "v2026.12.08"
    "v2026.0.1" "v2026.13.1" "v2026.1.0" "v2026.1.32" "v2026.4.31" "v2027.2.29" "v2100.2.29"
    "v2026.12.28.0" "v2026.12.28.8" "v2026.12.28.01" "v2026.12.28-rc1" "v2026.12.28." "vnext")
  fractal_parse_tag("${tag}" version au error)
  if(NOT error)
    message(SEND_ERROR "${tag}: accepted as ${version}, should be rejected")
  endif()
endforeach()
