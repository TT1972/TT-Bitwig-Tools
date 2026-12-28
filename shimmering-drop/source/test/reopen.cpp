// Opens and closes the window in the orders hosts use. Windows frees everything GDI+ made when it is shut down, Wine
// does not, so this test watches the calls and reports every use of an object from before a shutdown.
#include <algorithm>
using std::max; using std::min;
#include <windows.h>
#include <objidl.h>
#include <gdiplus.h>
#include <clap/clap.h>
#include <cstdio>
#include <cstring>
using namespace Gdiplus;
static int running = 0, generation = 0, madeIn = -1, stale = 0, starts = 0, clones = 0;
static void *generic = nullptr;
static decltype(&GdiplusStartup) oStart;
static decltype(&GdiplusShutdown) oStop;
typedef int(WINAPI *Get)(void **);
typedef int(WINAPI *Clone)(const void *, void **);
static Get oGet;
static Clone oClone;
static Status WINAPI hStart(ULONG_PTR *t, const GdiplusStartupInput *i, GdiplusStartupOutput *o) { running++; starts++; return oStart(t, i, o); }
static void WINAPI hStop(ULONG_PTR t) { if (!--running) generation++; oStop(t); }
static int WINAPI hGet(void **f) { int r = oGet(f); generic = *f; madeIn = generation; return r; }
static int WINAPI hClone(const void *f, void **o) { clones++; if (f == generic && madeIn != generation) stale++; return oClone(f, o); }
static void *hook(HMODULE m, const char *name, void *to) { // replaces an entry of the plugin's import table
  auto *b = reinterpret_cast<BYTE *>(m);
  auto *nt = reinterpret_cast<IMAGE_NT_HEADERS *>(b + reinterpret_cast<IMAGE_DOS_HEADER *>(b)->e_lfanew);
  auto *d = reinterpret_cast<IMAGE_IMPORT_DESCRIPTOR *>(b + nt->OptionalHeader.DataDirectory[IMAGE_DIRECTORY_ENTRY_IMPORT].VirtualAddress);
  for (; d->Name; d++) {
    if (_stricmp(reinterpret_cast<char *>(b + d->Name), "gdiplus.dll")) continue;
    auto *n = reinterpret_cast<IMAGE_THUNK_DATA *>(b + d->OriginalFirstThunk), *f = reinterpret_cast<IMAGE_THUNK_DATA *>(b + d->FirstThunk);
    for (; n->u1.AddressOfData; n++, f++)
      if (!strcmp(reinterpret_cast<char *>(b + n->u1.AddressOfData + 2), name)) {
        DWORD old;
        VirtualProtect(&f->u1.Function, sizeof(void *), PAGE_READWRITE, &old);
        void *was = reinterpret_cast<void *>(f->u1.Function);
        f->u1.Function = reinterpret_cast<ULONG_PTR>(to);
        return was;
      }
  }
  printf("import %s not found\n", name);
  exit(2);
}
static void pump(int ms) {
  DWORD t = GetTickCount();
  MSG m;
  while (GetTickCount() - t < DWORD(ms)) { while (GetTickCount() - t < DWORD(ms) && PeekMessageW(&m, nullptr, 0, 0, PM_REMOVE)) { TranslateMessage(&m); DispatchMessageW(&m); } Sleep(2); }
}
int main(int, char **a) {
  HMODULE dll = LoadLibraryA(a[1]);
  if (!dll) return 3;
  oStart = reinterpret_cast<decltype(oStart)>(hook(dll, "GdiplusStartup", reinterpret_cast<void *>(hStart)));
  oStop = reinterpret_cast<decltype(oStop)>(hook(dll, "GdiplusShutdown", reinterpret_cast<void *>(hStop)));
  oGet = reinterpret_cast<Get>(hook(dll, "GdipStringFormatGetGenericTypographic", reinterpret_cast<void *>(hGet)));
  oClone = reinterpret_cast<Clone>(hook(dll, "GdipCloneStringFormat", reinterpret_cast<void *>(hClone)));
  auto *en = reinterpret_cast<const clap_plugin_entry_t *>(reinterpret_cast<void *>(GetProcAddress(dll, "clap_entry")));
  clap_host_t host = {CLAP_VERSION_INIT, nullptr, "t", "", "", "1", [](const clap_host_t *, const char *) -> const void * { return nullptr; }, [](const clap_host_t *) {}, [](const clap_host_t *) {}, [](const clap_host_t *) {}};
  int bad = 0;
  for (int load = 0; load < 2; load++) { // the host may also end and start the whole plugin again
    if (!en->init(a[1])) bad++;
    auto *f = static_cast<const clap_plugin_factory_t *>(en->get_factory(CLAP_PLUGIN_FACTORY_ID));
    const char *id = f->get_plugin_descriptor(f, 0)->id;
    const clap_plugin_t *p[2] = {f->create_plugin(f, &host, id), f->create_plugin(f, &host, id)};
    const clap_plugin_gui_t *g[2];
    for (int i = 0; i < 2; i++) { p[i]->init(p[i]); p[i]->activate(p[i], 48000, 1, 512); g[i] = static_cast<const clap_plugin_gui_t *>(p[i]->get_extension(p[i], CLAP_EXT_GUI)); }
    auto open = [&](int i, bool scale) {
      HWND top = CreateWindowExW(0, L"STATIC", L"host", WS_POPUP | WS_CLIPCHILDREN, 0, 0, 1000, 760, nullptr, nullptr, nullptr, nullptr);
      ShowWindow(top, SW_SHOW);
      if (!g[i]->create(p[i], CLAP_WINDOW_API_WIN32, false)) bad++;
      if (scale) g[i]->set_scale(p[i], 1.25);
      clap_window_t w{}; w.api = CLAP_WINDOW_API_WIN32; w.win32 = top;
      if (!g[i]->set_parent(p[i], &w) || !g[i]->show(p[i])) bad++;
      pump(120);
      return top;
    };
    for (int r = 0; r < 8; r++) {
      HWND top = open(0, r & 1);
      if (r == 2) { g[0]->hide(p[0]); pump(60); g[0]->show(p[0]); pump(100); }            // hidden and shown again
      if (r == 3) { HWND t2 = open(1, false); g[1]->hide(p[1]); g[1]->destroy(p[1]); DestroyWindow(t2); pump(100); } // second instance
      if (r == 4) { DestroyWindow(top); g[0]->hide(p[0]); g[0]->destroy(p[0]); }          // parent goes first
      else if (r == 5) { g[0]->destroy(p[0]); DestroyWindow(top); }                       // without hide
      else { g[0]->hide(p[0]); g[0]->destroy(p[0]); DestroyWindow(top); }
      pump(20);
    }
    if (!g[0]->create(p[0], CLAP_WINDOW_API_WIN32, false)) bad++; // created but never shown
    g[0]->destroy(p[0]);
    for (auto *q : p) { q->deactivate(q); q->destroy(q); }
    en->deinit();
  }
  printf("starts %d, still running %d, text calls %d, uses of freed objects %d, bad %d\n", starts, running, clones, stale, bad);
  FreeLibrary(dll);
  fflush(stdout);
  return bad || stale || running;
}
