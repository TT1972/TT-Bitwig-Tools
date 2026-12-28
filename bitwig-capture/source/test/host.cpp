// Plays the timing test pattern through the plugin: host <plugin> <block> <play 0|1>
// 120 BPM, 48 kHz, 2 passes of 8 beats, starting at beat 4; prints the notes that came out
#include <clap/clap.h>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <vector>
#ifdef _WIN32
#include <windows.h>
#define pause(ms) Sleep(ms)
#else
#include <dlfcn.h>
#include <unistd.h>
#define pause(ms) usleep((ms) * 1000)
#endif
static std::vector<clap_event_note_t> now;
static int passed = 0;
int main(int c, char **a) {
  if (c < 4) return 2;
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
  const uint32_t blk = atoi(a[2]);
  const bool play = atoi(a[3]);
  if (!p->init(p) || !p->activate(p, 48000, 1, blk) || !p->start_processing(p)) return 1;
  clap_input_events_t in = {nullptr, [](const clap_input_events_t *) { return uint32_t(now.size()); },
                            [](const clap_input_events_t *, uint32_t i) -> const clap_event_header_t * { return &now[i].header; }};
  clap_output_events_t out = {nullptr, [](const clap_output_events_t *, const clap_event_header_t *) { passed++; return true; }};
  struct Ev { uint32_t at; bool on; int key; };
  std::vector<Ev> ev;
  for (int i = 0; i < 64; i++) { // a beat is 24000 samples
    const int k = i % 32, key = k < 16 ? 48 + k : 72;
    ev.push_back({uint32_t(i * 6000), true, key});
    ev.push_back({uint32_t(i * 6000 + 3000), false, key});
  }
  size_t e = 0;
  int blocks = 0;
  for (uint32_t t = 0; t < 64 * 6000; t += blk) {
    now.clear();
    for (; e < ev.size() && ev[e].at < t + blk; e++) {
      clap_event_note_t n{};
      n.header = {sizeof n, ev[e].at - t, CLAP_CORE_EVENT_SPACE_ID, uint16_t(ev[e].on ? CLAP_EVENT_NOTE_ON : CLAP_EVENT_NOTE_OFF), 0};
      n.note_id = -1; n.key = int16_t(ev[e].key); n.velocity = 100 / 127.;
      now.push_back(n);
    }
    clap_event_transport_t tr{};
    tr.header = {sizeof tr, 0, CLAP_CORE_EVENT_SPACE_ID, CLAP_EVENT_TRANSPORT, 0};
    tr.flags = CLAP_TRANSPORT_HAS_TEMPO | CLAP_TRANSPORT_HAS_BEATS_TIMELINE | (play ? CLAP_TRANSPORT_IS_PLAYING : 0);
    tr.tempo = 120;
    tr.song_pos_beats = llround((4 + t / 24000.) * CLAP_BEATTIME_FACTOR);
    clap_process_t pr{};
    pr.steady_time = -1; pr.frames_count = blk; pr.transport = &tr; pr.in_events = &in; pr.out_events = &out;
    p->process(p, &pr);
    if (++blocks % 32 == 0) pause(4);
  }
  pause(100);
  p->stop_processing(p); p->deactivate(p); p->destroy(p);
  en->deinit();
  printf("passed through %d of %d\n", passed, int(ev.size()));
}
