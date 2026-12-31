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
  src/c45.cpp
  src/c45_model.cpp
  src/net.cpp
  src/net_model.cpp
  src/train_history.cpp)
target_include_directories(tetris_core PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/src)
# ui.cpp spawns the batch trainer on a worker thread behind the progress
# bar; pthreads is part of the public link surface of tetris_core.
find_package(Threads REQUIRED)
target_link_libraries(tetris_core PUBLIC Threads::Threads)
# trainNet() has an OpenMP-parallel training branch (src/net_model.cpp).
# Compile the core with OpenMP when available so test_net exercises it —
# a zeroed-before-reduce gradient buffer once made the parallel path a
# no-op (dead training) that the sequential-only test path couldn't see.
find_package(OpenMP QUIET)
if(OpenMP_CXX_FOUND)
  target_compile_options(tetris_core PRIVATE ${OpenMP_CXX_FLAGS})
  target_link_libraries(tetris_core PUBLIC OpenMP::OpenMP_CXX)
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
# ncurses, but both link tetris_core for game/session/c45/runlog.
add_executable(gen_search tools/gen_search.cpp)
target_link_libraries(gen_search PRIVATE tetris_core)

add_executable(gen_evaldata tools/gen_evaldata.cpp)
target_link_libraries(gen_evaldata PRIVATE tetris_core)

add_executable(mirror_augment tools/mirror_augment.cpp)
target_link_libraries(mirror_augment PRIVATE tetris_core)

add_executable(gen_dagger tools/gen_dagger.cpp)
target_link_libraries(gen_dagger PRIVATE tetris_core)

# Learning-experiment harnesses (headless; same core link surface).
add_executable(learnability tools/learnability.cpp)
target_link_libraries(learnability PRIVATE tetris_core)

add_executable(synth_control tools/synth_control.cpp)
target_link_libraries(synth_control PRIVATE tetris_core)

add_executable(probe_play tools/probe_play.cpp)
target_link_libraries(probe_play PRIVATE tetris_core)

add_executable(bench_autoplay tools/bench_autoplay.cpp)
target_link_libraries(bench_autoplay PRIVATE tetris_core)

enable_testing()
add_executable(test_game tests/test_game.cpp)
target_link_libraries(test_game PRIVATE tetris_core Catch2::Catch2WithMain)
add_test(NAME test_game COMMAND test_game)

add_executable(test_mirror tests/test_mirror.cpp)
target_link_libraries(test_mirror PRIVATE tetris_core Catch2::Catch2WithMain)
add_test(NAME test_mirror COMMAND test_mirror)

add_executable(test_score_history tests/test_score_history.cpp)
target_link_libraries(test_score_history PRIVATE tetris_core Catch2::Catch2WithMain)
add_test(NAME test_score_history COMMAND test_score_history)

add_executable(test_session tests/test_session.cpp)
target_link_libraries(test_session PRIVATE tetris_core Catch2::Catch2WithMain)
add_test(NAME test_session COMMAND test_session)

add_executable(test_c45 tests/test_c45.cpp)
target_link_libraries(test_c45 PRIVATE tetris_core Catch2::Catch2WithMain)
add_test(NAME test_c45 COMMAND test_c45)

add_executable(test_c45_model tests/test_c45_model.cpp)
target_link_libraries(test_c45_model PRIVATE tetris_core Catch2::Catch2WithMain)
add_test(NAME test_c45_model COMMAND test_c45_model)

add_executable(test_net tests/test_net.cpp)
target_link_libraries(test_net PRIVATE tetris_core Catch2::Catch2WithMain)
add_test(NAME test_net COMMAND test_net)

add_executable(test_train_history tests/test_train_history.cpp)
target_link_libraries(test_train_history PRIVATE tetris_core Catch2::Catch2WithMain)
add_test(NAME test_train_history COMMAND test_train_history)

add_executable(test_audio tests/test_audio.cpp)
target_link_libraries(test_audio PRIVATE tetris_core Catch2::Catch2WithMain)
# audio.h's ensureReady() uses std::call_once -> pthread_once. The ref is
# weak, so --as-needed drops a plain -lpthread from DT_NEEDED and the
# unresolved stub returns -1; -pthread keeps libpthread needed (as in
# build.sh, which links the game with -pthread).
target_compile_options(test_audio PRIVATE -pthread)
target_link_options(test_audio PRIVATE -pthread)
add_test(NAME test_audio COMMAND test_audio)