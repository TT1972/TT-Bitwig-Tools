// Window for Windows with two designs: "Studio 1974" (faders, screen) and "Synthi" (knobs, joystick). Drawn with GDI+ on a 960 x 720 grid, freely scalable.
#pragma once
#include <algorithm>
using std::max;
using std::min;
#define WIN32_LEAN_AND_MEAN
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <windowsx.h>
#include <objidl.h>
#include <gdiplus.h>
#include <memory>
#include <string>
#include <vector>
#include "fonts.h"
#include "user_presets.h"

namespace lzgui {
using namespace Gdiplus;

struct Backend { // what the window needs from the plugin; all calls happen on the main thread
  virtual ~Backend() = default;
  virtual double get(int id) = 0;                 // plain value
  virtual void begin(int id) = 0;                 // gesture start
  virtual void set(int id, double v) = 0;
  virtual void end(int id) = 0;
  virtual void text(int id, double v, char *b, int n) = 0;
  virtual const char *name(int id) = 0;
  virtual int presetCount() = 0;
  virtual const char *presetName(int which) = 0;
  virtual double preset(int which, int id) = 0;
  virtual std::string pack(const double *v) = 0;  // all values <-> file content
  virtual bool unpack(const std::string &b, double *v) = 0;
  virtual lz::Engine &engine() = 0;
};

// GDI+ runs from the first window until the host unloads the plugin, not per window: the header keeps the object
// behind StringFormat::GenericTypographic() for good, and after a restart of GDI+ it would point to freed memory.
// That crashed the second opening of the window on Windows (fixed in 0.4.1).
struct GdiPlus {
  static ULONG_PTR &token() { static ULONG_PTR t = 0; return t; }
  static void start() {
    GdiplusStartupInput in;
    if (!token()) GdiplusStartup(&token(), &in, nullptr);
  }
  static void stop() {
    if (!token()) return;
    _GdipStringFormatCachedGenericTypographic = nullptr; // fetched again after the next start
    GdiplusShutdown(token());
    token() = 0;
  }
};

struct Slot { int id; const char *label; };
struct Section { const char *name; unsigned color; bool dark; int n; Slot s[9]; };
static const Section kSections[] = {
    {"Stick", 0xD9482B, false, 5, {{lz::pSpeed, "Speed"}, {lz::pXRange, "X Rng"}, {lz::pPitch, "Pitch"}, {lz::pYRange, "Y Rng"}, {lz::pGlide, "Glide"}}},
    {"Laser", 0xE79A1F, false, 3, {{lz::pSweep, "Sweep"}, {lz::pShape, "Shape"}, {lz::pWave, "Wave"}}},
    {"Envelope", 0xF0CF3A, true, 4, {{lz::pAttack, "Attack"}, {lz::pOn, "On"}, {lz::pDecay, "Decay"}, {lz::pXDecay, "X>Dec"}}},
    {"Filter", 0x3F8F86, false, 3, {{lz::pCutoff, "Cutoff"}, {lz::pReso, "Reso"}, {lz::pEnvFilter, "Env"}}},
    {"Echo", 0x2F5FA0, false, 5, {{lz::pEchoTime, "Time"}, {lz::pEchoFb, "Fdbk"}, {lz::pEchoMix, "Mix"}, {lz::pEchoSide, "Side"}, {lz::pEchoTone, "Tone"}}},
    {"Reverb", 0x8A3F6B, false, 2, {{lz::pRevMix, "Mix"}, {lz::pRevDecay, "Decay"}}},
    {"Drift", 0x6E7F3A, false, 4, {{lz::pDriftPitch, "Pitch"}, {lz::pDriftSpeed, "Speed"}, {lz::pDriftFilter, "Filt"}, {lz::pDriftTape, "Tape"}}},
    {"Output", 0x33312D, false, 2, {{lz::pKeyTrack, "Keys"}, {lz::pOutput, "Level"}}},
};
constexpr int kWinW = 960, kWinH = 720;
constexpr float kW = kWinW, kH = kWinH, kSlotW = 29.5f, kGap = 5.f, kTop = 448, kLen = 190;
constexpr float kPadX = 58, kPadY = 40, kPadW = 520, kPadH = 330;    // stick
constexpr float kRight = 612, kBtnX = 672, kBtnY = 186, kBtnR = 46;  // attack button
constexpr float kSwX = 766, kSwY[2] = {146, 196};                    // switches: hold, pad plays
constexpr float kMeterY = 278;
// ---- second design: modules with knobs after the front panel of the early 1970s matrix synthesizers
struct Knob { int id; const char *label; float x, y, r; };
struct Module { const char *name; float x, y, w, h; int n; Knob k[5]; };
static const Module kModules[] = {
    {"OSCILLATOR", 48, 26, 270, 162, 3, {{lz::pPitch, "PITCH", 100, 122, 27}, {lz::pWave, "WAVE", 189, 122, 20}, {lz::pKeyTrack, "KEYS", 270, 122, 20}}},
    {"RAMP OSCILLATOR", 326, 26, 270, 162, 3, {{lz::pSpeed, "SPEED", 378, 122, 27}, {lz::pSweep, "SWEEP", 467, 122, 20}, {lz::pShape, "SHAPE", 548, 122, 20}}},
    {"FILTER", 48, 196, 236, 162, 3, {{lz::pCutoff, "CUTOFF", 94, 292, 27}, {lz::pReso, "RESPONSE", 173, 292, 19}, {lz::pEnvFilter, "ENV", 247, 292, 19}}},
    {"ENVELOPE SHAPER", 292, 196, 304, 162, 4, {{lz::pAttack, "ATTACK", 331, 292, 19}, {lz::pOn, "ON", 406, 292, 19}, {lz::pDecay, "DECAY", 481, 292, 19}, {lz::pXDecay, "X > DECAY", 556, 292, 19}}},
    {"TAPE ECHO", 48, 366, 366, 162, 5, {{lz::pEchoTime, "TIME", 86, 462, 19}, {lz::pEchoFb, "FEEDBACK", 158, 462, 19}, {lz::pEchoMix, "MIX", 231, 462, 19}, {lz::pEchoSide, "SIDE", 304, 462, 19}, {lz::pEchoTone, "TONE", 376, 462, 19}}},
    {"REVERBERATION", 422, 366, 174, 162, 2, {{lz::pRevMix, "MIX", 466, 462, 20}, {lz::pRevDecay, "DECAY", 551, 462, 20}}},
    {"OUTPUT", 48, 536, 112, 162, 1, {{lz::pOutput, "LEVEL", 104, 632, 27}}},
    {"DRIFT", 168, 536, 284, 162, 4, {{lz::pDriftPitch, "PITCH", 206, 632, 17}, {lz::pDriftSpeed, "SPEED", 275, 632, 17}, {lz::pDriftFilter, "FILTER", 344, 632, 17}, {lz::pDriftTape, "TAPE", 413, 632, 17}}},
    {"STICK", 604, 126, 308, 132, 3, {{lz::pXRange, "X RANGE", 704, 199, 19}, {lz::pYRange, "Y RANGE", 786, 199, 19}, {lz::pGlide, "GLIDE", 868, 199, 19}}},
};
// where things are; the drawing of the first design uses the constants above directly
struct Places { float padX, padY, padW, padH, btnX, btnY, btnR, meterX, meterY, meterDx, meterDy, meterS; RectF sw[2], sync[2]; };
static const Places kPlaces[2] = {
    {kPadX, kPadY, kPadW, kPadH, kBtnX, kBtnY, kBtnR, kRight + 16, kMeterY, 140, 0, 1, {RectF(kSwX, kSwY[0] - 4, 140, 32), RectF(kSwX, kSwY[1] - 4, 140, 32)}, {RectF(kRight, 247, 144, 24), RectF(kSwX, 247, 144, 24)}},
    {622, 266, 272, 272, 662, 632, 26, 471, 540, 0, 81, .87f, {RectF(728, 580, 76, 110), RectF(822, 580, 80, 110)}, {RectF(476, 33, 82, 22), RectF(332, 373, 74, 22)}},
};
constexpr float kDesX = 836, kDesY = 34, kDesW = 74, kDesH = 24; // button that changes the design

// built-in presets leave the sync as it is, own presets store it
inline bool isSync(int id) { return id == lz::pSync || id == lz::pEchoSync; }
// not part of a preset: the button, the pad switch; the stick position is, but moving it does not count as an edit
inline bool presetSkips(int id) { return id == lz::pAttackKey || id == lz::pPadPlays; }
inline bool presetIgnores(int id) { return presetSkips(id) || id == lz::pX || id == lz::pY; }

struct Range { double lo, hi, def; bool log, cube; };

class Window {
public:
  Window(Backend &b, const Range *r, HINSTANCE inst) : be(b), rng(r), hinst(inst) {
    GdiPlus::start();
    fonts = std::make_unique<PrivateFontCollection>();
    fonts->AddMemoryFont(kFontMedium, sizeof kFontMedium);
    fonts->AddMemoryFont(kFontSemi, sizeof kFontSemi);
    fonts->AddMemoryFont(kFontBold, sizeof kFontBold);
    static const wchar_t *const names[3] = {L"SDrop Medium", L"SDrop Semi", L"SDrop Bold"};
    for (int i = 0; i < 3; i++) {
      fam[i] = std::make_unique<FontFamily>(names[i], fonts.get());
      if (!fam[i]->IsAvailable()) fam[i] = std::make_unique<FontFamily>(L"Arial Narrow");
      if (!fam[i]->IsAvailable()) fam[i] = std::make_unique<FontFamily>(L"Arial");
    }
    swprintf(cls, 64, L"LazerStick_%p", static_cast<void *>(this));
    WNDCLASSEXW wc{};
    wc.cbSize = sizeof wc;
    wc.style = CS_DBLCLKS | CS_OWNDC;
    wc.lpfnWndProc = proc;
    wc.hInstance = hinst;
    wc.hCursor = LoadCursorW(nullptr, reinterpret_cast<LPCWSTR>(IDC_ARROW));
    wc.lpszClassName = cls;
    RegisterClassExW(&wc);
    float x = 48;
    int k = 0;
    for (auto &s : kSections) {
      for (int i = 0; i < s.n; i++) { slotX[k] = x + i * kSlotW + kSlotW / 2 - 1.5f; slotId[k] = s.s[i].id; slotSec[k++] = &s; }
      x += s.n * kSlotW + kGap;
    }
    nSlots = k;
    for (auto &m : kModules) for (int i = 0; i < m.n; i++) knobs[nKnobs++] = m.k[i];
    const std::wstring ini = settingsFile();
    skin = !ini.empty() && GetPrivateProfileIntW(L"window", L"design", 0, ini.c_str()) == 1;
    loadList();
  }
  ~Window() {
    if (hwnd) { endDrag(); endPress(); stopNaming(false); KillTimer(hwnd, 1); DestroyWindow(hwnd); }
    UnregisterClassW(cls, hinst);
    freeBack();
    for (auto &f : fam) f.reset();
    fonts.reset();
  }
  bool attach(HWND parent) {
    hwnd = CreateWindowExW(0, cls, L"Lazer Stick", WS_CHILD | WS_CLIPSIBLINGS | WS_CLIPCHILDREN, 0, 0, w, h, parent, nullptr, hinst, this);
    return hwnd != nullptr;
  }
  void show(bool on) {
    if (!hwnd) return;
    if (!on) { endDrag(); endPress(); closeMenu(); stopNaming(false); }
    ShowWindow(hwnd, on ? SW_SHOWNA : SW_HIDE);
    if (on) SetTimer(hwnd, 1, 33, nullptr); else KillTimer(hwnd, 1);
  }
  void resize(int nw, int nh) {
    w = nw; h = nh;
    if (hwnd) SetWindowPos(hwnd, nullptr, 0, 0, w, h, SWP_NOMOVE | SWP_NOZORDER | SWP_NOACTIVATE);
    placeEdit();
  }
  int w = int(kW), h = int(kH);

private:
  Backend &be;
  const Range *rng;
  HINSTANCE hinst;
  HWND hwnd = nullptr;
  wchar_t cls[64];
  std::unique_ptr<PrivateFontCollection> fonts;
  std::unique_ptr<FontFamily> fam[3];
  HDC memDc = nullptr, panelDc = nullptr; // panelDc: everything that never moves
  HBITMAP memBmp = nullptr, panelBmp = nullptr;
  HGDIOBJ oldBmp = nullptr, oldPanel = nullptr;
  int bw = 0, bh = 0;
  int skin = 0, nKnobs = 0; // design; it belongs to the user, not to the project
  Knob knobs[32]{};
  const Places &at() const { return kPlaces[skin]; }
  float slotX[32]{};
  int slotId[32]{}, nSlots = 0, hover = -1, drag = -1;
  const Section *slotSec[32]{};
  float dragY = 0;
  double dragN = 0;
  float needle[2]{};
  int wheelRest = 0;
  ULONGLONG nextPaint = 0;

