// Shimmering Drop - signal path: tremolo > random band-pass > auto-pan > ping-pong delay > reverb > exciter
#pragma once
#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstdint>
#include <vector>

namespace sd {

constexpr double kPi = 3.14159265358979323846;
constexpr int kChunk = 16; // control rate in samples

enum Param {
  pTremDepth, pTremSync, pTremRate,
  pDropMix, pDropRate, pDropCenter, pDropRange, pDropReso, pDropGlide, pDropSpread,
  pPanAmount, pPanPeriod,
  pDelayTime, pDelayFeedback, pDelayMix, pDelayTone,
  pRevMix, pRevDecay, pRevSize, pRevTone, pRevMotion, pRevShimmer,
  pExcLow, pExcHigh, pMix, pOutput,
  pTail, pDuck,     // since 0.2
  pChaos, pDensity, // since 0.3
  pPing,            // since 0.4
  kNumParams
};

struct Note { const char *name; double beats; };
// Tremolo: entry 0 runs freely in Hz
inline const Note kTremNotes[] = {{"Free (Hz)", 0}, {"1/4", 1}, {"1/8", .5}, {"1/8T", 1. / 3}, {"1/16", .25}, {"1/16T", 1. / 6}, {"1/32", .125}};
inline const Note kDropNotes[] = {{"1/1", 4}, {"1/2", 2}, {"1/4.", 1.5}, {"1/4", 1}, {"1/8.", .75}, {"1/4T", 2. / 3}, {"1/8", .5}, {"1/8T", 1. / 3}, {"1/16", .25}, {"1/16T", 1. / 6}, {"1/32", .125}};
inline const Note kPanNotes[] = {{"1 beat", 1}, {"2 beats", 2}, {"4 beats", 4}, {"8 beats", 8}, {"16 beats", 16}, {"20 beats", 20}, {"32 beats", 32}};
inline const Note kDelayNotes[] = {{"1/16", .25}, {"1/8T", 1. / 3}, {"1/8", .5}, {"1/8.", .75}, {"1/4", 1}, {"1/4.", 1.5}, {"2 beats", 2}, {"3 beats", 3}, {"4 beats", 4}, {"5 beats", 5}, {"6 beats", 6}, {"8 beats", 8}};

inline float flush(float x) { return std::fabs(x) < 1e-20f ? 0.f : x; }

inline float hash01(uint64_t x) {
  x += 0x9E3779B97F4A7C15ull;
  x = (x ^ (x >> 30)) * 0xBF58476D1CE4E5B9ull;
  x = (x ^ (x >> 27)) * 0x94D049BB133111EBull;
  x ^= x >> 31;
  return float(double(x >> 11) / 9007199254740992.0);
}

struct Ramp { // linear per-sample ramp towards a value set once per chunk
  float v = 0, d = 0;
  void reset(float x) { v = x; d = 0; }
  void to(float x, int n) { d = (x - v) / float(n); }
  float next() { return v += d; }
};

struct Ring {
  std::vector<float> b;
  size_t mask = 0, w = 0;
  void init(size_t minLen) {
    size_t n = 1;
    while (n < minLen + 8) n <<= 1;
    b.assign(n, 0.f);
    mask = n - 1;
    w = 0;
  }
  void clear() { std::fill(b.begin(), b.end(), 0.f); }
  void push(float x) { b[w] = x; w = (w + 1) & mask; }
  float at(size_t d) const { return b[(w - d) & mask]; } // d >= 1: 1 = newest
  float read(double d) const {                          // cubic Hermite, d >= 2
    size_t i = size_t(d);
    float f = float(d - double(i));
    float a = at(i - 1), b0 = at(i), c = at(i + 1), e = at(i + 2);
    float c1 = .5f * (c - a), c2 = a - 2.5f * b0 + 2.f * c - .5f * e, c3 = .5f * (e - a) + 1.5f * (b0 - c);
    return ((c3 * f + c2) * f + c1) * f + b0;
  }
};

struct Svf { // trapezoidal state variable filter, band-pass with unity peak gain
  float s1 = 0, s2 = 0;
  float bp(float x, float g, float k) {
    float a1 = 1.f / (1.f + g * (g + k));
    float v1 = a1 * (s1 + g * (x - s2)), v2 = s2 + g * v1;
    s1 = flush(2.f * v1 - s1);
    s2 = flush(2.f * v2 - s2);
    return k * v1;
  }
};

struct OnePole {
  float z = 0;
  float lp(float x, float a) { return z = flush(z + a * (x - z)); }
};

struct Allpass {
  Ring r;
  size_t len = 1;
  float process(float x, float g) {
    float d = r.at(len), y = d - g * x;
    r.push(flush(x + g * y));
    return y;
  }
};

struct Engine {
  double sr = 48000, tempo = 120, beat = 0, tremPhase = 0;
  float target[kNumParams]{}, cur[kNumParams]{};

