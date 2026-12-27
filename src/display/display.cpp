// Author: Pandas
// Modul [Display] - tryb ekranu (borderless / okno / pelny ekran).
// WLASCICIEL: Programista 2. Korzysta tylko z API rdzenia (src/core/core.h).
//
// [Display] Mode= w ForagerFix.ini:
//   borderless - opcja gry "Pelny ekran" daje okno bez ramki na caly monitor:
//                bez zmiany rozdzielczosci monitora i bez trybu wylacznego
//                DirectX (szybki alt-tab). Odznaczenie jej w grze daje okno.
//   fullscreen - nic nie zmieniamy (oryginalny pelny ekran gry).
//   windowed   - gra zawsze w zwyklym oknie.
// Monitor= 0 = monitor, na ktorym jest okno; N = monitor nr N w Windows.
// Hotkey=  F1..F24 lub 0 - przelacza borderless <-> okno w trakcie gry.
// Debug=1  - szczegolowy log wywolan okna gry w ForagerFix.log.
//
// Technika: laty IAT w Forager.exe (USER32: SetWindowLongW, SetWindowPos,
// MoveWindow, ShowWindow, ChangeDisplaySettingsW, CreateWindowExW), laty we
// wspolnej vtable IDXGISwapChain (SetFullscreenState, GetFullscreenState,
// ResizeTarget; Present zaklada rdzen) i subclass okna gry.

#include "../core/core.h"
#include "display.h"
#include <d3d11.h>
#include <atomic>