  static Color rgb(unsigned c, int a = 255) { return Color(BYTE(a), BYTE(c >> 16), BYTE(c >> 8), BYTE(c)); }
  float scale() const { return min(float(w) / kW, float(h) / kH); }

  // ---- fader position 0..1 <-> value
  double toNorm(int id, double v) const {
    const Range &r = rng[id];
    if (r.log) return std::log(v / r.lo) / std::log(r.hi / r.lo);
    double n = (v - r.lo) / (r.hi - r.lo);
    return r.cube ? std::cbrt(n) : n;
  }
  double fromNorm(int id, double n) const {
    const Range &r = rng[id];
    n = std::clamp(n, 0., 1.);
    if (r.log) return r.lo * std::pow(r.hi / r.lo, n);
    if (r.cube) n = n * n * n;
    return r.lo + n * (r.hi - r.lo);
  }

  // ---- drawing helpers
  static void roundPath(GraphicsPath &p, float x, float y, float ww, float hh, float r) {
    float d = min(2 * r, min(ww, hh));
    p.AddArc(x, y, d, d, 180, 90);
    p.AddArc(x + ww - d, y, d, d, 270, 90);
    p.AddArc(x + ww - d, y + hh - d, d, d, 0, 90);
    p.AddArc(x, y + hh - d, d, d, 90, 90);
    p.CloseFigure();
  }
  static void round(Graphics &g, float x, float y, float ww, float hh, float r, const Brush &b) {
    GraphicsPath p;
    roundPath(p, x, y, ww, hh, r);
    g.FillPath(&b, &p);
  }
  static void round(Graphics &g, float x, float y, float ww, float hh, float r, Color c) { SolidBrush b(c); round(g, x, y, ww, hh, r, b); }
  static void line(Graphics &g, float x1, float y1, float x2, float y2, Color c, float t = 1) { Pen p(c, t); g.DrawLine(&p, x1, y1, x2, y2); }
  static void circle(Graphics &g, float x, float y, float r, Color c) { SolidBrush b(c); g.FillEllipse(&b, x - r, y - r, 2 * r, 2 * r); }
  // text by baseline; align 0 left, 1 centre
  void text(Graphics &g, const char *s, float x, float base, float size, Color c, int align, int weight) {
    wchar_t t[96];
    int n = 0;
    for (; s[n] && n < 95; n++) t[n] = wchar_t(static_cast<unsigned char>(s[n]));
    t[n] = 0;
    const FontFamily &f = *fam[weight];
    Font font(&f, size, FontStyleRegular, UnitPixel);
    StringFormat sf(StringFormat::GenericTypographic());
    sf.SetAlignment(align ? StringAlignmentCenter : StringAlignmentNear);
    sf.SetFormatFlags(sf.GetFormatFlags() | StringFormatFlagsNoWrap | StringFormatFlagsNoClip);
    float asc = size * f.GetCellAscent(FontStyleRegular) / max<int>(1, f.GetEmHeight(FontStyleRegular));
    SolidBrush b(c);
    g.DrawString(t, n, &font, PointF(x, base - asc), &sf, &b);
  }
  static void quality(Graphics &g, float s) {
    g.SetSmoothingMode(SmoothingModeAntiAlias);
    g.SetPixelOffsetMode(PixelOffsetModeHalf);
    g.SetTextRenderingHint(TextRenderingHintAntiAlias);
    g.ScaleTransform(s, s);
  }