  Svf f1[2], f2[2];
  float oct[2]{};
  Ring dl[2];
  OnePole dlLp[2], dlHp[2];
  double dNow = 0, dNew = 0;
  float dFade = 1;
  Ring pre;
  Ring pre2;
  Allpass ap[2][4];
  Ring line[8];
  double lineLen[8]{}, lfo[8]{};
  OnePole damp[8], dc[2];
  Ring shift;
  double shiftPos = 0;
  OnePole exLo[2], exHi[2];
  Ramp tremD, dropM, panA, dFb, dWet, dDry, rWet, rDry, shimA, exL, exH, mixW, mixD, outG, revIn, tailA, duckA, pingA;
  float duckEnv = 0, gate = 1, gateTo = 1, gateA = 1;

  void init(double sampleRate) {
    sr = sampleRate;
    for (auto &r : dl) r.init(size_t(sr * kMaxDelay));
    pre.init(size_t(sr * .05));
    pre2.init(size_t(sr * .05));
    static const double apMs[2][4] = {{4.77, 3.59, 12.73, 9.31}, {4.93, 3.41, 12.11, 9.77}};
    for (int c = 0; c < 2; c++)
      for (int i = 0; i < 4; i++) {
        ap[c][i].len = std::max<size_t>(1, size_t(sr * apMs[c][i] * .001));
        ap[c][i].r.init(ap[c][i].len);
      }
    for (auto &l : line) l.init(size_t(sr * .26));
    shift.init(size_t(sr * .2));
    reset();
  }
  static constexpr double kMaxDelay = 12.0;

  void reset() {
    for (int c = 0; c < 2; c++) {
      f1[c] = f2[c] = Svf();
      dl[c].clear();
      dlLp[c] = dlHp[c] = exLo[c] = exHi[c] = dc[c] = OnePole();
      for (auto &a : ap[c]) a.r.clear();
      oct[c] = 0;
    }
    duckEnv = 0;
    gate = 1;
    pre.clear(); pre2.clear(); shift.clear();
    for (int i = 0; i < 8; i++) { line[i].clear(); damp[i] = OnePole(); lfo[i] = i * .125; }
    std::copy(target, target + kNumParams, cur);
    dNow = dNew = 0; dFade = 1; shiftPos = 0; tremPhase = 0;
    updateChunk(1);
    for (Ramp *r : {&tremD, &dropM, &panA, &dFb, &dWet, &dDry, &rWet, &rDry, &shimA, &exL, &exH, &mixW, &mixD, &outG, &revIn, &tailA, &duckA, &pingA})
      r->reset(r->v + r->d);
  }

  float gLP = .5f, gHP = .01f, revLp = .5f, exLoA = .01f, exHiA = .5f, kRes = 1, makeup = 1, glideA = 1, lineG[8]{};
  double tremInc = 0, beatInc = 0, dropBeats = .5, panBeats = 20, tremBeats = 0;
  float g1[2]{};
  float centerOct = 0;

  float lpCoef(double hz) const { return float(1. - std::exp(-2. * kPi * std::min(hz, sr * .45) / sr)); }

