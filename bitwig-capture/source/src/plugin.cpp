// Capture (CLAP note effect): passes everything through unchanged and reports each note,
// timed to the sample, to the Capture controller script via UDP on this computer.
#include <atomic>
#include <chrono>
#include <clap/clap.h>
#include <cstdio>
#include <cstring>
#include <random>
#include <thread>
#ifdef _WIN32
#include <winsock2.h>
#include <ws2tcpip.h>
#else
#include <arpa/inet.h>
#include <sys/socket.h>
#include <unistd.h>
#define INVALID_SOCKET -1
#define closesocket close
typedef int SOCKET;
#endif

namespace {

constexpr int kPort = 47611;

struct Note {
  bool on, playing;
  int key, vel;
  double ms, beat, bpm; // running time, song position, tempo
};

struct Plugin {
  clap_plugin_t clap;
  uint32_t id = 0;
  double rate = 48000, ms = 0; // ms: running time at the start of the block
  // song state, valid from sample `at` of the block
  double beat = 0, bpm = 120;
  uint32_t at = 0;
  bool playing = false;

  // single producer (audio), single consumer (sender)
  static constexpr uint32_t kSize = 1024;
  Note ring[kSize];
  std::atomic<uint32_t> head{0}, tail{0};
  std::atomic<bool> quit{false};
  std::thread sender;

  void push(uint32_t time, bool on, int key, double vel) {
    if (key < 0 || key > 127) return;
    const uint32_t h = head.load(std::memory_order_relaxed);
    if (h - tail.load(std::memory_order_acquire) >= kSize) return;
    int v = int(vel * 127 + .5);
    v = v < 1 ? 1 : v > 127 ? 127 : v;
    ring[h % kSize] = {on, playing, key, v, ms + time * 1000. / rate,
                       playing ? beat + (time - at) / rate * bpm / 60 : 0, bpm};
    head.store(h + 1, std::memory_order_release);
  }

  void transport(const clap_event_transport_t *t, uint32_t time) {
    if (!t) return;
    if (t->flags & CLAP_TRANSPORT_HAS_TEMPO) bpm = t->tempo;
    playing = (t->flags & CLAP_TRANSPORT_IS_PLAYING) && (t->flags & CLAP_TRANSPORT_HAS_BEATS_TIMELINE);
    beat = double(t->song_pos_beats) / CLAP_BEATTIME_FACTOR;
    at = time;
  }

  void event(const clap_event_header_t *h) {
    if (h->space_id != CLAP_CORE_EVENT_SPACE_ID) return;
    if (h->type == CLAP_EVENT_TRANSPORT) {
      transport(reinterpret_cast<const clap_event_transport_t *>(h), h->time);
    } else if (h->type == CLAP_EVENT_NOTE_ON || h->type == CLAP_EVENT_NOTE_OFF) {
      auto *n = reinterpret_cast<const clap_event_note_t *>(h);
      push(h->time, h->type == CLAP_EVENT_NOTE_ON, n->key, n->velocity);
    } else if (h->type == CLAP_EVENT_MIDI) {
      auto *m = reinterpret_cast<const clap_event_midi_t *>(h);
      const int st = m->data[0] & 0xF0;
      if (st == 0x90 || st == 0x80) push(h->time, st == 0x90 && m->data[2], m->data[1], m->data[2] / 127.);
    }
  }

  void send() {
#ifdef _WIN32
    WSADATA w;
    if (WSAStartup(MAKEWORD(2, 2), &w)) return;
#endif
    SOCKET s = socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP);
    sockaddr_in to{};
    to.sin_family = AF_INET;
    to.sin_port = htons(kPort);
    to.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    while (s != INVALID_SOCKET && !quit.load()) {
      uint32_t t = tail.load(std::memory_order_relaxed);
      for (; t != head.load(std::memory_order_acquire); t++) {
        const Note &n = ring[t % kSize];
        // integers only: printf writes a decimal comma under some host locales
        char b[160];
        const int len = snprintf(b, sizeof b, "CAP1 %08x %d %d %d %lld %d %lld %lld", unsigned(id), n.on, n.key, n.vel,
                                 (long long)(n.ms * 1000 + .5), n.playing,
                                 (long long)(n.beat * 1e6 + (n.beat < 0 ? -.5 : .5)), (long long)(n.bpm * 1e4 + .5));
        sendto(s, b, len, 0, reinterpret_cast<sockaddr *>(&to), sizeof to);
        tail.store(t + 1, std::memory_order_release);
      }
      std::this_thread::sleep_for(std::chrono::milliseconds(3));
    }
    if (s != INVALID_SOCKET) closesocket(s);
#ifdef _WIN32
    WSACleanup();
#endif
  }
};

