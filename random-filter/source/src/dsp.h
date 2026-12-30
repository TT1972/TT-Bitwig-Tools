// Random Filter - every step of a clock draws a new random cutoff for a resonant high-, band- or low-pass
#pragma once
#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstdint>

namespace rf {

constexpr double kPi = 3.14159265358979323846;
constexpr int kChunk = 16; // control rate in samples

enum Param {
  pType, pSync, pSpeed, pBalance, pVolume,
  pCenter, pRange, pReso, pSlope,
  pGlide, pSpread, pLoop, pPattern,
  kNumParams
};
enum { kHigh, kBand, kLow };

struct Note { const char *name; double beats; };
inline const Note kTypes[] = {{"HPF", 0}, {"BPF", 0}, {"LPF", 0}};
inline const Note kSlopes[] = {{"12 dB", 0}, {"24 dB", 0}};
inline const Note kLoops[] = {{"Off", 0}, {"2 steps", 2}, {"3 steps", 3}, {"4 steps", 4}, {"6 steps", 6}, {"8 steps", 8}, {"12 steps", 12}, {"16 steps", 16}, {"32 steps", 32}};
// slow to fast; entry 0 runs freely in Hz
inline const Note kSync[] = {{"Free (Hz)", 0}, {"8 beats", 8}, {"4 beats", 4}, {"3 beats", 3}, {"2 beats", 2}, {"1/4.", 1.5}, {"1/2T", 4. / 3}, {"1/4", 1}, {"1/8.", .75}, {"1/4T", 2. / 3}, {"1/8", .5}, {"1/16.", .375}, {"1/8T", 1. / 3}, {"1/16", .25}, {"1/16T", 1. / 6}, {"1/32", .125}};

inline float flush(float x) { return std::fabs(x) < 1e-20f ? 0.f : x; }

inline float hash01(uint64_t x) {
  x += 0x9E3779B97F4A7C15ull;
  x = (x ^ (x >> 30)) * 0xBF58476D1CE4E5B9ull;
  x = (x ^ (x >> 27)) * 0x94D049BB133111EBull;
  x ^= x >> 31;
  return float(double(x >> 11) / 9007199254740992.0);
}
// random value -1 .. 1 of a step; the loop repeats the first steps of the pattern
inline float draw(int64_t step, int loop, int pattern, int channel) {
  if (loop > 0) step = ((step % loop) + loop) % loop;
  return hash01((uint64_t(step) * 2 + uint64_t(channel)) ^ (uint64_t(pattern) << 48)) * 2 - 1;
}

struct Shape { float k1, k2, gain; }; // damping of both stages, loudness correction
inline Shape shapeOf(int type, bool steep, float reso) {
  if (type == kBand) { // Q 0.8 .. 22 per stage; narrow bands carry less energy
    const float q = .8f * std::pow(27.f, reso);
    return {1 / q, 1 / q, std::sqrt(q / .8f)};
  }
  const float q = .7f * std::pow(20.f, reso); // Q 0.7 .. 14; high resonance lowers the pass band a little
  return {steep ? 1 / .6f : 1 / q, 1 / q, std::pow(q / .7f, -.4f)};
}
// gain at frequency f for cutoff fc (for the display)
inline float response(double f, double fc, int type, bool steep, float reso) {
  const Shape s = shapeOf(type, steep, reso);
  const double w = f / fc, w2 = w * w;
  auto stage = [&](double k) {
    const double num = type == kLow ? 1 : type == kHigh ? w2 : k * w;
    return num / std::sqrt((1 - w2) * (1 - w2) + k * k * w2);
  };
  return float(s.gain * stage(s.k1) * (steep ? stage(s.k2) : 1));
}

struct Ramp { // linear per-sample ramp towards a value set once per chunk
  float v = 0, d = 0;
  void to(float x, int n) { d = (x - v) / float(n); }
  void jump() { v += d; d = 0; }
  float next() { return v += d; }
};

struct Svf { // trapezoidal state variable filter; stays stable while the cutoff jumps
  float s1 = 0, s2 = 0;
  float run(float x, float g, float k, float wh, float wb, float wl) {
    const float a1 = 1.f / (1.f + g * (g + k));
    const float bp = a1 * (s1 + g * (x - s2)), lp = s2 + g * bp;
    s1 = flush(2.f * bp - s1);
    s2 = flush(2.f * lp - s2);
    return wh * (x - k * bp - lp) + wb * k * bp + wl * lp;
  }
};

struct Engine {
  double sr = 48000, tempo = 120, beat = 0, freePos = 0;
  float target[kNumParams]{}, cur[kNumParams]{};
  Svf f1[2], f2[2];
  float oct[2]{};
  Ramp g[2], k1, k2, gain, wt[3], steep, mix, vol;
  bool fresh = true; // first chunk after a reset starts on its values instead of moving there