  GraphicsState toMeter(Graphics &g, int i) const { // origin and scale of one meter
    const GraphicsState st = g.Save();
    g.TranslateTransform(at().meterX + i * at().meterDx, at().meterY + i * at().meterDy);
    g.ScaleTransform(at().meterS, at().meterS);
    return st;
  }
  void drawMeterFaces(Graphics &g) {
    for (int i = 0; i < 2; i++) {
      const float x = 0, y = 0;
      const GraphicsState st = toMeter(g, i);
      round(g, x, y, 128, 84, 6, rgb(0x24221F));
      LinearGradientBrush face(PointF(0, y), PointF(0, y + 84), rgb(0xFFF3CF), rgb(0xF5DD9C));
      round(g, x + 5, y + 5, 118, 74, 3, face);
      g.SetClip(RectF(x + 5, y + 5, 118, 74));
      Pen ink(rgb(0x23211E), 1.6f), red(rgb(0xD23B22), 4);
      g.DrawArc(&ink, x + 2, y + 30, 124.f, 124.f, 216.f, 86.4f);
      g.DrawArc(&red, x + 2, y + 30, 124.f, 124.f, 302.4f, 21.6f);
      for (int k = 0; k <= 8; k++) {
        float a = float(-lz::kPi * (.8 - k * .075));
        line(g, x + 64 + std::cos(a) * 62, y + 92 + std::sin(a) * 62, x + 64 + std::cos(a) * 69, y + 92 + std::sin(a) * 69, rgb(0x23211E), 1.4f);
      }
      g.ResetClip();
      text(g, i ? "R" : "L", x + 16, y + 26, 16, rgb(0x23211E), 0, 2);
      g.Restore(st);
    }
  }
  void drawPanel(Graphics &g) {
    if (skin) return drawPanel2(g);
    SolidBrush wood(rgb(0x3A1F12));
    g.FillRectangle(&wood, -200.f, -200.f, 1400.f, 1200.f);
    for (int i = 0; i < 72; i++) {
      SolidBrush b(rgb(i % 3 ? 0x4B2A18 : 0x2C160C));
      g.FillRectangle(&b, 0.f, i * 10 + 3 * std::sin(float(i)), 20.f, 2.2f);
      g.FillRectangle(&b, 940.f, i * 10 + 3 * std::cos(float(i)), 20.f, 2.2f);
    }
    LinearGradientBrush metal(PointF(0, -1), PointF(0, 721), rgb(0xDCDAD2), rgb(0xB2B0A6));
    g.FillRectangle(&metal, 20.f, 0.f, 920.f, 720.f);
    for (int i = 0; i < 180; i++) line(g, 20, i * 4 + .5f, 940, i * 4 + .5f, i % 2 ? rgb(0xFFFFFF, 22) : rgb(0, 10));
    const float sc[4][2] = {{36, 16}, {924, 16}, {36, 704}, {924, 704}};
    for (auto &p : sc) {
      circle(g, p[0], p[1], 7, rgb(0x8D8B83));
      circle(g, p[0] - .7f, p[1] - .7f, 6, rgb(0xE8E6DE));
      line(g, p[0] - 4, p[1] + 3, p[0] + 4, p[1] - 3, rgb(0x5E5C55), 1.8f);
    }
    round(g, 48, 30, 540, 350, 16, rgb(0x24221F));
    text(g, "Lazer Stick", kRight, 58, 34, rgb(0x23211E), 0, 2);
    drawMeterFaces(g);
    circle(g, kBtnX, kBtnY, kBtnR + 9, rgb(0x24221F));
    circle(g, kBtnX, kBtnY, kBtnR + 5, rgb(0xB8A26A));
    circle(g, kBtnX, kBtnY, kBtnR + 1, rgb(0x24221F));
    text(g, "Hold", kSwX + 54, kSwY[0] + 18, 18, rgb(0x23211E), 0, 1);
    text(g, "Pad plays", kSwX + 54, kSwY[1] + 18, 18, rgb(0x23211E), 0, 1);
    float x = 48;
    for (auto &s : kSections) {
      float ww = s.n * kSlotW;
      round(g, x, 396, ww - 3, 26, 3, rgb(s.color));
      text(g, s.name, x + (ww - 3) / 2, 415, 18, s.dark ? rgb(0x23211E) : rgb(0xFFFFFF), 1, 1);
      if (x > 50) line(g, x - 3.8f, 430, x - 3.8f, 694, rgb(0x8F8D84), 1.2f);
      for (int i = 0; i < s.n; i++) {
        float X = x + i * kSlotW + kSlotW / 2 - 1.5f;
        for (int k = 0; k <= 10; k++) line(g, X - 10, kTop + k * 19.f, X + 10, kTop + k * 19.f, rgb(0x5A5850), k % 5 ? .6f : 1.4f);
        round(g, X - 3, kTop - 6, 6, kLen + 12, 3, rgb(0x1C1A18));
        text(g, s.s[i].label, X, 668, strlen(s.s[i].label) > 5 ? 10.8f : strlen(s.s[i].label) > 4 ? 11.8f : 13.f, rgb(0x23211E), 1, 1);
      }
      x += ww + kGap;
    }
  }

  // ---- the stick: X = speed, Y = pitch. The rays show the running sweep, newest at the right edge
  static float padX(double v) { return kPadX + float(v * .01) * kPadW; }
  static float padY(double v) { return kPadY + kPadH * float(1 - v * .01); }
  double tempo() { return be.engine().visTempo.load(std::memory_order_relaxed); }
  double freeSpeed(double x) { return std::clamp(be.get(lz::pSpeed) * std::exp2((x * .02 - 1) * be.get(lz::pXRange)), .02, 200.); }
  double speedAt(double x) { // what is heard: free or the nearest note
    const int m = int(be.get(lz::pSync));
    return m ? tempo() / 60 / lz::rampNote(freeSpeed(x), tempo(), m == 2).beats : freeSpeed(x);
  }
  void speedText(char *b, size_t n, double x) {
    const int m = int(be.get(lz::pSync));
    if (m) snprintf(b, n, "%s", lz::rampNote(freeSpeed(x), tempo(), m == 2).name);
    else hz(b, n, speedAt(x));
  }
  void valueText(int id, double v, char *b, int n) { // like the host shows it, but a synced echo as a note
    if (id == lz::pEchoTime && be.get(lz::pEchoSync) > .5) snprintf(b, size_t(n), "%s", lz::echoNote(v, tempo()).name);
    else be.text(id, v, b, n);
  }
  double pitchAt(double y) { return be.get(lz::pPitch) * std::exp2((y * .02 - 1) * be.get(lz::pYRange)); }
  static void hz(char *b, size_t n, double v) { snprintf(b, n, v >= 9950 ? "%.0f kHz" : v >= 1000 ? "%.1f kHz" : v >= 20 ? "%.0f Hz" : "%.1f Hz", v >= 1000 ? v / 1000 : v); }
  PointF trail[24];
  int trailN = 0;
  void drawScreen(Graphics &g) {
    lz::Engine &e = be.engine();
    const float x1 = kPadX + kPadW, y1 = kPadY + kPadH;
    GraphicsPath clip;
    roundPath(clip, kPadX, kPadY, kPadW, kPadH, 22);
    LinearGradientBrush glass(PointF(0, kPadY - 1), PointF(0, y1 + 1), rgb(0x103A2D), rgb(0x0A221B));
    g.FillPath(&glass, &clip);
    g.SetClip(&clip);
    for (int i = 1; i < 16; i++) line(g, kPadX + i * kPadW / 16, kPadY, kPadX + i * kPadW / 16, y1, rgb(0x7FE0B0, i == 8 ? 70 : 28));
    for (int i = 1; i < 10; i++) line(g, kPadX, kPadY + i * kPadH / 10, x1, kPadY + i * kPadH / 10, rgb(0x7FE0B0, i == 5 ? 70 : 28));

    const double sx = be.get(lz::pX), sy = be.get(lz::pY), speed = speedAt(sx), centre = pitchAt(sy);
    const float env = e.visEnv.load(std::memory_order_relaxed);
    if (env > .003f) {
      const double rise = be.get(lz::pShape) * .01, sweep = be.get(lz::pSweep) * .5, phase = e.visPhase.load(std::memory_order_relaxed);
      const double span = 1.2; // seconds across the screen
      const float a = std::pow(env, .4f);
      auto Y = [&](double r) { return y1 - 6 - (kPadH - 12) * float(std::log2(std::max(centre * std::exp2(r * sweep), 1.) / 20.) / 10.); };
      auto XX = [&](double ph) { return x1 - float((phase - ph) / speed / span) * kPadW; };
      const int n = min(80, int(speed * span) + 2);
      for (int k = 0; k < n; k++) {
        const double p0 = -k, p1 = p0 + 1 - rise, p2 = p0 + 1;
        const float dim = a * float(std::clamp(1 - (k - 1) / (speed * span + 1), .15, 1.));
        Pen glow(rgb(0x78FFB4, int(50 * dim)), 6), ray(rgb(0xD8FFE8, int(210 * dim)), 1.6f);
        auto seg = [&](double a0, double r0, double b0, double r1) {
          if (a0 >= phase || b0 <= a0) return;
          if (b0 > phase) { r1 = r0 + (r1 - r0) * (phase - a0) / (b0 - a0); b0 = phase; }
          if (n < 20) g.DrawLine(&glow, XX(a0), Y(r0), XX(b0), Y(r1));
          g.DrawLine(&ray, XX(a0), Y(r0), XX(b0), Y(r1));
        };
        seg(p0, 1, p1, -1);
        seg(p1, -1, p2, 1);
      }
    }
    char b[32];
    for (int i = 0; i < 3; i++) { // scales: speed below, pitch at the left
      const float X = i == 0 ? kPadX + 34 : i == 1 ? kPadX + kPadW / 2 : x1 - 34;
      speedText(b, sizeof b, i * 50);
      text(g, b, X, y1 - 8, 14, rgb(0x9FF5C4, 190), 1, 0);
      if (!i) continue;
      hz(b, sizeof b, pitchAt(i * 50));
      text(g, b, kPadX + 8, i == 1 ? kPadY + kPadH / 2 - 5 : kPadY + 22, 14, rgb(0x9FF5C4, 190), 0, 0);
    }
    text(g, "Speed", kPadX + kPadW * .75f, y1 - 8, 15, rgb(0x9FF5C4, 230), 1, 1);
    text(g, "Pitch", kPadX + 8, kPadY + kPadH * .27f, 15, rgb(0x9FF5C4, 230), 0, 1);

    const float X = padX(sx), Yp = padY(sy);
    for (int i = 23; i > 0; i--) trail[i] = trailN ? trail[i - 1] : PointF(X, Yp);
    trail[0] = PointF(X, Yp);
    trailN = 1;
    for (int i = 22; i >= 0; i--)
      if (trail[i].X != trail[i + 1].X || trail[i].Y != trail[i + 1].Y) line(g, trail[i].X, trail[i].Y, trail[i + 1].X, trail[i + 1].Y, rgb(0xFF8A5C, 200 - i * 8), 5.f - i * .17f);
    line(g, kPadX, Yp, x1, Yp, rgb(0xFF8A5C, 90));
    line(g, X, kPadY, X, y1, rgb(0xFF8A5C, 90));
    GraphicsPath gp;
    const float R = 34 + 22 * env;
    gp.AddEllipse(X - R, Yp - R, 2 * R, 2 * R);
    PathGradientBrush glow(&gp);
    glow.SetCenterColor(rgb(0xFF6A3C, 110 + int(120 * env)));
    Color rim = rgb(0xFF6A3C, 0);
    int one = 1;
    glow.SetSurroundColors(&rim, &one);
    g.FillPath(&glow, &gp);
    circle(g, X, Yp, 11, rgb(0x24221F));
    circle(g, X, Yp, 9, rgb(0xF7F5EE));
    circle(g, X, Yp, 5, rgb(0xD9482B));
    PointF shine[4] = {{kPadX, kPadY}, {kPadX + 250, kPadY}, {kPadX + 90, y1}, {kPadX, y1}};
    SolidBrush sh(rgb(0xFFFFFF, 9));
    g.FillPolygon(&sh, shine, 4);
    g.ResetClip();

    // attack button and switches
    const bool down = be.get(lz::pAttackKey) > .5;
    LinearGradientBrush cap(PointF(0, kBtnY - kBtnR - 1), PointF(0, kBtnY + kBtnR + 1), rgb(down ? 0xC93A1E : 0xF0603C), rgb(down ? 0xFF7A50 : 0xB02E16));
    const float r = kBtnR - (down ? 3 : 0);
    g.FillEllipse(&cap, kBtnX - r, kBtnY - r, 2 * r, 2 * r);
    circle(g, kBtnX, kBtnY, r - 7, rgb(0xFFB08A, 30 + int(170 * env)));
    text(g, "Attack", kBtnX, kBtnY + 7, 21, rgb(0xFFFFFF), 1, 2);
    const bool on[2] = {held(), be.get(lz::pPadPlays) > .5};
    for (int i = 0; i < 2; i++) {
      round(g, kSwX, kSwY[i], 44, 24, 12, rgb(0x24221F));
      round(g, kSwX + 2, kSwY[i] + 2, 40, 20, 10, rgb(on[i] ? 0xD9482B : 0x6B6860));
      circle(g, kSwX + (on[i] ? 32 : 12), kSwY[i] + 12, 8, rgb(0xF7F5EE));
    }

  }
  void drawMeters(Graphics &g) {
    lz::Engine &e = be.engine();
    for (int i = 0; i < 2; i++) { // meters: -40 dB .. 0 dB
      float db = 20 * std::log10(e.visPeak[i].load(std::memory_order_relaxed) + 1e-6f);
      float want = std::clamp((db + 40) / 40, 0.f, 1.f);
      needle[i] += (want - needle[i]) * (want > needle[i] ? .55f : .25f);
      const float x = 0, y = 0, a = float(-lz::kPi * (.8 - .6 * needle[i]));
      const GraphicsState st = toMeter(g, i);
      g.SetClip(RectF(x + 5, y + 5, 118, 74));
      line(g, x + 64, y + 92, x + 64 + std::cos(a) * 66, y + 92 + std::sin(a) * 66, rgb(0xB82A14), 2);
      g.Restore(st);
    }
  }

