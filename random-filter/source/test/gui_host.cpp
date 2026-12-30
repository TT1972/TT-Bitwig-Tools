// Opens the plugin window in a small Windows host, plays chords through it, uses the mouse and saves pictures.
#include <algorithm>
using std::max; using std::min;
#include <windows.h>
#include <objidl.h>
#include <gdiplus.h>
#include <clap/clap.h>
#include <atomic>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <thread>
#include <vector>
static std::atomic<int> nBegin{0}, nVal{0}, nEnd{0}, flushReq{0};
static std::atomic<double> last{0};
static bool push(const clap_output_events_t *, const clap_event_header_t *h) {
  if (h->type == CLAP_EVENT_PARAM_GESTURE_BEGIN) nBegin++;
  if (h->type == CLAP_EVENT_PARAM_GESTURE_END) nEnd++;
  if (h->type == CLAP_EVENT_PARAM_VALUE) { nVal++; last = reinterpret_cast<const clap_event_param_value_t *>(h)->value; }
  return true;
}
static const clap_host_params_t hp = {[](const clap_host_t *, clap_param_rescan_flags) {}, [](const clap_host_t *, clap_id, clap_param_clear_flags) {}, [](const clap_host_t *) { flushReq++; }};
static const void *hext(const clap_host_t *, const char *id) { return strcmp(id, CLAP_EXT_PARAMS) ? nullptr : &hp; }
static uint32_t zero(const clap_input_events_t *) { return 0; }
static const clap_event_header_t *none(const clap_input_events_t *, uint32_t) { return nullptr; }
static void pump(int ms) {
  DWORD t = GetTickCount();
  MSG m;
  while (GetTickCount() - t < DWORD(ms)) { while (PeekMessageW(&m, nullptr, 0, 0, PM_REMOVE)) { TranslateMessage(&m); DispatchMessageW(&m); } Sleep(2); }
}
static void shot(HWND h, const wchar_t *file) {
  RECT r; GetClientRect(h, &r);
  HDC dc = GetDC(h), m = CreateCompatibleDC(dc);
  HBITMAP b = CreateCompatibleBitmap(dc, r.right, r.bottom);
  HGDIOBJ o = SelectObject(m, b);
  BitBlt(m, 0, 0, r.right, r.bottom, dc, 0, 0, SRCCOPY);
  SelectObject(m, o);
  { Gdiplus::Bitmap bm(b, nullptr); CLSID png = {0x557cf406, 0x1a04, 0x11d3, {0x9a, 0x73, 0, 0, 0xf8, 0x1e, 0xf3, 0x2e}}; bm.Save(file, &png, nullptr); }
  DeleteObject(b); DeleteDC(m); ReleaseDC(h, dc);
}
#define OK(x) do { bool good_ = (x); printf("%s  %s\n", good_ ? "ok  " : "FAIL", #x); if (!good_) fails++; } while (0)
int main(int, char **a) {
  int fails = 0;
  Gdiplus::GdiplusStartupInput gi; ULONG_PTR tok; Gdiplus::GdiplusStartup(&tok, &gi, nullptr);
  CreateDirectoryW(L"Z:\\tmp\\v\\appdata", nullptr); SetEnvironmentVariableW(L"APPDATA", L"Z:\\tmp\\v\\appdata"); // never touch real presets
  { wchar_t b[300]; GetEnvironmentVariableW(L"APPDATA", b, 300); printf("appdata %ls\n", b); }
  HMODULE dll = LoadLibraryA(a[1]);
  auto *en = reinterpret_cast<const clap_plugin_entry_t *>(reinterpret_cast<void *>(GetProcAddress(dll, "clap_entry")));
  en->init(a[1]);
  auto *f = static_cast<const clap_plugin_factory_t *>(en->get_factory(CLAP_PLUGIN_FACTORY_ID));
  clap_host_t host = {CLAP_VERSION_INIT, nullptr, "t", "", "", "1", hext, [](const clap_host_t *) {}, [](const clap_host_t *) {}, [](const clap_host_t *) {}};
  auto *p = f->create_plugin(f, &host, "tt-tools.random-filter");
  p->init(p);
  auto *gui = static_cast<const clap_plugin_gui_t *>(p->get_extension(p, CLAP_EXT_GUI));
  auto *par = static_cast<const clap_plugin_params_t *>(p->get_extension(p, CLAP_EXT_PARAMS));
  p->activate(p, 48000, 1, 480);
  std::atomic<bool> run{true};
  std::thread audio([&] {
    std::vector<float> l(480), r(480), ol(480), orr(480);
    double ph[4]{}, t = 0, lp = 0;
    const double fr[4] = {130.8, 155.6, 196, 233.1};
    clap_input_events_t in = {nullptr, zero, none};
    clap_output_events_t out = {nullptr, push};
    p->start_processing(p);
    while (run) {
      for (int i = 0; i < 480; i++, t += 1 / 48000.) {
        double x = 0;
        for (int k = 0; k < 4; k++) { ph[k] += fr[k] / 48000; ph[k] -= std::floor(ph[k]); x += (2 * ph[k] - 1) * .15; }
        lp += .15 * (x * (std::fmod(t, 4) < 2.2 ? 1 : 0) - lp);
        l[i] = r[i] = float(lp);
      }
      float *ip[2] = {l.data(), r.data()}, *op[2] = {ol.data(), orr.data()};
      clap_audio_buffer_t ib{}, ob{};
      ib.data32 = ip; ob.data32 = op; ib.channel_count = ob.channel_count = 2;
      clap_process_t pr{};
      pr.frames_count = 480; pr.audio_inputs = &ib; pr.audio_outputs = &ob; pr.audio_inputs_count = pr.audio_outputs_count = 1;
      pr.in_events = &in; pr.out_events = &out;
      p->process(p, &pr);
      Sleep(10);
    }
    p->stop_processing(p);
  });
  uint32_t W = 0, H = 0;
  for (int round = 0; round < 3; round++) { // open and close repeatedly
    OK(gui->create(p, CLAP_WINDOW_API_WIN32, false));
    OK(gui->get_size(p, &W, &H) && W == 960 && H == 600);
    HWND top = CreateWindowExW(0, L"STATIC", L"host", WS_POPUP | WS_CLIPCHILDREN, 0, 0, 1440, 900, nullptr, nullptr, nullptr, nullptr);
    ShowWindow(top, SW_SHOW);
    clap_window_t cw{}; cw.api = CLAP_WINDOW_API_WIN32; cw.win32 = top;
    OK(gui->set_parent(p, &cw));
    OK(gui->show(p));
    HWND h = GetWindow(top, GW_CHILD);
    pump(round ? 300 : 2100);
    if (round == 0) {
      double v0, v, q0, q;
      auto get = [&](int id) { double x = -1; par->get_value(p, clap_id(id), &x); return x; };
      auto msg = [&](UINT m, WPARAM w, int x, int y) { SendMessageW(h, m, w, MAKELPARAM(x, y)); };
      auto click = [&](int x, int y) { msg(WM_LBUTTONDOWN, MK_LBUTTON, x, y); msg(WM_LBUTTONUP, 0, x, y); pump(60); };
      auto rowY = [](int r) { return 100 + r * 23; };
      shot(h, L"Z:\\tmp\\v\\gui1.png");
      // fader: Balance is the fourth slot
      const int bx = 48 + 3 * 64 + 30;
      v0 = get(3);
      const int y = int(318 + 190 * (1 - v0 / 100));
      msg(WM_LBUTTONDOWN, MK_LBUTTON, bx, y);
      for (int d = 0; d <= 57; d += 3) msg(WM_MOUSEMOVE, MK_LBUTTON, bx, y + d);
      msg(WM_LBUTTONUP, 0, bx, y + 57); pump(60);
      v = get(3);
      OK(std::fabs(v - (v0 - 30)) < .6); OK(last == v); OK(nBegin == 1 && nEnd == 1 && nVal > 5);
      msg(WM_LBUTTONDBLCLK, 0, bx, 400); msg(WM_LBUTTONUP, 0, bx, 400); OK(get(3) == v0);
      // push buttons
      const int tx = 78, sx = int(48 + 5 * 64 + 15 + 3 * 64 + 30);
      click(tx, 340); OK(get(0) == 0); click(tx, 410); OK(get(0) == 1); shot(h, L"Z:\\tmp\\v\\gui2.png"); click(tx, 490); OK(get(0) == 2);
      click(sx, 480); OK(get(8) == 1); click(sx, 340); OK(get(8) == 0);
      // display: right = higher center, up = more resonance
      v0 = get(5); q0 = get(7);
      msg(WM_MOUSEMOVE, 0, 300, 150); msg(WM_LBUTTONDOWN, MK_LBUTTON, 300, 150);
      for (int d = 0; d <= 60; d += 5) msg(WM_MOUSEMOVE, MK_LBUTTON, 300 + d, 150 - d / 2);
      pump(60); shot(h, L"Z:\\tmp\\v\\gui3.png");
      msg(WM_LBUTTONUP, 0, 360, 120); pump(60);
      v = get(5); q = get(7);
      printf("pad: center %.0f -> %.0f, reso %.1f -> %.1f\n", v0, v, q0, q);
      OK(std::fabs(std::log10(v / v0) - 60 / 180.) < .01); OK(std::fabs(q - q0 - 30 / 1.54) < .5); OK(nBegin == nEnd);
      msg(WM_LBUTTONDBLCLK, 0, 300, 150); OK(get(5) == v0 && get(7) == q0);
      // dice, wheel
      for (int i = 0; i < 20; i++) { v0 = get(12); click(888, 222); v = get(12); if (v == v0 || v < 1 || v > 100) { OK(false); } }
      POINT pt = {48 + 64 + 30, 400}; ClientToScreen(h, &pt);
      v0 = get(1); SendMessageW(h, WM_MOUSEWHEEL, MAKEWPARAM(0, 120), MAKELPARAM(pt.x, pt.y)); OK(get(1) == v0 + 1);
      // presets: all built-in ones, then own ones
      for (int i = 7; i >= 0; i--) {
        click(700, 73); msg(WM_MOUSEMOVE, 0, 700, rowY(i)); pump(50);
        if (i == 3) shot(h, L"Z:\\tmp\\v\\gui4.png");
        click(700, rowY(i)); msg(WM_MOUSEMOVE, 0, 700, 590); pump(700);
        wchar_t fn[60]; swprintf(fn, 60, L"Z:\\tmp\\v\\preset%d.png", i); shot(h, fn);
        OK(nBegin == nEnd);
      }
      OK(get(0) == 2 && get(1) == 10 && get(3) == 90 && get(5) == 900 && get(12) == 1);
      click(700, 73); click(60, 400); OK(get(0) == 2); // closes the menu, must not press the button below
      click(tx, 340);
      click(700, 73); click(700, rowY(8));
      HWND ed = GetWindow(h, GW_CHILD); OK(ed != nullptr);
      SetWindowTextW(ed, L"Tr\u00f6pfchen: 1/2?"); pump(60); click(815, 73); OK(!IsWindow(ed));
      click(700, 73); click(700, rowY(0)); OK(get(0) == 2);
      click(700, 73); click(700, rowY(8)); OK(get(0) == 0);
      shot(h, L"Z:\\tmp\\v\\gui5.png");
      click(700, 73); click(900, rowY(8)); click(890, rowY(8)); click(300, 580);
      click(700, 73); click(700, rowY(8)); ed = GetWindow(h, GW_CHILD); OK(ed != nullptr); // row 8 is "Save as" again: preset deleted
      SendMessageW(ed, WM_KEYDOWN, VK_ESCAPE, 0); OK(!IsWindow(ed));
      click(700, 73); click(700, rowY(0));
      W = 1500; H = 900; gui->adjust_size(p, &W, &H); OK(W == 1440 && H == 900);
      gui->set_size(p, W, H); pump(200); shot(h, L"Z:\\tmp\\v\\gui6.png");
      DWORD t = GetTickCount(); for (int i = 0; i < 30; i++) { InvalidateRect(h, nullptr, FALSE); UpdateWindow(h); } printf("draw %.1f ms per frame at 1440x900\n", (GetTickCount() - t) / 30.);
    }
    if (round == 1) { auto c = [&](int y) { SendMessageW(h, WM_LBUTTONDOWN, MK_LBUTTON, MAKELPARAM(700, y)); SendMessageW(h, WM_LBUTTONUP, 0, MAKELPARAM(700, y)); }; c(73); c(100 + 8 * 23); OK(GetWindow(h, GW_CHILD) != nullptr); } // closed while the name field is open
    if (round == 2) { DestroyWindow(top); gui->destroy(p); } // parent goes first
    else { gui->hide(p); gui->destroy(p); DestroyWindow(top); }
    pump(30);
  }
  DWORD go0 = GetGuiResources(GetCurrentProcess(), GR_GDIOBJECTS);
  printf("gdi objects after closing %lu\n", go0);
  run = false; audio.join();
  p->deactivate(p); p->destroy(p); en->deinit(); FreeLibrary(dll);
  printf("fails %d\n", fails);
  fflush(stdout);
  return fails;
}
