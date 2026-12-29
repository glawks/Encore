# Encore (native). Build against an OpenRAC mod SDK:
#   cmake -S . -B build -G Ninja -DOPENRAC_SDK=<an unpacked SDK, or OpenRAC's sdk/ folder>
#   cmake --build build && ctest --test-dir build
#   python3 <sdk>/tools/package_mod.py build/package/encore -o dist
cmake_minimum_required(VERSION 3.20)
project(encore LANGUAGES C CXX)

# The SDK: OPENRAC_SDK=<dir> (an unpacked SDK, or sdk/ in a checkout of OpenRAC), else the release
# sdk.lock pins, which tools/fetch_sdk.py puts in .sdk/ (the release workflow does that).
if(NOT OpenRACMod_DIR)
  if(DEFINED OPENRAC_SDK)
    set(OpenRACMod_DIR "${OPENRAC_SDK}/cmake")
  elseif(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/sdk.lock")
    file(READ "${CMAKE_CURRENT_SOURCE_DIR}/sdk.lock" lock)
    string(JSON sdk_version GET "${lock}" version)
    set(OpenRACMod_DIR "${CMAKE_CURRENT_SOURCE_DIR}/.sdk/openrac-mod-sdk-${sdk_version}/cmake")
  endif()
endif()
find_package(OpenRACMod 1.15 REQUIRED)

openrac_add_mod(encore MANIFEST openrac-mod.json SOURCES src/encore.cpp)

# The rematch prompt's Oxanium glyph atlas, made at configure time from Google Fonts (checked by
# hash; Pillow is fetched into a cache if missing). No TTF is shipped, only its OFL notice.
find_package(Python3 REQUIRED COMPONENTS Interpreter)
set(FONT_DIR "${CMAKE_CURRENT_BINARY_DIR}/generated-fonts")
file(MAKE_DIRECTORY "${FONT_DIR}")
if(NOT EXISTS "${FONT_DIR}/nativeplus_fonts_generated.h" OR NOT EXISTS "${FONT_DIR}/oxanium-OFL.txt")
  execute_process(COMMAND "${Python3_EXECUTABLE}" "${CMAKE_CURRENT_SOURCE_DIR}/tools/generate_fonts.py"
    --output "${FONT_DIR}/nativeplus_fonts_generated.h" RESULT_VARIABLE FONT_RESULT)
  if(NOT FONT_RESULT EQUAL 0 OR NOT EXISTS "${FONT_DIR}/oxanium-OFL.txt")
    message(FATAL_ERROR "Encore: Oxanium atlas generation failed")
  endif()
endif()
target_include_directories(encore PRIVATE "${FONT_DIR}")
get_target_property(encore_package encore OPENRAC_MOD_PACKAGE_DIR)
if(encore_package)
  configure_file("${FONT_DIR}/oxanium-OFL.txt" "${encore_package}/LICENSE.Oxanium-OFL.txt" COPYONLY)
  # The rematch point's glow (tools/make_glow.py writes them), in the manifest's "assets" folder:
  # package_mod.py packs only that folder, the plugin and README/LICENSE files.
  configure_file("${CMAKE_CURRENT_SOURCE_DIR}/assets/glow.glb" "${encore_package}/assets/glow.glb" COPYONLY)
  configure_file("${CMAKE_CURRENT_SOURCE_DIR}/assets/glow.png" "${encore_package}/assets/glow.png" COPYONLY)
  configure_file("${CMAKE_CURRENT_SOURCE_DIR}/THIRD_PARTY_NOTICES.md" "${encore_package}/LICENSE.third-party.md" COPYONLY)
endif()

enable_testing()
add_executable(encore_recipes_test tests/test_recipes.cpp)
target_include_directories(encore_recipes_test PRIVATE src)
target_compile_features(encore_recipes_test PRIVATE cxx_std_17)
add_test(NAME encore_recipes COMMAND encore_recipes_test)
add_executable(encore_placed_mobys_test tests/test_placed_mobys.cpp)
target_include_directories(encore_placed_mobys_test PRIVATE src)
target_compile_features(encore_placed_mobys_test PRIVATE cxx_std_17)
add_test(NAME encore_placed_mobys COMMAND encore_placed_mobys_test)

# The whole mod in a fake OpenRAC (dlopen: Linux and macOS).
if(UNIX)
  add_executable(encore_host_test tests/host_test.cpp)
  target_link_libraries(encore_host_test PRIVATE OpenRAC::mod ${CMAKE_DL_LIBS})
  target_compile_features(encore_host_test PRIVATE cxx_std_17)
  add_test(NAME encore_host COMMAND encore_host_test $<TARGET_FILE:encore>)
  add_executable(encore_host_rac3_test tests/host_test_rac3.cpp)
  target_link_libraries(encore_host_rac3_test PRIVATE OpenRAC::mod ${CMAKE_DL_LIBS})
  target_compile_features(encore_host_rac3_test PRIVATE cxx_std_17)
  add_test(NAME encore_host_rac3_pal COMMAND encore_host_rac3_test $<TARGET_FILE:encore> pal)
  add_test(NAME encore_host_rac3_ntsc COMMAND encore_host_rac3_test $<TARGET_FILE:encore> ntsc)
endif()
