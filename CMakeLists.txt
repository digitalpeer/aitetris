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
# Prefer the system package (libncurses-dev / ncurses-devel). Fallback:
# a private sysroot (e.g. ~/ncurses-sysroot) for machines without the
# dev package — same path build.sh uses. See docs/TODO.md: installing
# libncurses-dev everywhere retires the fallback and build.sh.
find_package(Curses QUIET)
if(NOT CURSES_FOUND)
  set(_aitetris_ncurses_sysroot "$ENV{HOME}/ncurses-sysroot")
  if(EXISTS "${_aitetris_ncurses_sysroot}/usr/include/curses.h")
    file(GLOB _aitetris_ncursesw "${_aitetris_ncurses_sysroot}/usr/lib/*/libncursesw.*")
    file(GLOB _aitetris_tinfo "${_aitetris_ncurses_sysroot}/usr/lib/*/libtinfo.*")
    list(APPEND _aitetris_ncursesw ${_aitetris_tinfo})
    set(CURSES_INCLUDE_DIRS "${_aitetris_ncurses_sysroot}/usr/include")
    set(CURSES_LIBRARIES ${_aitetris_ncursesw})
    set(CURSES_FOUND TRUE)
    message(STATUS "Curses: sysroot fallback ${_aitetris_ncurses_sysroot} (install libncurses-dev to retire this)")
  endif()
endif()
if(NOT CURSES_FOUND)
  message(FATAL_ERROR "ncurses not found: install libncurses-dev, or provide ~/ncurses-sysroot (usr/include/curses.h + usr/lib/*/libncursesw.*)")
endif()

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
  src/runlog.cpp
  src/c50.cpp
  src/c50_inproc.cpp
  src/c45_model.cpp
  src/thirdparty/rulequest/rulequest.c)
# The vendored RuleQuest sample source is frozen 2002 C code; these
# suppressions silence its inherent quirks (pointer/int casts, K&R-style
# parentheses, fall-off-the-end returns) — see its README.md.
set_source_files_properties(src/thirdparty/rulequest/rulequest.c PROPERTIES
  COMPILE_FLAGS "-Wno-int-to-pointer-cast -Wno-pointer-to-int-cast -Wno-parentheses -Wno-return-type -Wno-unused-parameter -Wno-maybe-uninitialized -Wno-format-overflow")
target_include_directories(tetris_core PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/src)
# ui.cpp spawns the batch trainer on a worker thread behind the progress
# bar; pthreads is part of the public link surface of tetris_core.
find_package(Threads REQUIRED)
target_link_libraries(tetris_core PUBLIC Threads::Threads)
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

# Headless search-based labeler (1-piece lookahead -> session CSV) and
# the autoplay evaluation harness (fixed-seed benchmark). Pure logic, no
# ncurses, but both link tetris_core for game/session/c50/runlog.
add_executable(gen_search tools/gen_search.cpp)
target_link_libraries(gen_search PRIVATE tetris_core)

add_executable(bench_autoplay tools/bench_autoplay.cpp)
target_link_libraries(bench_autoplay PRIVATE tetris_core)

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

add_executable(test_c45_model tests/test_c45_model.cpp)
target_link_libraries(test_c45_model PRIVATE tetris_core Catch2::Catch2WithMain)
add_test(NAME test_c45_model COMMAND test_c45_model)