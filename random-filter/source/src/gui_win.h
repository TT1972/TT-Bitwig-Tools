// Window for Windows, look "Studio 1974". Drawn with GDI+ on a 960 x 600 grid, freely scalable.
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

namespace rfgui {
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
  virtual rf::Engine &engine() = 0;
};

// GDI+ runs from the first window until the host unloads the plugin, not per window: the header keeps the object
// behind StringFormat::GenericTypographic() for good, and after a restart of GDI+ it would point to freed memory
// (crash when the window is opened a second time).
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
struct Section { const char *name; unsigned color; int n; Slot s[5]; };
static const Section kSections[] = {
    {"Main", 0xD9482B, 5, {{rf::pType, "Type"}, {rf::pSync, "Sync"}, {rf::pSpeed, "Speed"}, {rf::pBalance, "Balance"}, {rf::pVolume, "Volume"}}},
    {"Filter", 0x3F8F86, 4, {{rf::pCenter, "Center"}, {rf::pRange, "Range"}, {rf::pReso, "Reso"}, {rf::pSlope, "Slope"}}},
    {"Motion", 0x2F5FA0, 4, {{rf::pGlide, "Glide"}, {rf::pSpread, "Spread"}, {rf::pLoop, "Loop"}, {rf::pPattern, "Pattern"}}},
};
constexpr float kW = 960, kH = 600, kSlotW = 64.f, kGap = 15.f, kTop = 318, kLen = 190;
// display: 20 Hz .. 20 kHz from left to right, +24 .. -48 dB from top to bottom
constexpr float kScrX = 66, kScrY = 40, kScrW = 540, kScrH = 194;
constexpr float kDiceX = 866, kDiceY = 211, kDiceW = 44, kDiceH = 22;

