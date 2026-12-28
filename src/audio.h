// src/audio.h — Game-Boy-style sound: synthesized pulse-wave music and
// SFX, played through aplay (ALSA). Header-only by design: C++17 inline
// variables give the whole program one shared audio state without
// touching the build files. Everything is generated at runtime — no
// audio assets, no new library dependencies.
//
// Sound is OFF by default (user rule 2026-12-26): enable with the
// --sound/-s CLI flag, AITETRIS_SOUND=1, or the in-game 's' key.
// The music is the Korobeiniki (Tetris "type A") melody transcribed from
// the user's Game Boy recording, rendered as a monophonic pulse wave
// (no pedal bass — the recording is a single line); SFX are square-wave
// arpeggios (line clear / tetris) and a descending glide (game over).
// Revert = delete this file and the audio:: hooks in ui.cpp.
#pragma once

#include <atomic>
#include <chrono>
#include <cmath>
#include <csignal>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <ctime>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

namespace tetris
{
namespace audio
{
// ---- shared state (inline => one instance program-wide) ----
inline bool g_enabled = false;
inline bool g_aplayMissing = false;
inline bool g_musicGb = false;  // AITETRIS_MUSIC=gb
inline std::atomic<bool> g_musicRun{false};
inline std::thread g_musicThread;

namespace
{
constexpr int kRate = 22050;        // sample rate (Hz)
constexpr int kSpcu = kRate / 10;  // samples per 16th note at 150 BPM
constexpr double kFullScale = 32767.0;  // int16 full-scale amplitude

// Korobeiniki (the Tetris theme): transcribed 2026-12-27 from the user's
// Game-Boy recording (untitled2.wav) with basic-pitch — the full folk
// melody as the GB performs it, including the raised-strain section, at
// the recording's own tempo (77 s loop).
const int kMelodyGb[][2] = {
    {64, 8}, {76, 2}, {64, 2}, {76, 2}, {64, 2}, {75, 2},  // E4 E5 E4 E5 E4 D#5
    {64, 2}, {75, 2}, {78, 6}, {75, 2}, {76, 4}, {64, 2},  // E4 D#5 F#5 D#5 E5 E4
    {76, 2}, {79, 8}, {76, 2}, {75, 4}, {66, 2}, {70, 4},  // E5 G5 E5 D#5 F#4 A#4
    {75, 12}, {64, 2}, {76, 2}, {64, 6}, {75, 2}, {78, 2},  // D#5 E4 E5 E4 D#5 F#5
    {75, 2}, {78, 8}, {75, 2}, {76, 4}, {64, 4}, {69, 6},  // D#5 F#5 D#5 E5 E4 A4
    {64, 2}, {75, 2}, {68, 2}, {75, 12}, {76, 4}, {71, 2},  // E4 D#5 G#4 D#5 E5 B4
    {72, 4}, {74, 2}, {72, 2}, {71, 2}, {69, 2}, {76, 4},  // C5 D5 C5 B4 A4 E5
    {72, 2}, {76, 4}, {74, 2}, {72, 2}, {68, 4}, {71, 4},  // C5 E5 D5 C5 G#4 B4
    {72, 4}, {74, 2}, {76, 4}, {72, 2}, {76, 2}, {69, 2},  // C5 D5 E5 C5 E5 A4
    {76, 2}, {69, 12}, {74, 2}, {77, 2}, {81, 2}, {72, 2},  // E5 A4 D5 F5 A5 C5
    {79, 2}, {77, 2}, {76, 6}, {72, 4}, {76, 2}, {74, 2},  // G5 F5 E5 C5 E5 D5
    {72, 2}, {71, 2}, {59, 2}, {71, 2}, {72, 4}, {74, 4},  // C5 B4 B3 B4 C5 D5
    {76, 2}, {72, 8}, {69, 8}, {76, 4}, {71, 2}, {72, 4},  // E5 C5 A4 E5 B4 C5
    {74, 2}, {72, 2}, {71, 2}, {69, 2}, {76, 2}, {69, 6},  // D5 C5 B4 A4 E5 A4
    {76, 2}, {74, 2}, {72, 4}, {71, 4}, {72, 4}, {74, 4},  // E5 D5 C5 B4 C5 D5
    {76, 2}, {72, 2}, {76, 6}, {69, 2}, {76, 10}, {74, 2},  // E5 C5 E5 A4 E5 D5
    {77, 2}, {81, 2}, {72, 2}, {79, 2}, {77, 4}, {76, 4},  // F5 A5 C5 G5 F5 E5
    {72, 4}, {76, 2}, {74, 2}, {72, 2}, {71, 2}, {59, 2},  // C5 E5 D5 C5 B4 B3
    {71, 2}, {72, 4}, {74, 4}, {76, 4}, {72, 6}, {69, 4},  // B4 C5 D5 E5 C5 A4
    {46, 2}, {42, 2}, {36, 2}, {50, 4}, {64, 2}, {76, 2},  // A#2 F#2 C2 D3 E4 E5
    {64, 2}, {76, 2}, {64, 2}, {75, 2}, {78, 2}, {75, 2},  // E4 E5 E4 D#5 F#5 D#5
    {78, 8}, {75, 2}, {76, 2}, {64, 12}, {76, 6}, {75, 12},  // F#5 D#5 E5 E4 E5 D#5
    {64, 8}, {76, 2}, {64, 4}, {76, 2}, {75, 2}, {78, 2},  // E4 E5 E4 E5 D#5 F#5
    {75, 2}, {64, 6}, {75, 2}, {78, 2}, {76, 6}, {64, 2},  // D#5 E4 D#5 F#5 E5 E4
    {69, 6}, {64, 2}, {75, 2}, {64, 4}, {75, 10}, {76, 4},  // A4 E4 D#5 E4 D#5 E5
    {71, 2}, {72, 4}, {74, 2}, {72, 2}, {71, 6}, {69, 2},  // B4 C5 D5 C5 B4 A4
    {72, 4}, {76, 2}, {74, 2}, {72, 4}, {71, 4}, {72, 4},  // C5 E5 D5 C5 B4 C5
    {74, 4}, {76, 2}, {72, 2}, {76, 2}, {69, 2}, {76, 2},  // D5 E5 C5 E5 A4 E5
    {69, 2}, {76, 8}, {74, 4}, {77, 2}, {81, 4}, {72, 2},  // A4 E5 D5 F5 A5 C5
    {79, 2}, {77, 4}, {76, 4}, {72, 2}, {76, 4}, {74, 2},  // G5 F5 E5 C5 E5 D5
    {72, 4}, {71, 2}, {72, 6}, {74, 4}, {76, 2}, {72, 8},  // C5 B4 C5 D5 E5 C5
    {69, 10}, {76, 2}, {71, 2}, {72, 4}, {74, 2}, {72, 2},  // A4 E5 B4 C5 D5 C5
    {71, 2}, {69, 2}, {76, 2}, {69, 2}, {72, 4}, {76, 2},  // B4 A4 E5 A4 C5 E5
    {74, 2}, {72, 2}, {71, 6}, {72, 4}, {74, 2}, {76, 4},  // D5 C5 B4 C5 D5 E5
    {72, 2}, {76, 2}, {69, 2}, {76, 2}, {69, 2}, {76, 10},  // C5 E5 A4 E5 A4 E5
    {74, 2}, {77, 2}, {81, 2}, {72, 2}, {79, 2}, {77, 2},  // D5 F5 A5 C5 G5 F5
    {76, 6}, {72, 4}, {76, 2}, {74, 2}, {72, 6}, {71, 2},  // E5 C5 E5 D5 C5 B4
    {72, 4}, {74, 4}, {76, 2}, {72, 8}, {69, 10}, {64, 4},  // C5 D5 E5 C5 A4 E4
};
constexpr int kBassMidi = 45;  // A2 pedal

double noteFreq(int midi)
{
  return 440.0 * std::pow(2.0, (midi - 69) / 12.0);
}

// Pulse-wave sample (chip-tune style); phase in [0,1), duty in (0,1].
double pulseSample(double phase, double duty)
{
  return phase < duty ? 1.0 : -1.0;
}

int clamp16(double v)
{
  if (v > 32767.0)
    return 32767;
  if (v < -32768.0)
    return -32768;
  return static_cast<int>(v);
}

// Short linear fade at note boundaries to avoid clicks.
double noteEnvelope(size_t i, size_t n)
{
  size_t fade = n / 8;
  if (fade > 128)
    fade = 128;
  if (fade < 16)
    fade = 16;
  if (i < fade)
    return static_cast<double>(i) / static_cast<double>(fade);
  if (i >= n - fade)
    return static_cast<double>(n - i) / static_cast<double>(fade);
  return 1.0;
}

// Original theme ("A I T E T R I S" house tune, 2026-12-27): an
// A-minor natural-minor melody in the same chip spirit as the GB
// recording (stepwise motion, a few leaps, 150 BPM, same 0.1 s unit
// grid) but an original contour — arpeggio rise, F5 colour section,
// cadence back to the tonic. Default music; AITETRIS_MUSIC=gb selects
// the GB transcription instead.
const int kMelodyTheme[][2] = {
    {69, 4}, {72, 2}, {76, 4}, {74, 2}, {72, 2}, {71, 2},  // A4 C5 E5 D5 C5 B4
    {69, 4}, {69, 2}, {71, 2}, {72, 4}, {74, 4},            // A4 . A4 B4 C5 D5
    {76, 4}, {74, 2}, {72, 4}, {71, 2}, {69, 4},            // E5 D5 C5 B4 A4
    {69, 8}, {72, 2}, {74, 2}, {76, 4}, {74, 4},            // A4 . . C5 D5 E5 D5
    {76, 4}, {72, 2}, {76, 4}, {79, 4}, {77, 4}, {76, 2},  // E5 C5 E5 G5 F5 E5
    {74, 2}, {72, 4}, {74, 2}, {76, 2}, {74, 4}, {72, 4},  // D5 C5 D5 E5 D5 C5
    {65, 4}, {69, 2}, {72, 4}, {74, 4}, {76, 4}, {77, 4},  // F4 A4 C5 D5 E5 F5
    {76, 2}, {74, 2}, {72, 4}, {71, 2}, {72, 4}, {69, 8},  // E5 D5 C5 B4 C5 A4 .
};

inline const int (*selectMelody(size_t& count))[2]
{
  if (g_musicGb)
  {
    count = sizeof(kMelodyGb) / sizeof(kMelodyGb[0]);
    return kMelodyGb;
  }
  count = sizeof(kMelodyTheme) / sizeof(kMelodyTheme[0]);
  return kMelodyTheme;
}

// The theme: melody (25% duty pulse) over an A2 pedal (12.5% duty),
// 16-bit mono PCM at kRate.
std::vector<int16_t> renderTheme()
{
  size_t cnt = 0;
  const int (*const melody)[2] = selectMelody(cnt);
  size_t units = 0;
  for (size_t i = 0; i < cnt; i++)
    units += static_cast<size_t>(melody[i][1]);
  std::vector<int16_t> out(units * kSpcu, 0);

  size_t pos = 0;
  for (size_t i = 0; i < cnt; i++)
  {
    const int* nn = melody[i];
    int midi = nn[0];
    size_t n = static_cast<size_t>(nn[1]) * kSpcu;
    if (midi > 0)
    {
      double inc = noteFreq(midi) / kRate;
      double phase = 0.0;
      for (size_t i = 0; i < n; i++)
      {
        double env = noteEnvelope(i, n);
        out[pos + i] = static_cast<int16_t>(clamp16(
            0.45 * kFullScale * env * pulseSample(std::fmod(phase, 1.0), 0.25)));
        phase += inc;
      }
    }
    pos += n;
  }

  // (User recording is monophonic melody-only: the A2 pedal drone was
  // removed 2026-12-27 to match it. Re-add a pedal here if ever wanted.)

  // Gentle one-pole low-pass to tame square-wave aliasing buzz. Raise
  // kLpCutoffHz toward 11000 for a brighter, harsher edge.
  {
    constexpr double kPi = 3.14159265358979323846;
    constexpr double kLpCutoffHz = 8000.0;
    const double a = 1.0 - std::exp(-2.0 * kPi * kLpCutoffHz / kRate);
    double y = 0.0;
    for (auto& s : out)
    {
      y += a * (s / kFullScale - y);
      s = static_cast<int16_t>(clamp16(y * kFullScale));
    }
  }
  return out;
}

// Square-wave arpeggio SFX: each note lasts noteSamples, then a short
// decaying tail. notes[] are midi pitches; 0 = skip.
std::vector<int16_t> renderArp(const int* notes, int count,
                                int noteSamples, int tailSamples)
{
  std::vector<int16_t> out;
  out.reserve(count * noteSamples + tailSamples);
  for (int k = 0; k < count; k++)
  {
    if (notes[k] <= 0)
      continue;
    double inc = noteFreq(notes[k]) / kRate;
    double phase = 0.0;
    for (int i = 0; i < noteSamples; i++)
    {
      double env = noteEnvelope(static_cast<size_t>(i),
                                static_cast<size_t>(noteSamples));
      out.push_back(static_cast<int16_t>(clamp16(
          0.5 * kFullScale * env * pulseSample(std::fmod(phase, 1.0), 0.25))));
      phase += inc;
    }
  }
  // Decay tail on the last note's frequency... use silence-ish decay:
  double phase = 0.0;
  double inc = count > 0 && notes[count - 1] > 0
                   ? noteFreq(notes[count - 1]) / kRate
                   : 0.0;
  for (int i = 0; i < tailSamples; i++)
  {
    double env = 1.0 - static_cast<double>(i) / tailSamples;
    out.push_back(static_cast<int16_t>(clamp16(
        0.5 * kFullScale * env * env * pulseSample(std::fmod(phase, 1.0), 0.25))));
    phase += inc;
  }
  return out;
}

// Descending glide SFX (game over).
std::vector<int16_t> renderGlide(int fromMidi, int toMidi, int samples)
{
  std::vector<int16_t> out;
  out.reserve(samples);
  double f0 = noteFreq(fromMidi), f1 = noteFreq(toMidi);
  double phase = 0.0;
  for (int i = 0; i < samples; i++)
  {
    double t = static_cast<double>(i) / samples;
    double freq = f0 * std::pow(f1 / f0, t);  // log sweep
    double env = 1.0 - 0.7 * t;
    out.push_back(static_cast<int16_t>(clamp16(
        0.5 * kFullScale * env * pulseSample(std::fmod(phase, 1.0), 0.25))));
    phase += freq / kRate;
  }
  return out;
}

void writeWavHeaderTo(FILE* f, size_t sampleCount)
{
  uint32_t dataSize = static_cast<uint32_t>(sampleCount * sizeof(int16_t));
  uint32_t riffSize = dataSize + 36;
  uint16_t fmt = 1, channels = 1, bits = 16;
  uint32_t rate = kRate;
  uint32_t byteRate = rate * channels * bits / 8;
  fwrite("RIFF", 1, 4, f);
  fwrite(&riffSize, 4, 1, f);
  fwrite("WAVEfmt ", 1, 8, f);
  uint32_t fmtSize = 16;
  fwrite(&fmtSize, 4, 1, f);
  fwrite(&fmt, 2, 1, f);
  fwrite(&channels, 2, 1, f);
  fwrite(&rate, 4, 1, f);
  fwrite(&byteRate, 4, 1, f);
  fwrite(&channels, 2, 1, f);
  fwrite(&bits, 2, 1, f);
  fwrite("data", 1, 4, f);
  fwrite(&dataSize, 4, 1, f);
}

// Music thread: streams the looping theme to aplay as raw PCM. Raw (not
// WAV): a WAV header declares a fixed data size and aplay would stop after
// one 6.4 s theme. aplay's stdout/stderr are redirected to /dev/null so its
// messages never land on the ncurses screen. Paced against an absolute
// deadline (not a relative sleep) so the writer stays locked to real time
// and the ALSA buffer never starves. Ends when g_musicRun clears.
void musicLoop()
{
  std::string cmd = "aplay -q -t raw -r " + std::to_string(kRate) +
                    " -c 1 -f s16_le - >/dev/null 2>&1";
  FILE* p = popen(cmd.c_str(), "w");
  if (p == nullptr)
  {
    g_musicRun = false;
    return;
  }
  std::vector<int16_t> theme = renderTheme();
  const size_t chunk = kRate / 5;  // 200 ms
  size_t pos = 0;
  auto next = std::chrono::steady_clock::now();
  while (g_musicRun)
  {
    std::vector<int16_t> buf(chunk);
    for (size_t i = 0; i < chunk; i++)
    {
      buf[i] = theme[pos % theme.size()];
      pos++;
    }
    fwrite(buf.data(), sizeof(int16_t), buf.size(), p);
    fflush(p);
    if (ferror(p))
      break;
    next += std::chrono::milliseconds(200);
    std::this_thread::sleep_until(next);
  }
  g_musicRun = false;  // keep state consistent for the next musicStart()
  pclose(p);
}

std::string sfxPath(const char* name)
{
  return std::string("/tmp/aitetris_sfx_") + name + ".wav";
}

void writeSfxWav(const char* name, const std::vector<int16_t>& samples)
{
  std::string path = sfxPath(name);
  FILE* f = fopen(path.c_str(), "wb");
  if (f == nullptr)
    return;
  writeWavHeaderTo(f, samples.size());
  if (!samples.empty())
    fwrite(samples.data(), sizeof(int16_t), samples.size(), f);
  fclose(f);
}

void ensureReady()
{
  static std::once_flag once;
  std::call_once(once, []() {
    // Writing to a dead aplay pipe must not kill the game.
    std::signal(SIGPIPE, SIG_IGN);
    FILE* p = popen("command -v aplay >/dev/null 2>&1 && echo ok", "r");
    bool ok = false;
    if (p != nullptr)
    {
      char buf[16] = {0};
      if (fgets(buf, sizeof(buf), p) != nullptr &&
          strcmp(buf, "ok\n") == 0)
        ok = true;
      pclose(p);
    }
    g_aplayMissing = !ok;
    if (!g_aplayMissing)
    {
      static const int kClear[] = {69, 72, 76};       // A4 C5 E5
      static const int kTetris[] = {69, 72, 76, 81};  // + A5
      static const int kRotate[] = {88, 93};           // E6 A6: short blip
      writeSfxWav("lineclear", renderArp(kClear, 3, 900, 1400));
      writeSfxWav("tetris", renderArp(kTetris, 4, 1100, 2200));
      writeSfxWav("rotate", renderArp(kRotate, 2, 250, 120));
      writeSfxWav("gameover", renderGlide(69, 45, 9000));
    }
  });
}
}  // namespace

// ---- public API ----

// Call once per interactive loop entry. Sound is OFF by default; only
// an explicit AITETRIS_SOUND value other than "0" turns it on (the
// --sound/-s CLI flag simply sets that environment variable).
inline void initFromEnv()
{
  const char* e = std::getenv("AITETRIS_SOUND");
  g_enabled = (e != nullptr && strcmp(e, "0") != 0);
  const char* m = std::getenv("AITETRIS_MUSIC");
  g_musicGb = (m != nullptr && strcmp(m, "gb") == 0);
  if (g_enabled)
    ensureReady();
}

inline bool enabled()
{
  return g_enabled && !g_aplayMissing;
}

// Runtime toggle (the in-game 's' key; user rule 2026-12-26). Turning
// sound on prepares the SFX files; the caller decides whether the music
// thread should (re)start.
inline void setOn(bool on)
{
  g_enabled = on;
  if (on)
    ensureReady();
}

inline bool toggle()
{
  setOn(!g_enabled);
  return g_enabled;
}

inline void playSfxFile(const char* name)
{
  if (!enabled())
    return;
  std::string cmd = "aplay -q '" + sfxPath(name) + "' >/dev/null 2>&1 &";
  int rc = std::system(cmd.c_str());
  (void)rc;
}

inline void musicStop()
{
  g_musicRun = false;
  if (g_musicThread.joinable())
    g_musicThread.join();  // latency <= one 200 ms chunk
}

inline void musicStart()
{
  if (!enabled())
    return;
  if (g_musicRun.exchange(true))
    return;  // already running
  if (g_musicThread.joinable())
    g_musicThread.join();  // reap a thread that ended on its own
  g_musicThread = std::thread(musicLoop);
}

// rows >= 4 plays the bigger tetris arpeggio.
inline void lineClear(int rows)
{
  playSfxFile(rows >= 4 ? "tetris" : "lineclear");
}

// Piece rotation: very short high blip (user request 2026-12-27: the
// original Game Boy played a sound when changing orientation).
inline void rotateSfx()
{
  playSfxFile("rotate");
}

// Game over: stop the music, play the descending glide.
inline void gameOver()
{
  musicStop();
  playSfxFile("gameover");
}

}  // namespace audio
}  // namespace tetris
