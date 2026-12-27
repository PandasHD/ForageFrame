// Author: Pandas
// Rdzen ForagerFix: proxy winmm.dll + watek roboczy + ini + log + hak Present.
#include "core.h"
#include <d3d11.h>
#include <cstdarg>
#include <cstdio>
#include <vector>
#include <atomic>

void ff_winmm_resolve(HMODULE real);

namespace {
HMODULE g_self = nullptr;
HMODULE g_real = nullptr;
std::wstring g_dir, g_ini, g_log;
// Log przez Win32 (nie stdio z CRT): watki moda moga pisac takze wtedy, gdy proces
// konczy sie przez exit() i CRT zamyka swoje strumienie (to dawalo 0xC0000005 w ucrtbase).
CRITICAL_SECTION g_logCs;
std::vector<ff::PrePresentFn> g_pre;
std::vector<ff::PresentFilterFn> g_filter;
std::vector<ff::PostPresentFn> g_post;
std::vector<ff::ConfigChangedFn> g_cfg;
std::vector<ff::TickFn> g_tick;
std::vector<ff::MenuOption> g_menu;  // wypelniane w *_Init, potem tylko czytane
std::atomic<HWND> g_hwnd{nullptr};

using PresentFn = HRESULT(STDMETHODCALLTYPE*)(IDXGISwapChain*, UINT, UINT);
using Present1Fn = HRESULT(STDMETHODCALLTYPE*)(IDXGISwapChain*, UINT, UINT, const void*);
PresentFn o_Present = nullptr;
Present1Fn o_Present1 = nullptr;

void BeforePresent(IDXGISwapChain* sc, UINT& si, UINT& fl) {
  if (!g_hwnd.load()) {
    DXGI_SWAP_CHAIN_DESC d{};
    if (SUCCEEDED(sc->GetDesc(&d)) && d.OutputWindow) {
      g_hwnd = d.OutputWindow;
      ff::Log("okno gry: %p, bufor %ux%u, swapEffect=%d, windowed=%d, gra prosi syncInterval=%u",
              (void*)d.OutputWindow, d.BufferDesc.Width, d.BufferDesc.Height, (int)d.SwapEffect,
              (int)d.Windowed, si);
    }
  }
  for (auto f : g_pre) f(sc, si, fl);
}
bool SkipPresent(IDXGISwapChain* sc) {
  for (auto f : g_filter)
    if (f(sc)) return true;
  return false;
}
void AfterPresent(IDXGISwapChain* sc) {
  for (auto f : g_post) f(sc);
}

// Blokada ponownego wejscia: inne haki w procesie (nakladka Steam, NVIDIA) potrafia
// z wnetrza oryginalnego Present wolac Present jeszcze raz przez te sama vtable.
// Wtedy przepuszczamy wywolanie prosto do oryginalu - limiter dziala tylko raz na klatke.
thread_local int t_depth = 0;
std::atomic<bool> g_reentryLogged{false};
void ModName(void* addr, char* out, size_t n) {
  HMODULE m = nullptr;
  out[0] = 0;
  if (GetModuleHandleExA(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                         (LPCSTR)addr, &m) && m) {
    char p[MAX_PATH];
    GetModuleFileNameA(m, p, MAX_PATH);
    const char* s = strrchr(p, '\\');
    snprintf(out, n, "%s+0x%lx", s ? s + 1 : p, (unsigned long)((char*)addr - (char*)m));
  } else {
    snprintf(out, n, "?%p", addr);
  }
}
void NoteReentry(void* caller) {
  if (!g_reentryLogged.exchange(true)) {
    char c[300];
    ModName(caller, c, sizeof c);
    ff::Log("Present wywolany ponownie z wnetrza Present, wolajacy: %s", c);
  }
}

HRESULT STDMETHODCALLTYPE hk_Present(IDXGISwapChain* sc, UINT si, UINT fl) {
  if (t_depth > 0) {
    NoteReentry(__builtin_return_address(0));
    return o_Present(sc, si, fl);
  }
  static std::atomic<bool> first{true};
  if (first.exchange(false)) {
    char c[300], o[300];
    ModName(__builtin_return_address(0), c, sizeof c);
    ModName((void*)o_Present, o, sizeof o);
    const unsigned char* b = (const unsigned char*)o_Present;
    ff::Log("pierwszy Present od: %s; oryginal: %s, bajty %02x %02x %02x %02x %02x %02x", c, o, b[0], b[1], b[2], b[3],
            b[4], b[5]);
  }
  if (fl & DXGI_PRESENT_TEST) return o_Present(sc, si, fl);
  ++t_depth;
  BeforePresent(sc, si, fl);
  HRESULT hr = S_OK;
  if (!SkipPresent(sc)) {  // pominieta klatka: gra policzyla krok, ale obrazu nie pokazujemy
    hr = o_Present(sc, si, fl);
    AfterPresent(sc);
  }
  --t_depth;
  return hr;
}
HRESULT STDMETHODCALLTYPE hk_Present1(IDXGISwapChain* sc, UINT si, UINT fl, const void* p) {
  if (t_depth > 0) {
    NoteReentry(__builtin_return_address(0));
    return o_Present1(sc, si, fl, p);
  }
  if (fl & DXGI_PRESENT_TEST) return o_Present1(sc, si, fl, p);
  ++t_depth;
  BeforePresent(sc, si, fl);
  HRESULT hr = S_OK;
  if (!SkipPresent(sc)) {
    hr = o_Present1(sc, si, fl, p);
    AfterPresent(sc);
  }
  --t_depth;
  return hr;
}

BOOL CALLBACK FindGameWnd(HWND h, LPARAM lp) {
  DWORD pid = 0;
  GetWindowThreadProcessId(h, &pid);
  wchar_t cls[64];
  if (pid == GetCurrentProcessId() && IsWindowVisible(h) && GetClassNameW(h, cls, 64) &&
      wcscmp(cls, L"ForagerFixDummy") != 0) {
    *(HWND*)lp = h;
    return FALSE;
  }
  return TRUE;
}
void WaitForGameWindow() {
  for (int i = 0; i < 1200; ++i) {  // maks. 60 s
    HWND h = nullptr;
    EnumWindows(FindGameWnd, (LPARAM)&h);
    if (h) return;
    Sleep(50);
  }
}

bool PatchSlot(void** vt, int idx, void* fn, void** orig) {
  DWORD old;
  if (!VirtualProtect(&vt[idx], sizeof(void*), PAGE_EXECUTE_READWRITE, &old)) return false;
  if (vt[idx] != fn) {
    *orig = vt[idx];
    vt[idx] = fn;
  }
  VirtualProtect(&vt[idx], sizeof(void*), old, &old);
  return true;
}

// Tworzy pomocnicze urzadzenie D3D11 + swapchain, zeby poznac vtable CDXGISwapChain
// (wspolna dla wszystkich swapchainow w procesie) i podmienia w niej Present/Present1.
bool HookPresent() {
  HMODULE d3d = LoadLibraryW(L"d3d11.dll");
  if (!d3d) return false;
  auto create = (PFN_D3D11_CREATE_DEVICE_AND_SWAP_CHAIN)GetProcAddress(d3d, "D3D11CreateDeviceAndSwapChain");
  if (!create) return false;

  WNDCLASSEXW wc{sizeof(wc)};
  wc.lpfnWndProc = DefWindowProcW;
  wc.hInstance = g_self;
  wc.lpszClassName = L"ForagerFixDummy";
  RegisterClassExW(&wc);
  HWND w = CreateWindowExW(0, wc.lpszClassName, L"", WS_OVERLAPPED, 0, 0, 64, 64, nullptr, nullptr, g_self, nullptr);
  if (!w) return false;

  DXGI_SWAP_CHAIN_DESC sd{};
  sd.BufferCount = 1;
  sd.BufferDesc.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
  sd.BufferDesc.Width = 64;
  sd.BufferDesc.Height = 64;
  sd.BufferUsage = DXGI_USAGE_RENDER_TARGET_OUTPUT;
  sd.OutputWindow = w;
  sd.SampleDesc.Count = 1;
  sd.Windowed = TRUE;
  sd.SwapEffect = DXGI_SWAP_EFFECT_DISCARD;

  IDXGISwapChain* sc = nullptr;
  ID3D11Device* dev = nullptr;
  ID3D11DeviceContext* ctx = nullptr;
  HRESULT hr = create(nullptr, D3D_DRIVER_TYPE_HARDWARE, nullptr, 0, nullptr, 0, D3D11_SDK_VERSION, &sd, &sc, &dev, nullptr, &ctx);
  if (FAILED(hr))
    hr = create(nullptr, D3D_DRIVER_TYPE_WARP, nullptr, 0, nullptr, 0, D3D11_SDK_VERSION, &sd, &sc, &dev, nullptr, &ctx);
  void** vt = nullptr;
  bool has1 = false;
  if (SUCCEEDED(hr) && sc) {
    vt = *(void***)sc;
    IUnknown* sc1 = nullptr;  // IDXGISwapChain1 -> Present1 (slot 22), jesli dostepny
    static const GUID IID_SC1 = {0x790a45f7, 0x0d42, 0x4876, {0x98, 0x3a, 0x0a, 0x55, 0xcf, 0xe6, 0xf4, 0xaa}};
    if (SUCCEEDED(sc->QueryInterface(IID_SC1, (void**)&sc1)) && sc1) {
      has1 = *(void***)sc1 == vt;
      sc1->Release();
    }
  } else {
    ff::Log("BLAD: D3D11CreateDeviceAndSwapChain hr=0x%08lx", (unsigned long)hr);
  }
  if (ctx) ctx->Release();
  if (dev) dev->Release();
  if (sc) sc->Release();
  DestroyWindow(w);
  if (!vt) return false;

  // Hak zakladamy dopiero, gdy gra ma juz widoczne okno i chwile rysuje. Nakladki
  // (np. Steam) zakladaja swoje haki Present przy pierwszych klatkach gry; nasz musi
  // byc NAD nimi, inaczej nakladka i nasz hak wolaja sie w kolko (przepelnienie stosu).
  WaitForGameWindow();
  Sleep((DWORD)ff::IniInt(L"General", L"HookDelayMs", 3000));
  char m[300];
  ModName(vt[8], m, sizeof m);
  ff::Log("Present w vtable przed hakiem: %s", m);
  bool ok = PatchSlot(vt, 8, (void*)&hk_Present, (void**)&o_Present);
  if (has1) PatchSlot(vt, 22, (void*)&hk_Present1, (void**)&o_Present1);
  return ok;
}

FILETIME IniTime() {
  WIN32_FILE_ATTRIBUTE_DATA a{};
  if (!GetFileAttributesExW(g_ini.c_str(), GetFileExInfoStandard, &a)) return FILETIME{};
  return a.ftLastWriteTime;
}

DWORD WINAPI HookThread(LPVOID) {
  bool ok = HookPresent();
  ff::Log(ok ? "hak Present zalozony" : "BLAD: nie udalo sie zalozyc haka Present - mod nieaktywny");
  return 0;
}

DWORD WINAPI Worker(LPVOID) {
  ff::Log("ForagerFix start (proxy winmm.dll), folder: %ls", g_dir.c_str());
  if (GetFileAttributesW(g_ini.c_str()) == INVALID_FILE_ATTRIBUTES)
    ff::Log("UWAGA: brak ForagerFix.ini - uzywam ustawien domyslnych");
#ifdef FF_HAS_MENU
  Menu_Init();
#endif
  Display_Init();
  Fps_Init();
  if (ff::IniInt(L"General", L"Enabled", 1)) {
    HANDLE t = CreateThread(nullptr, 0, HookThread, nullptr, 0, nullptr);
    if (t) CloseHandle(t);
  } else {
    ff::Log("[General] Enabled=0 - mod wylaczony");
  }
  FILETIME last = IniTime();
  for (unsigned n = 0;; ++n) {
    Sleep(50);
    for (auto f : g_tick) f();
    if (n % 10 == 0) {
      FILETIME now = IniTime();
      if (CompareFileTime(&now, &last) != 0) {
        last = now;
        ff::Log("ForagerFix.ini zmieniony - wczytuje ponownie");
        for (auto f : g_cfg) f();
      }
    }
  }
  return 0;
}

bool IsForager() {
  wchar_t p[MAX_PATH];
  GetModuleFileNameW(nullptr, p, MAX_PATH);
  const wchar_t* n = wcsrchr(p, L'\\');
  return n && _wcsicmp(n + 1, L"Forager.exe") == 0;
}
}  // namespace