  // ---- second design
  static constexpr double kKnobFrom = 120, kKnobSpan = 300; // degrees, clockwise from the right; 0 at the lower left
  static PointF onCircle(float x, float y, float r, double deg) { return PointF(x + r * float(std::cos(deg * lz::kPi / 180)), y + r * float(std::sin(deg * lz::kPi / 180))); }
  static void screw(Graphics &g, float x, float y) {
    circle(g, x, y, 6, rgb(0x6F695A));
    circle(g, x - .6f, y - .6f, 5, rgb(0xCFC8B4));
    line(g, x - 3.4f, y - 2.4f, x + 3.4f, y + 2.4f, rgb(0x4A4538), 1.6f);
  }
  static void ball(Graphics &g, float x, float y, float r, Color light, Color dark) { // round thing lit from the upper left
    GraphicsPath p;
    p.AddEllipse(x - r, y - r, 2 * r, 2 * r);
    PathGradientBrush b(&p);
    b.SetCenterPoint(PointF(x - r * .32f, y - r * .38f));
    b.SetCenterColor(light);
    int one = 1;
    b.SetSurroundColors(&dark, &one);
    g.FillPath(&b, &p);
  }
  void drawPanel2(Graphics &g) {
    const Color ink = rgb(0x1E1B17);
    LinearGradientBrush wood(PointF(0, -1), PointF(0, 721), rgb(0x6E2A18), rgb(0x45160C));
    g.FillRectangle(&wood, -200.f, -200.f, 1400.f, 1200.f);
    for (int i = 0; i < 90; i++) {
      const float y = i * 8.1f, d = 3 * std::sin(i * 1.7f);
      line(g, 0, y, 36, y + d, rgb(i % 3 ? 0x2E0D06 : 0x9A4A2C, 70), 1.3f);
      line(g, 924, y + d, 960, y, rgb(i % 3 ? 0x2E0D06 : 0x9A4A2C, 70), 1.3f);
    }
    LinearGradientBrush face(PointF(0, -1), PointF(0, 721), rgb(0xE2D7BA), rgb(0xCDBF9C));
    g.FillRectangle(&face, 36.f, 0.f, 888.f, 720.f);
    line(g, 36, 0, 36, 720, rgb(0, 150), 3);
    line(g, 924, 0, 924, 720, rgb(0, 150), 3);
    for (float x : {43.f, 917.f}) for (float y : {12.f, 708.f}) screw(g, x < 100 ? 47 : 913, y);
    text(g, "Lazer Stick", kRight, 58, 34, ink, 0, 2);
    char n[8];
    for (auto &m : kModules) {
      const RectF frame(m.x, m.y, m.w, m.h);
      Pen border(ink, 2.4f);
      g.DrawRectangle(&border, frame);
      const float tw = 16 + strlen(m.name) * 8.f;
      SolidBrush strip(ink);
      g.FillRectangle(&strip, m.x + 8, m.y + 8, tw, 20.f);
      text(g, m.name, m.x + 8 + tw / 2, m.y + 23.5f, 16, rgb(0xF3ECD8), 1, 1);
      for (int i = 0; i < m.n; i++) {
        const Knob &k = m.k[i];
        text(g, k.label, k.x, k.y - k.r - 23, 13.5f, ink, 1, 1);
        for (int s = 0; s <= 10; s++) {
          const double a = kKnobFrom + kKnobSpan * s / 10;
          const PointF p = onCircle(k.x, k.y, k.r + 2, a), q = onCircle(k.x, k.y, k.r + 6, a), d = onCircle(k.x, k.y, k.r + 12, a);
          line(g, p.X, p.Y, q.X, q.Y, ink, 1.2f);
          snprintf(n, sizeof n, "%d", s);
          text(g, n, d.X, d.Y + 3.5f, 10.5f, ink, 1, 1);
        }
        circle(g, k.x + 1.5f, k.y + 3, k.r + 1, rgb(0, 60)); // shadow
      }
    }
    drawMeterFaces(g);
    // joystick field
    const Places &p = at();
    const float cx = p.padX + p.padW / 2, cy = p.padY + p.padH / 2;
    Pen dash(rgb(0xB3261E), 1.4f);
    dash.SetDashStyle(DashStyleDash);
    g.DrawRectangle(&dash, p.padX, p.padY, p.padW, p.padH);
    circle(g, cx + 2, cy + 4, 102, rgb(0, 60));
    ball(g, cx, cy, 100, rgb(0x4A4844), rgb(0x0E0D0C));
    circle(g, cx, cy, 84, rgb(0x171614));
    ball(g, cx, cy, 80, rgb(0x3A3835), rgb(0x121110));
    for (double a : {90., 210., 330.}) { const PointF s = onCircle(cx, cy, 92, a); screw(g, s.X, s.Y); }
    text(g, "SPEED", cx, p.padY + p.padH + 17, 15, ink, 1, 1);
    text(g, "PITCH", p.padX + 6, p.padY + 17, 15, ink, 0, 1);
    // attack button and toggle switches
    text(g, "ATTACK", p.btnX, 594, 15, ink, 1, 1);
    circle(g, p.btnX + 1.5f, p.btnY + 3, p.btnR + 6, rgb(0, 60));
    ball(g, p.btnX, p.btnY, p.btnR + 5, rgb(0xFFF2C4), rgb(0x6E5524));
    circle(g, p.btnX, p.btnY, p.btnR - 3, ink);
    static const char *const names[2] = {"HOLD", "PAD PLAYS"};
    for (int i = 0; i < 2; i++) {
      const float x = p.sw[i].X + p.sw[i].Width / 2;
      text(g, names[i], x, 594, 15, ink, 1, 1);
      text(g, "ON", x, 688, 13, ink, 1, 1);
      circle(g, x + 1, 635, 15, rgb(0, 60));
      ball(g, x, 632, 14, rgb(0xF4EFE0), rgb(0x6A6456));
      circle(g, x, 632, 7, ink);
    }
  }
  void drawKnobs(Graphics &g) {
    char b[48];
    for (int k = 0; k < nKnobs; k++) {
      const Knob &q = knobs[k];
      const double v = be.get(q.id), a = kKnobFrom + kKnobSpan * toNorm(q.id, v);
      const bool hot = k == drag || (drag < 0 && k == hover);
      circle(g, q.x, q.y, q.r, rgb(0x15130F));
      for (int i = 0; i < 8; i++) { const PointF n = onCircle(q.x, q.y, q.r, a + 22.5 + i * 45); circle(g, n.X, n.Y, q.r * .11f, rgb(0x3A362E)); }
      ball(g, q.x, q.y, q.r * .7f, rgb(0xFFFFFF), rgb(hot ? 0xB5AF9C : 0x7C776A));
      const PointF d = onCircle(q.x, q.y, q.r * .85f, a);
      circle(g, d.X, d.Y, q.r > 24 ? 3.f : 2.4f, rgb(0xFFFFFF));
      valueText(q.id, v, b, sizeof b);
      text(g, b, q.x, q.y + q.r + 31, 14, rgb(hot ? 0xB3261E : 0x3B362C), 1, hot ? 1 : 0);
    }
  }
  void drawStick(Graphics &g) {
    lz::Engine &e = be.engine();
    const Places &p = at();
    const Color ink = rgb(0x1E1B17);
    char b[32];
    const double sx = be.get(lz::pX), sy = be.get(lz::pY);
    speedText(b, sizeof b, 0); text(g, b, p.padX, p.padY + p.padH + 17, 14, ink, 0, 0);
    speedText(b, sizeof b, 100); text(g, b, p.padX + p.padW - 22, p.padY + p.padH + 17, 14, ink, 1, 0);
    hz(b, sizeof b, pitchAt(100)); text(g, b, p.padX + 6, p.padY + 33, 14, ink, 0, 0);
    hz(b, sizeof b, pitchAt(0)); text(g, b, p.padX + 6, p.padY + p.padH - 7, 14, ink, 0, 0);

    // the tip follows the mouse; the stick itself leans from the middle of the base
    const float cx = p.padX + p.padW / 2, cy = p.padY + p.padH / 2;
    const float x = p.padX + float(sx * .01) * p.padW, y = p.padY + float(1 - sy * .01) * p.padH;
    const float dx = x - cx, dy = y - cy, len = std::sqrt(dx * dx + dy * dy);
    ball(g, cx, cy, 24, rgb(0x6A6863), rgb(0x050505));
    if (len > 1) {
      const float nx = -dy / len, ny = dx / len;
      auto shaft = [&](float w0, float w1, float ox, float oy, Color c) {
        PointF q[4] = {{cx + nx * w0 + ox, cy + ny * w0 + oy}, {x + nx * w1 + ox, y + ny * w1 + oy}, {x - nx * w1 + ox, y - ny * w1 + oy}, {cx - nx * w0 + ox, cy - ny * w0 + oy}};
        SolidBrush s(c);
        g.FillPolygon(&s, q, 4);
      };
      shaft(9, 13, 5, 8, rgb(0, 70));
      shaft(9, 13, 0, 0, rgb(0x77746D));
      shaft(6, 9, -1.5f, -1.5f, rgb(0xB9B6AE));
      shaft(2, 3, -2.5f, -2.5f, rgb(0xF2F0EA));
    }
    circle(g, x + 4, y + 6, 18, rgb(0, 70));
    ball(g, x, y, 18, rgb(0xFFFFFF), rgb(0x8B8880));
    ball(g, x, y, 12, rgb(0xFFFFFF), rgb(0xC9C6BD));

    const bool down = be.get(lz::pAttackKey) > .5;
    ball(g, p.btnX, p.btnY, p.btnR - (down ? 8.f : 6.f), rgb(down ? 0xFF9A80 : 0xFF6A54), rgb(down ? 0xC21A10 : 0x8E120A));
    const bool on[2] = {held(), be.get(lz::pPadPlays) > .5};
    for (int i = 0; i < 2; i++) { // lever down = on, as on the original mains switch
      const float X = p.sw[i].X + p.sw[i].Width / 2, tip = 632 + (on[i] ? 28.f : -24.f);
      Pen lever(rgb(on[i] ? 0xC8281C : 0x7A1A12), 11);
      lever.SetLineCap(LineCapRound, LineCapRound, DashCapFlat);
      g.DrawLine(&lever, X, 632.f, X, tip);
      line(g, X - 2.5f, 632, X - 2.5f, tip, rgb(0xFFFFFF, 110), 2.2f);
    }
    // lamps: ramp oscillator (blinks with every laser) and envelope
    const float env = e.visEnv.load(std::memory_order_relaxed), ph = e.visPhase.load(std::memory_order_relaxed);
    const float lit[2] = {env > .003f ? (.25f + .75f * float(lz::ramp(ph, std::clamp(be.get(lz::pShape) * .01, 0., 1.)) * .5 + .5)) * std::sqrt(env) : 0.f, env};
    const float lx[2] = {572, 572}, ly[2] = {48, 218};
    for (int i = 0; i < 2; i++) {
      if (lit[i] > .02f) {
        GraphicsPath gp;
        gp.AddEllipse(lx[i] - 24, ly[i] - 24, 48.f, 48.f);
        PathGradientBrush glow(&gp);
        glow.SetCenterColor(rgb(0xFF3A20, int(170 * lit[i])));
        Color rim = rgb(0xFF3A20, 0);
        int one = 1;
        glow.SetSurroundColors(&rim, &one);
        g.FillPath(&glow, &gp);
      }
      circle(g, lx[i], ly[i], 10, ink);
      ball(g, lx[i], ly[i], 8, rgb(lit[i] > .4f ? 0xFFD0B0 : 0xB0402E), rgb(0x500A06));
      circle(g, lx[i], ly[i], 7, rgb(0xFF4A2A, int(200 * lit[i])));
    }
  }
  void drawSync(Graphics &g) {
    static const char *const names[2][3] = {{"FREE", "SYNC", "SYNC + T"}, {"Free", "Sync", "Sync + T"}};
    for (int i = 0; i < 2; i++) {
      const RectF &r = at().sync[i];
      const int m = int(be.get(i ? lz::pEchoSync : lz::pSync));
      char b[32];
      if (skin) snprintf(b, sizeof b, "%s", names[0][m]);
      else snprintf(b, sizeof b, "%s: %s", i ? "Echo" : "Speed", names[1][m]);
      round(g, r.X, r.Y, r.Width, r.Height, 4, rgb(0x24221F));
      round(g, r.X + 1.5f, r.Y + 1.5f, r.Width - 3, r.Height - 3, 3, rgb(m ? 0xD9482B : 0xF7F5EE));
      text(g, b, r.X + r.Width / 2, r.Y + r.Height / 2 + 5.5f, skin ? 14.f : 15.5f, rgb(m ? 0xFFFFFF : 0x23211E), 1, 1);
    }
  }
  void drawDesignButton(Graphics &g) {
    round(g, kDesX, kDesY, kDesW, kDesH, 5, rgb(0x24221F));
    text(g, "Design", kDesX + kDesW / 2, kDesY + 17, 15, rgb(0xF7F5EE), 1, 1);
  }