namespace {

enum Mode { MODE_FULLSCREEN = 0, MODE_BORDERLESS = 1, MODE_WINDOWED = 2 };
const char* const kModeNames[] = {"fullscreen", "borderless", "windowed"};

std::atomic<int> g_mode{MODE_BORDERLESS};
// Tryb zapisany w ini, gdy rozni sie od dzialajacego (-1 = taki sam). Po zalozeniu hakow
// (gra startowala bez trybu fullscreen) "fullscreen" zapisujemy na nastepne uruchomienie,
// a do tego czasu dziala borderless (wyglada tak samo: caly ekran).
std::atomic<int> g_shown{-1};
std::atomic<int> g_monitor{0};
std::atomic<UINT> g_hotkey{VK_F11};
std::atomic<bool> g_debug{false};
std::atomic<bool> g_enabled{true};

std::atomic<HWND> g_hwnd{nullptr};
WNDPROC g_origProc = nullptr;
std::atomic<bool> g_gameWantsFs{false};   // co gra uwaza za swoj stan
std::atomic<bool> g_userWindowed{false};  // skrot klawiszowy wymusil okno
// Skad wiemy o pelnym ekranie: 0 brak, 1 DXGI (SetFullscreenState), 2 styl okna, 3 skrot.
// Styl okna od gry moze wylaczyc tylko pelny ekran wlaczony stylem okna.
std::atomic<int> g_fsSource{0};
std::atomic<bool> g_altEnterBlocked{false};
std::atomic<bool> g_hooked{false};
// Gra wystartowala bez hakow (Mode=fullscreen / Enabled=0). Zakladanie hakow DXGI w biegu
// konczy sie wtedy rekurencja w nakladce Steam (przepelnienie stosu), wiec zmiana trybu
// w takiej sesji jest tylko zapisywana i dziala od nastepnego uruchomienia gry.
bool g_noLateHooks = false;
std::atomic<int> g_applying{0};
std::atomic<IDXGISwapChain*> g_sc{nullptr};  // lancuch wymiany gry (z Present)
thread_local int g_fsDepth = 0;              // ochrona przed rekurencja SetFullscreenState
bool g_haveSaved = false;
RECT g_savedRect{};
LONG g_savedStyle = 0, g_savedEx = 0;

#define DLOG(...) do { if (g_debug) ff::Log("display: " __VA_ARGS__); } while (0)

// ---------- oryginalne funkcje ----------
using SetWindowLongW_t = LONG(WINAPI*)(HWND, int, LONG);
using SetWindowPos_t = BOOL(WINAPI*)(HWND, HWND, int, int, int, int, UINT);
using MoveWindow_t = BOOL(WINAPI*)(HWND, int, int, int, int, BOOL);
using ShowWindow_t = BOOL(WINAPI*)(HWND, int);
using ChangeDisplaySettingsW_t = LONG(WINAPI*)(DEVMODEW*, DWORD);
using CreateWindowExW_t = HWND(WINAPI*)(DWORD, LPCWSTR, LPCWSTR, DWORD, int, int, int, int, HWND, HMENU,
                                        HINSTANCE, LPVOID);
SetWindowLongW_t o_SetWindowLongW = SetWindowLongW;
SetWindowPos_t o_SetWindowPos = SetWindowPos;
MoveWindow_t o_MoveWindow = MoveWindow;
ShowWindow_t o_ShowWindow = ShowWindow;
ChangeDisplaySettingsW_t o_ChangeDisplaySettingsW = ChangeDisplaySettingsW;
CreateWindowExW_t o_CreateWindowExW = CreateWindowExW;

using SetFS_t = HRESULT(STDMETHODCALLTYPE*)(IDXGISwapChain*, BOOL, IDXGIOutput*);
using GetFS_t = HRESULT(STDMETHODCALLTYPE*)(IDXGISwapChain*, BOOL*, IDXGIOutput**);
using ResizeTarget_t = HRESULT(STDMETHODCALLTYPE*)(IDXGISwapChain*, const DXGI_MODE_DESC*);
SetFS_t o_SetFS = nullptr;
GetFS_t o_GetFS = nullptr;
ResizeTarget_t o_ResizeTarget = nullptr;

bool Intercepting() { return g_enabled && g_mode != MODE_FULLSCREEN; }
bool BorderlessActive() {
  return g_enabled && g_mode == MODE_BORDERLESS && g_gameWantsFs && !g_userWindowed;
}
bool IsGameWindow(HWND h) { return h && h == g_hwnd.load(); }

const LONG kFrame = WS_CAPTION | WS_THICKFRAME | WS_SYSMENU | WS_MINIMIZEBOX | WS_MAXIMIZEBOX | WS_BORDER | WS_DLGFRAME;
const LONG kFrameEx = WS_EX_DLGMODALFRAME | WS_EX_CLIENTEDGE | WS_EX_STATICEDGE | WS_EX_WINDOWEDGE;
LONG BorderlessStyle(LONG s) { return (s & ~kFrame) | WS_POPUP | WS_VISIBLE; }
LONG BorderlessEx(LONG s) { return s & ~(kFrameEx | WS_EX_TOPMOST); }
// Styl "pelnego ekranu" gry: popup bez belki tytulu.
bool LooksFullscreenStyle(LONG s) { return (s & WS_POPUP) && !(s & WS_CAPTION); }

// ---------- monitor ----------
struct MonFind { int want; HMONITOR found; };
BOOL CALLBACK MonEnum(HMONITOR m, HDC, LPRECT, LPARAM lp) {
  auto* f = (MonFind*)lp;
  MONITORINFOEXW mi; mi.cbSize = sizeof(mi);
  if (GetMonitorInfoW(m, &mi)) {
    const wchar_t* p = wcsstr(mi.szDevice, L"DISPLAY");
    if (p && _wtoi(p + 7) == f->want) { f->found = m; return FALSE; }
  }
  return TRUE;
}

BOOL CALLBACK MonLog(HMONITOR m, HDC, LPRECT, LPARAM) {
  MONITORINFOEXW mi; mi.cbSize = sizeof(mi);
  if (GetMonitorInfoW(m, &mi)) {
    const wchar_t* p = wcsstr(mi.szDevice, L"DISPLAY");
    ff::Log("display: Monitor=%d -> %ldx%ld na (%ld,%ld)%s", p ? _wtoi(p + 7) : 0,
            mi.rcMonitor.right - mi.rcMonitor.left, mi.rcMonitor.bottom - mi.rcMonitor.top, mi.rcMonitor.left,
            mi.rcMonitor.top, (mi.dwFlags & MONITORINFOF_PRIMARY) ? " (glowny)" : "");
  }
  return TRUE;
}

bool MonitorRect(RECT* out) {
  HMONITOR m = nullptr;
  if (g_monitor > 0) {
    MonFind f{g_monitor, nullptr};
    EnumDisplayMonitors(nullptr, nullptr, MonEnum, (LPARAM)&f);
    m = f.found;
  }
  if (!m) m = MonitorFromWindow(g_hwnd, MONITOR_DEFAULTTOPRIMARY);
  MONITORINFO mi; mi.cbSize = sizeof(mi);
  if (!GetMonitorInfoW(m, &mi)) return false;
  *out = mi.rcMonitor;
  return true;
}

bool CoversMonitor(int x, int y, int cx, int cy) {
  RECT r;
  if (!MonitorRect(&r)) return false;
  return cx >= r.right - r.left && cy >= r.bottom - r.top && x <= r.left && y <= r.top;
}

// ---------- zastosowanie trybu ----------
void SaveWindowed(HWND h) {
  LONG st = GetWindowLongW(h, GWL_STYLE);
  if (LooksFullscreenStyle(st)) return;  // zapamietujemy tylko prawdziwe okno
  GetWindowRect(h, &g_savedRect);
  g_savedStyle = st;
  g_savedEx = GetWindowLongW(h, GWL_EXSTYLE);
  g_haveSaved = true;
}

void ApplyBorderless(const char* why) {
  HWND h = g_hwnd;
  RECT r;
  if (!h || !MonitorRect(&r)) return;
  ++g_applying;
  SaveWindowed(h);
  o_SetWindowLongW(h, GWL_STYLE, BorderlessStyle(GetWindowLongW(h, GWL_STYLE)));
  o_SetWindowLongW(h, GWL_EXSTYLE, BorderlessEx(GetWindowLongW(h, GWL_EXSTYLE)));
  o_SetWindowPos(h, HWND_TOP, r.left, r.top, r.right - r.left, r.bottom - r.top,
                 SWP_FRAMECHANGED | SWP_NOOWNERZORDER | SWP_SHOWWINDOW);
  --g_applying;
  ff::Log("display: borderless (%s): %ldx%ld na (%ld,%ld)", why, r.right - r.left, r.bottom - r.top, r.left, r.top);
}

void ApplyWindowed(const char* why) {
  HWND h = g_hwnd;
  if (!h) return;
  LONG st = GetWindowLongW(h, GWL_STYLE);
  if (!LooksFullscreenStyle(st)) {
    // juz okno; upewnij sie tylko, ze nie zakrywa calego monitora bez ramki
    return;
  }
  ++g_applying;
  LONG ns = g_haveSaved ? g_savedStyle : ((st & ~WS_POPUP) | WS_OVERLAPPEDWINDOW);
  o_SetWindowLongW(h, GWL_STYLE, ns | WS_VISIBLE);
  if (g_haveSaved) o_SetWindowLongW(h, GWL_EXSTYLE, g_savedEx);
  RECT r = g_savedRect, mr{};
  MonitorRect(&mr);
  if (!g_haveSaved || r.right - r.left < 200 || r.bottom - r.top < 150 ||
      (r.right - r.left >= mr.right - mr.left && r.bottom - r.top >= mr.bottom - mr.top)) {
    int w = (mr.right - mr.left) * 2 / 3, hh = (mr.bottom - mr.top) * 2 / 3;
    r.left = mr.left + (mr.right - mr.left - w) / 2;
    r.top = mr.top + (mr.bottom - mr.top - hh) / 2;
    r.right = r.left + w;
    r.bottom = r.top + hh;
  }
  o_SetWindowPos(h, HWND_NOTOPMOST, r.left, r.top, r.right - r.left, r.bottom - r.top,
                 SWP_FRAMECHANGED | SWP_NOOWNERZORDER | SWP_SHOWWINDOW);
  --g_applying;
  ff::Log("display: okno (%s): %ldx%ld", why, r.right - r.left, r.bottom - r.top);
}

void Reapply(const char* why) {
  if (BorderlessActive()) ApplyBorderless(why);
  else if (Intercepting()) ApplyWindowed(why);
}

// ---------- haki USER32 (wywolania z Forager.exe) ----------
LONG WINAPI h_SetWindowLongW(HWND h, int idx, LONG v) {
  if (IsGameWindow(h) && !g_applying && (idx == GWL_STYLE || idx == GWL_EXSTYLE)) {
    DLOG("gra: SetWindowLongW(%s, 0x%08lX)", idx == GWL_STYLE ? "STYLE" : "EXSTYLE", v);
    if (idx == GWL_STYLE && Intercepting()) {
      // Gra sama przelacza pelny ekran stylem okna - zapamietaj jej zamiar.
      bool fs = LooksFullscreenStyle(v);
      bool canChange = fs || g_fsSource == 2 || g_fsSource == 0;
      if (fs != g_gameWantsFs && canChange) {
        if (fs) SaveWindowed(h);
        g_fsSource = fs ? 2 : 0;
        g_gameWantsFs = fs && g_mode == MODE_BORDERLESS;
        if (fs) g_userWindowed = false;
        ff::Log("display: gra %s pelny ekran (styl okna)", fs ? "wlacza" : "wylacza");
      }
      if (fs && g_mode == MODE_WINDOWED)
        v = g_haveSaved ? g_savedStyle : ((v & ~WS_POPUP) | WS_OVERLAPPEDWINDOW);
    }
    if (BorderlessActive()) v = idx == GWL_STYLE ? BorderlessStyle(v) : BorderlessEx(v);
  }
  return o_SetWindowLongW(h, idx, v);
}

BOOL WINAPI h_SetWindowPos(HWND h, HWND after, int x, int y, int cx, int cy, UINT fl) {
  if (IsGameWindow(h) && !g_applying) {
    DLOG("gra: SetWindowPos(%d,%d %dx%d fl=0x%X)", x, y, cx, cy, fl);
    RECT r;
    if (BorderlessActive() && MonitorRect(&r)) {
      x = r.left; y = r.top; cx = r.right - r.left; cy = r.bottom - r.top;
      fl &= ~(SWP_NOMOVE | SWP_NOSIZE);
      if (after == HWND_TOPMOST) after = HWND_TOP;
    } else if (g_mode == MODE_WINDOWED && g_enabled && !(fl & SWP_NOSIZE) && CoversMonitor(x, y, cx, cy)) {
      ApplyWindowed("gra chciala caly ekran");
      return TRUE;
    }
  }
  return o_SetWindowPos(h, after, x, y, cx, cy, fl);
}

BOOL WINAPI h_MoveWindow(HWND h, int x, int y, int cx, int cy, BOOL rp) {
  if (IsGameWindow(h) && !g_applying) {
    DLOG("gra: MoveWindow(%d,%d %dx%d)", x, y, cx, cy);
    RECT r;
    if (BorderlessActive() && MonitorRect(&r)) {
      x = r.left; y = r.top; cx = r.right - r.left; cy = r.bottom - r.top;
    }
  }
  return o_MoveWindow(h, x, y, cx, cy, rp);
}

BOOL WINAPI h_ShowWindow(HWND h, int cmd) {
  if (IsGameWindow(h)) {
    DLOG("gra: ShowWindow(%d)", cmd);
    // W borderless gra nie musi sie sama minimalizowac przy alt-tab.
    if (BorderlessActive() && (cmd == SW_MINIMIZE || cmd == SW_SHOWMINIMIZED || cmd == SW_SHOWMINNOACTIVE ||
                               cmd == SW_FORCEMINIMIZE) && GetForegroundWindow() != h) {
      DLOG("  -> pominiete (borderless)");
      return TRUE;
    }
  }
  return o_ShowWindow(h, cmd);
}

LONG WINAPI h_ChangeDisplaySettingsW(DEVMODEW* dm, DWORD fl) {
  DLOG("gra: ChangeDisplaySettingsW(%s, 0x%lX)", dm ? "tryb" : "NULL", fl);
  if (Intercepting()) {
    if (dm) ff::Log("display: zablokowano zmiane rozdzielczosci monitora na %lux%lu", dm->dmPelsWidth, dm->dmPelsHeight);
    return DISP_CHANGE_SUCCESSFUL;
  }
  return o_ChangeDisplaySettingsW(dm, fl);
}

LRESULT CALLBACK GameWndProc(HWND, UINT, WPARAM, LPARAM);

void AttachWindow(HWND h) {
  HWND expected = nullptr;
  if (!h || !g_hwnd.compare_exchange_strong(expected, h)) return;
  g_origProc = (WNDPROC)SetWindowLongPtrW(h, GWLP_WNDPROC, (LONG_PTR)GameWndProc);
  LONG st = GetWindowLongW(h, GWL_STYLE);
  RECT wr; GetWindowRect(h, &wr);
  ff::Log("display: okno gry przejete (%p), %ldx%ld, styl 0x%08lX", (void*)h, wr.right - wr.left,
          wr.bottom - wr.top, st);
  if (LooksFullscreenStyle(st) && CoversMonitor(wr.left, wr.top, wr.right - wr.left, wr.bottom - wr.top)) {
    // gra wlaczyla pelny ekran zanim ja zobaczylismy
    g_gameWantsFs = g_mode == MODE_BORDERLESS;
    g_fsSource = 2;
    Reapply("start");
  } else {
    SaveWindowed(h);
  }
}

HWND WINAPI h_CreateWindowExW(DWORD ex, LPCWSTR cls, LPCWSTR name, DWORD st, int x, int y, int w, int hgt,
                              HWND parent, HMENU menu, HINSTANCE inst, LPVOID p) {
  HWND h = o_CreateWindowExW(ex, cls, name, st, x, y, w, hgt, parent, menu, inst, p);
  if (h && !parent && !(st & WS_CHILD) && !g_hwnd) {
    wchar_t c[64] = {};
    GetClassNameW(h, c, 63);
    DLOG("gra: CreateWindowExW klasa=%ls %dx%d", c, w, hgt);
    if (wcscmp(c, L"YYGameMakerYY") == 0) AttachWindow(h);
  }
  return h;
}

// ---------- subclass okna gry ----------
LRESULT CALLBACK GameWndProc(HWND h, UINT msg, WPARAM wp, LPARAM lp) {
  switch (msg) {
    case WM_WINDOWPOSCHANGING:
      if (BorderlessActive() && !IsIconic(h)) {
        auto* p = (WINDOWPOS*)lp;
        RECT r;
        if (!(p->flags & SWP_NOSIZE) || !(p->flags & SWP_NOMOVE)) {
          if (MonitorRect(&r)) {
            p->x = r.left; p->y = r.top; p->cx = r.right - r.left; p->cy = r.bottom - r.top;
          }
        }
      }
      break;
    case WM_STYLECHANGING:
      if (BorderlessActive()) {
        auto* ss = (STYLESTRUCT*)lp;
        if ((int)wp == GWL_STYLE) ss->styleNew = BorderlessStyle(ss->styleNew);
        else if ((int)wp == GWL_EXSTYLE) ss->styleNew = BorderlessEx(ss->styleNew);
      }
      break;
    case WM_ACTIVATEAPP:
      DLOG("WM_ACTIVATEAPP %d", (int)wp);
      if (wp && BorderlessActive()) {
        LRESULT res = CallWindowProcW(g_origProc, h, msg, wp, lp);
        ApplyBorderless("powrot do gry");
        return res;
      }
      break;
    case WM_SYSKEYDOWN:
      // Alt+Enter: nie wpuszczamy do DXGI (przelaczylby w tryb wylaczny).
      if (wp == VK_RETURN && Intercepting()) return 0;
      [[fallthrough]];
    case WM_KEYDOWN:
      if (g_hotkey && wp == g_hotkey && !(lp & (1 << 30)) && g_enabled && g_mode == MODE_BORDERLESS) {
        // Gra pilnuje rozmiaru swojego okna, wiec skrot dziala tylko, gdy gra
        // jest w "pelnym ekranie" (borderless <-> okno). Gdy gra jest w oknie,
        // wymuszanie borderless walczyloby z gra.
        if (!g_gameWantsFs) {
          ff::Log("display: F%u - gra jest w oknie; wlacz 'Pelny ekran' w opcjach gry", g_hotkey - VK_F1 + 1);
          return 0;
        }
        g_userWindowed = !g_userWindowed;
        Reapply("skrot klawiszowy");
        return 0;
      }
      break;
  }
  return CallWindowProcW(g_origProc, h, msg, wp, lp);
}

// ---------- DXGI ----------
HRESULT STDMETHODCALLTYPE h_SetFS(IDXGISwapChain* sc, BOOL fs, IDXGIOutput* out) {
  // Ochrona przed rekurencja: DXGI/nakladka Steam moga wyslac komunikaty do
  // okna gry, a gra wtedy znowu wola SetFullscreenState (stack overflow).
  if (!Intercepting()) {
    // Nakladka Steam zaklada swoj hak na to, co jest w vtable (czyli na nasz hak), wiec
    // przepuszczenie wraca do nas w kolko. Dlatego po zalozeniu hakow tryb "fullscreen"
    // dziala dopiero od nastepnego uruchomienia (patrz g_shown); tu tylko zabezpieczenie.
    if (g_fsDepth >= 3) {
      DLOG("  zagniezdzone SetFullscreenState(%d) pominiete", fs);
      return S_OK;
    }
    ++g_fsDepth;
    HRESULT hr = o_SetFS(sc, fs, out);
    --g_fsDepth;
    DLOG("gra: SetFullscreenState(%d) bez zmian (poziom %d) -> 0x%08lx", fs, (int)g_fsDepth, (unsigned long)hr);
    return hr;
  }
  if (g_fsDepth > 0) {
    DLOG("  zagniezdzone SetFullscreenState(%d) pominiete", fs);
    return S_OK;
  }
  bool wantFs = fs && g_mode == MODE_BORDERLESS;
  if (!fs && !g_gameWantsFs && g_fsSource != 1) {
    // Gra powtarza "wylacz pelny ekran", a juz jest wylaczony: nic nie rob.
    return S_OK;
  }
  struct Guard { Guard() { ++g_fsDepth; } ~Guard() { --g_fsDepth; } } guard;
  ff::Log("display: gra: SetFullscreenState(%d) -> okno%s", fs, wantFs ? " bez ramki" : "");
  if (!g_hwnd) {
    DXGI_SWAP_CHAIN_DESC d{};
    if (SUCCEEDED(sc->GetDesc(&d))) AttachWindow(d.OutputWindow);
  }
  if (fs && g_hwnd) SaveWindowed(g_hwnd);
  g_gameWantsFs = fs && g_mode == MODE_BORDERLESS;
  g_fsSource = fs ? 1 : 0;
  if (fs) g_userWindowed = false;
  BOOL realFs = FALSE;
  if (SUCCEEDED(o_GetFS(sc, &realFs, nullptr)) && realFs) o_SetFS(sc, FALSE, nullptr);
  Reapply(fs ? "gra wlacza pelny ekran" : "gra wylacza pelny ekran");
  return S_OK;
}

HRESULT STDMETHODCALLTYPE h_GetFS(IDXGISwapChain* sc, BOOL* fs, IDXGIOutput** out) {
  HRESULT hr = o_GetFS(sc, fs, out);
  if (Intercepting() && SUCCEEDED(hr) && fs) *fs = g_gameWantsFs ? TRUE : FALSE;
  return hr;
}

HRESULT STDMETHODCALLTYPE h_ResizeTarget(IDXGISwapChain* sc, const DXGI_MODE_DESC* d) {
  DLOG("gra: ResizeTarget(%ux%u)", d ? d->Width : 0, d ? d->Height : 0);
  if (BorderlessActive()) return S_OK;
  return o_ResizeTarget(sc, d);
}

void PrePresent(IDXGISwapChain* sc, UINT&, UINT&) {
  if (g_altEnterBlocked || !Intercepting()) return;
  DXGI_SWAP_CHAIN_DESC d{};
  if (FAILED(sc->GetDesc(&d)) || !d.OutputWindow) return;
  if (!g_hwnd) AttachWindow(d.OutputWindow);
  if (d.OutputWindow != g_hwnd) return;
  IDXGIFactory* f = nullptr;
  if (SUCCEEDED(sc->GetParent(__uuidof(IDXGIFactory), (void**)&f)) && f) {
    f->MakeWindowAssociation(d.OutputWindow, DXGI_MWA_NO_ALT_ENTER);
    f->Release();
  }
  g_altEnterBlocked = true;
  ff::Log("display: Alt+Enter DXGI wylaczony, bufor gry %ux%u", d.BufferDesc.Width, d.BufferDesc.Height);
}

bool PatchPtr(void** slot, void* nw, void** old) {
  DWORD op;
  if (!VirtualProtect(slot, sizeof(void*), PAGE_EXECUTE_READWRITE, &op)) return false;
  if (*slot != nw) {
    if (old) *old = *slot;
    *slot = nw;
  }
  VirtualProtect(slot, sizeof(void*), op, &op);
  return true;
}

bool HookSwapChain() {
  HMODULE d3d = LoadLibraryW(L"d3d11.dll");
  auto create = d3d ? (PFN_D3D11_CREATE_DEVICE_AND_SWAP_CHAIN)GetProcAddress(d3d, "D3D11CreateDeviceAndSwapChain")
                    : nullptr;
  if (!create) return false;
  WNDCLASSEXW wc{sizeof(wc)};
  wc.lpfnWndProc = DefWindowProcW;
  wc.hInstance = GetModuleHandleW(nullptr);
  wc.lpszClassName = L"ForagerFixDisplayDummy";
  RegisterClassExW(&wc);
  HWND w = CreateWindowExW(0, wc.lpszClassName, L"", WS_OVERLAPPED, 0, 0, 64, 64, nullptr, nullptr, wc.hInstance,
                           nullptr);
  if (!w) return false;
  DXGI_SWAP_CHAIN_DESC sd{};
  sd.BufferCount = 1;
  sd.BufferDesc.Width = 64;
  sd.BufferDesc.Height = 64;
  sd.BufferDesc.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
  sd.BufferUsage = DXGI_USAGE_RENDER_TARGET_OUTPUT;
  sd.OutputWindow = w;
  sd.SampleDesc.Count = 1;
  sd.Windowed = TRUE;
  sd.SwapEffect = DXGI_SWAP_EFFECT_DISCARD;
  IDXGISwapChain* sc = nullptr;
  ID3D11Device* dev = nullptr;
  ID3D11DeviceContext* ctx = nullptr;
  HRESULT hr = create(nullptr, D3D_DRIVER_TYPE_HARDWARE, nullptr, 0, nullptr, 0, D3D11_SDK_VERSION, &sd, &sc, &dev,
                      nullptr, &ctx);
  if (FAILED(hr))
    hr = create(nullptr, D3D_DRIVER_TYPE_WARP, nullptr, 0, nullptr, 0, D3D11_SDK_VERSION, &sd, &sc, &dev, nullptr,
                &ctx);
  bool ok = false;
  if (SUCCEEDED(hr) && sc) {
    void** vt = *(void***)sc;
    // IDXGISwapChain: 10 SetFullscreenState, 11 GetFullscreenState, 14 ResizeTarget
    ok = PatchPtr(&vt[10], (void*)&h_SetFS, (void**)&o_SetFS) && PatchPtr(&vt[11], (void*)&h_GetFS, (void**)&o_GetFS) &&
         PatchPtr(&vt[14], (void*)&h_ResizeTarget, (void**)&o_ResizeTarget);
    HMODULE m = nullptr;
    wchar_t mn[MAX_PATH] = L"?";
    if (GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                           (LPCWSTR)o_SetFS, &m))
      GetModuleFileNameW(m, mn, MAX_PATH);
    DLOG("SetFullscreenState oryginal %p w %ls", (void*)o_SetFS, mn);
  } else {
    ff::Log("display: BLAD D3D11CreateDeviceAndSwapChain hr=0x%08lx", (unsigned long)hr);
  }
  if (ctx) ctx->Release();
  if (dev) dev->Release();
  if (sc) sc->Release();
  DestroyWindow(w);
  return ok;
}

