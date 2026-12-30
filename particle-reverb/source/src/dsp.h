// Particle Reverb - signal path: input > ring buffer > cloud of overlapping grains > diffusion > output,
// and from there through the filters back into the ring buffer. Pitch changes per pass add up in this loop.
#pragma once
#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstdint>
#include <vector>

namespace pr {

constexpr double kPi = 3.14159265358979323846;
constexpr int kChunk = 16;   // control rate in samples
constexpr int kGrains = 32;
constexpr double kOverlap = 10; // grains sounding at the same time, on average

enum Param {
  pMode, pDecay, pGain, pMix, pMono, // the pedal's controls
  pGrain, pScatter, pSwell,
  pDetune, pRise, pChaos,
  pTone, pLowCut,
  pWidth, pOutput, pFreeze,
  kNumParams
};
enum Mode { mStable, mCritical, mHazard };

inline float flush(float x) { return std::fabs(x) < 1e-20f ? 0.f : x; }

struct Ramp { // linear per-sample ramp towards a value set once per chunk
  float v = 0, d = 0;
  void reset(float x) { v = x; d = 0; }
  void to(float x, int n) { d = (x - v) / float(n); }
  float next() { return v += d; }
};

struct OnePole {
  float z = 0;
  float lp(float x, float a) { return z = flush(z + a * (x - z)); }
};

struct Allpass {
  std::vector<float> b;
  size_t i = 0;
  void init(size_t n) { b.assign(std::max<size_t>(1, n), 0.f); i = 0; }
  float process(float x, float g) {
    float d = b[i], y = d - g * x;
    b[i] = flush(x + g * y);
    if (++i == b.size()) i = 0;
    return y;
  }
};

struct Grain {
  bool on = false;
  int src = 0, age = 0, len = 1;
  double pos = 0, rate = 1; // absolute read position in samples
  float gl = 0, gr = 0, semis = 0;
};

struct Engine {
  double sr = 48000;
  float target[kNumParams]{}, cur[kNumParams]{};
  std::vector<float> ring[2];
  int64_t w = 0, mask = 0;
  Grain grain[kGrains];
  double nextIn = 0; // samples until the next grain starts
  uint32_t rng = 1;
  Allpass ap[2][4];
  OnePole lp[2], hp[2], hp2[2];
  Ramp fb, inG, wet, dry, out, mono;
  float lpA = 1, hpA = 0, hold = 0;
  double level = 0, ref = 0; // loop power now and at the moment of freezing
  bool frozen = false;
  float hann[1025];

  // for the window: one entry per grain, written by the audio thread
  struct Dot { std::atomic<float> x{0}, y{0}, a{0}; };
  Dot dot[kGrains];
  std::atomic<float> visPeak[2]{};

  void init(double sampleRate) {
    sr = sampleRate;
    int64_t n = 1;
    while (n < int64_t(sr * 3.2)) n <<= 1;
    for (auto &r : ring) r.assign(size_t(n), 0.f);
    mask = n - 1;
    static const double ms[2][4] = {{4.77, 11.31, 19.73, 7.11}, {5.23, 10.67, 21.19, 7.93}};
    for (int c = 0; c < 2; c++)
      for (int i = 0; i < 4; i++) ap[c][i].init(size_t(sr * ms[c][i] * .001));
    for (int i = 0; i <= 1024; i++) hann[i] = float(.5 - .5 * std::cos(2 * kPi * i / 1024));
    reset();
  }

  void reset() {
    for (int c = 0; c < 2; c++) {
      std::fill(ring[c].begin(), ring[c].end(), 0.f);
      for (auto &a : ap[c]) std::fill(a.b.begin(), a.b.end(), 0.f);
      lp[c] = hp[c] = hp2[c] = OnePole();
    }
    for (auto &g : grain) g = Grain();
    w = mask + 1;
    nextIn = 0;
    rng = 0x2545F491;
    level = ref = 0;
    frozen = false;
    std::copy(target, target + kNumParams, cur);
    update(1);
    for (Ramp *r : {&fb, &inG, &wet, &dry, &out, &mono}) r->reset(r->v + r->d);
  }

  float rnd() { // 0 .. 1
    rng ^= rng << 13; rng ^= rng >> 17; rng ^= rng << 5;
    return float(rng >> 8) * (1.f / 16777216.f);
  }
  float coef(double hz) const { return float(1 - std::exp(-2 * kPi * std::min(hz, sr * .45) / sr)); }
  int mode() const { return int(target[pMode] + .5f); }

