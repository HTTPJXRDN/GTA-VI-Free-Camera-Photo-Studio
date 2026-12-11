cmake_minimum_required(VERSION 3.24)
project(PhotoModeFreeLook LANGUAGES CXX)

add_library(PhotoModeFreeLook SHARED photo_mode.cpp)
target_compile_features(PhotoModeFreeLook PRIVATE cxx_std_20)
target_compile_definitions(PhotoModeFreeLook PRIVATE WIN32_LEAN_AND_MEAN NOMINMAX)
target_compile_options(PhotoModeFreeLook PRIVATE /W4 /EHsc)
target_link_libraries(PhotoModeFreeLook PRIVATE Xinput9_1_0)
set_target_properties(PhotoModeFreeLook PROPERTIES
    MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")

include(CTest)
if(BUILD_TESTING)
    add_executable(photo_mode_checks photo_mode_checks.cpp)
    target_compile_features(photo_mode_checks PRIVATE cxx_std_20)
    target_compile_options(photo_mode_checks PRIVATE /W4 /EHsc)
    add_test(NAME photo_mode_geometry COMMAND photo_mode_checks)
endif()
