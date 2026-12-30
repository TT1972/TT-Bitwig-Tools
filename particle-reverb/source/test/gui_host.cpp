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
#define OK(x) do { bool q = (x); printf("%s  %s\n", q ? "ok  " : "FAIL", #x); if (!q) fails++; } while (0)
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
  auto *p = f->create_plugin(f, &host, "tt-tools.particle-reverb");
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
      double v0, v;
      auto val = [&](int id) { double q; par->get_value(p, clap_id(id), &q); return q; };
      auto click = [&](int cx, int cy) { SendMessageW(h, WM_LBUTTONDOWN, MK_LBUTTON, MAKELPARAM(cx, cy)); SendMessageW(h, WM_LBUTTONUP, 0, MAKELPARAM(cx, cy)); pump(80); };
      shot(h, L"Z:\\tmp\\v\\gui1.png");
      const int x = 209; // Mix
      v0 = val(3);
      int y = int(318 + 190 * (1 - v0 / 100));
      SendMessageW(h, WM_LBUTTONDOWN, MK_LBUTTON, MAKELPARAM(x, y));
      for (int d = 0; d <= 57; d += 3) SendMessageW(h, WM_MOUSEMOVE, MK_LBUTTON, MAKELPARAM(x, y + d));
      SendMessageW(h, WM_LBUTTONUP, 0, MAKELPARAM(x, y + 57));
      pump(100);
      v = val(3);
      printf("drag 57 px: %.1f -> %.1f, host saw %.1f; begin %d values %d end %d flush %d\n", v0, v, last.load(), nBegin.load(), nVal.load(), nEnd.load(), flushReq.load());
      OK(std::fabs(v - (v0 - 30)) < .6); OK(last == v); OK(nBegin == 1 && nEnd == 1 && nVal > 5);
      SendMessageW(h, WM_LBUTTONDBLCLK, 0, MAKELPARAM(x, 400)); pump(60); OK(val(3) == v0); OK(nBegin == nEnd);
      POINT pt = {x, 400}; ClientToScreen(h, &pt);
      SendMessageW(h, WM_MOUSEWHEEL, MAKEWPARAM(0, 120), MAKELPARAM(pt.x, pt.y)); OK(std::fabs(val(3) - v0 - 2) < 1e-6);
      SendMessageW(h, WM_LBUTTONDBLCLK, 0, MAKELPARAM(x, 400));
      const int bx[3] = {668, 722, 776};
      for (int i : {1, 2, 0}) { click(bx[i], 222); OK(val(0) == i); }
      click(835, 222); OK(val(4) == 1); SendMessageW(h, WM_LBUTTONDBLCLK, 0, MAKELPARAM(835, 222)); OK(val(4) == 0);
      click(884, 222); OK(val(15) == 1); click(884, 222); OK(val(15) == 0); OK(nBegin == nEnd);
      auto rowY = [](int r) { return 100 + r * 23; };
      const double want[8][2] = {{0, 75}, {1, 75}, {2, 75}, {0, 88}, {0, 45}, {1, 90}, {2, 70}, {2, 98}}; // Mode, Decay
      for (int i : {1, 2, 3, 4, 5, 6, 7, 0}) { // preset menu
        click(700, 73);
        if (i == 3) { SendMessageW(h, WM_MOUSEMOVE, 0, MAKELPARAM(700, rowY(i))); pump(60); shot(h, L"Z:\\tmp\\v\\gui4.png"); }
        click(700, rowY(i)); OK(val(0) == want[i][0] && val(1) == want[i][1]); OK(nBegin == nEnd);
        if (i == 7) { pump(2500); shot(h, L"Z:\\tmp\\v\\gui5.png"); }
      }
      int e0 = nEnd;
      click(700, 73); click(78, 400); OK(val(1) == 75); OK(nEnd == e0); // open, click elsewhere: closes, moves nothing
      // own presets (APPDATA points to an empty test folder)
      auto exists = [](const wchar_t *n) { wchar_t b[600]; GetEnvironmentVariableW(L"APPDATA", b, 400); wcscat(b, L"\\Particle Reverb\\Presets\\"); wcscat(b, n); return GetFileAttributesW(b) != INVALID_FILE_ATTRIBUTES; };
      click(776, 222); click(700, 73); click(700, rowY(8)); // Save as
      HWND ed = GetWindow(h, GW_CHILD); OK(ed != nullptr);
      SetWindowTextW(ed, L"Tr\u00f6pfchen: 1?"); click(815, 73); OK(!IsWindow(ed)); OK(exists(L"Tr\u00f6pfchen  1.prpreset"));
      click(700, 73); click(700, rowY(0)); OK(val(0) == 0);
      click(700, 73); click(700, rowY(8)); OK(val(0) == 2); // own preset loads
      click(700, 73); click(900, rowY(8)); OK(exists(L"Tr\u00f6pfchen  1.prpreset")); click(890, rowY(8)); OK(!exists(L"Tr\u00f6pfchen  1.prpreset"));
      click(300, 150); click(700, 73); click(700, rowY(0)); OK(val(0) == 0); OK(nBegin == nEnd);
      W = 1500; H = 900; gui->adjust_size(p, &W, &H); OK(W == 1440 && H == 900);
      gui->set_size(p, W, H); pump(200); shot(h, L"Z:\\tmp\\v\\gui3.png");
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
