cmake_minimum_required(VERSION 3.16)
project(BoomerangAustralia LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

option(COVERAGE "Enable code coverage" OFF)
if(COVERAGE)
    add_compile_options(--coverage -O0 -g)
    add_link_options(--coverage)
endif()

add_library(boomerang_game game.cpp protocol.cpp)
target_include_directories(boomerang_game PUBLIC ${CMAKE_CURRENT_SOURCE_DIR})

find_package(PkgConfig REQUIRED)
pkg_check_modules(GTK4 REQUIRED IMPORTED_TARGET gtk4)

add_executable(BoomerangAustralia
    main.cpp
    client_session.cpp
    terminal_ui.cpp
    gui_app.cpp
    gui_prompt.cpp
)
target_link_libraries(BoomerangAustralia PRIVATE boomerang_game PkgConfig::GTK4)

include(FetchContent)
FetchContent_Declare(googletest
    GIT_REPOSITORY https://github.com/google/googletest.git
    GIT_TAG v1.14.0)
set(INSTALL_GTEST OFF CACHE BOOL "" FORCE)
FetchContent_MakeAvailable(googletest)

enable_testing()
add_executable(boomerang_tests tests/test_basic.cpp gui_prompt.cpp)
target_link_libraries(boomerang_tests PRIVATE boomerang_game GTest::gtest_main)
include(GoogleTest)
gtest_discover_tests(boomerang_tests)