  // ---- preset menu: built-in presets, own presets, "Save as"
  static constexpr float kMenuX = kRight, kMenuY = 74, kMenuW = 298, kMenuH = 23, kItemH = 23, kListY = kMenuY + kMenuH + 4;
  static constexpr int kMaxRows = 20; // rows on screen before the list scrolls
  struct Entry { std::wstring name; bool own; double v[lz::kNumParams]; };
  std::vector<Entry> entries;
  bool menuOpen = false, overMenu = false;
  int menuHover = -1, menuTop = 0, askDelete = -1;
  bool overX = false;
  std::wstring lastName, note;
  bool lastOwn = false;
  ULONGLONG noteEnd = 0;
  HWND edit = nullptr, oldFocus = nullptr;
  HFONT editFont = nullptr;

  static std::wstring widen(const char *s) { return std::wstring(s, s + strlen(s)); }
  void loadList() {
    entries.clear();
    for (int i = 0; i < be.presetCount(); i++) {
      Entry e{widen(be.presetName(i)), false, {}};
      for (int k = 0; k < lz::kNumParams; k++) e.v[k] = be.preset(i, k);
      entries.push_back(e);
    }
    for (auto &u : loadPresets()) {
      Entry e{u.name, true, {}};
      if (be.unpack(u.data, e.v)) entries.push_back(e);
    }
  }
  int rows() const { return min(int(entries.size()), kMaxRows); }
  static bool inBox(float x, float y) { return x >= kMenuX && x <= kMenuX + kMenuW && y >= kMenuY && y <= kMenuY + kMenuH; }
  int menuRow(float x, float y) const { // row on screen; rows() is "Save as"
    float r = y - kListY;
    if (x < kMenuX || x > kMenuX + kMenuW || r < 0 || r >= kItemH * (rows() + 1)) return -1;
    return int(r / kItemH);
  }
  bool onDelete(int row, float x) const {
    const int i = row + menuTop;
    return row >= 0 && row < rows() && entries[i].own && x >= kMenuX + kMenuW - (askDelete == i ? 62 : 26);
  }
  int activePreset() const {
    for (int pass = 0; pass < 2; pass++) // the name chosen last wins if two presets are equal
      for (int i = 0; i < int(entries.size()); i++) {
        if (!pass && (entries[i].name != lastName || entries[i].own != lastOwn)) continue;
        bool same = true;
        for (int k = 0; k < lz::kNumParams && same; k++) same = presetIgnores(k) || (isSync(k) && !entries[i].own) || std::fabs(be.get(k) - entries[i].v[k]) < 1e-9;
        if (same) return i;
      }
    return -1;
  }
  void say(const std::wstring &t) { note = t; noteEnd = GetTickCount64() + 3000; }
  void choose(int i) {
    const Entry e = entries[i];
    for (int id = 0; id < lz::kNumParams; id++)
      if (!presetSkips(id) && !(isSync(id) && !e.own) && be.get(id) != e.v[id]) { be.begin(id); be.set(id, e.v[id]); be.end(id); }
    lastName = e.name;
    lastOwn = e.own;
  }
  void openMenu() { loadList(); menuOpen = true; menuTop = 0; askDelete = menuHover = hover = -1; }
  void closeMenu() { menuOpen = false; askDelete = menuHover = -1; }
  void clickMenu(float x, float y) {
    const int row = menuRow(x, y), i = row + menuTop;
    if (row < 0) return closeMenu();
    if (row == rows()) { closeMenu(); startNaming(); return; }
    if (onDelete(row, x)) {
      if (askDelete != i) { askDelete = i; return; }
      const std::wstring n = entries[i].name;
      say(deletePreset(n) ? L"Deleted: " + n : L"Could not delete " + n);
      loadList();
      menuTop = std::clamp(menuTop, 0, int(entries.size()) - rows());
      askDelete = -1;
      return;
    }
    choose(i);
    closeMenu();
  }