// ---------- IAT ----------
int PatchIat(const char* fn, void* nw, void** old) {
  BYTE* base = (BYTE*)GetModuleHandleW(nullptr);
  auto* nt = (IMAGE_NT_HEADERS*)(base + ((IMAGE_DOS_HEADER*)base)->e_lfanew);
  IMAGE_DATA_DIRECTORY dd = nt->OptionalHeader.DataDirectory[IMAGE_DIRECTORY_ENTRY_IMPORT];
  if (!dd.VirtualAddress) return 0;
  int hits = 0;
  for (auto* d = (IMAGE_IMPORT_DESCRIPTOR*)(base + dd.VirtualAddress); d->Name; ++d) {
    if (_stricmp((char*)(base + d->Name), "USER32.dll") != 0 || !d->OriginalFirstThunk) continue;
    auto* nameT = (IMAGE_THUNK_DATA*)(base + d->OriginalFirstThunk);
    auto* addrT = (IMAGE_THUNK_DATA*)(base + d->FirstThunk);
    for (; nameT->u1.AddressOfData; ++nameT, ++addrT) {
      if (IMAGE_SNAP_BY_ORDINAL(nameT->u1.Ordinal)) continue;
      auto* ibn = (IMAGE_IMPORT_BY_NAME*)(base + nameT->u1.AddressOfData);
      if (strcmp((char*)ibn->Name, fn) != 0) continue;
      void* prev = nullptr;
      if (PatchPtr((void**)&addrT->u1.Function, nw, &prev)) {
        if (old && prev && prev != nw) *old = prev;
        ++hits;
      }
    }
  }
  return hits;
}