  void updateChunk(int n) {
    const float sm = float(1. - std::exp(-double(n) / (sr * .02)));
    for (int i = 0; i < kNumParams; i++) cur[i] += sm * (target[i] - cur[i]);
    const float *p = cur;
    beatInc = tempo / 60. / sr;
    tremBeats = kTremNotes[int(target[pTremSync] + .5f)].beats;
    tremInc = p[pTremRate] / sr;
    dropBeats = kDropNotes[int(target[pDropRate] + .5f)].beats;
    panBeats = kPanNotes[int(target[pPanPeriod] + .5f)].beats;
    tremD.to(p[pTremDepth] * .01f, n);
    dropM.to(p[pDropMix] * .01f, n);
    panA.to(p[pPanAmount] * .01f, n);

    // random band-pass: resonance 0..100 % -> Q 0.8..22 per stage
    float q = .8f * std::pow(27.f, p[pDropReso] * .01f);
    kRes = 1.f / q;
    makeup = std::pow(q / .8f, .6f); // narrow bands carry less energy
    centerOct = std::log2(p[pDropCenter]);
    glideA = p[pDropGlide] < .5f ? 1.f : float(1. - std::exp(-double(kChunk) / (sr * p[pDropGlide] * .001 / 2.5)));

    double want = std::min(kDelayNotes[int(target[pDelayTime] + .5f)].beats * 60. / tempo, kMaxDelay - .01) * sr;
    if (dNow < 2) dNow = dNew = want;
    if (dFade >= 1.f && std::fabs(want - dNow) > .5) { dNew = want; dFade = 0; }
    dFb.to(p[pDelayFeedback] * .01f, n);
    float dm = p[pDelayMix] * .01f;
    dWet.to(std::min(1.f, 2 * dm), n);
    dDry.to(std::min(1.f, 2 * (1 - dm)), n);
    gLP = lpCoef(p[pDelayTone]);
    gHP = lpCoef(70);

    float rm = p[pRevMix] * .01f;
    rWet.to(std::sin(rm * float(kPi) * .5f), n);
    rDry.to(std::cos(rm * float(kPi) * .5f), n);
    static const double ms[8] = {31.71, 37.11, 41.17, 47.93, 53.03, 61.27, 71.89, 83.21};
    double scale = .5 + p[pRevSize] * .02, e = 0; // 0.5 .. 2.5
    for (int i = 0; i < 8; i++) {
      lineLen[i] = ms[i] * .001 * scale * sr;
      lineG[i] = float(std::pow(10., -3. * ms[i] * .001 * scale / p[pRevDecay]));
      e += lineG[i] * lineG[i];
    }
    revIn.to(float(std::sqrt(std::max(1e-6, 1. - e / 8.))), n); // keeps wet level independent of decay
    revLp = lpCoef(p[pRevTone]);
    shimA.to(p[pRevShimmer] * .01f, n);

    exLoA = lpCoef(150);
    exHiA = lpCoef(3500);
    exL.to(std::pow(10.f, p[pExcLow] * .01f * 6.f / 20.f) - 1.f, n);
    exH.to(std::pow(10.f, p[pExcHigh] * .01f * 9.f / 20.f) - 1.f, n);
    float m = p[pMix] * .01f;
    mixW.to(m, n);
    mixD.to(1 - m, n);
    tailA.to(p[pTail] * .01f, n);
    duckA.to(p[pDuck] * .01f, n);
    pingA.to(p[pPing] * .01f, n);
    outG.to(std::pow(10.f, p[pOutput] / 20.f), n);

    // each step draws one value per channel, tied to the song position: every bounce sounds the same
    const float chaos = p[pChaos] * .01f, dens = p[pDensity] * .01f;
    const double pos = beat / dropBeats + 1e-9;
    int64_t step = int64_t(std::floor(pos));
    if (chaos > 0) { // every step starts a little early or late, so drops get uneven lengths
      auto start = [&](int64_t k) { return double(k) + .9 * chaos * (rnd(k, 1) - .5f); };
      if (pos < start(step)) step--;
      else if (pos >= start(step + 1)) step++;
    }
    // density: chance that a step sounds at all; chaos: uneven loudness; rest of the level is made up
    float depth = .8f * chaos, meanPow = dens * (1 - depth + depth * depth / 3);
    float loud = std::min(2.f, 1 / std::sqrt(std::max(.05f, meanPow)));
    gateTo = rnd(step, 2) < dens ? (1 - depth * rnd(step, 3)) * loud : 0.f;
    gateA = float(1 - std::exp(-1 / (.006 * sr)));
    float a = hash01(uint64_t(step) * 2) * 2 - 1, b = hash01(uint64_t(step) * 2 + 1) * 2 - 1;
    float sp = p[pDropSpread] * .01f, rng = p[pDropRange] * .01f * 2.f; // +/- 2 octaves
    float r[2] = {a, a + sp * (b - a)};
    if (step != visLast) { visLast = step; visStep[step & 15].store(0, std::memory_order_relaxed); }
    visBeat.store(beat, std::memory_order_relaxed);
    for (int c = 0; c < 2; c++) {
      oct[c] += glideA * (r[c] * rng - oct[c]);
      double hz = std::clamp(double(std::exp2(centerOct + oct[c])), 30., sr * .42);
      g1[c] = float(std::tan(kPi * hz / sr));
    }
  }

  static float rnd(int64_t k, uint64_t tag) { return hash01(uint64_t(k) ^ (tag << 56)); }
  static float wander(double t) { // smooth noise, -1 .. 1
    double i = std::floor(t);
    float f = float(t - i), a = rnd(int64_t(i), 4), b = rnd(int64_t(i) + 1, 4);
    f = f * f * (3 - 2 * f);
    return 2 * (a + f * (b - a)) - 1;
  }
  static float limit(float x) { // transparent below -3 dB, never above 0 dB
    float a = std::fabs(x);
    if (a <= .7f) return x;
    return std::copysign(.7f + .3f * std::tanh((a - .7f) / .3f), x);
  }

