# CalVer release tags: vYYYY.M.D, or vYYYY.M.D.N for same-day revision N (1-7).

# Parses a tag into the version string every format reports and the integer AU hosts compare.
# On a malformed tag, sets only out_error.
function(fractal_parse_tag tag out_version out_au out_error)
  set(${out_version} "" PARENT_SCOPE)
  set(${out_au} "" PARENT_SCOPE)
  set(${out_error} "" PARENT_SCOPE)
  set(num "([1-9][0-9]?)")   # no leading zeros
  if(NOT tag MATCHES "^v(20[0-9][0-9])\\.${num}\\.${num}(\\.([1-7]))?$")
    set(${out_error} "expected vYYYY.M.D or vYYYY.M.D.N (N = 1-7), without leading zeros" PARENT_SCOPE)
    return()
  endif()
  set(year ${CMAKE_MATCH_1})
  set(month ${CMAKE_MATCH_2})
  set(day ${CMAKE_MATCH_3})
  set(revision 0)
  if(CMAKE_MATCH_5)
    set(revision ${CMAKE_MATCH_5})
  endif()

  set(days_in_month 31 28 31 30 31 30 31 31 30 31 30 31)
  set(last_day 0)
  if(month LESS_EQUAL 12)
    math(EXPR index "${month} - 1")
    list(GET days_in_month ${index} last_day)
    math(EXPR in_cycle "${year} % 4")
    math(EXPR in_century "${year} % 100")
    math(EXPR in_quad "${year} % 400")
    if(month EQUAL 2 AND in_cycle EQUAL 0 AND (NOT in_century EQUAL 0 OR in_quad EQUAL 0))
      set(last_day 29)
    endif()
  endif()
  if(day GREATER last_day)
    set(${out_error} "${year}.${month}.${day} is not a calendar date" PARENT_SCOPE)
    return()
  endif()

  string(REGEX REPLACE "^v" "" version "${tag}")
  # An AU version is one integer: major (16 bits), minor (8), patch (8). JUCE would drop N, so the patch
  # byte holds day * 8 + N (at most 31 * 8 + 7 = 255).
  math(EXPR au "(${year} << 16) + (${month} << 8) + ${day} * 8 + ${revision}")
  set(${out_version} "${version}" PARENT_SCOPE)
  set(${out_au} "${au}" PARENT_SCOPE)
endfunction()

# JUCE writes each AU Info.plist at configure time; replace the integer it put there.
function(fractal_set_au_version target au_version)
  get_target_property(plist ${target} MACOSX_BUNDLE_INFO_PLIST)
  file(READ "${plist}" content)
  set(pattern "(<key>version</key>[ \t\r\n]*<integer>)[0-9]+(</integer>)")
  string(REGEX MATCHALL "${pattern}" matches "${content}")
  list(LENGTH matches count)
  if(NOT count EQUAL 1)
    message(FATAL_ERROR "${target}: expected one AU version in ${plist}, found ${count}")
  endif()
  string(REGEX REPLACE "${pattern}" "\\1${au_version}\\2" content "${content}")
  file(WRITE "${plist}" "${content}")
endfunction()
