// Random Filter - CLAP wrapper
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

using namespace rf;

namespace {

enum Fmt { fPercent, fHz, fOct, fMs, fDb, fNote, fInt };
struct Def {
  const char *name, *module;
  double min, max, def;
  Fmt fmt;
  const Note *notes;
};
#define NOTES(t) 0, double(sizeof(t) / sizeof(t[0]) - 1)
// The array index is the parameter id saved in projects: append only, never reorder.
const Def kDefs[kNumParams] = {
    {"Type", "Pedal", NOTES(kTypes), kLow, fNote, kTypes},
    {"Speed Sync", "Pedal", NOTES(kSync), 10, fNote, kSync},
    {"Speed", "Pedal", .1, 30, 4, fHz, nullptr},
    {"Balance", "Pedal", 0, 100, 90, fPercent, nullptr},
    {"Volume", "Pedal", -24, 12, 0, fDb, nullptr},
    {"Center", "Filter", 60, 12000, 900, fHz, nullptr},
    {"Range", "Filter", 0, 4, 2, fOct, nullptr},
    {"Resonance", "Filter", 0, 100, 55, fPercent, nullptr},
    {"Slope", "Filter", NOTES(kSlopes), 0, fNote, kSlopes},
    {"Glide", "Motion", 0, 1000, 8, fMs, nullptr},
    {"Spread", "Motion", 0, 100, 0, fPercent, nullptr},
    {"Loop", "Motion", NOTES(kLoops), 0, fNote, kLoops},
    {"Pattern", "Motion", 1, 100, 1, fInt, nullptr},
};
// Presets of the window: changes to the defaults. The first one equals the defaults.
struct Change { int id; double v; }; // id -1 ends the list
struct Preset { const char *name; Change c[12]; };
const Preset kPresets[] = {
    {"Random Low-Pass", {{-1, 0}}},
    {"MS-70 Dotted Band", {{pType, kBand}, {pSync, 5}, {pBalance, 50}, {pCenter, 1300}, {pRange, 1.16}, {pReso, 50}, {pSlope, 1}, {pSpread, 5}, {pVolume, 3}, {-1, 0}}},
    {"Bubbles", {{pType, kBand}, {pSync, 13}, {pBalance, 100}, {pCenter, 1100}, {pRange, 2.2}, {pReso, 78}, {pSlope, 1}, {pSpread, 35}, {pVolume, 2}, {-1, 0}}},
    {"8-Step Sequence", {{pSync, 13}, {pBalance, 100}, {pCenter, 700}, {pReso, 70}, {pSlope, 1}, {pLoop, 5}, {pPattern, 7}, {pVolume, 6}, {-1, 0}}},
    {"Slow Drift", {{pSync, 4}, {pCenter, 1000}, {pRange, 1.6}, {pReso, 35}, {pSlope, 1}, {pGlide, 900}, {pSpread, 60}, {pVolume, 5}, {-1, 0}}},
    {"Thin Air", {{pType, kHigh}, {pBalance, 100}, {pCenter, 1500}, {pRange, 1.8}, {pReso, 60}, {pSpread, 50}, {-1, 0}}},
    {"Wide Stereo", {{pType, kBand}, {pSync, 12}, {pBalance, 75}, {pCenter, 1200}, {pReso, 45}, {pGlide, 30}, {pSpread, 100}, {-1, 0}}},
    {"Old Computer", {{pType, kBand}, {pSync, 0}, {pSpeed, 14}, {pBalance, 100}, {pCenter, 1000}, {pRange, 2.6}, {pReso, 88}, {pSlope, 1}, {pGlide, 0}, {pVolume, 5}, {-1, 0}}},
};
[[maybe_unused]] double presetValue(int which, int id) {
  const Preset &p = kPresets[which];
  for (const Change *c = p.c; c->id >= 0; c++) if (c->id == id) return c->v;
  return kDefs[id].def;
}

double sane(int i, double v) {
  if (!(v == v)) return kDefs[i].def;
  v = std::clamp(v, kDefs[i].min, kDefs[i].max);
  return kDefs[i].notes || kDefs[i].fmt == fInt ? std::floor(v + .5) : v;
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
    : rfgui::Backend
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
  std::unique_ptr<rfgui::Window> win;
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
  o->flags = CLAP_PARAM_IS_AUTOMATABLE | (d.notes ? (CLAP_PARAM_IS_STEPPED | CLAP_PARAM_IS_ENUM) : d.fmt == fInt ? CLAP_PARAM_IS_STEPPED : CLAP_PARAM_IS_MODULATABLE);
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
  case fOct: snprintf(b, n, "%.2f oct", v); break;
  case fInt: snprintf(b, n, "%.0f", v); break;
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
  struct { char magic[4]; uint32_t version, count; } h = {{'R', 'F', 'L', 'T'}, 1, kNumParams};
  std::string b(reinterpret_cast<char *>(&h), sizeof h);
  b.append(reinterpret_cast<const char *>(v), sizeof(double) * kNumParams);
  return b;
}
bool unpackState(const std::string &b, double *out) {
  if (b.size() < 12 || memcmp(b.data(), "RFLT", 4)) return false;
  uint32_t version, count;
  memcpy(&version, b.data() + 4, 4);
  memcpy(&count, b.data() + 8, 4);
  if (version != 1 || count > 1024 || b.size() < 12 + size_t(count) * 8) return false;
  for (uint32_t i = 0; i < kNumParams; i++) {
    double v = kDefs[i].def;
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
    {"Main", {pType, pSync, pSpeed, pBalance, pCenter, pRange, pReso, pVolume}},
    {"Filter", {pType, pSlope, pCenter, pRange, pReso, pBalance, pVolume, X}},
    {"Motion", {pSync, pSpeed, pGlide, pSpread, pLoop, pPattern, X, X}},
};
uint32_t rcCount(const clap_plugin_t *) { return uint32_t(sizeof kPages / sizeof kPages[0]); }
bool rcGet(const clap_plugin_t *p, uint32_t i, clap_remote_controls_page_t *o) {
  if (i >= rcCount(p)) return false;
  *o = {};
  snprintf(o->section_name, sizeof o->section_name, "Random Filter");
  snprintf(o->page_name, sizeof o->page_name, "%s", kPages[i].name);
  o->page_id = i;
  std::copy(kPages[i].p, kPages[i].p + 8, o->param_ids);
  return true;
}
const clap_plugin_remote_controls_t extRemote = {rcCount, rcGet};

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
  static rfgui::Range r[kNumParams];
  for (int i = 0; i < kNumParams; i++) {
    const Def &d = kDefs[i];
    r[i] = {d.min, d.max, d.def, d.notes != nullptr || d.fmt == fInt, d.fmt == fHz, d.fmt == fMs};
  }
  self(p)->win = std::make_unique<rfgui::Window>(*self(p), r, module());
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
#ifdef _WIN32
  if (!strcmp(id, CLAP_EXT_GUI)) return &extGui;
#endif
  if (!strcmp(id, CLAP_EXT_REMOTE_CONTROLS) || !strcmp(id, CLAP_EXT_REMOTE_CONTROLS_COMPAT)) return &extRemote;
  return nullptr;
}
void plMain(const clap_plugin_t *) {}

const char *const kFeatures[] = {CLAP_PLUGIN_FEATURE_AUDIO_EFFECT, CLAP_PLUGIN_FEATURE_FILTER, CLAP_PLUGIN_FEATURE_STEREO, nullptr};
const clap_plugin_descriptor_t kDesc = {CLAP_VERSION_INIT, "tt-tools.random-filter", "Random Filter", "TT-Tools", "", "", "", "0.1.0",
                                        "Resonant filter that jumps to a new random cutoff on every step", kFeatures};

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
  rfgui::GdiPlus::stop();
#endif
}
const void *enFactory(const char *id) { return strcmp(id, CLAP_PLUGIN_FACTORY_ID) ? nullptr : &kFactory; }

} // namespace

extern "C" CLAP_EXPORT const clap_plugin_entry_t clap_entry = {CLAP_VERSION_INIT, enInit, enDeinit, enFactory};
