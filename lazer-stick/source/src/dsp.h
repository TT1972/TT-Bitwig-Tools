// Lazer Stick - signal path after the VCS3 patch "Oxygene2 Lazer":
// falling ramp (osc 3) > pitch of a sine (osc 1) > low-pass opened by the envelope > tape echo > reverb
// Stick: X = ramp speed (and decay), Y = pitch
#pragma once
#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstdint>
#include <vector>

namespace lz {

constexpr double kPi = 3.14159265358979323846;
constexpr int kChunk = 16; // control rate in samples

enum Param {
  pX, pY, pAttackKey,                                // stick and attack button
  pSpeed, pXRange, pPitch, pYRange, pGlide,          // centre and reach of the stick
  pSweep, pShape, pWave,
  pAttack, pOn, pDecay, pXDecay,
  pCutoff, pReso, pEnvFilter,
  pEchoTime, pEchoFb, pEchoMix, pEchoSide, pEchoTone,
  pRevMix, pRevDecay,
  pKeyTrack, pOutput,
  pPadPlays,                                         // window: does the pad also trigger?
  pSync, pEchoSync,                                  // since 0.3
  pDriftPitch, pDriftSpeed, pDriftFilter, pDriftTape, // since 0.4
  kNumParams
};

// note values, length in quarter notes
struct Note { const char *name; double beats; bool plain; }; // plain: used by both modes of the laser sync
inline const Note kRampNotes[] = {{"2 bars", 8, true}, {"1 bar", 4, true}, {"1/2", 2, true}, {"1/2T", 4. / 3, false}, {"1/4", 1, true}, {"1/4T", 2. / 3, false},
                                  {"1/8", .5, true}, {"1/8T", 1. / 3, false}, {"1/16", .25, true}, {"1/16T", 1. / 6, false}, {"1/32", .125, true}, {"1/32T", 1. / 12, false}, {"1/64", .0625, true}};
inline const Note kEchoNotes[] = {{"1/1", 4, true}, {"1/2.", 3, true}, {"1/2", 2, true}, {"1/4.", 1.5, true}, {"1/2T", 4. / 3, true}, {"1/4", 1, true}, {"1/8.", .75, true}, {"1/4T", 2. / 3, true},
                                  {"1/8", .5, true}, {"1/16.", .375, true}, {"1/8T", 1. / 3, true}, {"1/16", .25, true}, {"1/16T", 1. / 6, true}, {"1/32", .125, true}};
// the note whose length is closest to the wanted one, by ratio
template <size_t N> const Note &nearest(const Note (&list)[N], double beats, bool all, double longest = 1e9) {
  const Note *best = &list[N - 1];
  double d = 1e9;
  for (const Note &n : list) {
    const double e = std::fabs(std::log2(n.beats / beats));
    if ((all || n.plain) && n.beats <= longest && e < d) { d = e; best = &n; }
  }
  return *best;
}
inline const Note &rampNote(double hz, double tempo, bool triplets) { return nearest(kRampNotes, tempo / 60 / hz, triplets); }
inline const Note &echoNote(double ms, double tempo) { return nearest(kEchoNotes, ms * .001 * tempo / 60, true, 1.5 * tempo / 60); }

inline float flush(float x) { return std::fabs(x) < 1e-20f ? 0.f : x; }
inline float limit(float x) { // straight up to 0.7, then bends softly towards 1
  float a = std::fabs(x);
  return a <= .7f ? x : std::copysign(.7f + .3f * std::tanh((a - .7f) / .3f), x);
}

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

// ramp of osc 3, phase 0..1 -> +1..-1. rise = share of the cycle that goes up: 0 falling, .5 triangle, 1 rising
inline double ramp(double ph, double rise) {
  return ph < 1 - rise ? 1 - 2 * ph / (1 - rise) : -1 + 2 * (ph - (1 - rise)) / rise;
}

// the unrest of analogue parts: a value that wanders slowly around 0, usually within +-2
struct Drift {
  uint32_t rng;
  double v = 0;
  explicit Drift(uint32_t seed) : rng(seed * 2654435761u + 1) {}
  double rnd() { // about normal, spread 1
    double s = 0;
    for (int i = 0; i < 4; i++) { rng ^= rng << 13; rng ^= rng >> 17; rng ^= rng << 5; s += rng / 4294967296. - .5; }
    return s * 1.7320508;
  }
  double wander(double seconds, double tau) {
    v += -v * seconds / tau + std::sqrt(2 * seconds / tau) * rnd();
    return v = std::clamp(v, -2.5, 2.5);
  }
};
inline uint32_t nextSeed() { static std::atomic<uint32_t> n{1}; return n.fetch_add(1); } // every instance drifts on its own

struct Engine {
  double sr = 48000;
  double tempo = 120, beat = 0; // from the host; beat counts on by itself within a block
  bool playing = false;
  float target[kNumParams]{}, cur[kNumParams]{};

