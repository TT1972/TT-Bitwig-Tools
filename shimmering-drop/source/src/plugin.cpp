// Shimmering Drop - CLAP wrapper
#include "dsp.h"
#include <atomic>
#include <clap/clap.h>
#include <clap/ext/remote-controls.h>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#if defined(__SSE2__)
#include <emmintrin.h>
#endif

#ifdef _WIN32
#include "gui_win.h"
#endif

using namespace sd;

namespace {

enum Fmt { fPercent, fHz, fSec, fMs, fDb, fNote };
struct Def {
  const char *name, *module;
  double min, max, def;
  Fmt fmt;
  const Note *notes;
};
#define NOTES(t) 0, double(sizeof(t) / sizeof(t[0]) - 1)
// The array index is the parameter id saved in projects: append only, never reorder.
const Def kDefs[kNumParams] = {
    {"Trem Depth", "Tremolo", 0, 100, 0, fPercent, nullptr},
    {"Trem Sync", "Tremolo", NOTES(kTremNotes), 3, fNote, kTremNotes},
    {"Trem Rate", "Tremolo", .1, 20, 6, fHz, nullptr},
    {"Drop Mix", "Drops", 0, 100, 50, fPercent, nullptr},
    {"Drop Rate", "Drops", NOTES(kDropNotes), 2, fNote, kDropNotes},
    {"Drop Center", "Drops", 100, 6000, 1300, fHz, nullptr},
    {"Drop Range", "Drops", 0, 100, 58, fPercent, nullptr},
    {"Drop Reso", "Drops", 0, 100, 50, fPercent, nullptr},
    {"Drop Glide", "Drops", 0, 500, 8, fMs, nullptr},
    {"Drop Spread", "Drops", 0, 100, 5, fPercent, nullptr},
    {"Pan Amount", "Pan", 0, 100, 5, fPercent, nullptr},
    {"Pan Period", "Pan", NOTES(kPanNotes), 5, fNote, kPanNotes},
    {"Delay Time", "Delay", NOTES(kDelayNotes), 9, fNote, kDelayNotes},
    {"Delay Feedback", "Delay", 0, 95, 41, fPercent, nullptr},
    {"Delay Mix", "Delay", 0, 100, 63, fPercent, nullptr},
    {"Delay Tone", "Delay", 300, 16000, 8900, fHz, nullptr},
    {"Reverb Mix", "Reverb", 0, 100, 31, fPercent, nullptr},
    {"Reverb Decay", "Reverb", .5, 30, 18, fSec, nullptr},
    {"Reverb Size", "Reverb", 0, 100, 88, fPercent, nullptr},
    {"Reverb Tone", "Reverb", 500, 16000, 11000, fHz, nullptr},
    {"Reverb Motion", "Reverb", 0, 100, 0, fPercent, nullptr},
    {"Shimmer", "Reverb", 0, 100, 0, fPercent, nullptr},
    {"Exciter Low", "Output", 0, 100, 27, fPercent, nullptr},
    {"Exciter High", "Output", 0, 100, 12, fPercent, nullptr},
    {"Mix", "Output", 0, 100, 100, fPercent, nullptr},
    {"Output", "Output", -24, 12, 9, fDb, nullptr},
    {"Tail Amount", "Tail", 0, 100, 0, fPercent, nullptr},
    {"Tail Duck", "Tail", 0, 100, 33, fPercent, nullptr},
    {"Drop Chaos", "Drops", 0, 100, 0, fPercent, nullptr},
    {"Drop Density", "Drops", 0, 100, 100, fPercent, nullptr},
    {"Ping-Pong", "Delay", 0, 100, 0, fPercent, nullptr},
};
// Presets of the window: a base (defaults or kDrops) plus changes. The first one equals the defaults.
const double kDrops[kNumParams] = {37, 3, 6, 70, 8, 900, 100, 80, 8, 60, 36, 5, 9, 44, 50, 2500, 45, 9, 60, 5500, 40, 0, 50, 33, 100, 0, 100, 60, 65, 65, 100};
struct Change { int id; double v; }; // id -1 ends the list
struct Preset { const char *name; const double *base; Change c[8]; };
const Preset kPresets[] = {
    {"MS-70 XArcturuGW", nullptr, {{-1, 0}}},
    {"MS-70 Clean Lead", nullptr, {{pTail, 100}, {pDuck, 60}, {pOutput, 3}, {-1, 0}}},
    {"MS-70 Restless", nullptr, {{pChaos, 70}, {pDensity, 75}, {pDropRate, 4}, {pDropReso, 65}, {-1, 0}}},
    {"Drops", kDrops, {{-1, 0}}},
    {"Sparse Drops", kDrops, {{pChaos, 100}, {pDensity, 35}, {pRevMix, 35}, {-1, 0}}},
    {"Octave Shimmer", kDrops, {{pRevShimmer, 60}, {pRevMix, 60}, {pRevDecay, 14}, {-1, 0}}},
};
[[maybe_unused]] double presetValue(int which, int id) {
  const Preset &p = kPresets[which];
  for (const Change *c = p.c; c->id >= 0; c++) if (c->id == id) return c->v;
  return p.base ? p.base[id] : kDefs[id].def;
}

double sane(int i, double v) {
  if (!(v == v)) return kDefs[i].def;
  v = std::clamp(v, kDefs[i].min, kDefs[i].max);
  return kDefs[i].notes ? std::floor(v + .5) : v;
}

// Edits made in the window, on their way to the host (one writer: main thread, one reader: process or flush)
struct Edit { uint16_t type; uint16_t id; double v; };
struct EditQueue {
  static constexpr unsigned N = 1024;
  Edit e[N];
  std::atomic<unsigned> w{0}, r{0};
  bool push(Edit x) {
    unsigned i = w.load(std::memory_order_relaxed);
    if (i - r.load(std::memory_order_acquire) >= N) return false;
    e[i % N] = x;
    w.store(i + 1, std::memory_order_release);
    return true;
  }
  const Edit *front() { unsigned i = r.load(std::memory_order_relaxed); return i == w.load(std::memory_order_acquire) ? nullptr : &e[i % N]; }
  void pop() { r.fetch_add(1, std::memory_order_release); }
};

std::string packState(const double *v);
bool unpackState(const std::string &b, double *out);

struct Plugin
#ifdef _WIN32
    : sdgui::Backend
#endif
{
  clap_plugin_t clap{};
  const clap_host_t *host = nullptr;
  Engine eng;
  std::atomic<double> value[kNumParams];
  double mod[kNumParams]{}; // audio thread only

  void push(int i) { eng.target[i] = float(sane(i, value[i].load(std::memory_order_relaxed) + mod[i])); }

  void event(const clap_event_header_t *h) {
    if (h->space_id != CLAP_CORE_EVENT_SPACE_ID) return;
    if (h->type == CLAP_EVENT_PARAM_VALUE) {
      auto *e = reinterpret_cast<const clap_event_param_value_t *>(h);
      if (e->param_id < kNumParams) value[e->param_id].store(sane(int(e->param_id), e->value), std::memory_order_relaxed);
    } else if (h->type == CLAP_EVENT_PARAM_MOD) {
      auto *e = reinterpret_cast<const clap_event_param_mod_t *>(h);
      if (e->param_id < kNumParams && e->amount == e->amount) mod[e->param_id] = e->amount;
    }
  }

  EditQueue edits;
  void sendEdits(const clap_output_events_t *out) {
    if (!out) return;
    while (const Edit *x = edits.front()) {
      bool ok;
      if (x->type == CLAP_EVENT_PARAM_VALUE) {
        clap_event_param_value_t e{};
        e.header = {sizeof e, 0, CLAP_CORE_EVENT_SPACE_ID, CLAP_EVENT_PARAM_VALUE, 0};
        e.param_id = x->id;
        e.note_id = e.port_index = e.channel = e.key = -1;
        e.value = x->v;
        ok = out->try_push(out, &e.header);
      } else {
        clap_event_param_gesture_t e{};
        e.header = {sizeof e, 0, CLAP_CORE_EVENT_SPACE_ID, x->type, 0};
        e.param_id = x->id;
        ok = out->try_push(out, &e.header);
      }
      if (!ok) return; // try again next time
      edits.pop();
    }
  }
#ifdef _WIN32
  std::unique_ptr<sdgui::Window> win;
  void queue(uint16_t type, int id, double v = 0) {
    edits.push({type, uint16_t(id), v});
    auto *hp = static_cast<const clap_host_params_t *>(host->get_extension(host, CLAP_EXT_PARAMS));
    if (hp && hp->request_flush) hp->request_flush(host);
  }
  double get(int id) override { return value[id].load(std::memory_order_relaxed); }
  void begin(int id) override { queue(CLAP_EVENT_PARAM_GESTURE_BEGIN, id); }
  void set(int id, double v) override {
    v = sane(id, v);
    if (v == get(id)) return;
    value[id].store(v, std::memory_order_relaxed);
    queue(CLAP_EVENT_PARAM_VALUE, id, v);
  }
  void end(int id) override { queue(CLAP_EVENT_PARAM_GESTURE_END, id); }
  void text(int id, double v, char *b, int n) override;
  const char *name(int id) override { return kDefs[id].name; }
  int presetCount() override { return int(sizeof kPresets / sizeof kPresets[0]); }
  const char *presetName(int which) override { return kPresets[which].name; }
  std::string pack(const double *v) override { return packState(v); }
  bool unpack(const std::string &b, double *v) override { return unpackState(b, v); }
  double preset(int which, int id) override { return presetValue(which, id); }
  Engine &engine() override { return eng; }
#endif
};
Plugin *self(const clap_plugin_t *p) { return static_cast<Plugin *>(p->plugin_data); }

// ---- audio ports
uint32_t portCount(const clap_plugin_t *, bool) { return 1; }
bool portGet(const clap_plugin_t *, uint32_t i, bool, clap_audio_port_info_t *o) {
  if (i) return false;
  *o = {};
  o->id = 0;
  snprintf(o->name, sizeof o->name, "Main");
  o->flags = CLAP_AUDIO_PORT_IS_MAIN;
  o->channel_count = 2;
  o->port_type = CLAP_PORT_STEREO;
  o->in_place_pair = 0;
  return true;
}
const clap_plugin_audio_ports_t extPorts = {portCount, portGet};

// ---- parameters
uint32_t parCount(const clap_plugin_t *) { return kNumParams; }
bool parInfo(const clap_plugin_t *, uint32_t i, clap_param_info_t *o) {
  if (i >= kNumParams) return false;
  *o = {};
  const Def &d = kDefs[i];
  o->id = i;
  o->flags = CLAP_PARAM_IS_AUTOMATABLE | (d.notes ? (CLAP_PARAM_IS_STEPPED | CLAP_PARAM_IS_ENUM) : CLAP_PARAM_IS_MODULATABLE);
  snprintf(o->name, sizeof o->name, "%s", d.name);
  snprintf(o->module, sizeof o->module, "%s", d.module);
  o->min_value = d.min;
  o->max_value = d.max;
  o->default_value = d.def;
  return true;
}
bool parValue(const clap_plugin_t *p, clap_id id, double *v) {
  if (id >= kNumParams) return false;
  *v = self(p)->value[id].load(std::memory_order_relaxed);
  return true;
}
bool parText(const clap_plugin_t *, clap_id id, double v, char *b, uint32_t n) {
  if (id >= kNumParams) return false;
  const Def &d = kDefs[id];
  switch (d.fmt) {
  case fNote: snprintf(b, n, "%s", d.notes[int(sane(int(id), v))].name); break;
  case fHz: snprintf(b, n, v < 100 ? "%.2f Hz" : "%.0f Hz", v); break;
  case fSec: snprintf(b, n, "%.1f s", v); break;
  case fMs: snprintf(b, n, "%.0f ms", v); break;
  case fDb: snprintf(b, n, "%.1f dB", v); break;
  default: snprintf(b, n, "%.1f %%", v);
  }
  return true;
}
bool parFromText(const clap_plugin_t *, clap_id id, const char *t, double *v) {
  if (id >= kNumParams) return false;
  const Def &d = kDefs[id];
  if (d.notes) {
    for (int i = 0; i <= int(d.max); i++)
      if (!strcmp(t, d.notes[i].name)) { *v = i; return true; }
    return false;
  }
  char *end;
  double x = strtod(t, &end);
  if (end == t) return false;
  *v = sane(int(id), x);
  return true;
}
void parFlush(const clap_plugin_t *p, const clap_input_events_t *in, const clap_output_events_t *out) {
  for (uint32_t i = 0, n = in->size(in); i < n; i++) self(p)->event(in->get(in, i));
  self(p)->sendEdits(out);
}
const clap_plugin_params_t extParams = {parCount, parInfo, parValue, parText, parFromText, parFlush};

// ---- state: magic, version, count, doubles (little endian; x86-64 only)
std::string packState(const double *v) {
  struct { char magic[4]; uint32_t version, count; } h = {{'S', 'D', 'R', 'P'}, 1, kNumParams};
  std::string b(reinterpret_cast<char *>(&h), sizeof h);
  b.append(reinterpret_cast<const char *>(v), sizeof(double) * kNumParams);
  return b;
}
bool unpackState(const std::string &b, double *out) {
  if (b.size() < 12 || memcmp(b.data(), "SDRP", 4)) return false;
  uint32_t version, count;
  memcpy(&version, b.data() + 4, 4);
  memcpy(&count, b.data() + 8, 4);
  if (version != 1 || count > 1024 || b.size() < 12 + size_t(count) * 8) return false;
  for (uint32_t i = 0; i < kNumParams; i++) {
    double v = i == pDensity || i == pPing ? 100 : i >= pTail ? 0 : kDefs[i].def; // older projects keep their sound
    if (i < count) memcpy(&v, b.data() + 12 + i * 8, 8);
    out[i] = sane(int(i), v);
  }
  return true;
}
bool stSave(const clap_plugin_t *p, const clap_ostream_t *s) {
  double v[kNumParams];
  for (int i = 0; i < kNumParams; i++) v[i] = self(p)->value[i].load();
  std::string b = packState(v);
  for (size_t o = 0; o < b.size();) {
    int64_t w = s->write(s, b.data() + o, b.size() - o);
    if (w <= 0) return false;
    o += size_t(w);
  }
  return true;
}
bool stLoad(const clap_plugin_t *p, const clap_istream_t *s) {
  std::string b;
  char t[512];
  int64_t r;
  while ((r = s->read(s, t, sizeof t)) > 0) {
    b.append(t, size_t(r));
    if (b.size() > 65536) return false;
  }
  double v[kNumParams];
  if (r < 0 || !unpackState(b, v)) return false;
  Plugin *pl = self(p);
  for (int i = 0; i < kNumParams; i++) pl->value[i].store(v[i]);
  auto *hp = static_cast<const clap_host_params_t *>(pl->host->get_extension(pl->host, CLAP_EXT_PARAMS));
  if (hp && hp->rescan) hp->rescan(pl->host, CLAP_PARAM_RESCAN_VALUES);
  return true;
}
const clap_plugin_state_t extState = {stSave, stLoad};

// ---- knob pages (8 per page) shown by hosts such as Bitwig
const clap_id X = CLAP_INVALID_ID;
struct Page { const char *name; clap_id p[8]; };
const Page kPages[] = {
    {"Main", {pDropMix, pDropRate, pDropReso, pChaos, pDensity, pDelayMix, pRevMix, pTail}},
    {"Drops", {pDropMix, pDropRate, pDropCenter, pDropRange, pDropReso, pDropGlide, pDropSpread, pTail}},
    {"Chaos + Tail", {pChaos, pDensity, pTail, pDuck, X, X, X, X}},
    {"Tremolo + Pan", {pTremDepth, pTremSync, pTremRate, pPanAmount, pPanPeriod, X, X, X}},
    {"Delay", {pDelayTime, pDelayFeedback, pDelayMix, pDelayTone, pPing, X, X, X}},
    {"Reverb", {pRevMix, pRevDecay, pRevSize, pRevTone, pRevMotion, pRevShimmer, X, X}},
    {"Output", {pExcLow, pExcHigh, pMix, pOutput, pTail, pDuck, X, X}},
};
uint32_t rcCount(const clap_plugin_t *) { return uint32_t(sizeof kPages / sizeof kPages[0]); }
bool rcGet(const clap_plugin_t *p, uint32_t i, clap_remote_controls_page_t *o) {
  if (i >= rcCount(p)) return false;
  *o = {};
  snprintf(o->section_name, sizeof o->section_name, "Shimmering Drop");
  snprintf(o->page_name, sizeof o->page_name, "%s", kPages[i].name);
  o->page_id = i;
  std::copy(kPages[i].p, kPages[i].p + 8, o->param_ids);
  return true;
}
const clap_plugin_remote_controls_t extRemote = {rcCount, rcGet};

uint32_t tailGet(const clap_plugin_t *p) {
  const float *t = self(p)->eng.target;
  double d = kDelayNotes[int(t[pDelayTime] + .5f)].beats * 60. / self(p)->eng.tempo, fb = t[pDelayFeedback] * .01;
  double reps = fb > .01 ? 2 - 3 / std::log10(fb) : 2; // repeats until -60 dB
  return uint32_t(std::min(600., d * reps + t[pRevDecay] * 1.5) * self(p)->eng.sr);
}
const clap_plugin_tail_t extTail = {tailGet};

#ifdef _WIN32
// ---- window
void Plugin::text(int id, double v, char *b, int n) { parText(&clap, clap_id(id), v, b, uint32_t(n)); }
HINSTANCE module() {
  HMODULE m = nullptr;
  GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT, reinterpret_cast<LPCWSTR>(&kDefs), &m);
  return m;
}
bool guSupported(const clap_plugin_t *, const char *api, bool floating) { return !floating && !strcmp(api, CLAP_WINDOW_API_WIN32); }
bool guPreferred(const clap_plugin_t *, const char **api, bool *floating) { *api = CLAP_WINDOW_API_WIN32; *floating = false; return true; }
bool guCreate(const clap_plugin_t *p, const char *api, bool floating) {
  if (!guSupported(p, api, floating) || self(p)->win) return false;
  static sdgui::Range r[kNumParams];
  for (int i = 0; i < kNumParams; i++) {
    const Def &d = kDefs[i];
    r[i] = {d.min, d.max, d.def, d.notes != nullptr, d.fmt == fHz || d.fmt == fSec, d.fmt == fMs};
  }
  self(p)->win = std::make_unique<sdgui::Window>(*self(p), r, module());
  return true;
}
void guDestroy(const clap_plugin_t *p) { self(p)->win.reset(); }
bool guScale(const clap_plugin_t *p, double s) {
  if (!self(p)->win || !(s > .2 && s < 8)) return false;
  self(p)->win->resize(int(960 * s + .5), int(600 * s + .5));
  return true;
}
bool guSize(const clap_plugin_t *p, uint32_t *w, uint32_t *h) {
  if (!self(p)->win) return false;
  *w = uint32_t(self(p)->win->w);
  *h = uint32_t(self(p)->win->h);
  return true;
}
bool guCanResize(const clap_plugin_t *) { return true; }
bool guHints(const clap_plugin_t *, clap_gui_resize_hints_t *h) { *h = {true, true, true, 8, 5}; return true; }
bool guAdjust(const clap_plugin_t *, uint32_t *w, uint32_t *h) {
  double s = std::clamp(std::min(*w / 960., *h / 600.), .6, 4.);
  *w = uint32_t(960 * s + .5);
  *h = uint32_t(600 * s + .5);
  return true;
}
bool guSetSize(const clap_plugin_t *p, uint32_t w, uint32_t h) {
  if (!self(p)->win) return false;
  self(p)->win->resize(int(w), int(h));
  return true;
}
bool guParent(const clap_plugin_t *p, const clap_window_t *w) { return self(p)->win && self(p)->win->attach(static_cast<HWND>(w->win32)); }
bool guTransient(const clap_plugin_t *, const clap_window_t *) { return false; }
void guTitle(const clap_plugin_t *, const char *) {}
bool guShow(const clap_plugin_t *p) { if (!self(p)->win) return false; self(p)->win->show(true); return true; }
bool guHide(const clap_plugin_t *p) { if (!self(p)->win) return false; self(p)->win->show(false); return true; }
const clap_plugin_gui_t extGui = {guSupported, guPreferred, guCreate, guDestroy, guScale, guSize, guCanResize, guHints,
                                  guAdjust, guSetSize, guParent, guTransient, guTitle, guShow, guHide};