BOOL CALLBACK FindGameWnd(HWND h, LPARAM) {
  DWORD pid;
  GetWindowThreadProcessId(h, &pid);
  if (pid != GetCurrentProcessId()) return TRUE;
  wchar_t c[64] = {};
  GetClassNameW(h, c, 63);
  if (wcscmp(c, L"YYGameMakerYY") == 0) { AttachWindow(h); return FALSE; }
  return TRUE;
}

void ReadConfig() {
  g_enabled = ff::IniInt(L"General", L"Enabled", 1) != 0;
  std::wstring m = ff::IniStr(L"Display", L"Mode", L"borderless");
  if (_wcsicmp(m.c_str(), L"fullscreen") == 0) g_mode = MODE_FULLSCREEN;
  else if (_wcsicmp(m.c_str(), L"windowed") == 0 || _wcsicmp(m.c_str(), L"window") == 0) g_mode = MODE_WINDOWED;
  else g_mode = MODE_BORDERLESS;
  g_shown = -1;
  if (g_mode == MODE_FULLSCREEN && g_hooked && g_enabled) {
    // Haki juz zalozone (patrz g_shown): wylaczny pelny ekran od nastepnego uruchomienia.
    g_shown = MODE_FULLSCREEN;
    g_mode = MODE_BORDERLESS;
  }
  g_monitor = ff::IniInt(L"Display", L"Monitor", 0);
  std::wstring hk = ff::IniStr(L"Display", L"Hotkey", L"F11");
  int fn = (hk.size() >= 2 && (hk[0] == L'F' || hk[0] == L'f')) ? _wtoi(hk.c_str() + 1) : 0;
  g_hotkey = (fn >= 1 && fn <= 24) ? (UINT)(VK_F1 + fn - 1) : 0;
  g_debug = ff::IniInt(L"Display", L"Debug", 0) != 0;
}