  // ---- name field; Save and Cancel also work without a keyboard
  static constexpr float kSaveX = 790, kCancelX = 852, kBtnW = 58;
  void placeEdit() {
    if (!edit) return;
    const float s = scale();
    HFONT f = CreateFontW(-int(15 * s + .5f), 0, 0, 0, FW_NORMAL, 0, 0, 0, DEFAULT_CHARSET, 0, 0, CLEARTYPE_QUALITY, 0, L"Segoe UI");
    SendMessageW(edit, WM_SETFONT, WPARAM(f), TRUE);
    if (editFont) DeleteObject(editFont);
    editFont = f;
    SetWindowPos(edit, HWND_TOP, int(kMenuX * s), int(kMenuY * s), int(172 * s), int(kMenuH * s + .5f), SWP_NOACTIVATE);
  }
  std::wstring typed() const {
    wchar_t b[64];
    GetWindowTextW(edit, b, 64);
    return cleanName(b);
  }
  bool nameTaken(const std::wstring &n) const {
    for (auto &e : entries) if (e.own && !lstrcmpiW(e.name.c_str(), n.c_str())) return true;
    return false;
  }
  void startNaming() {
    std::wstring n = lastOwn && nameTaken(lastName) ? lastName : L"";
    for (int i = 1; n.empty(); i++) if (!nameTaken(L"My Preset " + std::to_wstring(i))) n = L"My Preset " + std::to_wstring(i);
    edit = CreateWindowExW(0, L"EDIT", n.c_str(), WS_CHILD | WS_VISIBLE | WS_BORDER | ES_AUTOHSCROLL, 0, 0, 10, 10, hwnd, nullptr, hinst, nullptr);
    if (!edit) return;
    SetWindowLongPtrW(edit, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(this));
    oldEdit = reinterpret_cast<WNDPROC>(SetWindowLongPtrW(edit, GWLP_WNDPROC, reinterpret_cast<LONG_PTR>(editProc)));
    SendMessageW(edit, EM_SETLIMITTEXT, 40, 0);
    placeEdit();
    oldFocus = SetFocus(edit);
    SendMessageW(edit, EM_SETSEL, 0, -1);
  }
  void stopNaming(bool save) {
    if (!edit) return;
    if (save) {
      const std::wstring n = typed();
      if (n.empty()) { say(L"Please enter a name"); return; }
      double v[lz::kNumParams];
      for (int k = 0; k < lz::kNumParams; k++) v[k] = be.get(k);
      if (!savePreset(n, be.pack(v))) { say(L"Could not save"); return; }
      say(L"Saved: " + n);
      lastName = n;
      lastOwn = true;
      loadList();
    }
    HWND e = edit;
    edit = nullptr;
    if (GetFocus() == e) SetFocus(oldFocus && IsWindow(oldFocus) ? oldFocus : GetParent(hwnd)); // keys go back to the host
    DestroyWindow(e);
    if (editFont) { DeleteObject(editFont); editFont = nullptr; }
  }
  WNDPROC oldEdit = nullptr;
  static LRESULT CALLBACK editProc(HWND h, UINT m, WPARAM wp, LPARAM lp) {
    auto *w = reinterpret_cast<Window *>(GetWindowLongPtrW(h, GWLP_USERDATA));
    WNDPROC old = w->oldEdit;
    if (m == WM_GETDLGCODE) return DLGC_WANTALLKEYS | CallWindowProcW(old, h, m, wp, lp);
    if (m == WM_CHAR && (wp == VK_RETURN || wp == VK_ESCAPE)) return 0; // no beep
    if (m == WM_KEYDOWN && (wp == VK_RETURN || wp == VK_ESCAPE)) { w->stopNaming(wp == VK_RETURN); return 0; }
    return CallWindowProcW(old, h, m, wp, lp);
  }