  static constexpr double kMinDelay = .015;
  static double decaySeconds(double d) { return .4 * std::pow(50., d * .01); } // 0.4 .. 20 s
  double meanDelay(const float *p) const { // of one pass through the loop, in seconds
    double a = 1 / (1 + 2 * p[pSwell] * .01);
    return kMinDelay + p[pScatter] * .001 / (1 + a) + .043;
  }
  double loopGain(const float *p) const {
    double g = std::pow(10., -3 * meanDelay(p) / decaySeconds(p[pDecay]));
    if (mode() == mHazard) g = std::min(1.06, g * (1 + .12 * p[pDecay] * .01)); // more spill, may feed itself at the top of Decay
    return g;
  }

  void update(int n) {
    const float sm = float(1 - std::exp(-double(n) / (sr * .02)));
    for (int i = 0; i < kNumParams; i++) cur[i] += sm * (target[i] - cur[i]);
    const float *p = cur;
    const bool fr = target[pFreeze] > .5f;
    if (fr && !frozen) ref = level;
    frozen = fr;
    const double g = loopGain(p);
    double loop = g;
    if (fr) loop = ref > 1e-12 ? std::clamp(std::sqrt(ref / std::max(level, 1e-12)), .8, 1.12) : 0; // keeps the level
    fb.to(float(loop), n);
    // longer decays pile up more energy: take some of it back at the input
    inG.to(fr ? 0.f : float(std::pow(std::max(.05, 1 - g * g), .35)), n);
    hold += sm * ((fr ? 1.f : 0.f) - hold); // no loss of treble while frozen
    lpA = coef(p[pTone]);
    // far below 1 / scatter all grains add up in phase and the loop would run away: always cut there
    const double floorHz = std::max(20., 2000. / p[pScatter]);
    hpA = coef(std::max(fr ? 20. : double(p[pLowCut]), floorHz));
    const float m = p[pMix] * .01f;
    wet.to(std::min(1.f, 2 * m) * p[pGain] * .01f * 1.1f, n);
    dry.to(std::min(1.f, 2 * (1 - m)), n);
    out.to(std::pow(10.f, p[pOutput] / 20.f), n);
    mono.to(p[pMono], n);
  }

  void spawn(int at) {
    Grain *g = nullptr;
    for (auto &x : grain) if (!x.on) { g = &x; break; }
    if (!g) return;
    const float *p = target;
    const int md = frozen ? int(mStable) : mode();
    double len = p[pGrain] * .001 * (.75 + .5 * rnd()), cents = p[pDetune] * (2 * rnd() - 1);
    bool back = false;
    if (md == mCritical) cents += .25 * p[pRise];
    if (md == mHazard) {
      cents = 2 * cents + .25 * p[pRise] * (2.5 * rnd() - .5);
      if (rnd() < p[pChaos] * .01f * .6f) { // this grain leaves the pack
        static const float jump[5] = {1200, 1200, 700, -1200, 0};
        int k = int(rnd() * 5);
        cents += jump[k];
        back = k == 4 || rnd() < .25f;
      }
    }
    double r = std::exp2(cents / 1200);
    if (back) r = -r;
    const double a = 1 / (1 + 2 * p[pSwell] * .01), u = std::pow(double(rnd()), a);
    double d = kMinDelay + p[pScatter] * .001 * u;
    if (r > 1) d += (r - 1) * len; // must not overtake the write position
    g->on = true;
    g->age = 0;
    g->len = std::max(32, int(len * sr));
    g->src = rnd() < .5f ? 0 : 1;
    g->rate = r;
    g->pos = double(w + at) - d * sr;
    g->semis = float(cents * .01);
    // the source side stays put at full width, the rest is a random place
    float pan = std::clamp(.5f + (.35f * (g->src ? 1.f : -1.f) + .5f * (2 * rnd() - 1)) * p[pWidth] * .01f, 0.f, 1.f);
    const float norm = float(1 / std::sqrt(kOverlap * 3 / 16));
    g->gl = norm * std::cos(pan * float(kPi) * .5f);
    g->gr = norm * std::sin(pan * float(kPi) * .5f);
    Dot &v = dot[g - grain];
    v.x.store(pan, std::memory_order_relaxed);
    v.y.store(back ? g->semis - 24 : g->semis, std::memory_order_relaxed);
  }