void InstallHooks() {
  if (g_noLateHooks || g_hooked.exchange(true)) return;
  int n = 0;
  n += PatchIat("SetWindowLongW", (void*)&h_SetWindowLongW, (void**)&o_SetWindowLongW);
  n += PatchIat("SetWindowPos", (void*)&h_SetWindowPos, (void**)&o_SetWindowPos);
  n += PatchIat("MoveWindow", (void*)&h_MoveWindow, (void**)&o_MoveWindow);
  n += PatchIat("ShowWindow", (void*)&h_ShowWindow, (void**)&o_ShowWindow);
  n += PatchIat("ChangeDisplaySettingsW", (void*)&h_ChangeDisplaySettingsW, (void**)&o_ChangeDisplaySettingsW);
  n += PatchIat("CreateWindowExW", (void*)&h_CreateWindowExW, (void**)&o_CreateWindowExW);
  bool dx = HookSwapChain();
  ff::AddPrePresent(&PrePresent);
  ff::Log("display: haki okna %d/6, DXGI %s", n, dx ? "ok" : "BLAD");
  if (!g_hwnd) EnumWindows(FindGameWnd, 0);
}

void OnConfigChanged() {
  int oldMode = g_mode;
  ReadConfig();
  if (g_mode != oldMode) ff::Log("display: tryb zmieniony na %s", kModeNames[g_mode]);
  if (g_noLateHooks) {
    if (g_mode != oldMode) ff::Log("display: gra wystartowala w trybie oryginalnym - zmiana od nastepnego uruchomienia");
    return;
  }
  if (Intercepting()) {
    InstallHooks();
    if (oldMode == MODE_FULLSCREEN) {
      // gra mogla byc w trybie wylacznym - nie ruszamy go w biegu, zadziala
      // przy nastepnym przelaczeniu pelnego ekranu w grze lub restarcie.
      return;
    }
    if (g_mode == MODE_WINDOWED) g_gameWantsFs = false;
    Reapply("zmiana ForagerFix.ini");
  }
}

