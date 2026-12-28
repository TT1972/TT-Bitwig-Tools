// Own presets: one file per preset in %APPDATA%\Lazer Stick\Presets, content = plugin state
#pragma once
#include <algorithm>
#include <string>
#include <vector>
#include <windows.h>

namespace lzgui {
struct UserPreset { std::wstring name; std::string data; };

inline std::wstring presetDir() {
  wchar_t b[MAX_PATH * 2];
  DWORD n = GetEnvironmentVariableW(L"APPDATA", b, MAX_PATH * 2);
  return n && n < MAX_PATH * 2 ? std::wstring(b, n) + L"\\Lazer Stick\\Presets" : std::wstring();
}
inline std::wstring settingsFile() { std::wstring d = presetDir(); return d.empty() ? d : d.substr(0, d.rfind(L'\\')) + L"\\settings.ini"; }
inline std::wstring presetPath(const std::wstring &name) { return presetDir() + L"\\" + name + L".lzpreset"; }

inline std::wstring cleanName(std::wstring s) { // what is typed becomes a file name
  for (auto &c : s) if (c < 32 || wcschr(L"<>:\"/\\|?*", c)) c = L' ';
  while (!s.empty() && (s.back() == L' ' || s.back() == L'.')) s.pop_back();
  s.erase(0, s.find_first_not_of(L' '));
  if (s.empty()) return s;
  std::wstring stem = s.substr(0, s.find(L'.'));
  while (!stem.empty() && stem.back() == L' ') stem.pop_back();
  static const wchar_t *const devices[] = {L"CON", L"PRN", L"AUX", L"NUL"};
  bool dev = stem.size() == 4 && (!_wcsnicmp(stem.c_str(), L"COM", 3) || !_wcsnicmp(stem.c_str(), L"LPT", 3)) && stem[3] >= L'0' && stem[3] <= L'9';
  for (auto d : devices) dev = dev || !_wcsicmp(stem.c_str(), d);
  return dev ? L"_" + s : s;
}

inline bool readFile(const std::wstring &path, std::string &out) {
  HANDLE f = CreateFileW(path.c_str(), GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_DELETE, nullptr, OPEN_EXISTING, 0, nullptr);
  if (f == INVALID_HANDLE_VALUE) return false;
  char b[8192];
  DWORD n = 0;
  bool ok = ReadFile(f, b, sizeof b, &n, nullptr) != 0;
  CloseHandle(f);
  out.assign(b, n);
  return ok;
}
inline std::vector<UserPreset> loadPresets() {
  std::vector<UserPreset> v;
  if (presetDir().empty()) return v;
  WIN32_FIND_DATAW d;
  HANDLE h = FindFirstFileW(presetPath(L"*").c_str(), &d);
  if (h == INVALID_HANDLE_VALUE) return v;
  do {
    std::wstring n = d.cFileName;
    if ((d.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) || n.size() < 10) continue;
    n.resize(n.size() - 9); // ".lzpreset"
    UserPreset p{n, {}};
    if (readFile(presetPath(n), p.data)) v.push_back(std::move(p));
  } while (FindNextFileW(h, &d) && v.size() < 500);
  FindClose(h);
  std::sort(v.begin(), v.end(), [](const UserPreset &a, const UserPreset &b) { return lstrcmpiW(a.name.c_str(), b.name.c_str()) < 0; });
  return v;
}
inline bool savePreset(const std::wstring &name, const std::string &data) { // new file first, then swap: never half a preset
  std::wstring dir = presetDir();
  if (dir.empty() || name.empty()) return false;
  CreateDirectoryW(dir.substr(0, dir.rfind(L'\\')).c_str(), nullptr);
  CreateDirectoryW(dir.c_str(), nullptr);
  std::wstring tmp = presetPath(name) + L".tmp";
  HANDLE f = CreateFileW(tmp.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, 0, nullptr);
  if (f == INVALID_HANDLE_VALUE) return false;
  DWORD n = 0;
  bool ok = WriteFile(f, data.data(), DWORD(data.size()), &n, nullptr) && n == data.size();
  ok = CloseHandle(f) && ok;
  ok = ok && MoveFileExW(tmp.c_str(), presetPath(name).c_str(), MOVEFILE_REPLACE_EXISTING);
  if (!ok) DeleteFileW(tmp.c_str());
  return ok;
}
inline bool deletePreset(const std::wstring &name) { return DeleteFileW(presetPath(name).c_str()) != 0; }
} // namespace lzgui