  void init(double sampleRate) { sr = sampleRate; reset(); }
  void reset() {
    for (int c = 0; c < 2; c++) f1[c] = f2[c] = Svf();
    std::copy(target, target + kNumParams, cur);
    freePos = 0;
    fresh = true;
  }

  void updateChunk(int n) {
    const float sm = float(1. - std::exp(-double(n) / (sr * .015)));
    for (int i = 0; i < kNumParams; i++) cur[i] += sm * (target[i] - cur[i]);
    const int type = int(target[pType] + .5f);
    const bool st = target[pSlope] > .5f;

    // the clock: tied to the song position when synced, so every bounce sounds the same
    const double beats = kSync[int(target[pSync] + .5f)].beats;
    const double pos = beats > 0 ? beat / beats + 1e-9 : freePos;
    const int64_t step = int64_t(std::floor(pos));
    beat += tempo / 60. / sr * n;
    freePos += target[pSpeed] / sr * n;

    const int loop = int(kLoops[int(target[pLoop] + .5f)].beats), pat = int(target[pPattern] + .5f);
    const float a = draw(step, loop, pat, 0), b = draw(step, loop, pat, 1);
    const float want[2] = {a, a + cur[pSpread] * .01f * (b - a)};
    const float glide = fresh || cur[pGlide] < .5f ? 1.f : float(1. - std::exp(-double(n) / (sr * cur[pGlide] * .001 / 2.5)));
    const float mid = std::log2(cur[pCenter]);
    for (int c = 0; c < 2; c++) {
      oct[c] += glide * (want[c] - oct[c]);
      const double hz = std::clamp(double(std::exp2(mid + oct[c] * cur[pRange])), 20., std::min(20000., sr * .45));
      g[c].to(float(std::tan(kPi * hz / sr)), n);
      visHz[c].store(float(hz), std::memory_order_relaxed);
    }
    visStep.store(step, std::memory_order_relaxed);

    // type and slope are faded, the same 15 ms as everything else
    auto fade = [&](Ramp &r, float x) { r.to(fresh ? x : r.v + sm * (x - r.v), n); };
    const Shape s = shapeOf(type, st, cur[pReso] * .01f);
    fade(k1, s.k1);
    fade(k2, s.k2);
    fade(gain, s.gain);
    for (int i = 0; i < 3; i++) fade(wt[i], i == type ? 1.f : 0.f);
    fade(steep, st ? 1.f : 0.f);
    mix.to(cur[pBalance] * .01f, n);
    vol.to(std::pow(10.f, cur[pVolume] / 20.f), n);
    if (fresh) for (Ramp *r : {&g[0], &g[1], &k1, &k2, &gain, &wt[0], &wt[1], &wt[2], &steep, &mix, &vol}) { r->to(r->v + r->d * float(n), 1); r->jump(); }
    fresh = false;
  }

  static float limit(float x) { // transparent below -3 dB, never above 0 dB; filtered signal only
    const float a = std::fabs(x);
    if (a <= .7f) return x;
    return std::copysign(.7f + .3f * std::tanh((a - .7f) / .3f), x);
  }

  void process(const float *inL, const float *inR, float *outL, float *outR, int total) {
    for (int o = 0; o < total; o += kChunk) {
      const int n = std::min(kChunk, total - o);
      updateChunk(n);
      float pk[2] = {0, 0};
      for (int i = o; i < o + n; i++) {
        const float x[2] = {inL[i], inR[i]}, a = k1.next(), b = k2.next(), lv = gain.next();
        const float h = wt[0].next(), m = wt[1].next(), l = wt[2].next(), s = steep.next(), w = mix.next(), v = vol.next();
        float y[2];
        for (int c = 0; c < 2; c++) {
          const float gg = g[c].next(), y1 = f1[c].run(x[c], gg, a, h, m, l), y2 = f2[c].run(y1, gg, b, h, m, l);
          const float wet = limit((y1 + s * (y2 - y1)) * lv);
          y[c] = (x[c] + w * (wet - x[c])) * v;
          pk[c] = std::max(pk[c], std::fabs(y[c]));
        }
        outL[i] = y[0];
        outR[i] = y[1];
      }
      const float fall = float(std::exp(-double(n) / (.25 * sr)));
      for (int c = 0; c < 2; c++) visPeak[c].store(std::max(pk[c], visPeak[c].load(std::memory_order_relaxed) * fall), std::memory_order_relaxed);
    }
  }

  // read by the window thread
  std::atomic<int64_t> visStep{0};
  std::atomic<float> visHz[2]{}, visPeak[2]{};
};

} // namespace rf