void CaptureSwapChain(IDXGISwapChain* sc, UINT&, UINT&) { g_sc = sc; }

void WriteMode(int mode) {
  static const wchar_t* const kW[] = {L"fullscreen", L"borderless", L"windowed"};
  std::wstring ini = ff::GameDir() + L"\\ForagerFix.ini";
  WritePrivateProfileStringW(L"Display", L"Mode", kW[mode], ini.c_str());
}

void OnTick() {
  // Okno gry jeszcze nieznane (np. utworzone zanim zalozylismy haki).
  if (!g_hwnd && g_hooked) EnumWindows(FindGameWnd, 0);
}

}  // namespace

void Display_Init() {
  ReadConfig();
  ff::Log("display: Mode=%s Monitor=%d Hotkey=F%u (0=brak) Debug=%d", kModeNames[g_mode], (int)g_monitor,
          g_hotkey ? g_hotkey - VK_F1 + 1 : 0u, (int)g_debug);
  EnumDisplayMonitors(nullptr, nullptr, MonLog, 0);
  if (Intercepting()) InstallHooks();
  else {
    g_noLateHooks = true;
    ff::Log("display: tryb oryginalny gry, nic nie zmieniam");
  }
  ff::AddConfigChanged(&OnConfigChanged);
  ff::AddTick(&OnTick);
  ff::AddPrePresent(&CaptureSwapChain);
}

