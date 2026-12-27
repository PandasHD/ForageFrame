// Author: Pandas
// Test bez gry: program o nazwie Forager.exe (D3D11, Present z vsync=1), ktory statycznie
// importuje winmm.dll -> laduje sie proxy ForagerFix z tego samego folderu.
// Mierzy odstepy miedzy Present i wypisuje: sr. FPS, min/max/p99 czasu klatki.
// Uzycie: Forager.exe [sekundy=6]
#include <windows.h>
#include <d3d11.h>
#include <mmsystem.h>
#include <cstdio>
#include <vector>
#include <algorithm>

int main(int argc, char** argv) {
  int secs = argc > 1 ? atoi(argv[1]) : 6;
  timeGetTime();  // wymusza import winmm.dll
  WNDCLASSEXW wc{sizeof(wc)};
  wc.lpfnWndProc = DefWindowProcW;
  wc.hInstance = GetModuleHandleW(nullptr);
  wc.lpszClassName = L"FFHarness";
  RegisterClassExW(&wc);
  HWND w = CreateWindowExW(0, wc.lpszClassName, L"Forager (harness)", WS_OVERLAPPEDWINDOW | WS_VISIBLE, 100, 100, 640,
                           360, nullptr, nullptr, wc.hInstance, nullptr);
  DXGI_SWAP_CHAIN_DESC sd{};
  sd.BufferCount = 1;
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
    return 1;
  }
  Sleep(4500);  // hak ForagerFix zaklada sie ~3 s po pojawieniu sie okna
  LARGE_INTEGER f, a, b;
  QueryPerformanceFrequency(&f);
  QueryPerformanceCounter(&a);
  b = a;
  long long start = a.QuadPart;
  std::vector<double> ms;
  MSG m;
  while ((b.QuadPart - start) < f.QuadPart * secs) {
    while (PeekMessageW(&m, nullptr, 0, 0, PM_REMOVE)) DispatchMessageW(&m);
    sc->Present(1, 0);
    QueryPerformanceCounter(&b);
    ms.push_back((b.QuadPart - a.QuadPart) * 1000.0 / f.QuadPart);
    a = b;
  }
  ms.erase(ms.begin());
  std::vector<double> s = ms;
  std::sort(s.begin(), s.end());
  double sum = 0;
  for (double v : s) sum += v;
  printf("klatek %zu, sr FPS %.2f, czas ms: sr %.3f min %.3f max %.3f p99 %.3f\n", s.size(), s.size() / (sum / 1000.0),
         sum / s.size(), s.front(), s.back(), s[(size_t)(s.size() * 0.99)]);
  return 0;
}