struct Range { double lo, hi, def; bool stepped, log, cube; };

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
    swprintf(cls, 64, L"RandomFilter_%p", static_cast<void *>(this));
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
      for (int i = 0; i < s.n; i++) { slotX[k] = x + (i + .5f) * kSlotW - 1.5f; slotId[k] = s.s[i].id; slotSec[k++] = &s; }
      x += s.n * kSlotW + kGap;
    }
    nSlots = k;
    loadList();
  }
  ~Window() {
    if (hwnd) { endDrag(); stopNaming(false); KillTimer(hwnd, 1); DestroyWindow(hwnd); }
    UnregisterClassW(cls, hinst);
    freeBack();
    panel.reset();
    for (auto &f : fam) f.reset();
    fonts.reset();
  }
  bool attach(HWND parent) {
    hwnd = CreateWindowExW(0, cls, L"Random Filter", WS_CHILD | WS_CLIPSIBLINGS | WS_CLIPCHILDREN, 0, 0, w, h, parent, nullptr, hinst, this);
    return hwnd != nullptr;
  }
  void show(bool on) {
    if (!hwnd) return;
    if (!on) { endDrag(); closeMenu(); stopNaming(false); }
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
  std::unique_ptr<Bitmap> panel; // everything that never moves
  HDC memDc = nullptr;
  HBITMAP memBmp = nullptr;
  HGDIOBJ oldBmp = nullptr;
  int bw = 0, bh = 0;
  float slotX[32]{};
  int slotId[32]{}, nSlots = 0, hover = -1, drag = -1;
  const Section *slotSec[32]{};
  float dragY = 0;
  double dragN = 0;
  float needle[2]{};
  int wheelRest = 0;
  bool pad = false, overPad = false, overDice = false; // dragging in the display: Center and Reso
  float padX = 0, padY = 0;
  double padN[2]{};

  static int keysOf(int id) { return id == rf::pType ? 3 : id == rf::pSlope ? 2 : 0; } // drawn as push buttons
  static bool inScreen(float x, float y) { return x >= kScrX && x <= kScrX + kScrW && y >= kScrY && y <= kScrY + kScrH; }
  static bool inDice(float x, float y) { return x >= kDiceX && x <= kDiceX + kDiceW && y >= kDiceY && y <= kDiceY + kDiceH; }
  static float freqX(double hz) { return kScrX + kScrW * float(std::log10(hz / 20) / 3); }
  static float dbY(float db) { return kScrY + kScrH * (24 - db) / 72; }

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
    double v = r.lo + n * (r.hi - r.lo);
    return r.stepped ? std::floor(v + .5) : v;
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

  void drawPanel(Graphics &g) {
    SolidBrush wood(rgb(0x3A1F12));
    g.FillRectangle(&wood, -200.f, -200.f, 1400.f, 1000.f);
    for (int i = 0; i < 60; i++) {
      SolidBrush b(rgb(i % 3 ? 0x4B2A18 : 0x2C160C));
      g.FillRectangle(&b, 0.f, i * 10 + 3 * std::sin(float(i)), 20.f, 2.2f);
      g.FillRectangle(&b, 940.f, i * 10 + 3 * std::cos(float(i)), 20.f, 2.2f);
    }
    LinearGradientBrush metal(PointF(0, -1), PointF(0, 601), rgb(0xDCDAD2), rgb(0xB2B0A6));
    g.FillRectangle(&metal, 20.f, 0.f, 920.f, 600.f);
    for (int i = 0; i < 150; i++) line(g, 20, i * 4 + .5f, 940, i * 4 + .5f, i % 2 ? rgb(0xFFFFFF, 22) : rgb(0, 10));
    const float sc[4][2] = {{36, 16}, {924, 16}, {36, 584}, {924, 584}};
    for (auto &p : sc) {
      circle(g, p[0], p[1], 7, rgb(0x8D8B83));
      circle(g, p[0] - .7f, p[1] - .7f, 6, rgb(0xE8E6DE));
      line(g, p[0] - 4, p[1] + 3, p[0] + 4, p[1] - 3, rgb(0x5E5C55), 1.8f);
    }
    round(g, 56, 30, 560, 214, 16, rgb(0x24221F));
    text(g, "Random Filter", 642, 54, 29, rgb(0x23211E), 0, 2);
    for (int i = 0; i < 2; i++) {
      float x = 642 + i * 140.f, y = 112;
      round(g, x, y, 128, 84, 6, rgb(0x24221F));
      LinearGradientBrush face(PointF(0, y), PointF(0, y + 84), rgb(0xFFF3CF), rgb(0xF5DD9C));
      round(g, x + 5, y + 5, 118, 74, 3, face);
      g.SetClip(RectF(x + 5, y + 5, 118, 74));
      Pen ink(rgb(0x23211E), 1.6f), red(rgb(0xD23B22), 4);
      g.DrawArc(&ink, x + 2, y + 30, 124.f, 124.f, 216.f, 86.4f);
      g.DrawArc(&red, x + 2, y + 30, 124.f, 124.f, 302.4f, 21.6f);
      for (int k = 0; k <= 8; k++) {
        float a = float(-rf::kPi * (.8 - k * .075));
        line(g, x + 64 + std::cos(a) * 62, y + 92 + std::sin(a) * 62, x + 64 + std::cos(a) * 69, y + 92 + std::sin(a) * 69, rgb(0x23211E), 1.4f);
      }
      g.ResetClip();
      text(g, i ? "R" : "L", x + 16, y + 26, 16, rgb(0x23211E), 0, 2);
    }
    float x = 48;
    for (auto &s : kSections) {
      float ww = s.n * kSlotW;
      round(g, x, 266, ww - 3, 26, 3, rgb(s.color));
      text(g, s.name, x + (ww - 3) / 2, 285, 18, rgb(0xFFFFFF), 1, 1);
      if (x > 50) line(g, x - kGap / 2 - 1.5f, 268, x - kGap / 2 - 1.5f, 574, rgb(0x8F8D84), 1.2f);
      for (int i = 0; i < s.n; i++) {
        float X = x + (i + .5f) * kSlotW - 1.5f;
        text(g, s.s[i].label, X, 542, 16, rgb(0x23211E), 1, 1);
        if (keysOf(s.s[i].id)) { round(g, X - 27, kTop - 8, 54, kLen + 16, 6, rgb(0x24221F)); continue; }
        for (int k = 0; k <= 10; k++) line(g, X - 17, kTop + k * 19.f, X + 17, kTop + k * 19.f, rgb(0x5A5850), k % 5 ? .6f : 1.4f);
        round(g, X - 3.5f, kTop - 6, 7, kLen + 12, 3.5f, rgb(0x1C1A18));
      }
      x += ww + kGap;
    }
  }

  void drawScreen(Graphics &g) {
    rf::Engine &e = be.engine();
    GraphicsPath clip;
    roundPath(clip, 66, 40, 540, 194, 22);
    LinearGradientBrush glass(PointF(0, 39), PointF(0, 235), rgb(0x103A2D), rgb(0x0A221B));
    g.FillPath(&glass, &clip);
    g.SetClip(&clip);
    static const double marks[] = {50, 100, 200, 500, 1000, 2000, 5000, 10000};
    static const char *const names[] = {nullptr, "100", nullptr, nullptr, "1k", nullptr, nullptr, "10k"};
    for (int i = 0; i < 8; i++) {
      line(g, freqX(marks[i]), 40, freqX(marks[i]), 234, rgb(0x7FE0B0, names[i] ? 52 : 26));
      if (names[i]) text(g, names[i], freqX(marks[i]) + 4, 54, 12, rgb(0x9FF5C4, 130), 0, 0);
    }
    for (int i = 1; i < 6; i++) line(g, 66, 40 + i * kScrH / 6, 606, 40 + i * kScrH / 6, rgb(0x7FE0B0, i == 2 ? 52 : 26));

    const int type = int(be.get(rf::pType) + .5), pat = int(be.get(rf::pPattern) + .5);
    const int loop = int(rf::kLoops[int(be.get(rf::pLoop) + .5)].beats);
    const bool steep = be.get(rf::pSlope) > .5;
    const float reso = float(be.get(rf::pReso) * .01), wide = float(be.get(rf::pSpread) * .01);
    const double center = be.get(rf::pCenter), range = be.get(rf::pRange);
    const int64_t now = e.visStep.load(std::memory_order_relaxed);
    auto hzAt = [&](int64_t k, int c) {
      const float a = rf::draw(k, loop, pat, 0), b = rf::draw(k, loop, pat, 1);
      return std::clamp(center * std::exp2((c ? a + wide * (b - a) : a) * range), 20., 20000.);
    };
    { // where the cutoff can land
      const float a = freqX(std::clamp(center * std::exp2(-range), 20., 20000.)), b = freqX(std::clamp(center * std::exp2(range), 20., 20000.));
      SolidBrush area(rgb(0x7FE0B0, 16));
      g.FillRectangle(&area, a, 40.f, b - a, 194.f);
      line(g, a, 226, b, 226, rgb(0x9FF5C4, 90), 1.4f);
      line(g, a, 221, a, 231, rgb(0x9FF5C4, 90), 1.4f);
      line(g, b, 221, b, 231, rgb(0x9FF5C4, 90), 1.4f);
    }
    for (int k = 9; k >= 0; k--) // the last ten steps glow on the scale and fade away
      for (int c = 0; c < (wide > .01f ? 2 : 1); c++) {
        const float x = freqX(hzAt(now - k, c)), a = float(std::pow(1 - k / 10., 1.7)) * (c ? .5f : 1.f), rr = k ? 9.f : 16.f;
        GraphicsPath gp;
        gp.AddEllipse(x - rr, 226 - rr, 2 * rr, 2 * rr);
        PathGradientBrush glow(&gp);
        glow.SetCenterColor(rgb(0xAAFFCD, int(200 * a)));
        Color rim = rgb(0x78FFB4, 0);
        int one = 1;
        glow.SetSurroundColors(&rim, &one);
        g.FillPath(&glow, &gp);
        round(g, x - 1.7f, 219, 3.4f, 14, 1.7f, rgb(0xD8FFE8, int(255 * a)));
      }
    for (int c = wide > .01f ? 1 : 0; c >= 0; c--) { // filter curves as they sound now, right side darker
      const double hz = std::max(20.f, e.visHz[c].load(std::memory_order_relaxed));
      PointF pt[182];
      for (int i = 0; i <= 180; i++) {
        const double f = 20 * std::pow(1000., i / 180.);
        pt[i] = PointF(66 + i * 3.f, std::clamp(dbY(20 * std::log10(rf::response(f, hz, type, steep, reso) + 1e-6f)), 30.f, 250.f));
      }
      if (!c) {
        PointF fill[183];
        std::copy(pt, pt + 181, fill);
        fill[181] = PointF(606, 240);
        fill[182] = PointF(66, 240);
        LinearGradientBrush under(PointF(0, 39), PointF(0, 241), rgb(0x8CF0BE, 70), rgb(0x8CF0BE, 6));
        g.FillPolygon(&under, fill, 183);
      }
      Pen halo(rgb(0x78FFB4, c ? 20 : 45), 7), trace(rgb(c ? 0x6FC79B : 0xD8FFE8, c ? 170 : 255), c ? 1.6f : 2.2f);
      halo.SetLineJoin(LineJoinRound);
      trace.SetLineJoin(LineJoinRound);
      g.DrawLines(&halo, pt, 181);
      g.DrawLines(&trace, pt, 181);
    }
    if (overPad || pad) {
      const float x = freqX(center), y = kScrY + 14 + (kScrH - 40) * (1 - reso);
      line(g, x, 40, x, 234, rgb(0xFF6A3C, 90));
      line(g, 66, y, 606, y, rgb(0xFF6A3C, 90));
      circle(g, x, y, 7, rgb(0xFF6A3C, pad ? 255 : 190));
      circle(g, x, y, 3.4f, rgb(0x103A2D));
    }
    PointF shine[4] = {{66, 40}, {330, 40}, {220, 234}, {66, 234}};
    SolidBrush sh(rgb(0xFFFFFF, 11));
    g.FillPolygon(&sh, shine, 4);
    g.ResetClip();

    for (int i = 0; i < 2; i++) { // meters: -40 dB .. 0 dB
      float db = 20 * std::log10(e.visPeak[i].load(std::memory_order_relaxed) + 1e-6f);
      float want = std::clamp((db + 40) / 40, 0.f, 1.f);
      needle[i] += (want - needle[i]) * (want > needle[i] ? .55f : .25f);
      float x = 642 + i * 140.f, y = 112, a = float(-rf::kPi * (.8 - .6 * needle[i]));
      g.SetClip(RectF(x + 5, y + 5, 118, 74));
      line(g, x + 64, y + 92, x + 64 + std::cos(a) * 66, y + 92 + std::sin(a) * 66, rgb(0xB82A14), 2);
      g.ResetClip();
    }
    // lamps: one per step of the loop (up to 16)
    const int lamps = loop ? min(loop, 16) : 16;
    const int64_t len = loop ? loop : 16, at = ((now % len) + len) % len % 16;
    for (int i = 0; i < 16; i++) {
      float x = 643 + i * 13.6f;
      round(g, x, 212, 11, 20, 3, rgb(0x24221F, i < lamps ? 255 : 60));
      if (i < lamps) round(g, x + 2, 214, 7, 16, 2, rgb(i == int(at) ? 0xFF6A3C : 0x6B2A1C));
    }
    round(g, kDiceX, kDiceY, kDiceW, kDiceH, 5, rgb(0x24221F));
    round(g, kDiceX + 2, kDiceY + 2, kDiceW - 4, kDiceH - 4, 3, rgb(overDice ? 0xFF6A3C : 0xD9482B));
    text(g, "Dice", kDiceX + kDiceW / 2, kDiceY + 16.5f, 15, rgb(0xFFFFFF), 1, 1);
  }

  // ---- preset menu: built-in presets, own presets, "Save as"
  static constexpr float kMenuX = 642, kMenuY = 62, kMenuW = 268, kMenuH = 23, kItemH = 23, kListY = kMenuY + kMenuH + 4;
  static constexpr int kMaxRows = 20; // rows on screen before the list scrolls
  struct Entry { std::wstring name; bool own; double v[rf::kNumParams]; };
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
      for (int k = 0; k < rf::kNumParams; k++) e.v[k] = be.preset(i, k);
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
        for (int k = 0; k < rf::kNumParams && same; k++) same = std::fabs(be.get(k) - entries[i].v[k]) < 1e-9;
        if (same) return i;
      }
    return -1;
  }
  void say(const std::wstring &t) { note = t; noteEnd = GetTickCount64() + 3000; }
  void choose(int i) {
    const Entry e = entries[i];
    for (int id = 0; id < rf::kNumParams; id++)
      if (be.get(id) != e.v[id]) { be.begin(id); be.set(id, e.v[id]); be.end(id); }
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
    SetWindowPos(edit, HWND_TOP, int(kMenuX * s), int(kMenuY * s), int(142 * s), int(kMenuH * s + .5f), SWP_NOACTIVATE);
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
      double v[rf::kNumParams];
      for (int k = 0; k < rf::kNumParams; k++) v[k] = be.get(k);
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
    char b[48], t[96];
    const bool synced = be.get(rf::pSync) > .5;
    std::string info;
    for (int k = 0; k < nSlots; k++) {
      const int id = slotId[k];
      const double v = be.get(id);
      const float X = slotX[k];
      const bool hot = k == drag || (drag < 0 && k == hover);
      be.text(id, v, b, sizeof b);
      if (hot) {
        snprintf(t, sizeof t, "%s  %s", be.name(id), b);
        info = id == rf::pSpeed && synced ? "Speed  only with Sync = Free" : t;
      }
      if (const int n = keysOf(id)) { // push buttons, the pressed one is lit
        const float hh = (kLen + 8) / n;
        for (int i = 0; i < n; i++) {
          const float y = kTop - 4 + i * hh;
          const bool on = i == int(v + .5);
          round(g, X - 23, y + 1, 46, hh - 2, 4, rgb(!on ? 0x6F6D65 : id == rf::pType ? 0x8E2A15 : 0x255A54));
          LinearGradientBrush cap(PointF(0, y), PointF(0, y + hh), rgb(!on ? 0xF7F5EE : id == rf::pType ? 0xF0633F : 0x5BB0A6), rgb(on ? slotSec[k]->color : 0xB5B2A8));
          round(g, X - 23, y + (on ? 3 : 1), 46, hh - 5, 4, cap);
          const Color ink = rgb(on ? 0xFFFFFF : 0x4B4842);
          const float my = y + hh / 2 - (on ? 7 : 9);
          Pen p(ink, 1.8f);
          p.SetLineJoin(LineJoinRound);
          if (id == rf::pType) {
            PointF hp[4] = {{X - 13, my + 9}, {X - 3, my - 5}, {X + 3, my - 1}, {X + 13, my - 1}}, bp[3] = {{X - 13, my + 9}, {X, my - 6}, {X + 13, my + 9}};
            if (i == rf::kLow) for (auto &q : hp) q.X = 2 * X - q.X;
            if (i == rf::kBand) g.DrawLines(&p, bp, 3); else g.DrawLines(&p, hp, 4);
          } else {
            PointF sl[3] = {{X - 13, my - 4}, {X - 1, my - 4}, {X + (i ? 5.f : 13.f), my + 9}};
            g.DrawLines(&p, sl, 3);
          }
          be.text(id, i, t, sizeof t);
          text(g, t, X, my + 25, 14, ink, 1, 1);
        }
      } else {
        const bool off = id == rf::pSpeed && synced;
        const float y = kTop + kLen * float(1 - toNorm(id, v));
        round(g, X - 17, y - 8, 34, 24, 3, rgb(0, off ? 25 : 60));
        LinearGradientBrush cap(PointF(0, y - 12.5f), PointF(0, y + 12.5f), rgb(off ? 0xC9C7BE : hot ? 0xFFFFFF : 0xF7F5EE), rgb(off ? 0xA9A79E : hot ? 0xA6A399 : 0x8A887F));
        round(g, X - 17, y - 12, 34, 24, 3, cap);
        SolidBrush band(rgb(off ? 0x8F8D84 : slotSec[k]->color));
        g.FillRectangle(&band, X - 17, y - 3, 34.f, 6.f);
      }
      if (id == rf::pSpeed && synced) strcpy(b, "synced");
      text(g, b, X, 563, 15.f, hot ? rgb(0x23211E) : rgb(0x4B4842), 1, hot ? 1 : 0);
    }
    if (overPad || pad) {
      char c[32], q[32];
      be.text(rf::pCenter, be.get(rf::pCenter), c, sizeof c);
      be.text(rf::pReso, be.get(rf::pReso), q, sizeof q);
      info = std::string("Center  ") + c + "   Reso  " + q;
    } else if (overDice) info = "New random pattern";
    if (!info.empty()) text(g, info.c_str(), 642, 104, 16.5f, rgb(0x23211E), 0, 1);
    else if (GetTickCount64() < noteEnd) label(g, note, 642, 104, 268, rgb(0x23211E), 1);
    else text(g, "A new cutoff on every step", 642, 104, 16.5f, rgb(0x4B4842), 0, 0);
  }

  void freeBack() {
    if (!memDc) return;
    SelectObject(memDc, oldBmp);
    DeleteObject(memBmp);
    DeleteDC(memDc);
    memDc = nullptr;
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
      panel = std::make_unique<Bitmap>(w, h, PixelFormat32bppPARGB);
      Graphics g(panel.get());
      g.Clear(rgb(0x2C160C));
      quality(g, s);
      drawPanel(g);
    }
    {
      Graphics g(memDc);
      g.SetCompositingMode(CompositingModeSourceCopy);
      g.DrawImage(panel.get(), 0, 0, w, h);
      g.SetCompositingMode(CompositingModeSourceOver);
      quality(g, s);
      drawScreen(g);
      drawFaders(g);
      drawMenu(g);
    }
    BitBlt(dc, 0, 0, w, h, memDc, 0, 0, SRCCOPY);
  }

  // ---- mouse
  int hit(float x, float y) const {
    if (y < kTop - 16 || y > 568) return -1;
    for (int k = 0; k < nSlots; k++) if (std::fabs(x - slotX[k]) <= kSlotW / 2) return k;
    return -1;
  }
  void apply(int k, double v) { be.set(slotId[k], v); }
  void once(int k, double v) { be.begin(slotId[k]); apply(k, v); be.end(slotId[k]); }
  void movePad(float mx, float my, bool fine) {
    const float f = fine ? .1f : 1.f;
    const double was = rng[rf::pCenter].lo, span = std::log10(rng[rf::pCenter].hi / was);
    padN[0] = std::clamp(padN[0] + (mx - padX) / kScrW * 3 / span * f, 0., 1.);
    padN[1] = std::clamp(padN[1] - double(my - padY) / (kScrH - 40) * f, 0., 1.);
    padX = mx; padY = my;
    be.set(rf::pCenter, fromNorm(rf::pCenter, padN[0]));
    be.set(rf::pReso, fromNorm(rf::pReso, padN[1]));
  }
  void throwDice() {
    int n = int(GetTickCount() * 2654435761u >> 16) % 99 + 1; // 1..99, never the present one
    const int was = int(be.get(rf::pPattern) + .5);
    if (n >= was) n++;
    be.begin(rf::pPattern); be.set(rf::pPattern, n); be.end(rf::pPattern);
  }
  void pressKey(int k, float y) {
    const int n = keysOf(slotId[k]);
    once(k, std::clamp(int((y - kTop + 4) / ((kLen + 8) / n)), 0, n - 1));
  }
  void endDrag() {
    if (pad) {
      pad = false;
      be.end(rf::pCenter);
      be.end(rf::pReso);
      if (GetCapture() == hwnd) ReleaseCapture();
    }
    if (drag < 0) return;
    int k = drag;
    drag = -1;
    be.end(slotId[k]);
    if (GetCapture() == hwnd) ReleaseCapture();
  }

  LRESULT handle(UINT m, WPARAM wp, LPARAM lp) {
    const float s = scale(), mx = GET_X_LPARAM(lp) / s, my = GET_Y_LPARAM(lp) / s;
    switch (m) {
    case WM_ERASEBKGND: return 1;
    case WM_PAINT: {
      PAINTSTRUCT ps;
      HDC dc = BeginPaint(hwnd, &ps);
      paint(dc);
      EndPaint(hwnd, &ps);
      return 0;
    }
    case WM_TIMER: InvalidateRect(hwnd, nullptr, FALSE); return 0;
    case WM_LBUTTONDOWN: {
      if (edit) {
        if (my >= kMenuY && my <= kMenuY + kMenuH && mx >= kSaveX && mx <= kCancelX + kBtnW) { stopNaming(mx < kCancelX - 2); return 0; }
      } else if (menuOpen) { clickMenu(mx, my); return 0; }
      else if (inBox(mx, my)) { openMenu(); return 0; }
      if (edit) return 0;
      if (inDice(mx, my)) { throwDice(); return 0; }
      if (inScreen(mx, my)) {
        pad = true;
        padX = mx; padY = my;
        padN[0] = toNorm(rf::pCenter, be.get(rf::pCenter));
        padN[1] = toNorm(rf::pReso, be.get(rf::pReso));
        SetCapture(hwnd);
        be.begin(rf::pCenter);
        be.begin(rf::pReso);
        return 0;
      }
      int k = hit(mx, my);
      if (k < 0) return 0;
      if (keysOf(slotId[k])) { if (my <= kTop + kLen + 8) pressKey(k, my); return 0; }
      drag = k;
      dragY = my;
      dragN = toNorm(slotId[k], be.get(slotId[k]));
      SetCapture(hwnd);
      be.begin(slotId[k]);
      float y = kTop + kLen * float(1 - dragN);
      if (std::fabs(my - y) > 14 && my <= kTop + kLen + 14) { // click beside the cap: jump there
        dragN = std::clamp(1. - (my - kTop) / kLen, 0., 1.);
        apply(k, fromNorm(slotId[k], dragN));
      }
      return 0;
    }
    case WM_MOUSEMOVE: {
      if (pad) movePad(mx, my, (wp & MK_SHIFT) != 0);
      else if (drag >= 0) {
        float step = (dragY - my) / kLen * ((wp & MK_SHIFT) ? .1f : 1.f);
        dragY = my;
        dragN = std::clamp(dragN + step, 0., 1.);
        apply(drag, fromNorm(slotId[drag], dragN));
      } else {
        menuHover = menuOpen ? menuRow(mx, my) : -1;
        overX = menuOpen && onDelete(menuHover, mx);
        overMenu = inBox(mx, my);
        overPad = !menuOpen && inScreen(mx, my);
        overDice = !menuOpen && inDice(mx, my);
        hover = menuOpen ? -1 : hit(mx, my);
        TRACKMOUSEEVENT t = {sizeof t, TME_LEAVE, hwnd, 0};
        TrackMouseEvent(&t);
      }
      return 0;
    }
    case WM_MOUSELEAVE: hover = menuHover = -1; overMenu = overPad = overDice = false; return 0;
    case WM_LBUTTONUP: endDrag(); return 0;
    case WM_CAPTURECHANGED:
      if (reinterpret_cast<HWND>(lp) != hwnd) endDrag();
      return 0;
    case WM_LBUTTONDBLCLK: {
      if (menuOpen) return handle(WM_LBUTTONDOWN, wp, lp);
      int k = hit(mx, my);
      if (inDice(mx, my) || (k >= 0 && keysOf(slotId[k]))) return handle(WM_LBUTTONDOWN, wp, lp); // fast clicks
      if (inScreen(mx, my)) for (int id : {rf::pCenter, rf::pReso}) { be.begin(id); be.set(id, rng[id].def); be.end(id); }
      if (k >= 0) once(k, rng[slotId[k]].def);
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
      if (k < 0 || drag >= 0 || pad) return DefWindowProcW(hwnd, m, wp, lp);
      wheelRest += GET_WHEEL_DELTA_WPARAM(wp);
      int id = slotId[k];
      if (rng[id].stepped) {
        int n = wheelRest / WHEEL_DELTA;
        wheelRest -= n * WHEEL_DELTA;
        if (n) once(k, std::clamp(be.get(id) + (keysOf(id) ? -n : n), rng[id].lo, rng[id].hi));
      } else {
        double d = wheelRest / double(WHEEL_DELTA) * ((GET_KEYSTATE_WPARAM(wp) & MK_SHIFT) ? .002 : .02);
        wheelRest = 0;
        once(k, fromNorm(id, toNorm(id, be.get(id)) + d));
      }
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
} // namespace rfgui
