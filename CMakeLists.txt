cmake_minimum_required(VERSION 3.20)
project(rsframerate VERSION 3.0.0 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
if(NOT CMAKE_BUILD_TYPE AND NOT CMAKE_CONFIGURATION_TYPES)
  set(CMAKE_BUILD_TYPE Release)
endif()

option(RSFR_STATIC "Link the runtime libraries into the program, for downloads" OFF)
if(RSFR_STATIC)
  set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")
endif()

if(MSVC)
  add_compile_options(/W4 /utf-8 /permissive-)
  add_compile_definitions(_CRT_SECURE_NO_WARNINGS NOMINMAX)
else()
  add_compile_options(-Wall -Wextra -Wpedantic -Wshadow)
endif()

find_package(Threads REQUIRED)

add_library(rsfr STATIC
  src/cause.cpp src/child_process.cpp src/compare.cpp src/config.cpp src/judge.cpp src/project.cpp
  src/recording.cpp src/report.cpp src/runner.cpp src/scan.cpp)
target_include_directories(rsfr PUBLIC src)
target_compile_definitions(rsfr PUBLIC RSFR_VERSION="${PROJECT_VERSION}")
target_link_libraries(rsfr PUBLIC Threads::Threads)

if(MSVC)
  set(manifest src/windows.manifest)
endif()
add_executable(rsframerate src/main.cpp ${manifest})
target_link_libraries(rsframerate PRIVATE rsfr)
if(RSFR_STATIC AND CMAKE_SYSTEM_NAME STREQUAL "Linux")
  target_link_options(rsframerate PRIVATE -static)
endif()
install(TARGETS rsframerate)
install(FILES README.md CHANGELOG.md LICENSE NOTICE DESTINATION .)
install(DIRECTORY examples DESTINATION .)
install(DIRECTORY docs/images DESTINATION docs) # the readme shows them

add_executable(turret examples/turret.cpp)

include(CTest)
if(BUILD_TESTING)
  add_executable(unit_tests tests/unit_tests.cpp)
  target_link_libraries(unit_tests PRIVATE rsfr)
  add_test(NAME unit COMMAND unit_tests)

  add_executable(end_to_end tests/end_to_end.cpp ${manifest})
  target_link_libraries(end_to_end PRIVATE rsfr)
  add_test(NAME end_to_end
    COMMAND end_to_end $<TARGET_FILE:rsframerate> $<TARGET_FILE:turret>)

  # Needs a Godot 4 binary: GODOT=/path/to/godot ctest
  add_executable(godot_test tests/godot_test.cpp ${manifest})
  target_link_libraries(godot_test PRIVATE rsfr)
  add_test(NAME godot COMMAND godot_test $<TARGET_FILE:rsframerate>)
  add_test(NAME godot_project COMMAND godot_test $<TARGET_FILE:rsframerate> whole)
  add_test(NAME godot_record COMMAND godot_test $<TARGET_FILE:rsframerate> recorded)
  set_tests_properties(godot godot_project godot_record PROPERTIES SKIP_RETURN_CODE 77 TIMEOUT 1000)

  # Not a test for every push: about 60 scenarios. See docs/STATUS.md.
  add_executable(hint_games EXCLUDE_FROM_ALL tests/hint_games.cpp ${manifest})
  target_link_libraries(hint_games PRIVATE rsfr)
endif()

# cpack in the build folder writes rsframerate-3.0.0-linux-x64.zip and the like.
string(TOLOWER "${CMAKE_SYSTEM_NAME}-${CMAKE_SYSTEM_PROCESSOR}" platform)
string(REPLACE darwin macos platform "${platform}")
string(REGEX REPLACE "amd64|x86_64" x64 platform "${platform}")
set(CPACK_GENERATOR ZIP)
set(CPACK_PACKAGE_FILE_NAME "rsframerate-${PROJECT_VERSION}-${platform}")
if(NOT APPLE)  # stripping can break the signature every ARM Mac asks for
  set(CPACK_STRIP_FILES ON)
endif()
include(CPack)