  // sound source
  double ph = 0, lfoPh = 0, lfoZ = 1, key = 0;
  // envelope: 0 idle, 1 attack, 2 on, 3 decay
  int stage = 0;
  double env = 0, onLeft = 0;
  bool held = false;
  float vel = 1, velZ = 1;
  float s1 = 0, s2 = 0, s3 = 0; // filter
  // drift: slow wandering, plus a small difference from laser to laser
  Drift dPitch{nextSeed()}, dSpeed{nextSeed()}, dFilter{nextSeed()}, dTape{nextSeed()};
  double eachPitch = 0, eachSpeed = 0, wowPh = 0, flutPh = 0, wow = 0;
  // echo and reverb
  Ring dl;
  OnePole dLp, dHp;
  double dTime = 0;
  Ring line[8];
  Allpass ap[2][3];
  OnePole damp[8];
  double lineLen[8]{}, mot[8]{};
  float lineG[8]{};
  float w0[8]{}; // per-sample gains, see gains()

  void init(double sampleRate) {
    sr = sampleRate;
    dl.init(size_t(sr * 1.6));
    static const double ms[8] = {43.7, 50.9, 57.1, 63.3, 71.9, 79.7, 88.3, 97.1};
    static const double am[2][3] = {{4.77, 3.59, 12.73}, {4.93, 3.41, 12.11}};
    for (int i = 0; i < 8; i++) { lineLen[i] = ms[i] * .001 * sr; line[i].init(size_t(lineLen[i] + sr * .002) + 4); }
    for (int c = 0; c < 2; c++)
      for (int i = 0; i < 3; i++) { ap[c][i].len = std::max<size_t>(1, size_t(sr * am[c][i] * .001)); ap[c][i].r.init(ap[c][i].len); }
    reset();
  }
  void reset() {
    ph = lfoPh = 0; lfoZ = 1; stage = 0; env = 0; held = false; velZ = vel;
    s1 = s2 = s3 = 0;
    dl.clear();
    dLp = dHp = OnePole();
    for (int i = 0; i < 8; i++) { line[i].clear(); damp[i] = OnePole(); mot[i] = i * .125; }
    for (auto &c : ap) for (auto &a : c) a.r.clear();
    std::copy(target, target + kNumParams, cur);
    dTime = target[pEchoTime] * .001 * sr;
    gains(w0);
  }

  void trigger(float v, double semis) {
    vel = v;
    if (stage == 0) { velZ = v; ph = 0; }
    key = semis;
    lfoPh = 0; // every shot starts at the top of the ramp
    stage = 1;
    onLeft = std::max(target[pOn], target[pAttack] > 20 ? 0.f : target[pAttack]) * .001 * sr; // shortest sound, even for a quick click
    held = true;
  }
  void release() { held = false; }
  bool sounding() const { return stage != 0; }

  double stick(int p) const { return cur[p] * .02 - 1; } // -1..1
  double speedHz() const { return std::clamp(double(cur[pSpeed]) * std::exp2(stick(pX) * cur[pXRange]), .02, 200.); }
  double centreHz() const { return cur[pPitch] * std::exp2(stick(pY) * cur[pYRange] + key * cur[pKeyTrack] * .01 / 12); }

  // gains that move linearly within a chunk: dry L, dry R, echo L, echo R, reverb send, reverb out, echo feedback, output
  void gains(float *g) const {
    float side = cur[pEchoSide] * .01f, mix = cur[pEchoMix] * .01f, rv = cur[pRevMix] * .01f;
    float near = std::sqrt((1 + side) * .5f), far = std::sqrt((1 - side) * .5f);
    g[0] = near; g[1] = far;
    g[2] = far * mix; g[3] = near * mix;
    g[4] = rv > 0 ? 1.f : 0.f;
    g[5] = rv * rv * 1.6f;
    g[6] = cur[pEchoFb] * .01f;
    g[7] = std::pow(10.f, cur[pOutput] * .05f);
  }

  void process(float *L, float *R, int n) {
    for (int o = 0; o < n; o += kChunk) chunk(L + o, R + o, std::min(kChunk, n - o));
  }

