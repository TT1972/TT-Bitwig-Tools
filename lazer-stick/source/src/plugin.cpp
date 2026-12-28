// Lazer Stick - CLAP wrapper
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

using namespace lz;

namespace {

enum Fmt { fPercent, fHz, fSec, fMs, fDb, fOct, fSwitch, fSync };
const char *const kSyncNames[] = {"Off", "Straight", "Straight + Triplets"};
struct Def {
  const char *name, *module;
  double min, max, def;
  Fmt fmt;
};
// The array index is the parameter id saved in projects: append only, never reorder.
const Def kDefs[kNumParams] = {
    {"Stick X", "Stick", 0, 100, 50, fPercent},
    {"Stick Y", "Stick", 0, 100, 50, fPercent},
    {"Attack Button", "Stick", 0, 1, 0, fSwitch},
    {"Speed", "Stick", .2, 60, 6, fHz},
    {"X Range", "Stick", 0, 5, 3, fOct},
    {"Pitch", "Stick", 50, 8000, 1450, fHz},
    {"Y Range", "Stick", 0, 5, 2, fOct},
    {"Stick Glide", "Stick", 0, 2000, 80, fMs},
    {"Sweep", "Laser", 0, 8, 5.6, fOct},
    {"Shape", "Laser", 0, 100, 0, fPercent},
    {"Wave", "Laser", 0, 100, 65, fPercent},
    {"Attack", "Envelope", 1, 10000, 5, fMs},
    {"On Time", "Envelope", 0, 5000, 250, fMs},
    {"Decay", "Envelope", .02, 20, 2.5, fSec},
    {"X to Decay", "Envelope", -100, 100, -30, fPercent},
    {"Cutoff", "Filter", 60, 16000, 1800, fHz},
    {"Resonance", "Filter", 0, 100, 10, fPercent},
    {"Env to Filter", "Filter", 0, 8, 2, fOct},
    {"Echo Time", "Echo", 20, 1500, 350, fMs},
    {"Echo Feedback", "Echo", 0, 95, 35, fPercent},
    {"Echo Mix", "Echo", 0, 100, 80, fPercent},
    {"Echo Side", "Echo", 0, 100, 85, fPercent},
    {"Echo Tone", "Echo", 300, 16000, 6000, fHz},
    {"Reverb Mix", "Reverb", 0, 100, 25, fPercent},
    {"Reverb Decay", "Reverb", .3, 20, 3.5, fSec},
    {"Key Track", "Output", 0, 100, 0, fPercent},
    {"Output", "Output", -36, 12, 0, fDb},
    {"Pad Plays", "Stick", 0, 1, 1, fSwitch},
    {"Speed Sync", "Stick", 0, 2, 0, fSync},
    {"Echo Sync", "Echo", 0, 1, 0, fSwitch},
    {"Pitch Drift", "Drift", 0, 100, 0, fPercent},
    {"Speed Drift", "Drift", 0, 100, 0, fPercent},
    {"Filter Drift", "Drift", 0, 100, 0, fPercent},
    {"Tape Drift", "Drift", 0, 100, 0, fPercent},
};
// Presets of the window: changes to the defaults, id -1 ends the list. The first one equals the defaults.
struct Change { int id; double v; };
struct Preset { const char *name; Change c[12]; };
const Preset kPresets[] = {
    {"Oxygene Lazer", {{-1, 0}}},
    {"Single Shot", {{pSpeed, 1.6}, {pXRange, 2}, {pOn, 0}, {pDecay, .7}, {pXDecay, -100}, {-1, 0}}},
    {"Ray Gun", {{pSpeed, 20}, {pXRange, 1.5}, {pSweep, 4}, {pOn, 400}, {pDecay, .25}, {pEchoTime, 180}, {-1, 0}}},
    {"Slow Fall", {{pSpeed, .9}, {pXRange, 2}, {pAttack, 300}, {pDecay, 8}, {pRevMix, 45}, {pRevDecay, 7}, {-1, 0}}},
    {"Rising Rays", {{pShape, 100}, {pSpeed, 4}, {pRevMix, 35}, {-1, 0}}},
    {"Space Siren", {{pShape, 50}, {pSpeed, 2}, {pSweep, 1.8}, {pPitch, 900}, {pRevMix, 40}, {-1, 0}}},
    {"Fade In Swarm", {{pAttack, 3000}, {pSpeed, 12}, {pDecay, 6}, {pEchoFb, 60}, {pRevMix, 40}, {-1, 0}}},
    {"Dry Synth", {{pEchoMix, 0}, {pEchoSide, 0}, {pRevMix, 0}, {-1, 0}}},
    {"Old Machine", {{pDriftPitch, 50}, {pDriftSpeed, 40}, {pDriftFilter, 60}, {pDriftTape, 50}, {-1, 0}}},
};
[[maybe_unused]] double presetValue(int which, int id) {
  for (const Change *c = kPresets[which].c; c->id >= 0; c++) if (c->id == id) return c->v;
  return kDefs[id].def;
}

bool stepped(const Def &d) { return d.fmt == fSwitch || d.fmt == fSync; }
double sane(int i, double v) {
  if (!(v == v)) return kDefs[i].def;
  v = std::clamp(v, kDefs[i].min, kDefs[i].max);
  return stepped(kDefs[i]) ? std::floor(v + .5) : v;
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
    : lzgui::Backend
#endif
{
  clap_plugin_t clap{};
  const clap_host_t *host = nullptr;
  Engine eng;
  std::atomic<double> value[kNumParams];
  double mod[kNumParams]{}; // audio thread only

  // what holds the sound: notes and the attack button
  bool keyDown[128]{};
  int keysDown = 0;
  std::atomic<unsigned> clicks{0}; // presses in the window; counted, so that a short click is never lost
  unsigned clicksSeen = 0;

  void push(int i) { eng.target[i] = float(sane(i, value[i].load(std::memory_order_relaxed) + mod[i])); }
  void updateHold() { if (!keysDown && value[pAttackKey].load(std::memory_order_relaxed) < .5) eng.release(); }
  void noteOn(int key, double vel) {
    if (key < 0 || key > 127) return;
    if (!keyDown[key]) { keyDown[key] = true; keysDown++; }
    eng.trigger(float(.25 + .75 * std::clamp(vel, 0., 1.)), key - 60);
  }
  void noteOff(int key) { // -1: all
    for (int k = key < 0 ? 0 : key; k <= (key < 0 ? 127 : std::min(key, 127)); k++)
      if (keyDown[k]) { keyDown[k] = false; keysDown--; }
    updateHold();
  }

  // playing = false while the plugin is not processing (parameter flush): values are stored, nothing is triggered
  void event(const clap_event_header_t *h, bool playing) {
    if (h->space_id != CLAP_CORE_EVENT_SPACE_ID) return;
    switch (h->type) {
    case CLAP_EVENT_PARAM_VALUE: {
      auto *e = reinterpret_cast<const clap_event_param_value_t *>(h);
      if (e->param_id >= kNumParams) break;
      const double v = sane(int(e->param_id), e->value), was = value[e->param_id].exchange(v, std::memory_order_relaxed);
      if (playing && e->param_id == pAttackKey) {
        if (v > was) eng.trigger(1, 0);
        else updateHold();
      }
      break;
    }
    case CLAP_EVENT_PARAM_MOD: {
      auto *e = reinterpret_cast<const clap_event_param_mod_t *>(h);
      if (e->param_id < kNumParams && e->amount == e->amount) mod[e->param_id] = e->amount;
      break;
    }
    case CLAP_EVENT_NOTE_ON: {
      auto *e = reinterpret_cast<const clap_event_note_t *>(h);
      if (playing) noteOn(e->key, e->velocity);
      break;
    }
    case CLAP_EVENT_NOTE_OFF:
    case CLAP_EVENT_NOTE_CHOKE:
      noteOff(reinterpret_cast<const clap_event_note_t *>(h)->key);
      break;
    case CLAP_EVENT_MIDI: {
      auto *d = reinterpret_cast<const clap_event_midi_t *>(h)->data;
      const int st = d[0] & 0xF0;
      if (st == 0x90 && d[2]) { if (playing) noteOn(d[1] & 127, d[2] / 127.); }
      else if (st == 0x80 || st == 0x90) noteOff(d[1] & 127);
      else if (st == 0xB0 && (d[1] == 120 || d[1] == 123)) noteOff(-1);
      break;
    }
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
  std::unique_ptr<lzgui::Window> win;
  void queue(uint16_t type, int id, double v = 0) {
    edits.push({type, uint16_t(id), v});
    auto *hp = static_cast<const clap_host_params_t *>(host->get_extension(host, CLAP_EXT_PARAMS));
    if (hp && hp->request_flush) hp->request_flush(host);
  }
  double get(int id) override { return value[id].load(std::memory_order_relaxed); }
  void begin(int id) override { queue(CLAP_EVENT_PARAM_GESTURE_BEGIN, id); }
  void set(int id, double v) override {
    v = sane(id, v);
    if (v == get(id) && id != pAttackKey) return;
    value[id].store(v, std::memory_order_relaxed);
    // a project saved with the button held stays silent when loaded: only a press starts the sound
    if (id == pAttackKey && v > .5) {
      clicks.fetch_add(1, std::memory_order_release);
      if (host->request_process) host->request_process(host);
    }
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
uint32_t portCount(const clap_plugin_t *, bool in) { return in ? 0 : 1; }
bool portGet(const clap_plugin_t *, uint32_t i, bool in, clap_audio_port_info_t *o) {
  if (i || in) return false;
  *o = {};
  o->id = 0;
  snprintf(o->name, sizeof o->name, "Main");
  o->flags = CLAP_AUDIO_PORT_IS_MAIN;
  o->channel_count = 2;
  o->port_type = CLAP_PORT_STEREO;
  o->in_place_pair = CLAP_INVALID_ID;
  return true;
}
const clap_plugin_audio_ports_t extPorts = {portCount, portGet};

uint32_t noteCount(const clap_plugin_t *, bool in) { return in ? 1 : 0; }
bool noteGet(const clap_plugin_t *, uint32_t i, bool in, clap_note_port_info_t *o) {
  if (i || !in) return false;
  *o = {};
  o->id = 0;
  o->supported_dialects = CLAP_NOTE_DIALECT_CLAP | CLAP_NOTE_DIALECT_MIDI;
  o->preferred_dialect = CLAP_NOTE_DIALECT_CLAP;
  snprintf(o->name, sizeof o->name, "Notes");
  return true;
}
const clap_plugin_note_ports_t extNotes = {noteCount, noteGet};

// ---- parameters
uint32_t parCount(const clap_plugin_t *) { return kNumParams; }
bool parInfo(const clap_plugin_t *, uint32_t i, clap_param_info_t *o) {
  if (i >= kNumParams) return false;
  *o = {};
  const Def &d = kDefs[i];
  o->id = i;
  o->flags = CLAP_PARAM_IS_AUTOMATABLE | (stepped(d) ? CLAP_PARAM_IS_STEPPED | (d.fmt == fSync ? CLAP_PARAM_IS_ENUM : 0) : CLAP_PARAM_IS_MODULATABLE);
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
  case fSync: snprintf(b, n, "%s", kSyncNames[int(sane(int(id), v))]); break;
  case fSwitch: snprintf(b, n, "%s", v < .5 ? "Off" : "On"); break;
  case fOct: snprintf(b, n, "%.1f oct", v); break;
  case fHz: snprintf(b, n, v < 100 ? "%.2f Hz" : "%.0f Hz", v); break;
  case fSec: snprintf(b, n, "%.2f s", v); break;
  case fMs: snprintf(b, n, "%.0f ms", v); break;
  case fDb: snprintf(b, n, "%.1f dB", v); break;
  default: snprintf(b, n, "%.1f %%", v);
  }
  return true;
}
bool parFromText(const clap_plugin_t *, clap_id id, const char *t, double *v) {
  if (id >= kNumParams) return false;
  const Def &d = kDefs[id];
  if (d.fmt == fSync)
    for (int i = 0; i < 3; i++) if (!strcmp(t, kSyncNames[i])) { *v = i; return true; }
  if (d.fmt == fSwitch && (!strcmp(t, "On") || !strcmp(t, "Off"))) { *v = t[1] == 'n'; return true; }
  char *end;
  double x = strtod(t, &end);
  if (end == t) return false;
  *v = sane(int(id), x);
  return true;
}
void parFlush(const clap_plugin_t *p, const clap_input_events_t *in, const clap_output_events_t *out) {
  for (uint32_t i = 0, n = in->size(in); i < n; i++) self(p)->event(in->get(in, i), false);
  self(p)->sendEdits(out);
}
const clap_plugin_params_t extParams = {parCount, parInfo, parValue, parText, parFromText, parFlush};

// ---- state: magic, version, count, doubles (little endian; x86-64 only)
std::string packState(const double *v) {
  struct { char magic[4]; uint32_t version, count; } h = {{'L', 'Z', 'S', 'T'}, 1, kNumParams};
  std::string b(reinterpret_cast<char *>(&h), sizeof h);
  b.append(reinterpret_cast<const char *>(v), sizeof(double) * kNumParams);
  return b;
}
bool unpackState(const std::string &b, double *out) {
  if (b.size() < 12 || memcmp(b.data(), "LZST", 4)) return false;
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
    {"Main", {pX, pY, pAttackKey, pSweep, pDecay, pEchoMix, pRevMix, pOutput}},
    {"Stick", {pX, pY, pSpeed, pXRange, pPitch, pYRange, pGlide, pXDecay}},
    {"Laser", {pSweep, pShape, pWave, pCutoff, pReso, pEnvFilter, pKeyTrack, X}},
    {"Envelope", {pAttackKey, pAttack, pOn, pDecay, pXDecay, X, X, X}},
    {"Echo + Reverb", {pEchoTime, pEchoFb, pEchoMix, pEchoSide, pEchoTone, pRevMix, pRevDecay, pOutput}},
    {"Sync", {pSync, pEchoSync, X, X, X, X, X, X}},
    {"Drift", {pDriftPitch, pDriftSpeed, pDriftFilter, pDriftTape, X, X, X, X}},
};
uint32_t rcCount(const clap_plugin_t *) { return uint32_t(sizeof kPages / sizeof kPages[0]); }
bool rcGet(const clap_plugin_t *p, uint32_t i, clap_remote_controls_page_t *o) {
  if (i >= rcCount(p)) return false;
  *o = {};
  snprintf(o->section_name, sizeof o->section_name, "Lazer Stick");
  snprintf(o->page_name, sizeof o->page_name, "%s", kPages[i].name);
  o->page_id = i;
  std::copy(kPages[i].p, kPages[i].p + 8, o->param_ids);
  return true;
}
const clap_plugin_remote_controls_t extRemote = {rcCount, rcGet};

uint32_t tailGet(const clap_plugin_t *p) {
  const float *t = self(p)->eng.target;
  const double fb = t[pEchoFb] * .01, reps = fb > .01 ? 2 - 3 / std::log10(fb) : 2; // repeats until -60 dB
  const double decay = t[pOn] * .001 + t[pDecay] * std::exp2(std::fabs(t[pXDecay]) * .02) * 1.7;
  return uint32_t(std::min(600., decay + t[pEchoTime] * .001 * reps + t[pRevDecay] * 1.5) * self(p)->eng.sr);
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
  static lzgui::Range r[kNumParams];
  for (int i = 0; i < kNumParams; i++) {
    const Def &d = kDefs[i];
    r[i] = {d.min, d.max, d.def, d.fmt == fHz || d.fmt == fSec, d.fmt == fMs};
  }
  self(p)->win = std::make_unique<lzgui::Window>(*self(p), r, module());
  return true;
}
void guDestroy(const clap_plugin_t *p) { self(p)->win.reset(); }
bool guScale(const clap_plugin_t *p, double s) {
  if (!self(p)->win || !(s > .2 && s < 8)) return false;
  self(p)->win->resize(int(lzgui::kWinW * s + .5), int(lzgui::kWinH * s + .5));
  return true;
}
bool guSize(const clap_plugin_t *p, uint32_t *w, uint32_t *h) {
  if (!self(p)->win) return false;
  *w = uint32_t(self(p)->win->w);
  *h = uint32_t(self(p)->win->h);
  return true;
}
bool guCanResize(const clap_plugin_t *) { return true; }
bool guHints(const clap_plugin_t *, clap_gui_resize_hints_t *h) { *h = {true, true, true, 4, 3}; return true; }
bool guAdjust(const clap_plugin_t *, uint32_t *w, uint32_t *h) {
  double s = std::clamp(std::min(*w / double(lzgui::kWinW), *h / double(lzgui::kWinH)), .6, 4.);
  *w = uint32_t(lzgui::kWinW * s + .5);
  *h = uint32_t(lzgui::kWinH * s + .5);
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
  Plugin *s = self(p);
  for (int i = 0; i < kNumParams; i++) s->push(i);
  std::fill(s->keyDown, s->keyDown + 128, false);
  s->keysDown = 0;
  s->eng.reset();
}
void applyTransport(Engine &e, const clap_event_transport_t *t) {
  if (!t) return;
  if ((t->flags & CLAP_TRANSPORT_HAS_TEMPO) && t->tempo > 1) e.tempo = std::clamp(t->tempo, 10., 999.);
  e.playing = (t->flags & CLAP_TRANSPORT_IS_PLAYING) && (t->flags & CLAP_TRANSPORT_HAS_BEATS_TIMELINE);
  if (e.playing) e.beat = double(t->song_pos_beats) / double(CLAP_BEATTIME_FACTOR);
}
clap_process_status plProcess(const clap_plugin_t *p, const clap_process_t *pr) {
#if defined(__SSE2__)
  const unsigned csr = _mm_getcsr();
  _mm_setcsr(csr | 0x8040); // flush denormals
#endif
  Plugin *s = self(p);
  if (pr->transport) applyTransport(s->eng, pr->transport);
  else s->eng.playing = false;
  const unsigned clicks = s->clicks.load(std::memory_order_acquire);
  if (clicks != s->clicksSeen) { s->clicksSeen = clicks; s->eng.trigger(1, 0); }
  s->updateHold(); // the button may have been released in the window
  const uint32_t n = pr->frames_count, ne = pr->in_events ? pr->in_events->size(pr->in_events) : 0;
  auto &ob = pr->audio_outputs[0];
  uint32_t ev = 0, pos = 0;
  do {
    uint32_t next = n;
    while (ev < ne) {
      auto *h = pr->in_events->get(pr->in_events, ev);
      if (h->time > pos) { next = std::min(n, h->time); break; }
      if (h->space_id == CLAP_CORE_EVENT_SPACE_ID && h->type == CLAP_EVENT_TRANSPORT)
        applyTransport(s->eng, reinterpret_cast<const clap_event_transport_t *>(h));
      s->event(h, true);
      ev++;
    }
    for (int i = 0; i < kNumParams; i++) s->push(i);
    if (next > pos)
      s->eng.process(ob.data32[0] + pos, ob.data32[1] + pos, int(next - pos));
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
  if (!strcmp(id, CLAP_EXT_NOTE_PORTS)) return &extNotes;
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

const char *const kFeatures[] = {CLAP_PLUGIN_FEATURE_INSTRUMENT, CLAP_PLUGIN_FEATURE_SYNTHESIZER, CLAP_PLUGIN_FEATURE_STEREO, nullptr};
const clap_plugin_descriptor_t kDesc = {CLAP_VERSION_INIT, "tpop.lazer-stick", "Lazer Stick", "TT-Tools", "", "", "", "0.4.2",
                                        "Falling laser sweeps played with a stick, after a VCS3 patch", kFeatures};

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
  lzgui::GdiPlus::stop();
#endif
}
const void *enFactory(const char *id) { return strcmp(id, CLAP_PLUGIN_FACTORY_ID) ? nullptr : &kFactory; }

} // namespace

extern "C" CLAP_EXPORT const clap_plugin_entry_t clap_entry = {CLAP_VERSION_INIT, enInit, enDeinit, enFactory};
