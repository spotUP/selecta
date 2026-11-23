// SPDX-License-Identifier: GPL-3.0-or-later
// What every replayer ("engine") of bbmp-ay offers to the main program.
#ifndef BBMP_AY_ENGINE_H
#define BBMP_AY_ENGINE_H

#include <csetjmp>
#include <cstdint>
#include <memory>
#include <string>
#include <vector>

namespace ay {

struct Info {
  int tracks = 1;                   // subsongs, at least 1
  long duration_ms = 0;             // 0 when unknown
  std::string title, author, type, comment;
  std::vector<std::string> names;   // instrument or sample names
};

// Faults without C++ exceptions (Selecta I1223e): the Amiga LoadSeg module has no unwinder, so the engines build with
// -fno-exceptions. fail() longjmps to the innermost attempt() on this thread; frames in between run no destructors, so a
// fault is raised only where those frames own nothing on the heap, or the leak is a refusal's one-off few bytes.
enum Fault { kRefused = 1, kBroken, kSongOver, kUnplayable, kStopped, kBackToLoop, kNoteOver, kDrumOver };
struct Attempt {
  std::jmp_buf env;
  Attempt* outer;
};
inline Attempt*& attempt_top() {
#ifdef BBAY_NO_THREADS
  static Attempt* top = nullptr;
#else
  static thread_local Attempt* top = nullptr;
#endif
  return top;
}
// `why` is for the reader of the source; nothing reads it at run time.
[[noreturn]] inline void fail(int fault, const char* why = nullptr) {
  (void)why;
  std::longjmp(attempt_top()->env, fault);
}
// Runs f; returns 0, or the fault f raised. noinline: the caller's registers come back through a normal return.
template <class F>
__attribute__((noinline)) int attempt(F&& f) {
  Attempt a;
  a.outer = attempt_top();
  attempt_top() = &a;
  const int got = setjmp(a.env);
  if (got == 0) f();
  attempt_top() = a.outer;
  return got;
}
// Runs f; true when it raised `fault`. Any other fault goes on to the next attempt() out.
template <class F>
bool caught(int fault, F&& f) {
  const int got = attempt(f);
  if (got != 0 && got != fault) fail(got);
  return got != 0;
}

class Engine {
 public:
  virtual ~Engine() = default;
  // Reads the song and gets ready to play `track` at `rate` Hz. Fills `info`.
  // Raises kRefused (fail) when the file isn't the engine's format or can't be played right; call it inside attempt().
  virtual void open(const std::string& path, const std::vector<uint8_t>& data, int track,
                    int rate, Info& info) = 0;
  // Writes up to `frames` stereo frames (s16, interleaved) and returns how many;
  // fewer than asked for means that the song has ended.
  virtual int render(int16_t* out, int frames) = 0;
};

// One function per engine, each in its own <name>_engine.cpp.
void beepola_set_data_dir(const char* dir);  // folder of the three data files; BBMP_BEEPOLA_DATA wins when set
std::unique_ptr<Engine> make_beepola();   // Beepola .bbsong (ZX Spectrum beeper)
std::unique_ptr<Engine> make_fls();       // Flash Tracker .fls
std::unique_ptr<Engine> make_fxm();       // Fuxoft AY Language .fxm and ZXAYAMAD .amad
std::unique_ptr<Engine> make_strc();      // ZXAYSTRC: Sound Tracker compiled by Raxoft

}  // namespace ay

#endif
