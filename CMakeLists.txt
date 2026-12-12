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

enable_testing()
add_executable(encore_recipes_test tests/test_recipes.cpp)
target_include_directories(encore_recipes_test PRIVATE src)
target_compile_features(encore_recipes_test PRIVATE cxx_std_17)
add_test(NAME encore_recipes COMMAND encore_recipes_test)

# The whole mod in a fake OpenRAC (dlopen: Linux and macOS).
if(UNIX)
  add_executable(encore_host_test tests/host_test.cpp)
  target_link_libraries(encore_host_test PRIVATE OpenRAC::mod ${CMAKE_DL_LIBS})
  target_compile_features(encore_host_test PRIVATE cxx_std_17)
  add_test(NAME encore_host COMMAND encore_host_test $<TARGET_FILE:encore>)
endif()