  // own names may hold characters the built-in font lacks; those are drawn in Arial, long ones are cut
  void label(Graphics &g, const std::wstring &t, float x, float base, float width, Color c, int weight) {
    bool plain = true;
    for (wchar_t ch : t) plain = plain && ((ch >= 32 && ch < 127) || (ch >= 0xC0 && ch <= 0xFF));
    FontFamily arial(L"Arial");
    const FontFamily &f = plain || !arial.IsAvailable() ? *fam[weight] : arial;
    const float size = &f == &arial ? 14.f : 16.f;
    Font font(&f, size, FontStyleRegular, UnitPixel);
    StringFormat sf(StringFormat::GenericTypographic());
    sf.SetFormatFlags(StringFormatFlagsNoWrap);
    sf.SetTrimming(StringTrimmingEllipsisCharacter);
    const float asc = size * f.GetCellAscent(FontStyleRegular) / max<int>(1, f.GetEmHeight(FontStyleRegular));
    SolidBrush b(c);
    g.DrawString(t.c_str(), int(t.size()), &font, RectF(x, base - asc, width, size * 1.5f), &sf, &b);
  }
  void drawMenu(Graphics &g) {
    const Color ink = rgb(0x23211E), red = rgb(0xD9482B), paper = rgb(0xF7F5EE), white = rgb(0xFFFFFF);
    if (edit) {
      const bool taken = nameTaken(typed());
      for (int i = 0; i < 2; i++) {
        const float x = i ? kCancelX : kSaveX;
        round(g, x, kMenuY, kBtnW, kMenuH, 4, rgb(0x24221F));
        round(g, x + 1.5f, kMenuY + 1.5f, kBtnW - 3, kMenuH - 3, 3, i ? paper : red);
        text(g, i ? "Cancel" : taken ? "Replace" : "Save", x + kBtnW / 2, kMenuY + 17, 15, i ? ink : white, 1, 1);
      }
      return;
    }
    const int on = activePreset();
    if (on >= 0) { lastName = entries[on].name; lastOwn = entries[on].own; }
    round(g, kMenuX, kMenuY, kMenuW, kMenuH, 5, rgb(0x24221F));
    round(g, kMenuX + 2, kMenuY + 2, kMenuW - 4, kMenuH - 4, 3, menuOpen || overMenu ? white : paper);
    label(g, on >= 0 ? lastName : lastName.empty() ? L"Custom" : lastName + L" (edited)", kMenuX + 10, kMenuY + 17, kMenuW - 38, ink, 1);
    const float ax = kMenuX + kMenuW - 16, ay = kMenuY + 9;
    PointF tri[3] = {{ax - 5, ay}, {ax + 5, ay}, {ax, ay + 6}};
    SolidBrush rb(red);
    g.FillPolygon(&rb, tri, 3);
    if (!menuOpen) return;
    const int n = rows();
    const float hh = kItemH * (n + 1);
    round(g, kMenuX - 2, kListY - 2, kMenuW + 4, hh + 4, 5, rgb(0x24221F));
    round(g, kMenuX, kListY, kMenuW, hh, 3, paper);
    for (int r = 0; r < n; r++) {
      const int i = r + menuTop;
      const float y = kListY + r * kItemH;
      const bool hot = r == menuHover;
      const Color c = hot ? white : ink;
      if (hot) round(g, kMenuX + 2, y + 1, kMenuW - 4, kItemH - 2, 3, red);
      if (i == on) circle(g, kMenuX + 11, y + kItemH / 2, 3, hot ? white : red);
      label(g, entries[i].name, kMenuX + 22, y + 17, kMenuW - (askDelete == i ? 88 : 52), c, i == on ? 1 : 0);
      if (askDelete == i) {
        round(g, kMenuX + kMenuW - 62, y + 2, 58, kItemH - 4, 3, rgb(0x23211E));
        text(g, "Delete?", kMenuX + kMenuW - 33, y + 17, 15, white, 1, 1);
      } else if (entries[i].own && hot) {
        const float x = kMenuX + kMenuW - 14, m = y + kItemH / 2;
        line(g, x - 4, m - 4, x + 4, m + 4, white, overX ? 2.4f : 1.4f);
        line(g, x - 4, m + 4, x + 4, m - 4, white, overX ? 2.4f : 1.4f);
      }
      if (i > 0 && entries[i].own && !entries[i - 1].own) line(g, kMenuX + 8, y, kMenuX + kMenuW - 8, y, rgb(0x8F8D84), 1);
    }
    const float y = kListY + n * kItemH;
    line(g, kMenuX + 8, y, kMenuX + kMenuW - 8, y, rgb(0x8F8D84), 1);
    if (menuHover == n) round(g, kMenuX + 2, y + 1, kMenuW - 4, kItemH - 2, 3, red);
    text(g, "Save as...", kMenuX + 22, y + 17, 16, menuHover == n ? white : ink, 0, 1);
    if (int(entries.size()) > n) text(g, "Wheel scrolls", kMenuX + kMenuW - 84, y + 17, 14, menuHover == n ? white : rgb(0x6B6860), 0, 0);
  }
  void drawFaders(Graphics &g) {
    char b[48];
    for (int k = 0; k < nSlots; k++) {
      const int id = slotId[k];
      const double v = be.get(id);
      const float X = slotX[k], y = kTop + kLen * float(1 - toNorm(id, v));
      const bool hot = k == drag || (drag < 0 && k == hover);
      round(g, X - 11, y - 8, 22, 24, 3, rgb(0, 60));
      LinearGradientBrush cap(PointF(0, y - 12.5f), PointF(0, y + 12.5f), rgb(hot ? 0xFFFFFF : 0xF7F5EE), rgb(hot ? 0xA6A399 : 0x8A887F));
      round(g, X - 11, y - 12, 22, 24, 3, cap);
      SolidBrush band(rgb(slotSec[k]->color));
      g.FillRectangle(&band, X - 11, y - 3, 22.f, 6.f);
      valueText(id, v, b, sizeof b);
      shorten(b);
      text(g, b, X, 688, 13.5f, hot ? rgb(0x23211E) : rgb(0x4B4842), 1, hot ? 1 : 0);
    }
  }
  // one line below the preset menu: what the mouse is on, messages, or a hint
  void drawInfo(Graphics &g) {
    char b[48], t[96];
    if (const int k = drag >= 0 ? drag : hover; k >= 0) {
      const int id = controlId(k);
      valueText(id, be.get(id), b, sizeof b);
      snprintf(t, sizeof t, "%s  %s", be.name(id), b);
      text(g, t, kRight, 118, 16.5f, rgb(0x23211E), 0, 1);
    }
    if (press == kPad) {
      speedText(b, sizeof b, be.get(lz::pX));
      int n = snprintf(t, sizeof t, "Speed %s   Pitch ", b);
      hz(b, sizeof b, pitchAt(be.get(lz::pY)));
      snprintf(t + n, sizeof t - size_t(n), "%s", b);
      text(g, t, kRight, 118, 16.5f, rgb(0x23211E), 0, 1);
    } else if (GetTickCount64() < noteEnd) {
      if (hover < 0 && drag < 0) label(g, note, kRight, 118, 298, rgb(0x23211E), 1);
    } else if (hover < 0 && drag < 0) text(g, "Right mouse button: move silently", kRight, 118, 16.5f, rgb(0x4B4842), 0, 0);
  }
  static void shorten(char *b) { // "2500 Hz" -> "2.5k", "70.0 %" -> "70", "20 beats" -> "20 bt"
    char *u = strchr(b, ' ');
    if (!u) return;
    double v = atof(b);
    if (!strcmp(u, " Hz")) {
      if (v >= 1000) snprintf(b, 16, v < 9950 ? "%.1fk" : "%.0fk", v / 1000);
      else snprintf(b, 16, v < 20 ? "%.1f" : "%.0f", v);
    } else if (!strcmp(u, " %")) snprintf(b, 16, "%.0f", v);
    else *u = 0;
  }

  void freeBack() {
    if (!memDc) return;
    SelectObject(memDc, oldBmp);
    DeleteObject(memBmp);
    DeleteDC(memDc);
    SelectObject(panelDc, oldPanel);
    DeleteObject(panelBmp);
    DeleteDC(panelDc);
    memDc = panelDc = nullptr;
  }
  void paint(HDC dc) {
    if (w < 8 || h < 8) return;
    const float s = scale();
    if (!memDc || bw != w || bh != h) {
      freeBack();
      memDc = CreateCompatibleDC(dc);
      memBmp = CreateCompatibleBitmap(dc, w, h);
      oldBmp = SelectObject(memDc, memBmp);
      bw = w; bh = h;
      panelDc = CreateCompatibleDC(dc);
      panelBmp = CreateCompatibleBitmap(dc, w, h);
      oldPanel = SelectObject(panelDc, panelBmp);
      Graphics g(panelDc);
      g.Clear(rgb(0x2C160C));
      quality(g, s);
      drawPanel(g);
    }
    BitBlt(memDc, 0, 0, w, h, panelDc, 0, 0, SRCCOPY);
    {
      Graphics g(memDc);
      quality(g, s);
      if (skin) { drawStick(g); drawKnobs(g); }
      else { drawScreen(g); drawFaders(g); }
      drawMeters(g);
      drawSync(g);
      drawInfo(g);
      drawDesignButton(g);
      drawMenu(g);
    }
    BitBlt(dc, 0, 0, w, h, memDc, 0, 0, SRCCOPY);
  }

  // ---- mouse
  int controlId(int k) const { return skin ? knobs[k].id : slotId[k]; }
  int hit(float x, float y) const {
    if (skin) {
      for (int k = 0; k < nKnobs; k++) {
        const float dx = x - knobs[k].x, dy = y - knobs[k].y, r = knobs[k].r + 10;
        if (dx * dx + dy * dy <= r * r) return k;
      }
      return -1;
    }
    if (y < kTop - 16 || y > 696) return -1;
    for (int k = 0; k < nSlots; k++) if (std::fabs(x - slotX[k]) <= kSlotW / 2) return k;
    return -1;
  }
  void apply(int k, double v) { be.set(controlId(k), v); }
  void once(int k, double v) { be.begin(controlId(k)); apply(k, v); be.end(controlId(k)); }
  void endDrag() {
    if (drag < 0) return;
    int k = drag;
    drag = -1;
    be.end(controlId(k));
    if (GetCapture() == hwnd) ReleaseCapture();
  }