  void process(const float *inL, const float *inR, float *outL, float *outR, int n) {
    for (int o = 0; o < n; o += kChunk) {
      int m = std::min(kChunk, n - o);
      updateChunk(m);
      chunk(inL + o, inR + o, outL + o, outR + o, m);
    }
  }

  void chunk(const float *inL, const float *inR, float *outL, float *outR, int n) {
    const double lfoInc[8] = {.11 / sr, .17 / sr, .23 / sr, .31 / sr, .37 / sr, .43 / sr, .53 / sr, .61 / sr};
    const double modDepth = cur[pRevMotion] * .01 * .0009 * sr;
    double off[8];
    for (int i = 0; i < 8; i++) {
      lfo[i] += lfoInc[i] * n;
      lfo[i] -= std::floor(lfo[i]);
      off[i] = lineLen[i] + modDepth * (1 + std::sin(2 * kPi * lfo[i]));
      if (offPrev[i] == 0) offPrev[i] = off[i];
    }
    const double win = .085 * sr;
    const float duckAtt = float(1 - std::exp(-1 / (.008 * sr))), duckRel = float(1 - std::exp(-1 / (.35 * sr)));
    const double tremShift = cur[pChaos] * .01 * .9 * wander(beat * 1.7); // tremolo speeds up and slows down
    if (shiftWas > 9) shiftWas = tremShift;
    float stepPk = 0, pk[2] = {0, 0};
    for (int s = 0; s < n; s++) {
      const float dry[2] = {inL[s], inR[s]};
      float x[2] = {dry[0], dry[1]};

      // 1 tremolo
      double ph = tremBeats > 0 ? beat / tremBeats : tremPhase;
      ph += shiftWas + (tremShift - shiftWas) * (double(s + 1) / n);
      ph -= std::floor(ph);
      float tri = float(ph < .5 ? 1 - 2 * ph : 2 * ph - 1); // 1 at the beat, 0 half way
      tri = tri * tri * (3 - 2 * tri);
      float tg = 1 - tremD.next() * (1 - tri);
      tremPhase += tremInc;
      if (tremPhase >= 1) tremPhase -= 1;

      // 2 random band-pass
      float dm = dropM.next();
      for (int c = 0; c < 2; c++) {
        x[c] *= tg;
        float w = f2[c].bp(f1[c].bp(x[c], g1[c], kRes), g1[c], kRes) * makeup;
        x[c] += dm * (w - x[c]);
      }

      // 3 auto-pan (balance, equal power, unity in the centre)
      float pos = panA.next() * float(std::sin(2 * kPi * beat / panBeats));
      float ang = (pos + 1) * float(kPi) * .25f;
      x[0] *= std::cos(ang) * 1.41421356f;
      x[1] *= std::sin(ang) * 1.41421356f;
      beat += beatInc;

      // 4 delay
      // tail: the played signal itself stays clean, the drops only feed delay and reverb
      float tl = tailA.next();
      const float direct[2] = {x[0] + tl * (dry[0] - x[0]), x[1] + tl * (dry[1] - x[1])};
      // duck: echoes and reverb step back while something is played and rise when it stops
      float lv = std::max(std::fabs(dry[0]), std::fabs(dry[1]));
      duckEnv = flush(duckEnv + (lv > duckEnv ? duckAtt : duckRel) * (lv - duckEnv));
      gate += gateA * (gateTo - gate); // only what feeds delay and reverb
      x[0] *= gate;
      x[1] *= gate;
      stepPk = std::max(stepPk, std::fabs(x[0] + x[1]));
      float dk = 1 - duckA.next() * duckEnv / (duckEnv + .02f);

      float r0 = dl[0].read(std::max(2., dNow)), r1 = dl[1].read(std::max(2., dNow));
      if (dFade < 1.f) {
        r0 += dFade * (dl[0].read(std::max(2., dNew)) - r0);
        r1 += dFade * (dl[1].read(std::max(2., dNew)) - r1);
        dFade += float(1. / (.05 * sr));
        if (dFade >= 1.f) { dFade = 1; dNow = dNew; }
      }
      r0 = dlLp[0].lp(r0, gLP); r0 -= dlHp[0].lp(r0, gHP);
      r1 = dlLp[1].lp(r1, gLP); r1 -= dlHp[1].lp(r1, gHP);
      float fb = dFb.next();
      // ping-pong at 1; at 0 both sides repeat on their own, which keeps the pattern in place
      float pp = pingA.next(), st = 1 - pp;
      dl[0].push(flush(pp * (.5f * (x[0] + x[1]) + fb * r1) + st * (x[0] + fb * r0)));
      dl[1].push(flush(pp * r0 + st * (x[1] + fb * r1)));
      float dw = dWet.next(), dd = dDry.next();
      x[0] = dd * x[0] + dw * r0 * 1.2f;
      x[1] = dd * x[1] + dw * r1 * 1.2f;

      // 5 reverb: diffusers into an 8-line feedback delay network with slow pitch motion
      float in = revIn.next(), sh = shimA.next();
      pre.push(x[0]); pre2.push(x[1]);
      size_t pd = size_t(sr * .02);
      // shimmer: octave-up copy of the reverb input (two crossfading heads); outside the feedback loop, so it cannot run away
      shift.push(.5f * (x[0] + x[1]));
      shiftPos += 1. / win;
      if (shiftPos >= 1) shiftPos -= 1;
      double p2 = shiftPos < .5 ? shiftPos + .5 : shiftPos - .5;
      float h1 = float(std::sin(kPi * shiftPos)), h2 = float(std::sin(kPi * p2));
      float oc = sh * (h1 * h1 * shift.read(3 + win * (1 - shiftPos)) + h2 * h2 * shift.read(3 + win * (1 - p2)));
      float d0 = pre.at(pd) + oc, d1 = pre2.at(pd) + oc;
      for (int i = 0; i < 4; i++) { d0 = ap[0][i].process(d0, .62f); d1 = ap[1][i].process(d1, .62f); }
      float y[8], frac = float(s + 1) / float(n);
      for (int i = 0; i < 8; i++) {
        double d = offPrev[i] + (off[i] - offPrev[i]) * frac;
        y[i] = damp[i].lp(line[i].read(d), revLp) * lineG[i];
      }
      float wl = .5f * (y[0] - y[2] + y[4] - y[6]), wr = .5f * (y[1] - y[3] + y[5] - y[7]);
      float t[8];
      for (int i = 0; i < 4; i++) { t[i] = y[i] + y[i + 4]; t[i + 4] = y[i] - y[i + 4]; }
      for (int k = 0; k < 8; k += 4) {
        float a = t[k] + t[k + 2], b = t[k + 1] + t[k + 3], c = t[k] - t[k + 2], e = t[k + 1] - t[k + 3];
        t[k] = a + b; t[k + 1] = a - b; t[k + 2] = c + e; t[k + 3] = c - e;
      }
      for (int i = 0; i < 8; i++)
        line[i].push(flush(t[i] * .35355339f + ((i & 1) ? d1 : d0) * in * .7f));

      float rw = rWet.next(), rd = rDry.next();
      x[0] = rd * (dd * direct[0] + dk * dw * r0 * 1.2f) + dk * rw * wl * 2.2f;
      x[1] = rd * (dd * direct[1] + dk * dw * r1 * 1.2f) + dk * rw * wr * 2.2f;

      // 6 exciter: low shelf, high shelf with a little saturation
      float el = exL.next(), eh = exH.next(), mw = mixW.next(), md = mixD.next(), og = outG.next();
      for (int c = 0; c < 2; c++) {
        float lo = exLo[c].lp(x[c], exLoA), hi = x[c] - exHi[c].lp(x[c], exHiA);
        x[c] += el * lo + eh * std::tanh(1.5f * hi) * (1.f / 1.5f);
        x[c] = limit((md * dry[c] + mw * x[c]) * og);
      }
      for (int c = 0; c < 2; c++) pk[c] = std::max(pk[c], std::fabs(x[c]));
      outL[s] = x[0];
      outR[s] = x[1];
    }
    std::copy(off, off + 8, offPrev);
    shiftWas = tremShift;
    auto &vs = visStep[visLast & 15];
    vs.store(std::max(vs.load(std::memory_order_relaxed), stepPk), std::memory_order_relaxed);
    const float fall = float(std::exp(-double(n) / (.25 * sr)));
    for (int c = 0; c < 2; c++) visPeak[c].store(std::max(pk[c], visPeak[c].load(std::memory_order_relaxed) * fall), std::memory_order_relaxed);
  }
  double offPrev[8]{}, shiftWas = 10;

  // for the display: loudness of each of the last 16 steps and output peaks (read by the window thread)
  std::atomic<double> visBeat{0};
  std::atomic<float> visStep[16]{}, visPeak[2]{};
  int64_t visLast = -1;
};

} // namespace sd
