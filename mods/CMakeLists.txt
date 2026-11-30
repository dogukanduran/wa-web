# Game-owned native code, compiled into the kit's runtime without editing kit/.
#
# The stock recomp-kit adds ${RECOMP_GAME_DIR}/mods as a subdirectory after the
# recomp_runtime target exists (kit/CMakeLists.txt), so sources appended here
# build with the runtime's include paths and flags and link into every host.
# Import shims in these files register over the kit's own (imports_register:
# later registrations win), and guest hooks install into the generated table.
#
# Keep Worms-specific behaviour here. Do not patch kit/.
set(WA_NATIVE ${CMAKE_CURRENT_LIST_DIR}/../native)

target_sources(recomp_runtime PRIVATE
  ${WA_NATIVE}/wa_coro.cpp      # AI/turn coroutines (setjmp/longjmp stacks)
  ${WA_NATIVE}/net/wa_wsock.cpp # WSOCK32/WS2_32 over the WebSocket relay
  # Win32 imports WA.exe needs that the stock kit lacks (compat.h explains how)
  ${WA_NATIVE}/compat/install.cpp
  ${WA_NATIVE}/compat/kernel32_compat.cpp
  ${WA_NATIVE}/compat/advapi_winmm_compat.cpp
  ${WA_NATIVE}/compat/user32_compat.cpp
  ${WA_NATIVE}/compat/gdi32_compat.cpp
  ${WA_NATIVE}/compat/misc_compat.cpp
  ${WA_NATIVE}/compat/late_compat.cpp
  ${WA_NATIVE}/assets/packed_assets.cpp # web app files decoded on first open
)

# The stock kit passes its WebGPU JS library to the Emscripten link as
# "SHELL:--js-library <path>" without quotes, so a checkout path containing
# spaces (this one: "WA WEB RECOMP") splits into separate arguments. Quote it
# once the kit has defined its host targets: deferred to the end of the
# top-level CMakeLists, after add_subdirectory(host).
function(wa_quote_js_library_paths)
  foreach(target recomp_app pop_smoke host_tests)
    if(NOT TARGET ${target})
      continue()
    endif()
    get_target_property(options ${target} LINK_OPTIONS)
    if(NOT options)
      continue()
    endif()
    set(fixed "")
    foreach(option IN LISTS options)
      if(option MATCHES "^SHELL:--js-library ([^\"].* .*)$")
        set(option "SHELL:--js-library \"${CMAKE_MATCH_1}\"")
      endif()
      list(APPEND fixed "${option}")
    endforeach()
    set_property(TARGET ${target} PROPERTY LINK_OPTIONS "${fixed}")
  endforeach()
endfunction()
if(EMSCRIPTEN)
  cmake_language(DEFER DIRECTORY ${CMAKE_SOURCE_DIR} CALL wa_quote_js_library_paths)
endif()

# native/assets uses miniz (kit third_party) to inflate packed files. The stock
# kit compiles it as an OBJECT library and adds it only to recomp_app (for its
# launcher); give the other game hosts the same objects.
function(wa_link_miniz)
  if(NOT TARGET recomp_miniz)
    return()
  endif()
  get_target_property(type recomp_miniz TYPE)
  if(NOT type STREQUAL "OBJECT_LIBRARY")
    return() # a kit that links miniz into its runtime already provides it
  endif()
  foreach(target pop_headless pop_smoke)
    if(TARGET ${target})
      target_sources(${target} PRIVATE $<TARGET_OBJECTS:recomp_miniz>)
    endif()
  endforeach()
endfunction()
cmake_language(DEFER DIRECTORY ${CMAKE_SOURCE_DIR} CALL wa_link_miniz)
