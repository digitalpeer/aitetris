// test_audio.cpp — unit tests for the sound on/off contract.
//
// User rule 2026-12-26: sound is OFF by default; only an explicit
// AITETRIS_SOUND value other than "0" (or the runtime toggle / 's'
// key) turns it on. These tests pin that contract. They assert on
// g_enabled directly: enabled() also folds in the aplay-presence
// probe, which varies by machine.
#include "audio.h"

#include <catch2/catch_test_macros.hpp>
#include <cstdlib>

TEST_CASE("sound is off by default", "[audio]")
{
  unsetenv("AITETRIS_SOUND");
  tetris::audio::initFromEnv();
  REQUIRE(tetris::audio::g_enabled == false);
}

TEST_CASE("AITETRIS_SOUND=0 keeps sound off", "[audio]")
{
  setenv("AITETRIS_SOUND", "0", 1);
  tetris::audio::initFromEnv();
  REQUIRE(tetris::audio::g_enabled == false);
}

TEST_CASE("AITETRIS_SOUND=1 enables sound", "[audio]")
{
  setenv("AITETRIS_SOUND", "1", 1);
  tetris::audio::initFromEnv();
  REQUIRE(tetris::audio::g_enabled == true);
  unsetenv("AITETRIS_SOUND");
}

TEST_CASE("setOn/toggle flip the runtime state", "[audio]")
{
  unsetenv("AITETRIS_SOUND");
  tetris::audio::initFromEnv();
  REQUIRE(tetris::audio::g_enabled == false);

  tetris::audio::setOn(true);
  REQUIRE(tetris::audio::g_enabled == true);

  REQUIRE(tetris::audio::toggle() == false);  // returns new state: off
  REQUIRE(tetris::audio::g_enabled == false);

  tetris::audio::setOn(false);
  REQUIRE(tetris::audio::g_enabled == false);
}