#endif

// ---- plugin
bool plInit(const clap_plugin_t *) { return true; }
void plDestroy(const clap_plugin_t *p) { delete self(p); }
bool plActivate(const clap_plugin_t *p, double sr, uint32_t, uint32_t) {
  Plugin *s = self(p);
  for (int i = 0; i < kNumParams; i++) s->push(i);
  s->eng.init(sr);
  return true;
}
void plDeactivate(const clap_plugin_t *) {}
bool plStart(const clap_plugin_t *) { return true; }
void plStop(const clap_plugin_t *) {}
void plReset(const clap_plugin_t *p) {
  for (int i = 0; i < kNumParams; i++) self(p)->push(i);
  self(p)->eng.reset();
}
void applyTransport(Engine &e, const clap_event_transport_t *t) {
  if (!t) return;
  if ((t->flags & CLAP_TRANSPORT_HAS_TEMPO) && t->tempo > 1) e.tempo = std::clamp(t->tempo, 10., 999.);
  if ((t->flags & CLAP_TRANSPORT_IS_PLAYING) && (t->flags & CLAP_TRANSPORT_HAS_BEATS_TIMELINE))
    e.beat = double(t->song_pos_beats) / double(CLAP_BEATTIME_FACTOR);
}
clap_process_status plProcess(const clap_plugin_t *p, const clap_process_t *pr) {
#if defined(__SSE2__)
  const unsigned csr = _mm_getcsr();
  _mm_setcsr(csr | 0x8040); // flush denormals
#endif
  Plugin *s = self(p);
  applyTransport(s->eng, pr->transport);
  const uint32_t n = pr->frames_count, ne = pr->in_events ? pr->in_events->size(pr->in_events) : 0;
  const auto &ib = pr->audio_inputs[0];
  auto &ob = pr->audio_outputs[0];
  uint32_t ev = 0, pos = 0;
  do {
    uint32_t next = n;
    while (ev < ne) {
      auto *h = pr->in_events->get(pr->in_events, ev);
      if (h->time > pos) { next = std::min(n, h->time); break; }
      if (h->space_id == CLAP_CORE_EVENT_SPACE_ID && h->type == CLAP_EVENT_TRANSPORT)
        applyTransport(s->eng, reinterpret_cast<const clap_event_transport_t *>(h));
      s->event(h);
      ev++;
    }
    for (int i = 0; i < kNumParams; i++) s->push(i);
    if (next > pos)
      s->eng.process(ib.data32[0] + pos, ib.data32[1] + pos, ob.data32[0] + pos, ob.data32[1] + pos, int(next - pos));
    pos = next;
  } while (pos < n);
  ob.constant_mask = 0;
  s->sendEdits(pr->out_events);
#if defined(__SSE2__)
  _mm_setcsr(csr);
#endif
  return CLAP_PROCESS_CONTINUE;
}
const void *plExt(const clap_plugin_t *, const char *id) {
  if (!strcmp(id, CLAP_EXT_AUDIO_PORTS)) return &extPorts;
  if (!strcmp(id, CLAP_EXT_PARAMS)) return &extParams;
  if (!strcmp(id, CLAP_EXT_STATE)) return &extState;
  if (!strcmp(id, CLAP_EXT_TAIL)) return &extTail;
#ifdef _WIN32
  if (!strcmp(id, CLAP_EXT_GUI)) return &extGui;
#endif
  if (!strcmp(id, CLAP_EXT_REMOTE_CONTROLS) || !strcmp(id, CLAP_EXT_REMOTE_CONTROLS_COMPAT)) return &extRemote;
  return nullptr;
}
void plMain(const clap_plugin_t *) {}