  void chunk(float *L, float *R, int n) {
    const float sm = float(1 - std::exp(-n / (sr * .015))), gl = target[pGlide] < 1 ? 1.f : float(1 - std::exp(-n / (sr * target[pGlide] * .001 / 2.5)));
    for (int i = 0; i < kNumParams; i++) cur[i] += (i == pX || i == pY ? gl : sm) * (target[i] - cur[i]);
    float g1[8], g[8], gd[8];
    gains(g1);
    for (int i = 0; i < 8; i++) { g[i] = w0[i]; gd[i] = (g1[i] - w0[i]) / float(n); w0[i] = g1[i]; }

    const int sync = int(target[pSync] + .5f);
    const Note &note = rampNote(speedHz(), tempo, sync == 2);
    const double dt = n / sr, amtP = cur[pDriftPitch] * .01, amtS = cur[pDriftSpeed] * .01, amtF = cur[pDriftFilter] * .01, amtT = cur[pDriftTape] * .01;
    const double wP = dPitch.wander(dt, 1.5), wS = dSpeed.wander(dt, .8), wF = dFilter.wander(dt, 2.5), wT = dTape.wander(dt, .5);
    // in sync the tempo stays exact
    const double speed = sync ? tempo / 60 / note.beats : speedHz() * std::exp2(amtS * (.3 * wS + .25 * eachSpeed));
    const double centre0 = centreHz() * std::exp2(amtP * .12 * wP), sweep = cur[pSweep];
    const double rise = std::clamp(cur[pShape] * .01, .0, 1.);
    const double lz = 1 - std::exp(-1 / (sr * .0002)); // the flyback of the ramp takes a moment, as in the original
    const float wave = cur[pWave] * .01f * .85f;
    const double attInc = 1 / (sr * std::max(.0005, target[pAttack] * .001));
    const double dec = std::max(.005, double(cur[pDecay])) * std::exp2(2 * stick(pX) * cur[pXDecay] * .01);
    const double decMul = std::exp(-6.9078 / (dec * sr));
    const double cutBase = std::log2(cur[pCutoff]), envOct = cur[pEnvFilter];
    const float kq = 1.f / (.55f * std::pow(24.f, cur[pReso] * .01f));
    const double echoMs = target[pEchoSync] > .5f ? echoNote(target[pEchoTime], tempo).beats * 60000 / tempo : cur[pEchoTime];
    const double dWant = std::clamp(echoMs * .001 * sr, 2., sr * 1.5);
    const double dSm = 1 - std::exp(-1 / (sr * .12)); // tape machine: time changes bend the pitch
    const float eLp = float(1 - std::exp(-2 * kPi * std::min(double(cur[pEchoTone]), sr * .45) / sr)), eHp = float(1 - std::exp(-2 * kPi * 60 / sr));
    const float rLp = float(1 - std::exp(-2 * kPi * std::min(6500., sr * .45) / sr));
    for (int i = 0; i < 8; i++) lineG[i] = float(std::pow(10., -3 * lineLen[i] / sr / cur[pRevDecay]));
    const double beatInc = tempo / 60 / sr;
    double centre = centre0 * std::exp2(amtP * .1 * eachPitch), lastPh = lfoPh;
    // tape: slow wow, fast flutter and a little chance change the way to the playback head
    wowPh += .55 * dt; wowPh -= std::floor(wowPh);
    flutPh += 7.3 * dt; flutPh -= std::floor(flutPh);
    const double wowTo = amtT * sr * (.004 * std::sin(2 * kPi * wowPh) + .00015 * std::sin(2 * kPi * flutPh) + .0008 * wT), wowInc = (wowTo - wow) / n;
    float pk[2] = {0, 0};

    // the filter follows the envelope once per chunk
    const double fc = std::min(std::exp2(cutBase + amtF * .5 * wF - (1 - std::min(1., env)) * envOct), sr * .42);
    const float G = float(std::tan(kPi * std::max(20., fc) / sr)), a1 = 1.f / (1.f + G * (G + kq)), pA = G / (1 + G);

    for (int s = 0; s < n; s++) {
      for (int i = 0; i < 8; i++) g[i] += gd[i];
      float x = 0;
      if (stage) {
        switch (stage) {
        case 1: env += attInc; if (env >= 1) { env = 1; stage = 2; } [[fallthrough]];
        case 2: if (--onLeft <= 0 && !held) stage = 3; break;
        default: env *= decMul; if (env < 1e-5) { env = 0; stage = 0; }
        }
        if (sync && playing) lfoPh = (beat + s * beatInc) / note.beats; // on the grid of the song
        else lfoPh += speed / sr;
        lfoPh -= std::floor(lfoPh);
        if (lfoPh < lastPh) { eachPitch = dPitch.rnd(); eachSpeed = dSpeed.rnd(); centre = centre0 * std::exp2(amtP * .1 * eachPitch); }
        lastPh = lfoPh;
        lfoZ += lz * (ramp(lfoPh, rise) - lfoZ);
        const double f = std::clamp(centre * std::exp2(lfoZ * sweep * .5), 5., sr * .45);
        ph += f / sr;
        ph -= std::floor(ph);
        // sine plus harmonics; each one fades out before it reaches half the sample rate, so nothing folds back
        const float a = float(2 * kPi * ph), c2 = 2 * std::cos(a);
        float sk = std::sin(a), sp = 0, amp = 1;
        x = sk;
        for (int k = 2; k <= 8; k++) {
          amp *= wave;
          const float room = float((sr * .46 - k * f) / (sr * .08));
          if (amp < .001f || room <= 0) break;
          const float nx = c2 * sk - sp;
          sp = sk; sk = nx;
          x += amp * std::min(1.f, room) * nx;
        }
        velZ += .002f * (vel - velZ);
        x *= .5f * float(env) * velZ;
      }
      // low-pass 18 dB/octave
      const float v1 = a1 * (s1 + G * (x - s2)), v2 = s2 + G * v1;
      s1 = flush(2 * v1 - s1);
      s2 = flush(2 * v2 - s2);
      const float v3 = pA * (v2 - s3);
      x = v3 + s3;
      s3 = flush(x + v3);

      // tape echo: one repeat on the other side, more with feedback
      wow += wowInc;
      dTime += dSm * (dWant - dTime);
      float e = dLp.lp(dl.read(std::max(2., dTime + wow)), eLp);
      e -= dHp.lp(e, eHp);
      const float in = x + g[6] * e;
      dl.push(flush(std::tanh(in * .8f) * 1.25f));

      float l = g[0] * x + g[2] * e, r = g[1] * x + g[3] * e;
      // reverb: diffusers into an 8-line feedback delay network
      float d0 = l * g[4], d1 = r * g[4];
      for (int i = 0; i < 3; i++) { d0 = ap[0][i].process(d0, .62f); d1 = ap[1][i].process(d1, .62f); }
      float y[8], t[8];
      for (int i = 0; i < 8; i++) {
        y[i] = damp[i].lp(line[i].read(lineLen[i] + motNow[i]), rLp) * lineG[i];
        motNow[i] += motInc[i];
      }
      for (int i = 0; i < 4; i++) { t[i] = y[i] + y[i + 4]; t[i + 4] = y[i] - y[i + 4]; }
      for (int k = 0; k < 8; k += 4) {
        float a = t[k] + t[k + 2], b = t[k + 1] + t[k + 3], c = t[k] - t[k + 2], d = t[k + 1] - t[k + 3];
        t[k] = a + b; t[k + 1] = a - b; t[k + 2] = c + d; t[k + 3] = c - d;
      }
      for (int i = 0; i < 8; i++) line[i].push(flush(t[i] * .35355339f + ((i & 1) ? d1 : d0) * .5f));
      l += g[5] * (y[0] - y[2] + y[4] - y[6]);
      r += g[5] * (y[1] - y[3] + y[5] - y[7]);
      L[s] = limit(l * g[7]);
      R[s] = limit(r * g[7]);
      pk[0] = std::max(pk[0], std::fabs(L[s]));
      pk[1] = std::max(pk[1], std::fabs(R[s]));
    }
    for (int i = 0; i < 8; i++) { // slow motion of the reverb lines, +-0.3 ms; the end point is always reached exactly
      mot[i] += (.31 + .07 * i) * n / sr;
      mot[i] -= std::floor(mot[i]);
      const double to = std::sin(2 * kPi * mot[i]) * .0003 * sr;
      motInc[i] = (to - motNow[i]) / kChunk;
    }
    if (playing) beat += n * beatInc;
    visTempo.store(float(tempo), std::memory_order_relaxed);
    const float fall = float(std::exp(-n / (.25 * sr)));
    for (int c = 0; c < 2; c++) visPeak[c].store(std::max(pk[c], visPeak[c].load(std::memory_order_relaxed) * fall), std::memory_order_relaxed);
    visEnv.store(float(env), std::memory_order_relaxed);
    visPhase.store(float(lfoPh), std::memory_order_relaxed);
  }
  double motNow[8]{}, motInc[8]{};

  // for the display (read by the window thread)
  std::atomic<float> visPeak[2]{}, visEnv{0}, visPhase{0}, visTempo{120};
};

} // namespace lz
