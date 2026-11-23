// C ABI over the bbmp ay engines (third_party/bbmp_ay): open a song, render stereo s16 frames, close. Engines refuse a
// file with ay::fail(kRefused) (no C++ exceptions, I1223e); ay::attempt turns any fault into a NULL return here.
#include "engine.h"

#include <cstdint>
#include <cstdio>
#include <cstring>
#include <memory>
#include <string>
#include <vector>

extern "C" {

struct bbay {
  std::unique_ptr<ay::Engine> engine;
  ay::Info info;
};

// kind: 0 fls, 1 fxm (also .amad), 2 strc, 3 beepola (.bbsong). Fills the strings (NUL terminated, truncated). Returns NULL when refused.
struct bbay* bbay_open(int kind, const uint8_t* data, uint32_t size, uint32_t track, uint32_t rate, uint32_t* tracks,
                       uint32_t* duration_ms, char* title, char* author, char* comment, uint32_t text_max) {
  // Owned outside the attempt: a fault skips the destructors of the frames it leaves.
  bbay* s = new bbay;
  s->engine = kind == 0 ? ay::make_fls() : kind == 1 ? ay::make_fxm() : kind == 3 ? ay::make_beepola() : ay::make_strc();
  std::vector<uint8_t> bytes(data, data + size);
  if (ay::attempt([&] { s->engine->open("", bytes, static_cast<int>(track), static_cast<int>(rate), s->info); }) != 0) {
    delete s;
    return nullptr;
  }
  *tracks = s->info.tracks < 1 ? 1u : static_cast<uint32_t>(s->info.tracks);
  *duration_ms = s->info.duration_ms > 0 ? static_cast<uint32_t>(s->info.duration_ms) : 0u;
  std::snprintf(title, text_max, "%s", s->info.title.c_str());
  std::snprintf(author, text_max, "%s", s->info.author.c_str());
  std::snprintf(comment, text_max, "%s", s->info.comment.c_str());
  return s;
}

uint32_t bbay_render(struct bbay* s, int16_t* out, uint32_t frames) {
  int n = 0;
  if (ay::attempt([&] { n = s->engine->render(out, static_cast<int>(frames)); }) != 0) return 0;
  return n < 0 ? 0u : static_cast<uint32_t>(n);
}

void bbay_close(struct bbay* s) { delete s; }

void bbay_set_data_dir(const char* dir) { ay::beepola_set_data_dir(dir); }

}  // extern "C"