Plugin *self(const clap_plugin_t *p) { return static_cast<Plugin *>(p->plugin_data); }

bool plInit(const clap_plugin_t *p) {
  auto *s = self(p);
  // new on every load, so that a duplicated track gets its own
  s->id = std::random_device{}() ^ uint32_t(std::chrono::steady_clock::now().time_since_epoch().count());
  s->sender = std::thread([s] { s->send(); });
  return true;
}
void plDestroy(const clap_plugin_t *p) {
  auto *s = self(p);
  s->quit = true;
  if (s->sender.joinable()) s->sender.join();
  delete s;
}
bool plActivate(const clap_plugin_t *p, double rate, uint32_t, uint32_t) { self(p)->rate = rate; return true; }
void plDeactivate(const clap_plugin_t *) {}
bool plStart(const clap_plugin_t *) { return true; }
void plStop(const clap_plugin_t *) {}
void plReset(const clap_plugin_t *) {}

clap_process_status plProcess(const clap_plugin_t *p, const clap_process_t *pr) {
  auto *s = self(p);
  s->transport(pr->transport, 0);
  const uint32_t n = pr->in_events->size(pr->in_events);
  for (uint32_t i = 0; i < n; i++) {
    auto *h = pr->in_events->get(pr->in_events, i);
    s->event(h);
    if (h->space_id != CLAP_CORE_EVENT_SPACE_ID || h->type != CLAP_EVENT_TRANSPORT)
      pr->out_events->try_push(pr->out_events, h);
  }
  s->ms += pr->frames_count * 1000. / s->rate;
  return CLAP_PROCESS_CONTINUE; // keep running, the clock has to go on between notes
}

uint32_t npCount(const clap_plugin_t *, bool) { return 1; }
bool npGet(const clap_plugin_t *, uint32_t i, bool in, clap_note_port_info_t *o) {
  if (i) return false;
  o->id = in ? 0 : 1;
  o->supported_dialects = CLAP_NOTE_DIALECT_CLAP | CLAP_NOTE_DIALECT_MIDI | CLAP_NOTE_DIALECT_MIDI_MPE;
  o->preferred_dialect = CLAP_NOTE_DIALECT_CLAP;
  snprintf(o->name, sizeof o->name, "%s", in ? "Notes In" : "Notes Out");
  return true;
}
const clap_plugin_note_ports_t extNotes = {npCount, npGet};

const void *plExt(const clap_plugin_t *, const char *id) { return strcmp(id, CLAP_EXT_NOTE_PORTS) ? nullptr : &extNotes; }
void plMain(const clap_plugin_t *) {}

const char *const kFeatures[] = {CLAP_PLUGIN_FEATURE_NOTE_EFFECT, CLAP_PLUGIN_FEATURE_UTILITY, nullptr};
const clap_plugin_descriptor_t kDesc = {CLAP_VERSION_INIT, "tpop.capture", "Capture", "TT-Tools", "", "", "", "0.4.1",
                                        "Reports the notes of its track to the Capture controller script", kFeatures};

uint32_t faCount(const clap_plugin_factory_t *) { return 1; }
const clap_plugin_descriptor_t *faDesc(const clap_plugin_factory_t *, uint32_t i) { return i ? nullptr : &kDesc; }
const clap_plugin_t *faCreate(const clap_plugin_factory_t *, const clap_host_t *host, const char *id) {
  if (!clap_version_is_compatible(host->clap_version) || strcmp(id, kDesc.id)) return nullptr;
  auto *s = new Plugin;
  s->clap = {&kDesc, s, plInit, plDestroy, plActivate, plDeactivate, plStart, plStop, plReset, plProcess, plExt, plMain};
  return &s->clap;
}
const clap_plugin_factory_t kFactory = {faCount, faDesc, faCreate};
bool enInit(const char *) { return true; }
void enDeinit() {}
const void *enFactory(const char *id) { return strcmp(id, CLAP_PLUGIN_FACTORY_ID) ? nullptr : &kFactory; }

} // namespace

extern "C" CLAP_EXPORT const clap_plugin_entry_t clap_entry = {CLAP_VERSION_INIT, enInit, enDeinit, enFactory};
