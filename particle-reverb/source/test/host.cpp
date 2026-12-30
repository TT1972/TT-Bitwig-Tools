// Minimal CLAP host: host <plugin> <out.f32> <seconds> <samplerate> <block> <input: chord|stabs|impulse|noise|silence|file:stereo.f32> <noteoff s> [id=value ...]
// env BPM sets the tempo (default 120), START the first beat (default 0)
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
static std::vector<clap_event_param_value_t> evs;
static uint32_t esize(const clap_input_events_t *) { return uint32_t(evs.size()); }
static const clap_event_header_t *eget(const clap_input_events_t *, uint32_t i) { return &evs[i].header; }
static bool epush(const clap_output_events_t *, const clap_event_header_t *) { return true; }
static const void *hext(const clap_host_t *, const char *) { return nullptr; }
static void hnop(const clap_host_t *) {}
int main(int c, char **a) {
  if (c < 8) return 2;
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
  clap_host_t host = {CLAP_VERSION_INIT, nullptr, "test", "", "", "1", hext, hnop, hnop, hnop};
  auto *p = f->create_plugin(f, &host, f->get_plugin_descriptor(f, 0)->id);
  double sr = atof(a[4]), secs = atof(a[3]), off = atof(a[7]);
  int blk = atoi(a[5]);
  std::string mode = a[6];
  for (int i = 8; i < c; i++) {
    clap_event_param_value_t e{};
    e.header = {sizeof e, 0, CLAP_CORE_EVENT_SPACE_ID, CLAP_EVENT_PARAM_VALUE, 0};
    e.param_id = clap_id(atoi(a[i]));
    e.note_id = e.port_index = e.channel = e.key = -1;
    e.value = atof(strchr(a[i], '=') + 1);
    evs.push_back(e);
  }
  if (!p->init(p)) return 1;
  clap_input_events_t in = {nullptr, esize, eget};
  clap_output_events_t out = {nullptr, epush};
  static_cast<const clap_plugin_params_t *>(p->get_extension(p, CLAP_EXT_PARAMS))->flush(p, &in, &out);
  evs.clear();
  p->activate(p, sr, 1, uint32_t(blk));
  p->start_processing(p);
  std::vector<float> il(blk), ir(blk), ol(blk), orr(blk), all;
  size_t N = size_t(secs * sr);
  const double fr[4] = {65.41, 130.81, 155.56, 233.08};
  double ph[8]{}, lp[2]{}, lp2[2]{}, peak = 0, us = 0;
  size_t bad = 0;
  const double bpm = getenv("BPM") ? atof(getenv("BPM")) : 120;
  const double start = getenv("START") ? atof(getenv("START")) : 0;
  std::vector<float> file;
  if (mode.rfind("file:", 0) == 0) {
    FILE *fi = fopen(mode.c_str() + 5, "rb");
    if (!fi) { puts("cannot open input"); return 1; }
    float buf[4096];
    for (size_t k; (k = fread(buf, 4, 4096, fi)) > 0;) file.insert(file.end(), buf, buf + k);
    fclose(fi);
  }
  const char *late = getenv("LATE"); // one change while running: id=value@seconds
  unsigned rng = 1;
  for (size_t o = 0; o < N; o += size_t(blk)) {
    int n = int(std::min(size_t(blk), N - o));
    for (int i = 0; i < n; i++) {
      double t = double(o + i) / sr, x[2] = {0, 0};
      if (mode == "chord" || mode == "stabs") {
        double cut = 1 - std::exp(-2 * 3.14159265 * 900 / sr), env = t < off ? 1 : 0;
        if (mode == "stabs") { double q = std::fmod(t, 8); env *= q < 1.2 ? std::min(1., q / .01) : std::exp(-(q - 1.2) / .15); }
        for (int k = 0; k < 8; k++) {
          ph[k] += fr[k / 2] * (k & 1 ? 1.003 : .998) / sr;
          ph[k] -= std::floor(ph[k]);
          x[k & 1] += (2 * ph[k] - 1) * .12;
        }
        for (int ch = 0; ch < 2; ch++) { lp[ch] += cut * (x[ch] * env - lp[ch]); lp2[ch] += cut * (lp[ch] - lp2[ch]); x[ch] = lp2[ch]; }
      } else if (mode == "impulse") x[0] = x[1] = (o + i == 0) ? .9 : 0;
      else if (mode == "noise") { rng = rng * 1664525u + 1013904223u; x[0] = x[1] = t < off ? (int(rng) / 2147483648.0) * .9 : 0; }
      size_t fp = (o + size_t(i)) * 2;
      if (fp + 1 < file.size()) { x[0] = file[fp]; x[1] = file[fp + 1]; }
      il[i] = float(x[0]); ir[i] = float(x[1]);
    }
    const float *ip[2] = {il.data(), ir.data()};
    float *op[2] = {ol.data(), orr.data()};
    clap_audio_buffer_t ib{}, ob{};
    ib.data32 = const_cast<float **>(ip); ib.channel_count = 2;
    ob.data32 = op; ob.channel_count = 2;
    clap_event_transport_t tr{};
    tr.header = {sizeof tr, 0, CLAP_CORE_EVENT_SPACE_ID, CLAP_EVENT_TRANSPORT, 0};
    tr.flags = CLAP_TRANSPORT_HAS_TEMPO | CLAP_TRANSPORT_HAS_BEATS_TIMELINE | CLAP_TRANSPORT_IS_PLAYING;
    tr.tempo = bpm;
    tr.song_pos_beats = clap_beattime(std::llround((start + double(o) / sr * bpm / 60) * double(CLAP_BEATTIME_FACTOR)));
    clap_process_t pr{};
    pr.steady_time = int64_t(o); pr.frames_count = uint32_t(n); pr.transport = &tr;
    pr.audio_inputs = &ib; pr.audio_outputs = &ob; pr.audio_inputs_count = pr.audio_outputs_count = 1;
    pr.in_events = &in; pr.out_events = &out;
    if (late && double(o) / sr >= atof(strchr(late, '@') + 1)) {
      clap_event_param_value_t e{};
      e.header = {sizeof e, 0, CLAP_CORE_EVENT_SPACE_ID, CLAP_EVENT_PARAM_VALUE, 0};
      e.param_id = clap_id(atoi(late));
      e.note_id = e.port_index = e.channel = e.key = -1;
      e.value = atof(strchr(late, '=') + 1);
      evs.assign(1, e);
      late = nullptr;
    } else evs.clear();
    auto t0 = std::chrono::steady_clock::now();
    p->process(p, &pr);
    us += std::chrono::duration<double, std::micro>(std::chrono::steady_clock::now() - t0).count();
    for (int i = 0; i < n; i++)
      for (float v : {ol[i], orr[i]}) {
        if (!std::isfinite(v)) bad++;
        peak = std::max(peak, double(std::fabs(v)));
        all.push_back(v);
      }
  }
  p->stop_processing(p); p->deactivate(p); p->destroy(p); en->deinit();
  FILE *o = fopen(a[2], "wb");
  fwrite(all.data(), 4, all.size(), o);
  fclose(o);
  double e = 0; size_t T = std::min(all.size(), size_t(sr) * 2);
  for (size_t i = all.size() - T; i < all.size(); i++) e += double(all[i]) * all[i];
  printf("sr %.0f blk %d %s peak %.3f nonfinite %zu cpu %.2f%% lastsecond %.1f dB\n", sr, blk, mode.c_str(), peak, bad, us / (secs * 1e4), 10 * std::log10(e / double(T) + 1e-20));
  return bad ? 1 : 0;
}
