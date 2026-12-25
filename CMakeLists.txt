cmake_minimum_required(VERSION 3.10)
project(aitetris CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

if(CMAKE_CXX_COMPILER_ID MATCHES "GNU|Clang")
  add_compile_options(-Wall -Wextra)
endif()

# Wide-character ncurses: the UI draws U+2588 block glyphs (2 terminal
# columns per cell). Narrow ncurses splits the 3 UTF-8 bytes into
# separate cells and garbles the board; CURSES_NEED_WIDE selects
# libncursesw.
set(CURSES_NEED_WIDE ON)
find_package(Curses REQUIRED)

include(FetchContent)
FetchContent_Declare(Catch2
  GIT_REPOSITORY https://github.com/catchorg/Catch2.git
  GIT_TAG v3.5.4
  GIT_SHALLOW TRUE)
FetchContent_MakeAvailable(Catch2)

# Pure game logic (no ncurses).
add_library(tetris_core STATIC src/game.cpp)
target_include_directories(tetris_core PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/src)

# Playable executable (main + ncurses UI).
add_executable(aitetris src/main.cpp src/ui.cpp)
target_include_directories(aitetris PRIVATE ${CURSES_INCLUDE_DIRS})
target_link_libraries(aitetris PRIVATE tetris_core ${CURSES_LIBRARIES})

enable_testing()
add_executable(test_game tests/test_game.cpp)
target_link_libraries(test_game PRIVATE tetris_core Catch2::Catch2WithMain)
add_test(NAME test_game COMMAND test_game)