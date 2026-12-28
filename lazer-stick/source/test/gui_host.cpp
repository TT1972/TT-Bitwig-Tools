// Opens the plugin window in a small Windows host, uses the mouse and saves pictures.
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
#include <string>
#include <vector>
static std::atomic<int> nBegin{0}, nVal{0}, nEnd{0}, flushReq{0};
static std::atomic<double> last{0};
static std::atomic<float> peak{0};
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
  while (GetTickCount() - t < DWORD(ms)) { while (GetTickCount() - t < DWORD(ms) && PeekMessageW(&m, nullptr, 0, 0, PM_REMOVE)) { TranslateMessage(&m); DispatchMessageW(&m); } Sleep(2); }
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
#define OK(x) do { bool q = (x); printf("%s  %s\n", q ? "ok  " : "FAIL", #x); if (!q) fails++; } while (0)
int main(int argc, char **a) { // second argument "design": test the knob design instead of the first one
  int fails = 0;
  const bool design = argc > 2 && !strcmp(a[2], "design");
  Gdiplus::GdiplusStartupInput gi; ULONG_PTR tok; Gdiplus::GdiplusStartup(&tok, &gi, nullptr);
  { const wchar_t *d = design ? L"Z:\\tmp\\v\\appdata2" : L"Z:\\tmp\\v\\appdata"; CreateDirectoryW(d, nullptr); SetEnvironmentVariableW(L"APPDATA", d); DeleteFileW((std::wstring(d) + L"\\Lazer Stick\\settings.ini").c_str()); } // never touch real presets
  { wchar_t b[300]; GetEnvironmentVariableW(L"APPDATA", b, 300); printf("appdata %ls\n", b); }
  HMODULE dll = LoadLibraryA(a[1]);
  auto *en = reinterpret_cast<const clap_plugin_entry_t *>(reinterpret_cast<void *>(GetProcAddress(dll, "clap_entry")));
  en->init(a[1]);
  auto *f = static_cast<const clap_plugin_factory_t *>(en->get_factory(CLAP_PLUGIN_FACTORY_ID));
  clap_host_t host = {CLAP_VERSION_INIT, nullptr, "t", "", "", "1", hext, [](const clap_host_t *) {}, [](const clap_host_t *) {}, [](const clap_host_t *) {}};
  auto *p = f->create_plugin(f, &host, "tpop.lazer-stick");
  p->init(p);
  auto *gui = static_cast<const clap_plugin_gui_t *>(p->get_extension(p, CLAP_EXT_GUI));
  auto *par = static_cast<const clap_plugin_params_t *>(p->get_extension(p, CLAP_EXT_PARAMS));
  p->activate(p, 48000, 1, 480);
  std::atomic<bool> run{true};
  std::thread audio([&] {
    std::vector<float> ol(480), orr(480);
    clap_input_events_t in = {nullptr, zero, none};
    clap_output_events_t out = {nullptr, push};
    p->start_processing(p);
    while (run) {
      float *op[2] = {ol.data(), orr.data()};
      clap_audio_buffer_t ob{};
      ob.data32 = op; ob.channel_count = 2;
      clap_process_t pr{};
      pr.frames_count = 480; pr.audio_outputs = &ob; pr.audio_outputs_count = 1;
      pr.in_events = &in; pr.out_events = &out;
      p->process(p, &pr);
      float m = 0; for (float x : ol) m = max(m, std::fabs(x)); peak = m;
      Sleep(10);
    }
    p->stop_processing(p);
  });
  SetCursorPos(1590, 1190); // the real pointer must not send moves into the window
  pump(100);
  uint32_t W = 0, H = 0;
  auto val = [&](int id) { double v = -1; par->get_value(p, clap_id(id), &v); return v; };
  for (int round = 0; round < 3; round++) { // open and close repeatedly
    OK(gui->create(p, CLAP_WINDOW_API_WIN32, false));
    OK(gui->get_size(p, &W, &H) && W == 960 && H == 720);
    HWND top = CreateWindowExW(0, L"STATIC", L"host", WS_POPUP | WS_CLIPCHILDREN, 0, 0, 1440, 1080, nullptr, nullptr, nullptr, nullptr);
    ShowWindow(top, SW_SHOW); pump(100); SetCursorPos(1590, 1190); pump(100);
    clap_window_t cw{}; cw.api = CLAP_WINDOW_API_WIN32; cw.win32 = top;
    OK(gui->set_parent(p, &cw)); OK(gui->show(p));
    HWND h = GetWindow(top, GW_CHILD);
    auto send = [&](UINT m, int x, int y, WPARAM w = 0) { SendMessageW(h, m, w, MAKELPARAM(x, y)); };
    pump(300);
    if (design) {
      auto click = [&](int cx, int cy) { send(WM_LBUTTONDOWN, cx, cy, MK_LBUTTON); send(WM_LBUTTONUP, cx, cy); pump(60); };
      if (round == 0) { shot(h, L"Z:\\tmp\\v\\d0.png"); click(870, 45); }
      if (round == 1) { // chosen design is remembered; closed while playing must not hang on
        pump(200); shot(h, L"Z:\\tmp\\v\\d5.png");
        send(WM_LBUTTONDOWN, 758, 402, MK_LBUTTON); OK(val(2) == 1); OK(std::fabs(val(0) - 50) < .1);
      }
      if (round == 0) {
        pump(200); shot(h, L"Z:\\tmp\\v\\d1.png");
        send(WM_LBUTTONDOWN, 758, 402, MK_LBUTTON); OK(std::fabs(val(0) - 50) < .1 && std::fabs(val(1) - 50) < .1); /* capture makes the system report the real pointer, so check before pumping */ pump(150); OK(peak > .02f);
        send(WM_MOUSEMOVE, 826, 334, MK_LBUTTON); OK(std::fabs(val(0) - 75) < .1 && std::fabs(val(1) - 75) < .1); pump(500); shot(h, L"Z:\\tmp\\v\\d2.png");
        send(WM_LBUTTONUP, 826, 334); OK(val(2) == 0);
        click(766, 640); OK(val(2) == 1); shot(h, L"Z:\\tmp\\v\\d3.png"); click(766, 640); OK(val(2) == 0);
        click(862, 640); OK(val(27) == 0); click(862, 640); OK(val(27) == 1);
        send(WM_LBUTTONDOWN, 662, 632, MK_LBUTTON); OK(val(2) == 1); send(WM_LBUTTONUP, 662, 632); OK(val(2) == 0);
        click(516, 44); OK(val(28) == 1); click(368, 384); OK(val(29) == 1); shot(h, L"Z:\\tmp\\v\\d7.png"); click(516, 44); click(516, 44); click(368, 384); OK(val(28) == 0 && val(29) == 0);
        struct K { int id, x, y; };
        const K ks[28] = {{5,100,122},{10,189,122},{25,270,122},{3,378,122},{8,467,122},{9,548,122},{15,94,292},{16,173,292},{17,247,292},{11,331,292},{12,406,292},{13,481,292},{14,556,292},
                          {18,86,462},{19,158,462},{20,231,462},{21,304,462},{22,376,462},{23,466,462},{24,551,462},{26,104,632},{30,206,632},{31,275,632},{32,344,632},{33,413,632},{4,704,199},{6,786,199},{7,868,199}};
        int bad = 0;
        for (auto &k : ks) {
          double b[34]; for (int q = 0; q < 34; q++) b[q] = val(q);
          send(WM_LBUTTONDOWN, k.x, k.y, MK_LBUTTON); if (val(k.id) != b[k.id]) { bad++; printf("jump %d\n", k.id); }
          send(WM_MOUSEMOVE, k.x, k.y + (b[k.id] > 0 ? 30 : -30), MK_LBUTTON); if (k.id == 13) { pump(80); shot(h, L"Z:\\tmp\\v\\d4.png"); } send(WM_LBUTTONUP, k.x, k.y);
          for (int q = 0; q < 34; q++) if ((val(q) != b[q]) != (q == k.id)) { bad++; printf("knob %d param %d\n", k.id, q); }
          send(WM_LBUTTONDBLCLK, k.x, k.y, MK_LBUTTON); send(WM_LBUTTONUP, k.x, k.y);
          if (std::fabs(val(k.id) - b[k.id]) > 1e-9) { bad++; printf("default %d\n", k.id); }
        }
        pump(60); OK(bad == 0); OK(nBegin == nEnd);
        POINT pt = {481, 292}; ClientToScreen(h, &pt); const double d0 = val(13); SendMessageW(h, WM_MOUSEWHEEL, MAKEWPARAM(0, 120), MAKELPARAM(pt.x, pt.y)); OK(val(13) > d0);
        click(700, 85); click(700, 112 + 4 * 23); OK(val(9) == 100); click(700, 85); click(700, 112); OK(val(9) == 0);
        W = 1440; H = 1080; gui->set_size(p, W, H); send(WM_LBUTTONDOWN, 1050, 656, MK_LBUTTON); pump(500); shot(h, L"Z:\\tmp\\v\\d6.png");
        DWORD t0 = GetTickCount(); for (int i = 0; i < 30; i++) { InvalidateRect(h, nullptr, FALSE); UpdateWindow(h); } printf("draw %.1f ms per frame at 1440x1080\n", (GetTickCount() - t0) / 30.);
        send(WM_LBUTTONUP, 1050, 656);
      }
    }
    if (!design && round == 0) {
      OK(peak < 1e-6f); shot(h, L"Z:\\tmp\\v\\g1.png"); // silent until played
      send(WM_LBUTTONDOWN, 318, 205, MK_LBUTTON); pump(150);
      OK(val(2) == 1); OK(peak > .02f);
      for (int i = 0; i <= 40; i++) { send(WM_MOUSEMOVE, 318 + 4 * i, 205 - int(90 * std::sin(i * .12)), MK_LBUTTON); pump(12); }
      printf("pad x %.1f y %.1f peak %.3f\n", val(0), val(1), peak.load());
      OK(std::fabs(val(0) - (478 - 58) / 5.2) < .1); shot(h, L"Z:\\tmp\\v\\g2.png");
      send(WM_MOUSEMOVE, 900, -50, MK_LBUTTON); OK(val(0) == 100 && val(1) == 100); // outside: stays at the edge
      send(WM_MOUSEMOVE, 188, 230, MK_LBUTTON); pump(900); shot(h, L"Z:\\tmp\\v\\g3.png");
      send(WM_MOUSEMOVE, 188, 230, MK_LBUTTON); send(WM_LBUTTONUP, 188, 230); // moved again: the system may have reported the real pointer meanwhile
      OK(val(2) == 0); pump(60);
      OK(nBegin == 3 && nEnd == 3); OK(std::fabs(val(0) - 25) < .1);
      const float p1 = peak; pump(4000); printf("decay %.4f -> %.5f\n", p1, peak.load()); OK(peak < p1 * .3f);
      pump(9000); printf("rest %.6f\n", peak.load());
      send(WM_RBUTTONDOWN, 318, 205, MK_RBUTTON); send(WM_MOUSEMOVE, 330, 205, MK_RBUTTON); pump(100); OK(val(2) == 0); OK(peak < .002f); send(WM_RBUTTONUP, 330, 205); // silent move
      // fast click on the button, down and up inside one audio block: still sounds
      send(WM_LBUTTONDOWN, 672, 186, MK_LBUTTON); send(WM_LBUTTONUP, 672, 186); pump(120); OK(peak > .02f); OK(val(2) == 0);
      send(WM_LBUTTONDBLCLK, 672, 186, MK_LBUTTON); OK(val(2) == 1); pump(80); shot(h, L"Z:\\tmp\\v\\g4.png"); send(WM_LBUTTONUP, 672, 186); OK(val(2) == 0);
      // sync: speed cycles through three states, echo toggles, built-in presets leave both alone
      auto tap = [&](int cx, int cy) { send(WM_LBUTTONDOWN, cx, cy, MK_LBUTTON); send(WM_LBUTTONUP, cx, cy); pump(60); };
      tap(680, 258); OK(val(28) == 1); tap(680, 258); OK(val(28) == 2); tap(840, 258); OK(val(29) == 1);
      tap(700, 85); tap(700, 74 + 23 + 4 + 11 + 23); OK(val(3) == 1.6); OK(val(28) == 2 && val(29) == 1);
      tap(700, 85); tap(700, 74 + 23 + 4 + 11); OK(val(3) == 6); shot(h, L"Z:\\tmp\\v\\g10.png");
      tap(680, 258); OK(val(28) == 0); tap(840, 258); OK(val(29) == 0);
      // hold
      send(WM_LBUTTONDOWN, 785, 158, MK_LBUTTON); send(WM_LBUTTONUP, 785, 158); OK(val(2) == 1);
      send(WM_LBUTTONDOWN, 318, 205, MK_LBUTTON); send(WM_LBUTTONUP, 318, 205); OK(val(2) == 1); // pad does not end the hold
      pump(5000); OK(peak > .02f); shot(h, L"Z:\\tmp\\v\\g5.png");
      send(WM_LBUTTONDOWN, 785, 158, MK_LBUTTON); send(WM_LBUTTONUP, 785, 158); OK(val(2) == 0);
      // pad without playing
      send(WM_LBUTTONDOWN, 785, 208, MK_LBUTTON); send(WM_LBUTTONUP, 785, 208); OK(val(27) == 0);
      send(WM_LBUTTONDOWN, 400, 205, MK_LBUTTON); OK(val(2) == 0); send(WM_LBUTTONUP, 400, 205);
      send(WM_LBUTTONDOWN, 785, 208, MK_LBUTTON); send(WM_LBUTTONUP, 785, 208); OK(val(27) == 1);
      // every fader: drag moves exactly one parameter, double click restores it
      const int order[28] = {3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15, 16, 17, 18, 19, 20, 21, 22, 23, 24, 30, 31, 32, 33, 25, 26};
      const int secs[8] = {5, 3, 4, 3, 5, 2, 4, 2};
      float x = 48; int k = 0, bad = 0;
      for (int s : secs) { for (int i = 0; i < s; i++, k++) {
        const int X = int(x + i * 29.5f + 13); double before[34]; for (int q = 0; q < 34; q++) before[q] = val(q);
        send(WM_LBUTTONDOWN, X, 470, MK_LBUTTON); send(WM_MOUSEMOVE, X, 500, MK_LBUTTON); if (k == 13) { pump(80); shot(h, L"Z:\\tmp\\v\\g6.png"); } send(WM_LBUTTONUP, X, 500);
        for (int q = 0; q < 34; q++) if ((val(q) != before[q]) != (q == order[k])) { bad++; printf("fader %d param %d\n", k, q); }
        send(WM_LBUTTONDBLCLK, X, 500, MK_LBUTTON); send(WM_LBUTTONUP, X, 500);
        if (std::fabs(val(order[k]) - before[order[k]]) > 1e-9) { bad++; printf("default %d\n", order[k]); }
      } x += s * 29.5f + 5; }
      OK(bad == 0); pump(60); OK(nBegin == nEnd); OK(flushReq > 0);
      // presets
      auto click = [&](int cx, int cy) { send(WM_LBUTTONDOWN, cx, cy, MK_LBUTTON); send(WM_LBUTTONUP, cx, cy); pump(60); };
      auto row = [](int r) { return 74 + 23 + 4 + 11 + r * 23; };
      click(700, 85); send(WM_MOUSEMOVE, 700, row(4)); pump(60); shot(h, L"Z:\\tmp\\v\\g7.png"); click(700, row(4)); OK(val(9) == 100); OK(val(0) == 50);
      click(700, 85); click(700, row(9)); HWND ed = GetWindow(h, GW_CHILD); OK(ed != nullptr); SetWindowTextW(ed, L"Mein Lazer \u00dc"); pump(50); shot(h, L"Z:\\tmp\\v\\g8.png"); click(815, 85); OK(!IsWindow(ed));
      click(700, 85); click(700, row(0)); OK(val(9) == 0); click(700, 85); click(700, row(9)); OK(val(9) == 100); OK(val(2) == 0);
      click(700, 85); click(900, row(9)); click(890, row(9)); click(300, 550); // delete it again
      click(700, 85); click(700, row(0)); OK(val(9) == 0);
      W = 1500; H = 1080; gui->adjust_size(p, &W, &H); OK(W == 1440 && H == 1080);
      gui->set_size(p, W, H); send(WM_LBUTTONDOWN, 400, 300, MK_LBUTTON); pump(600); shot(h, L"Z:\\tmp\\v\\g9.png");
      DWORD t0 = GetTickCount(); for (int i = 0; i < 30; i++) { InvalidateRect(h, nullptr, FALSE); UpdateWindow(h); } printf("draw %.1f ms per frame at 1440x1080\n", (GetTickCount() - t0) / 30.);
      send(WM_LBUTTONUP, 400, 300);
    }
    if (!design && round == 1) { send(WM_LBUTTONDOWN, 318, 205, MK_LBUTTON); OK(val(2) == 1); } // closed while playing: must not hang on
    if (round == 2) { DestroyWindow(top); gui->destroy(p); }
    else { gui->hide(p); gui->destroy(p); DestroyWindow(top); }
    OK(val(2) == 0); OK(nBegin == nEnd || (pump(60), nBegin == nEnd));
  }
  printf("gdi objects after closing %lu\n", GetGuiResources(GetCurrentProcess(), GR_GDIOBJECTS));
  run = false; audio.join();
  p->deactivate(p); p->destroy(p); en->deinit(); FreeLibrary(dll);
  printf("fails %d\n", fails);
  fflush(stdout);
  return fails;
}
