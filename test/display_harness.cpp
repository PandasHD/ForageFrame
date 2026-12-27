// Author: Pandas
// Test modulu Display bez gry: program o nazwie Forager.exe z oknem klasy
// YYGameMakerYY i swapchainem D3D11, ktory przelacza pelny ekran tak jak gra
// (SetFullscreenState i styl okna) i sprawdza, czy modul daje borderless.
// Uzycie: Forager.exe <borderless|windowed>   -> kod wyjscia 0 = wszystko OK
#include <windows.h>
#include <d3d11.h>
#include <mmsystem.h>
#include <cstdio>
#include <cstring>

static int g_fail = 0;
static void Check(bool ok, const char* what) {
  printf("%s  %s\n", ok ? "PASS" : "FAIL", what);
  if (!ok) ++g_fail;
}
static void Pump(HWND w, IDXGISwapChain* sc, int ms) {
  DWORD end = GetTickCount() + ms;
  while ((int)(end - GetTickCount()) > 0) {
    MSG m;
    while (PeekMessageW(&m, nullptr, 0, 0, PM_REMOVE)) { TranslateMessage(&m); DispatchMessageW(&m); }
    sc->Present(1, 0);
  }
  (void)w;
}
static RECT Mon(HWND w) {
  MONITORINFO mi{sizeof(mi)};
  GetMonitorInfoW(MonitorFromWindow(w, MONITOR_DEFAULTTOPRIMARY), &mi);
  return mi.rcMonitor;
}
static bool IsBorderless(HWND w) {
  RECT r, m = Mon(w);
  GetWindowRect(w, &r);
  LONG st = GetWindowLongW(w, GWL_STYLE);
  return (st & WS_POPUP) && !(st & WS_CAPTION) && !(st & WS_THICKFRAME) && EqualRect(&r, &m);
}
static bool IsFramedWindow(HWND w) {
  RECT r, m = Mon(w);
  GetWindowRect(w, &r);
  LONG st = GetWindowLongW(w, GWL_STYLE);
  return (st & WS_CAPTION) && !EqualRect(&r, &m) && (r.right - r.left) < (m.right - m.left);
}
static DWORD CurWidth() {
  DEVMODEW dm{}; dm.dmSize = sizeof(dm);
  EnumDisplaySettingsW(nullptr, ENUM_CURRENT_SETTINGS, &dm);
  return dm.dmPelsWidth;
}

