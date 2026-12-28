// Plays the plugin offline: host <plugin> <out.f32> <seconds> <samplerate> <block> <script>
// env BPM: the song plays at this tempo; START: first beat
// script lines: "<time s> <param id> <value>" or "<time s> on|off <key>", in order of time
#include <algorithm>
#include <chrono>
#include <clap/clap.h>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <vector>
#ifdef _WIN32
#include <windows.h>
#else
#include <dlfcn.h>
#endif
union Ev { clap_event_header_t h; clap_event_param_value_t p; clap_event_note_t n; };
static std::vector<Ev> now;
int main(int c, char **a) {
  if (c < 7) return 2;
#ifdef _WIN32
  HMODULE h = LoadLibraryA(a[1]);
  if (!h) { printf("load failed %lu\n", GetLastError()); return 1; }
  auto *en = reinterpret_cast<const clap_plugin_entry_t *>(reinterpret_cast<void *>(GetProcAddress(h, "clap_entry")));
#else
  void *h = dlopen(a[1], RTLD_NOW);
  if (!h) { puts(dlerror()); return 1; }
  auto *en = static_cast<const clap_plugin_entry_t *>(dlsym(h, "clap_entry"));
#endif
  en->init(a[1]);
  auto *f = static_cast<const clap_plugin_factory_t *>(en->get_factory(CLAP_PLUGIN_FACTORY_ID));
  clap_host_t host = {CLAP_VERSION_INIT, nullptr, "test", "", "", "1", [](const clap_host_t *, const char *) -> const void * { return nullptr; },
                      [](const clap_host_t *) {}, [](const clap_host_t *) {}, [](const clap_host_t *) {}};
  auto *p = f->create_plugin(f, &host, f->get_plugin_descriptor(f, 0)->id);
  const double secs = atof(a[3]), sr = atof(a[4]);
  const int blk = atoi(a[5]);
  struct Line { size_t at; Ev e; };
  std::vector<Line> script;
  FILE *s = fopen(a[6], "r");
  if (!s) { puts("no script"); return 1; }
  double t, v;
  char w[32];
  while (fscanf(s, "%lf %31s %lf", &t, w, &v) == 3) {
    Line l{size_t(t * sr + .5), {}};
    const bool on = !strcmp(w, "on");
    if (on || !strcmp(w, "off")) {
      l.e.n = {};
      l.e.n.header = {sizeof l.e.n, 0, CLAP_CORE_EVENT_SPACE_ID, uint16_t(on ? CLAP_EVENT_NOTE_ON : CLAP_EVENT_NOTE_OFF), 0};
      l.e.n.note_id = -1; l.e.n.key = int16_t(v); l.e.n.velocity = 1;
    } else {
      l.e.p = {};
      l.e.p.header = {sizeof l.e.p, 0, CLAP_CORE_EVENT_SPACE_ID, CLAP_EVENT_PARAM_VALUE, 0};
      l.e.p.param_id = clap_id(atoi(w)); l.e.p.note_id = l.e.p.port_index = l.e.p.channel = l.e.p.key = -1; l.e.p.value = v;
    }
    script.push_back(l);
  }
  fclose(s);
  clap_input_events_t in = {nullptr, [](const clap_input_events_t *) { return uint32_t(now.size()); }, [](const clap_input_events_t *, uint32_t i) -> const clap_event_header_t * { return &now[i].h; }};
  clap_output_events_t out = {nullptr, [](const clap_output_events_t *, const clap_event_header_t *) { return true; }};
  if (!p->init(p) || !p->activate(p, sr, 1, uint32_t(blk)) || !p->start_processing(p)) return 1;
  std::vector<float> l(blk), r(blk), all;
  const size_t N = size_t(secs * sr);
  size_t k = 0, bad = 0;
  double us = 0, peak = 0;
  for (size_t o = 0; o < N; o += size_t(blk)) {
    const int n = int(std::min(size_t(blk), N - o));
    now.clear();
    for (; k < script.size() && script[k].at < o + size_t(n); k++) { now.push_back(script[k].e); now.back().h.time = uint32_t(script[k].at - o); }
    float *op[2] = {l.data(), r.data()};
    clap_audio_buffer_t ob{};
    ob.data32 = op; ob.channel_count = 2;
    clap_process_t pr{};
    pr.steady_time = int64_t(o); pr.frames_count = uint32_t(n); pr.audio_outputs = &ob; pr.audio_outputs_count = 1; pr.in_events = &in; pr.out_events = &out;
    clap_event_transport_t tr{};
    if (const char *bpm = getenv("BPM")) {
      tr.header = {sizeof tr, 0, CLAP_CORE_EVENT_SPACE_ID, CLAP_EVENT_TRANSPORT, 0};
      tr.flags = CLAP_TRANSPORT_HAS_TEMPO | CLAP_TRANSPORT_HAS_BEATS_TIMELINE | CLAP_TRANSPORT_IS_PLAYING;
      tr.tempo = atof(bpm);
      tr.song_pos_beats = clap_beattime(std::llround(((getenv("START") ? atof(getenv("START")) : 0) + double(o) / sr * tr.tempo / 60) * double(CLAP_BEATTIME_FACTOR)));
      pr.transport = &tr;
    }
    auto t0 = std::chrono::steady_clock::now();
    p->process(p, &pr);
    us += std::chrono::duration<double, std::micro>(std::chrono::steady_clock::now() - t0).count();
    for (int i = 0; i < n; i++) for (float x : {l[i], r[i]}) { if (!std::isfinite(x)) bad++; peak = std::max(peak, double(std::fabs(x))); all.push_back(x); }
  }
  p->stop_processing(p); p->deactivate(p); p->destroy(p); en->deinit();
  FILE *o = fopen(a[2], "wb"); fwrite(all.data(), 4, all.size(), o); fclose(o);
  printf("sr %.0f block %d peak %.3f nonfinite %zu cpu %.2f%%\n", sr, blk, peak, bad, us / (secs * 1e4));
  return bad ? 1 : 0;
}