  // ---- playing: pad and attack button. Left plays (pad: if switched on), right only moves
  enum Press { kNone, kPad, kButton };
  Press press = kNone;
  bool plays = false, latched = false;
  bool onPad(float x, float y) const { const Places &p = at(); return x >= p.padX && x <= p.padX + p.padW && y >= p.padY && y <= p.padY + p.padH; }
  bool onButton(float x, float y) const { const Places &p = at(); return (x - p.btnX) * (x - p.btnX) + (y - p.btnY) * (y - p.btnY) <= (p.btnR + 5) * (p.btnR + 5); }
  int onSwitch(float x, float y) const {
    for (int i = 0; i < 2; i++) if (at().sw[i].Contains(x, y)) return i;
    return -1;
  }
  bool held() { return plays ? latched : be.get(lz::pAttackKey) > .5; }
  void movePad(float x, float y) {
    const Places &p = at();
    be.set(lz::pX, std::clamp((x - p.padX) / p.padW * 100., 0., 100.));
    be.set(lz::pY, std::clamp((1 - (y - p.padY) / p.padH) * 100., 0., 100.));
  }
  void changeDesign() {
    endDrag();
    endPress();
    skin = !skin;
    hover = -1;
    trailN = 0;
    freeBack(); // the still parts are drawn again
    const std::wstring ini = settingsFile();
    if (!ini.empty()) {
      CreateDirectoryW(ini.substr(0, ini.rfind(L'\\')).c_str(), nullptr);
      WritePrivateProfileStringW(L"window", L"design", skin ? L"1" : L"0", ini.c_str());
    }
  }
  void startPress(Press p, float x, float y, bool sound) {
    endPress();
    latched = be.get(lz::pAttackKey) > .5;
    hover = -1;
    press = p;
    plays = sound;
    SetCapture(hwnd);
    if (p == kPad) { be.begin(lz::pX); be.begin(lz::pY); movePad(x, y); }
    if (sound) { be.begin(lz::pAttackKey); be.set(lz::pAttackKey, 1); }
  }
  void endPress() {
    if (press == kNone) return;
    const Press p = press;
    press = kNone;
    if (plays) { if (!latched) be.set(lz::pAttackKey, 0); be.end(lz::pAttackKey); }
    plays = false;
    if (p == kPad) { be.end(lz::pX); be.end(lz::pY); }
    if (GetCapture() == hwnd) ReleaseCapture();
  }
  void toggle(int id) { be.begin(id); be.set(id, be.get(id) > .5 ? 0 : 1); be.end(id); }

  LRESULT handle(UINT m, WPARAM wp, LPARAM lp) {
    const float s = scale(), mx = GET_X_LPARAM(lp) / s, my = GET_Y_LPARAM(lp) / s;
    switch (m) {
    case WM_ERASEBKGND: return 1;
    case WM_PAINT: {
      PAINTSTRUCT ps;
      HDC dc = BeginPaint(hwnd, &ps);
      const ULONGLONG t0 = GetTickCount64();
      paint(dc);
      nextPaint = 2 * GetTickCount64() - t0; // drawing never takes more than half of the time
      EndPaint(hwnd, &ps);
      return 0;
    }
    case WM_TIMER: if (GetTickCount64() >= nextPaint) InvalidateRect(hwnd, nullptr, FALSE); return 0;
    case WM_LBUTTONDOWN: {
      if (edit) {
        if (my >= kMenuY && my <= kMenuY + kMenuH && mx >= kSaveX && mx <= kCancelX + kBtnW) { stopNaming(mx < kCancelX - 2); return 0; }
      } else if (menuOpen) { clickMenu(mx, my); return 0; }
      else if (inBox(mx, my)) { openMenu(); return 0; }
      if (mx >= kDesX && mx <= kDesX + kDesW && my >= kDesY && my <= kDesY + kDesH) { changeDesign(); return 0; }
      if (at().sync[0].Contains(mx, my)) { be.begin(lz::pSync); be.set(lz::pSync, (int(be.get(lz::pSync)) + 1) % 3); be.end(lz::pSync); return 0; }
      if (at().sync[1].Contains(mx, my)) { toggle(lz::pEchoSync); return 0; }
      if (onPad(mx, my)) { startPress(kPad, mx, my, be.get(lz::pPadPlays) > .5); return 0; }
      if (onButton(mx, my)) { startPress(kButton, mx, my, true); return 0; }
      if (const int sw = onSwitch(mx, my); sw >= 0) { toggle(sw ? lz::pPadPlays : lz::pAttackKey); return 0; }
      int k = hit(mx, my);
      if (k < 0) return 0;
      drag = k;
      dragY = my;
      dragN = toNorm(controlId(k), be.get(controlId(k)));
      SetCapture(hwnd);
      be.begin(controlId(k));
      float y = kTop + kLen * float(1 - dragN);
      if (!skin && std::fabs(my - y) > 14 && my <= kTop + kLen + 14) { // click beside the cap: jump there
        dragN = std::clamp(1. - (my - kTop) / kLen, 0., 1.);
        apply(k, fromNorm(controlId(k), dragN));
      }
      return 0;
    }
    case WM_RBUTTONDOWN:
    case WM_RBUTTONDBLCLK:
      if (press == kNone && drag < 0 && !menuOpen && onPad(mx, my)) startPress(kPad, mx, my, false);
      return 0;
    case WM_RBUTTONUP: if (press == kPad && !plays) endPress(); return 0;
    case WM_MOUSEMOVE: {
      if (press != kNone) { if (press == kPad) movePad(mx, my); return 0; }
      if (drag >= 0) {
        float step = (dragY - my) / kLen * ((wp & MK_SHIFT) ? .1f : 1.f);
        dragY = my;
        dragN = std::clamp(dragN + step, 0., 1.);
        apply(drag, fromNorm(controlId(drag), dragN));
      } else {
        menuHover = menuOpen ? menuRow(mx, my) : -1;
        overX = menuOpen && onDelete(menuHover, mx);
        overMenu = inBox(mx, my);
        hover = menuOpen ? -1 : hit(mx, my);
        TRACKMOUSEEVENT t = {sizeof t, TME_LEAVE, hwnd, 0};
        TrackMouseEvent(&t);
      }
      return 0;
    }
    case WM_MOUSELEAVE: hover = menuHover = -1; overMenu = false; return 0;
    case WM_LBUTTONUP: endDrag(); endPress(); return 0;
    case WM_CAPTURECHANGED:
      if (reinterpret_cast<HWND>(lp) != hwnd) { endDrag(); endPress(); }
      return 0;
    case WM_LBUTTONDBLCLK: {
      if (menuOpen || hit(mx, my) < 0) return handle(WM_LBUTTONDOWN, wp, lp); // fast taps count
      int k = hit(mx, my);
      if (k >= 0) once(k, rng[controlId(k)].def);
      return 0;
    }
    case WM_MOUSEWHEEL: {
      POINT p = {GET_X_LPARAM(lp), GET_Y_LPARAM(lp)};
      ScreenToClient(hwnd, &p);
      int k = hit(p.x / s, p.y / s);
      if (menuOpen) {
        if (menuRow(p.x / s, p.y / s) < 0) return 0;
        menuTop = std::clamp(menuTop - GET_WHEEL_DELTA_WPARAM(wp) / WHEEL_DELTA, 0, int(entries.size()) - rows());
        askDelete = -1;
        return 0;
      }
      if (k < 0 || drag >= 0) return DefWindowProcW(hwnd, m, wp, lp);
      wheelRest += GET_WHEEL_DELTA_WPARAM(wp);
      int id = controlId(k);
      const double d = wheelRest / double(WHEEL_DELTA) * ((GET_KEYSTATE_WPARAM(wp) & MK_SHIFT) ? .002 : .02);
      wheelRest = 0;
      once(k, fromNorm(id, toNorm(id, be.get(id)) + d));
      return 0;
    }
    }
    return DefWindowProcW(hwnd, m, wp, lp);
  }
  static LRESULT CALLBACK proc(HWND hw, UINT m, WPARAM wp, LPARAM lp) {
    if (m == WM_NCCREATE) {
      auto *self = static_cast<Window *>(reinterpret_cast<CREATESTRUCTW *>(lp)->lpCreateParams);
      self->hwnd = hw;
      SetWindowLongPtrW(hw, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(self));
    }
    auto *self = reinterpret_cast<Window *>(GetWindowLongPtrW(hw, GWLP_USERDATA));
    if (!self) return DefWindowProcW(hw, m, wp, lp);
    if (m == WM_NCDESTROY) { // also when the host destroys the parent first
      SetWindowLongPtrW(hw, GWLP_USERDATA, 0);
      self->hwnd = nullptr;
      return DefWindowProcW(hw, m, wp, lp);
    }
    return self->handle(m, wp, lp);
  }
};
} // namespace lzgui