int main(int argc, char** argv) {
  bool borderless = argc < 2 || strcmp(argv[1], "windowed") != 0;
  timeGetTime();  // import winmm.dll -> laduje proxy ForagerFix
  SetProcessDPIAware();
  WNDCLASSEXW wc{sizeof(wc)};
  wc.lpfnWndProc = DefWindowProcW;
  wc.hInstance = GetModuleHandleW(nullptr);
  wc.lpszClassName = L"YYGameMakerYY";
  RegisterClassExW(&wc);
  Sleep(800);  // haki zakladaja sie na watku roboczym rdzenia
  HWND w = CreateWindowExW(0, wc.lpszClassName, L"Forager (harness display)", WS_OVERLAPPEDWINDOW | WS_VISIBLE, 100,
                           100, 800, 450, nullptr, nullptr, wc.hInstance, nullptr);
  DXGI_SWAP_CHAIN_DESC sd{};
  sd.BufferCount = 1;
  sd.BufferDesc.Width = 1280;
  sd.BufferDesc.Height = 720;
  sd.BufferDesc.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
  sd.BufferUsage = DXGI_USAGE_RENDER_TARGET_OUTPUT;
  sd.OutputWindow = w;
  sd.SampleDesc.Count = 1;
  sd.Windowed = TRUE;
  IDXGISwapChain* sc;
  ID3D11Device* dev;
  ID3D11DeviceContext* ctx;
  if (FAILED(D3D11CreateDeviceAndSwapChain(nullptr, D3D_DRIVER_TYPE_HARDWARE, nullptr, 0, nullptr, 0,
                                           D3D11_SDK_VERSION, &sd, &sc, &dev, nullptr, &ctx))) {
    printf("brak D3D11\n");
    return 2;
  }
  Pump(w, sc, 1000);
  DWORD width0 = CurWidth();
  Check(IsFramedWindow(w), "start: zwykle okno");

  // 1. Gra wlacza pelny ekran przez DXGI
  sc->SetFullscreenState(TRUE, nullptr);
  Pump(w, sc, 300);
  BOOL fs = FALSE; sc->GetFullscreenState(&fs, nullptr);
  if (borderless) {
    Check(IsBorderless(w), "DXGI pelny ekran -> okno bez ramki na caly monitor");
    Check(fs == TRUE, "gra dalej widzi GetFullscreenState=TRUE");
  } else {
    Check(IsFramedWindow(w), "windowed: DXGI pelny ekran zignorowany");
  }
  Check(CurWidth() == width0, "rozdzielczosc monitora bez zmian");

  // 2. Gra probuje nadpisac styl i rozmiar
  SetWindowLongW(w, GWL_STYLE, WS_OVERLAPPEDWINDOW | WS_VISIBLE);
  SetWindowPos(w, nullptr, 50, 50, 640, 360, SWP_NOZORDER | SWP_FRAMECHANGED);
  Pump(w, sc, 200);
  if (borderless) Check(IsBorderless(w), "styl/rozmiar od gry nie psuja borderless");

  // 3. Alt-tab (utrata i powrot fokusu)
  SendMessageW(w, WM_ACTIVATEAPP, FALSE, 0);
  SendMessageW(w, WM_ACTIVATEAPP, TRUE, 0);
  Pump(w, sc, 200);
  if (borderless) Check(IsBorderless(w) && !IsIconic(w), "po alt-tab nadal borderless");

  // 4. Gra zmienia rozdzielczosc ekranu (tylko test flagi, nic realnie nie zmienia)
  DEVMODEW dm{}; dm.dmSize = sizeof(dm);
  dm.dmPelsWidth = 1280; dm.dmPelsHeight = 720; dm.dmFields = DM_PELSWIDTH | DM_PELSHEIGHT;
  Check(ChangeDisplaySettingsW(&dm, CDS_TEST) == DISP_CHANGE_SUCCESSFUL && CurWidth() == width0,
        "ChangeDisplaySettings przechwycone");

  // 5. Gra wylacza pelny ekran
  sc->SetFullscreenState(FALSE, nullptr);
  Pump(w, sc, 300);
  Check(IsFramedWindow(w), "wylaczenie pelnego ekranu -> zwykle okno z ramka");

  // 6. Pelny ekran zrobiony stylem okna (jak GameMaker bez DXGI)
  RECT m = Mon(w);
  SetWindowLongW(w, GWL_STYLE, WS_POPUP | WS_VISIBLE);
  SetWindowPos(w, HWND_TOP, m.left, m.top, m.right - m.left, m.bottom - m.top, SWP_FRAMECHANGED);
  Pump(w, sc, 300);
  if (borderless) Check(IsBorderless(w), "pelny ekran stylem okna -> borderless");
  else Check(IsFramedWindow(w), "windowed: pelny ekran stylem okna zignorowany");

  if (borderless) {
    // 7. Skrot F11: borderless -> okno -> borderless
    SendMessageW(w, WM_KEYDOWN, VK_F11, 0);
    Pump(w, sc, 300);
    Check(IsFramedWindow(w), "F11 -> okno");
    SendMessageW(w, WM_KEYDOWN, VK_F11, 0);
    Pump(w, sc, 300);
    Check(IsBorderless(w), "F11 -> znowu borderless");
  }

  sc->SetFullscreenState(FALSE, nullptr);
  Pump(w, sc, 300);
  if (borderless) {
    // 8. Gra w oknie: F11 nic nie robi (nie walczy z gra o rozmiar okna)
    SendMessageW(w, WM_KEYDOWN, VK_F11, 0);
    Pump(w, sc, 300);
    Check(IsFramedWindow(w), "gra w oknie: F11 zostawia okno");
  }
  // 9. Gra wola SetFullscreenState(FALSE) w kolko (jak Forager co klatke)
  for (int i = 0; i < 2000; i++) sc->SetFullscreenState(FALSE, nullptr);
  Pump(w, sc, 200);
  Check(IsFramedWindow(w), "powtarzane wylaczanie pelnego ekranu bez skutkow ubocznych");

  ctx->Release(); dev->Release(); sc->Release();
  DestroyWindow(w);
  printf(g_fail ? "WYNIK: %d bledow\n" : "WYNIK: OK\n", g_fail);
  return g_fail ? 1 : 0;
}