// ---- API dla modulu menu (src/display/display.h) ----
int Display_GetMode() {
  int s = g_shown;
  return s >= 0 ? s : (int)g_mode;
}

namespace {
// "fullscreen" wybrany w grze, gdy haki sa juz zalozone: zapis na nastepne uruchomienie,
// teraz pelny ekran bez ramki (nakladka Steam nie pozwala przepuscic trybu wylacznego).
bool DeferFullscreen() {
  if (!g_hooked) return false;
  WriteMode(MODE_FULLSCREEN);
  g_shown = MODE_FULLSCREEN;
  g_mode = MODE_BORDERLESS;
  ff::Log("display: tryb z menu gry: fullscreen - od nastepnego uruchomienia gry, teraz caly ekran bez ramki");
  return true;
}
}  // namespace

void Display_SetMode(int mode) {
  if (mode < MODE_FULLSCREEN || mode > MODE_WINDOWED || mode == Display_GetMode()) return;
  if (mode == MODE_FULLSCREEN && DeferFullscreen()) return;
  WriteMode(mode);
  g_shown = -1;
  g_mode = mode;
  ff::Log("display: tryb z menu gry: %s", kModeNames[mode]);
  if (Intercepting()) InstallHooks();
}

bool Display_SwitchFullscreen(int mode) {
  if ((mode != MODE_FULLSCREEN && mode != MODE_BORDERLESS) || !g_enabled) return false;
  if (mode == Display_GetMode()) return true;
  if (mode == MODE_FULLSCREEN && DeferFullscreen()) return true;
  if (mode == MODE_BORDERLESS && g_shown >= 0 && g_mode == MODE_BORDERLESS) {
    // byl tylko zapisany "fullscreen" na nastepny start - okno juz jest bez ramki
    WriteMode(MODE_BORDERLESS);
    g_shown = -1;
    ff::Log("display: tryb z menu gry: borderless");
    return true;
  }
  if (g_noLateHooks) {
    // sesja bez hakow: zapis na nastepne uruchomienie, teraz zostaje pelny ekran gry
    WriteMode(mode);
    g_mode = mode;
    ff::Log("display: tryb z menu gry: %s - od nastepnego uruchomienia gry", kModeNames[mode]);
    return true;
  }
  InstallHooks();
  IDXGISwapChain* sc = g_sc;
  if (!sc || !g_hwnd || !o_SetFS || !o_GetFS) {
    ff::Log("display: BLAD - brak okna/lancucha DXGI, nie przelaczam rodzaju pelnego ekranu");
    return false;
  }
  WriteMode(mode);
  // Wywolania DXGI robimy w trybie fullscreen: nasz hak SetFullscreenState je przepuszcza.
  HRESULT hr = S_OK;
  if (mode == MODE_FULLSCREEN) {
    g_mode = MODE_FULLSCREEN;
    g_gameWantsFs = false;
    g_fsSource = 0;
    hr = o_SetFS(sc, TRUE, nullptr);
  } else {
    BOOL real = FALSE;
    if (SUCCEEDED(o_GetFS(sc, &real, nullptr)) && real) hr = o_SetFS(sc, FALSE, nullptr);
    g_mode = MODE_BORDERLESS;
    g_gameWantsFs = true;
    g_fsSource = 1;
    g_userWindowed = false;
    ApplyBorderless("menu gry");
  }
  ff::Log("display: menu gry - pelny ekran przelaczony na %s (hr=0x%08lx)", kModeNames[mode], (unsigned long)hr);
  return SUCCEEDED(hr);
}