  float play(Grain &g, int from, int n, float *l, float *r) {
    const float *b = ring[g.src].data();
    const float step = 1024.f / float(g.len);
    float pk = 0;
    for (int s = from; s < n; s++) {
      if (g.age >= g.len) { g.on = false; break; }
      float hx = float(g.age) * step;
      int hi = std::min(1023, int(hx));
      float env = hann[hi] + (hx - float(hi)) * (hann[hi + 1] - hann[hi]);
      const int64_t i = int64_t(g.pos); // always positive, w starts one buffer length in
      const float f = float(g.pos - double(i));
      float a = b[(i - 1) & mask], c0 = b[i & mask], c = b[(i + 1) & mask], e = b[(i + 2) & mask];
      float c1 = .5f * (c - a), c2 = a - 2.5f * c0 + 2.f * c - .5f * e, c3 = .5f * (e - a) + 1.5f * (c0 - c);
      float x = (((c3 * f + c2) * f + c1) * f + c0) * env;
      l[s] += x * g.gl;
      r[s] += x * g.gr;
      pk = std::max(pk, std::fabs(x));
      g.pos += g.rate;
      g.age++;
    }
    return pk;
  }

  static float limit(float x) { // transparent below -3 dB, never above 0 dB
    float a = std::fabs(x);
    if (a <= .7f) return x;
    return std::copysign(.7f + .3f * std::tanh((a - .7f) / .3f), x);
  }

  void process(const float *inL, const float *inR, float *outL, float *outR, int n) {
    for (int o = 0; o < n; o += kChunk) {
      int m = std::min(kChunk, n - o);
      update(m);
      chunk(inL + o, inR + o, outL + o, outR + o, m);
    }
  }

  void chunk(const float *inL, const float *inR, float *outL, float *outR, int n) {
    float gs[2][kChunk]{}, pk[2] = {0, 0};
    // the shortest delay is far longer than a chunk, so all grains read finished samples
    for (int k = 0; k < kGrains; k++) {
      Grain &g = grain[k];
      float a = 0;
      if (g.on) a = play(g, 0, n, gs[0], gs[1]);
      dot[k].a.store(g.on ? std::max(a, dot[k].a.load(std::memory_order_relaxed) * .985f) : 0.f, std::memory_order_relaxed);
    }
    while (nextIn < n) {
      int at = std::max(0, int(nextIn));
      bool was[kGrains];
      for (int k = 0; k < kGrains; k++) was[k] = grain[k].on;
      spawn(at);
      for (int k = 0; k < kGrains; k++) if (grain[k].on && !was[k]) play(grain[k], at, n, gs[0], gs[1]);
      nextIn += target[pGrain] * .001 * sr / kOverlap * (.5 + rnd());
    }
    nextIn -= n;
    const float lvA = float(1 / (.4 * sr));
    for (int s = 0; s < n; s++) {
      float x[2] = {gs[0][s], gs[1][s]};
      const float in[2] = {inL[s], inR[s]}, fbk = fb.next(), ig = inG.next();
      for (int c = 0; c < 2; c++) {
        for (auto &a : ap[c]) x[c] = a.process(x[c], .55f);
        float y = lp[c].lp(x[c], lpA);
        y += hold * (x[c] - y);
        y -= hp[c].lp(y, hpA);
        y -= hp2[c].lp(y, hpA);
        ring[c][size_t((w + s) & mask)] = flush(limit(y * fbk) + in[c] * ig);
      }
      level += lvA * (double(x[0]) * x[0] + double(x[1]) * x[1] - level);
      const float mo = mono.next(), mid = (x[0] + x[1]) * .70710678f, wg = wet.next(), dg = dry.next(), og = out.next();
      const float o[2] = {(dg * in[0] + limit(wg * (x[0] + mo * (mid - x[0])))) * og,
                          (dg * in[1] + limit(wg * (x[1] + mo * (mid - x[1])))) * og};
      outL[s] = o[0];
      outR[s] = o[1];
      for (int c = 0; c < 2; c++) pk[c] = std::max(pk[c], std::fabs(o[c]));
    }
    w += n;
    for (int c = 0; c < 2; c++) visPeak[c].store(std::max(pk[c], visPeak[c].load(std::memory_order_relaxed) * .998f), std::memory_order_relaxed);
  }
};
} // namespace pr
