cmake_minimum_required(VERSION 3.10)
project(aitetris C CXX)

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
add_library(tetris_core STATIC
  src/game.cpp
  src/score_history.cpp
  src/feature_rows.cpp
  src/session.cpp
  src/c50.cpp
  src/c50_inproc.cpp
  src/thirdparty/rulequest/rulequest.c)
# The vendored RuleQuest sample source is frozen 2002 C code; these
# suppressions silence its inherent quirks (pointer/int casts, K&R-style
# parentheses, fall-off-the-end returns) — see its README.md.
set_source_files_properties(src/thirdparty/rulequest/rulequest.c PROPERTIES
  COMPILE_FLAGS "-Wno-int-to-pointer-cast -Wno-pointer-to-int-cast -Wno-parentheses -Wno-return-type -Wno-unused-parameter -Wno-maybe-uninitialized -Wno-format-overflow")
target_include_directories(tetris_core PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/src)
if(UNIX AND NOT APPLE)
  # forkpty/openpty/login_tty live in libutil on glibc.
  target_link_libraries(tetris_core PUBLIC util)
endif()

# C5.0 demo binaries: extract the contrib tarball into the build tree so
# the executable finds them next to itself (build/c50/bin). Configure-time,
# idempotent; c50.cpp also searches $HOME/.aitetris/c50/bin and $PATH.
set(C50_TARBALL ${CMAKE_CURRENT_SOURCE_DIR}/contrib/C50Demo_linux.tgz)
if(EXISTS ${C50_TARBALL})
  file(MAKE_DIRECTORY ${CMAKE_CURRENT_BINARY_DIR}/c50)
  execute_process(
    COMMAND tar xzf ${C50_TARBALL}
            -C ${CMAKE_CURRENT_BINARY_DIR}/c50 --strip-components=1
    RESULT_VARIABLE C50_EXTRACT_RC)
  if(NOT C50_EXTRACT_RC EQUAL 0)
    message(WARNING "failed to extract ${C50_TARBALL} into build/c50")
  endif()
endif()

# Playable executable (main + ncurses UI).
add_executable(aitetris src/main.cpp src/ui.cpp)
target_include_directories(aitetris PRIVATE ${CURSES_INCLUDE_DIRS})
target_link_libraries(aitetris PRIVATE tetris_core ${CURSES_LIBRARIES})

# Headless golden-dataset generator (heuristic bot -> session CSV).
add_executable(gen_golden tools/gen_golden.cpp)
target_link_libraries(gen_golden PRIVATE tetris_core)

enable_testing()
add_executable(test_game tests/test_game.cpp)
target_link_libraries(test_game PRIVATE tetris_core Catch2::Catch2WithMain)
add_test(NAME test_game COMMAND test_game)

add_executable(test_score_history tests/test_score_history.cpp)
target_link_libraries(test_score_history PRIVATE tetris_core Catch2::Catch2WithMain)
add_test(NAME test_score_history COMMAND test_score_history)

add_executable(test_session tests/test_session.cpp)
target_link_libraries(test_session PRIVATE tetris_core Catch2::Catch2WithMain)
add_test(NAME test_session COMMAND test_session)

add_executable(test_c50 tests/test_c50.cpp)
target_link_libraries(test_c50 PRIVATE tetris_core Catch2::Catch2WithMain)
add_test(NAME test_c50 COMMAND test_c50)