const char *const kFeatures[] = {CLAP_PLUGIN_FEATURE_AUDIO_EFFECT, CLAP_PLUGIN_FEATURE_FILTER, CLAP_PLUGIN_FEATURE_DELAY,
                                 CLAP_PLUGIN_FEATURE_REVERB, CLAP_PLUGIN_FEATURE_STEREO, nullptr};
const clap_plugin_descriptor_t kDesc = {CLAP_VERSION_INIT, "tpop.shimmering-drop", "Shimmering Drop", "TT-Tools", "", "", "", "0.6.2",
                                        "Flickering random band-pass drops into ping-pong delay and reverb", kFeatures};

uint32_t faCount(const clap_plugin_factory_t *) { return 1; }
const clap_plugin_descriptor_t *faDesc(const clap_plugin_factory_t *, uint32_t i) { return i ? nullptr : &kDesc; }
const clap_plugin_t *faCreate(const clap_plugin_factory_t *, const clap_host_t *host, const char *id) {
  if (!clap_version_is_compatible(host->clap_version) || strcmp(id, kDesc.id)) return nullptr;
  auto *s = new Plugin;
  s->host = host;
  for (int i = 0; i < kNumParams; i++) { s->value[i].store(kDefs[i].def); s->push(i); }
  s->clap = {&kDesc, s, plInit, plDestroy, plActivate, plDeactivate, plStart, plStop, plReset, plProcess, plExt, plMain};
  return &s->clap;
}
const clap_plugin_factory_t kFactory = {faCount, faDesc, faCreate};
bool enInit(const char *) { return true; }
void enDeinit() {
#ifdef _WIN32
  sdgui::GdiPlus::stop();
#endif
}
const void *enFactory(const char *id) { return strcmp(id, CLAP_PLUGIN_FACTORY_ID) ? nullptr : &kFactory; }

} // namespace

extern "C" CLAP_EXPORT const clap_plugin_entry_t clap_entry = {CLAP_VERSION_INIT, enInit, enDeinit, enFactory};