namespace ff {
const std::wstring& GameDir() { return g_dir; }
int IniInt(const wchar_t* s, const wchar_t* k, int def) { return (int)GetPrivateProfileIntW(s, k, def, g_ini.c_str()); }
std::wstring IniStr(const wchar_t* s, const wchar_t* k, const wchar_t* def) {
  wchar_t buf[512];
  GetPrivateProfileStringW(s, k, def, buf, 512, g_ini.c_str());
  return buf;
}
void IniWriteInt(const wchar_t* s, const wchar_t* k, int v) {
  WritePrivateProfileStringW(s, k, std::to_wstring(v).c_str(), g_ini.c_str());
}
void Log(const char* fmt, ...) {
  char msg[1024];
  va_list ap;
  va_start(ap, fmt);
  vsnprintf(msg, sizeof msg, fmt, ap);
  va_end(ap);
  SYSTEMTIME t;
  GetLocalTime(&t);
  char line[1200];
  int n = snprintf(line, sizeof line, "%04d-%02d-%02d %02d:%02d:%02d.%03d  %s\r\n", t.wYear, t.wMonth, t.wDay, t.wHour,
                   t.wMinute, t.wSecond, t.wMilliseconds, msg);
  if (n < 0) return;
  if (n >= (int)sizeof line) n = sizeof line - 1;
  AppendFile(g_log.c_str(), line, (DWORD)n);
}
void AppendFile(const wchar_t* path, const char* data, DWORD len) {
  EnterCriticalSection(&g_logCs);
  HANDLE f = CreateFileW(path, FILE_APPEND_DATA, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, nullptr,
                         OPEN_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
  if (f != INVALID_HANDLE_VALUE) {
    DWORD w;
    WriteFile(f, data, len, &w, nullptr);
    CloseHandle(f);
  }
  LeaveCriticalSection(&g_logCs);
}
HMODULE RealWinmm() { return g_real; }
HWND GameWindow() { return g_hwnd.load(); }
void AddPresentFilter(PresentFilterFn f) { g_filter.push_back(f); }
void AddPrePresent(PrePresentFn f) { g_pre.push_back(f); }
void AddPostPresent(PostPresentFn f) { g_post.push_back(f); }
void AddConfigChanged(ConfigChangedFn f) { g_cfg.push_back(f); }
void AddTick(TickFn f) { g_tick.push_back(f); }
void AddMenuOption(const MenuOption& o) { g_menu.push_back(o); }
int MenuOptionCount() { return (int)g_menu.size(); }
const MenuOption* GetMenuOption(int i) { return i >= 0 && i < (int)g_menu.size() ? &g_menu[i] : nullptr; }
}  // namespace ff

extern "C" BOOL WINAPI DllMain(HINSTANCE h, DWORD reason, LPVOID) {
  if (reason != DLL_PROCESS_ATTACH) return TRUE;
  g_self = h;
  DisableThreadLibraryCalls(h);
  InitializeCriticalSection(&g_logCs);
  wchar_t sys[MAX_PATH];
  GetSystemDirectoryW(sys, MAX_PATH);  // proces 32-bit: przekierowane do SysWOW64
  g_real = LoadLibraryW((std::wstring(sys) + L"\\winmm.dll").c_str());
  if (!g_real) return FALSE;
  ff_winmm_resolve(g_real);

  wchar_t p[MAX_PATH];
  GetModuleFileNameW(h, p, MAX_PATH);
  g_dir = p;
  g_dir.resize(g_dir.find_last_of(L'\\'));
  g_ini = g_dir + L"\\ForagerFix.ini";
  g_log = g_dir + L"\\ForagerFix.log";

  if (IsForager()) {
    HANDLE t = CreateThread(nullptr, 0, Worker, nullptr, 0, nullptr);
    if (t) CloseHandle(t);
  }
  return TRUE;
}
