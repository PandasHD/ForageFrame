// Author: Pandas
// Modul [FPS]: rowne tempo klatek na kazdym monitorze + tryb 30 kl./s bez zwalniania gry.
//
// Logika Foragera to 1 krok na klatke przy 60 krokach/s, wiec:
//  - limiter zawsze trzyma 60 wywolan Present na sekunde (= 60 krokow logiki),
//  - MaxFPS=60: kazda klatka trafia na ekran,
//  - MaxFPS=30: na ekran trafia co druga klatka (druga jest pomijana w Present),
//    logika dalej liczy 60 krokow/s, wiec gra NIE zwalnia.
// Limiter: wysokorozdzielczy waitable timer do ~1 ms przed terminem, potem doczekanie
// na QueryPerformanceCounter. Terminy od stalego zegara (next += okres) - bez dryfu.
#include "../core/core.h"
#include <atomic>
#include <cstdio>
#include <cstring>
#include <cstdint>
#include <string>
#include <vector>
#include <algorithm>

#ifndef CREATE_WAITABLE_TIMER_HIGH_RESOLUTION
#define CREATE_WAITABLE_TIMER_HIGH_RESOLUTION 0x00000002
#endif

namespace {
const int kLogicFps = 60;

std::atomic<int> g_maxFps{60};  // 60 albo 30
std::atomic<int> g_vsyncOff{1};
std::atomic<int> g_logFrames{0};
std::atomic<int> g_hotkey{1};

LARGE_INTEGER g_freq;
HANDLE g_timer = nullptr;
long long g_next = 0;  // termin nastepnego kroku (ticks QPC)
unsigned g_step = 0;   // licznik krokow (do pomijania co drugiej klatki)

// statystyki (tylko watek renderujacy gry)
long long g_lastShown = 0;
long long g_statStart = 0;
unsigned g_stepsInStat = 0;
std::vector<float> g_frames;
std::string g_csvBuf;
unsigned long long g_frameNo = 0;
bool g_csvStarted = false;

long long Now() {
  LARGE_INTEGER t;
  QueryPerformanceCounter(&t);
  return t.QuadPart;
}

void ReadConfig() {
  int f = ff::IniInt(L"FPS", L"MaxFPS", 60);
  if (f != 30 && f != 60) {
    ff::Log("[FPS] MaxFPS=%d nieobslugiwane - dostepne 30 albo 60, uzywam 60", f);
    f = 60;
  }
  g_maxFps = f;
  g_vsyncOff = ff::IniInt(L"FPS", L"DisableVsync", 1) ? 1 : 0;
  g_logFrames = ff::IniInt(L"FPS", L"LogFrameTimes", 0) ? 1 : 0;
  g_hotkey = ff::IniInt(L"FPS", L"Hotkey", 1) ? 1 : 0;
  ff::Log("[FPS] MaxFPS=%d (logika gry zawsze %d krokow/s) DisableVsync=%d LogFrameTimes=%d Hotkey=%d", f, kLogicFps,
          (int)g_vsyncOff, (int)g_logFrames, (int)g_hotkey);
}

// Czeka do terminu 'target' (ticks QPC).
void WaitUntil(long long target) {
  for (;;) {
    long long left = target - Now();
    if (left <= 0) return;
    double ms = left * 1000.0 / g_freq.QuadPart;
    if (ms > 1.5 && g_timer) {
      LARGE_INTEGER due;
      due.QuadPart = -(long long)((ms - 1.0) * 10000.0);  // 100 ns, wzglednie
      if (SetWaitableTimerEx(g_timer, &due, 0, nullptr, nullptr, nullptr, 0)) {
        WaitForSingleObject(g_timer, INFINITE);
        continue;
      }
    }
    if (ms > 2.0) Sleep(1);
    else YieldProcessor();
  }
}

void FlushCsv() {
  if (g_csvBuf.empty()) return;
  std::wstring p = ff::GameDir() + L"\\ForagerFix_frametimes.csv";
  ff::AppendFile(p.c_str(), g_csvBuf.data(), (DWORD)g_csvBuf.size());
  g_csvBuf.clear();
}

void FlushStats(long long now) {
  if (g_frames.empty()) return;
  std::vector<float> s = g_frames;
  std::sort(s.begin(), s.end());
  double sum = 0;
  for (float v : s) sum += v;
  float p99 = s[std::min(s.size() - 1, (size_t)(s.size() * 0.99))];
  float period = 1000.0f / g_maxFps.load();
  int slow = 0;
  for (float v : s) if (v > 1.5f * period) ++slow;
  double secs = (double)(now - g_statStart) / g_freq.QuadPart;
  ff::Log("[FPS] ekran %.1f kl./s, logika %.1f krokow/s | czas klatki ms: sr %.3f min %.3f max %.3f p99 %.3f | "
          "klatek %u, >1,5x okresu: %d",
          s.size() / secs, g_stepsInStat / secs, sum / s.size(), s.front(), s.back(), p99, (unsigned)s.size(), slow);
  g_frames.clear();
  g_stepsInStat = 0;
  g_statStart = now;
  FlushCsv();
}

void PrePresent(IDXGISwapChain*, UINT& syncInterval, UINT&) {
  if (g_vsyncOff) syncInterval = 0;
  long long period = g_freq.QuadPart / kLogicFps;
  long long now = Now();
  if (g_next == 0 || now - g_next > period * 2) {
    g_next = now + period;  // start albo duze opoznienie (ladowanie) - bez "nadrabiania"
  } else {
    WaitUntil(g_next);
    g_next += period;
  }
  ++g_step;
  ++g_stepsInStat;
}

bool SkipFrame(IDXGISwapChain*) { return g_maxFps.load() == 30 && (g_step & 1); }

// --- Licznik FPS gry (opcja "Pokaz FPS") ---
// Gra rysuje wbudowana zmienna GML "fps" = kroki logiki na sekunde, czyli zawsze 60,
// takze gdy na ekran trafia co druga klatka. Podmieniamy tylko jej getter: przy limicie 30
// zwraca zmierzona liczbe klatek naprawde pokazanych w ostatniej sekundzie. Zmienna "fps"
// czyta w Foragerze wylacznie rysowanie licznika (logika uzywa room_speed), wiec tempo gry
// sie nie zmienia. Kod gry zmieniamy tylko w pamieci procesu, plikow gry nie ruszamy.
std::atomic<int> g_shownFps{0};         // pokazane klatki w ostatnim pelnym oknie ~1 s
std::atomic<long long> g_shownAt{0};    // kiedy policzono g_shownFps (QPC)
long long g_shownWinStart = 0;          // tylko watek renderujacy
unsigned g_shownInWin = 0;
const int* g_gameFps = nullptr;         // licznik runtime'u czytany przez oryginalny getter

void CountShown(long long now) {
  if (!g_shownWinStart || now - g_shownWinStart > g_freq.QuadPart * 3) {
    g_shownWinStart = now;  // start albo dluga przerwa (ladowanie)
    g_shownInWin = 0;
    return;
  }
  ++g_shownInWin;
  long long d = now - g_shownWinStart;
  if (d >= g_freq.QuadPart) {
    g_shownFps = (int)(g_shownInWin * (double)g_freq.QuadPart / d + 0.5);
    g_shownAt = now;
    g_shownWinStart = now;
    g_shownInWin = 0;
  }
}

#pragma pack(push, 4)
struct GmRValue { double real; int flags; int kind; };
#pragma pack(pop)

// Ta sama konwencja co oryginalny getter runtime'u: bool f(instancja, indeks, RValue* wynik).
bool __cdecl FpsGetter(void*, int, GmRValue* out) {
  int v = g_gameFps ? *g_gameFps : 60;
  if (g_maxFps.load() == 30) {
    long long at = g_shownAt.load();
    if (at && Now() - at < g_freq.QuadPart * 2) v = g_shownFps.load();
  }
  out->kind = 0;  // real
  out->real = (double)v;
  return true;
}

// Szuka napisu "name" (poprzedzonego zerem) w obrazie Forager.exe.
const uint8_t* FindCStr(const uint8_t* base, size_t size, const char* name) {
  size_t n = strlen(name) + 1;
  for (const uint8_t* q = base + 1; q + n <= base + size; ++q)
    if (q[0] == (uint8_t)name[0] && q[-1] == 0 && memcmp(q, name, n) == 0) return q;
  return nullptr;
}

void HookFpsCounter() {
  auto base = (const uint8_t*)GetModuleHandleW(nullptr);
  auto nt = (const IMAGE_NT_HEADERS*)(base + ((const IMAGE_DOS_HEADER*)base)->e_lfanew);
  size_t size = nt->OptionalHeader.SizeOfImage;
  const uint8_t* text = nullptr;
  size_t textSize = 0;
  auto sec = IMAGE_FIRST_SECTION(nt);
  for (int i = 0; i < nt->FileHeader.NumberOfSections; i++)
    if (memcmp(sec[i].Name, ".text", 5) == 0) { text = base + sec[i].VirtualAddress; textSize = sec[i].Misc.VirtualSize; }
  // Rejestracja zmiennej: push 0; push 0; push <getter>; push "fps"; call ...
  // Napis "fps" moze wystepowac kilka razy - sprawdzamy kazde wystapienie.
  uint8_t* getter = nullptr;
  for (const uint8_t* name = text ? FindCStr(base, size, "fps") : nullptr; name && !getter;
       name = FindCStr(name + 1, size - (name + 1 - base), "fps")) {
    uint32_t s = (uint32_t)(uintptr_t)name;
    for (const uint8_t* q = text + 5; q + 5 <= text + textSize; ++q) {
      if (q[0] == 0x68 && q[-5] == 0x68 && memcmp(q + 1, &s, 4) == 0) {
        uint32_t f;
        memcpy(&f, q - 4, 4);
        if (f >= (uint32_t)(uintptr_t)text && f < (uint32_t)(uintptr_t)(text + textSize)) { getter = (uint8_t*)(uintptr_t)f; break; }
      }
    }
  }
  // Oczekiwany getter: mov eax,[esp+0C]; mov dword [eax+0C],0; movd xmm0,[licznik]; ...
  static const uint8_t kSig[] = {0x8B, 0x44, 0x24, 0x0C, 0xC7, 0x40, 0x0C, 0, 0, 0, 0, 0x66, 0x0F, 0x6E, 0x05};
  if (!getter || memcmp(getter, kSig, sizeof kSig) != 0) {
    ff::Log("[FPS] licznik FPS gry: nie znaleziono gettera zmiennej fps - licznik zostaje bez zmian");
    return;
  }
  uint32_t cnt;
  memcpy(&cnt, getter + sizeof kSig, 4);
  g_gameFps = (const int*)(uintptr_t)cnt;
  uint8_t jmp[5] = {0xE9};
  int32_t rel = (int32_t)((uintptr_t)&FpsGetter - ((uintptr_t)getter + 5));
  memcpy(jmp + 1, &rel, 4);
  DWORD old;
  if (!VirtualProtect(getter, 5, PAGE_EXECUTE_READWRITE, &old)) {
    ff::Log("[FPS] licznik FPS gry: VirtualProtect nieudany (%lu)", GetLastError());
    return;
  }
  memcpy(getter, jmp, 5);
  VirtualProtect(getter, 5, old, &old);
  FlushInstructionCache(GetCurrentProcess(), getter, 5);
  ff::Log("[FPS] licznik FPS gry: przy limicie 30 pokazuje klatki na ekranie (getter 0x%08X)", (unsigned)(uintptr_t)getter);
}

void PostPresent(IDXGISwapChain*) {
  long long now = Now();
  CountShown(now);
  if (!g_logFrames) {
    if (!g_csvBuf.empty()) FlushCsv();
    g_lastShown = 0;
    g_statStart = 0;
    return;
  }
  if (g_lastShown) {
    float ms = (float)((now - g_lastShown) * 1000.0 / g_freq.QuadPart);
    if (!g_statStart) {
      g_statStart = g_lastShown;
      g_stepsInStat = 0;
    }
    g_frames.push_back(ms);
    if (!g_csvStarted) {
      g_csvStarted = true;
      g_csvBuf += "klatka;czas_ms;limit_fps\r\n";
    }
    char line[64];
    snprintf(line, sizeof line, "%llu;%.3f;%d\r\n", ++g_frameNo, ms, g_maxFps.load());
    g_csvBuf += line;
    if (now - g_statStart >= g_freq.QuadPart * 5) FlushStats(now);
  }
  g_lastShown = now;
}

// Ctrl+F9: przelacza 60 <-> 30, zapisuje do ini, na 2 s pokazuje w pasku tytulu okna.
wchar_t g_title[256];
DWORD g_titleUntil = 0;
std::atomic<bool> g_hotkeyHit{false};
bool g_f9Held = false;  // tylko w watku haka klawiatury

// Hak klawiatury niskiego poziomu: widzi kazde wcisniecie, nawet bardzo krotkie
// (odpytywanie co 50 ms gubilo szybkie stukniecia). Niczego nie blokuje.
LRESULT CALLBACK KbdProc(int code, WPARAM wp, LPARAM lp) {
  if (code == HC_ACTION) {
    auto* k = (KBDLLHOOKSTRUCT*)lp;
    if (k->vkCode == VK_F9) {
      bool up = (k->flags & LLKHF_UP) != 0;
      if (!up && !g_f9Held && g_hotkey && (GetAsyncKeyState(VK_CONTROL) & 0x8000)) {
        HWND w = ff::GameWindow();
        if (w && GetForegroundWindow() == w) g_hotkeyHit = true;
      }
      g_f9Held = !up;
    }
  }
  return CallNextHookEx(nullptr, code, wp, lp);
}

DWORD WINAPI KbdThread(void*) {
  HHOOK h = SetWindowsHookExW(WH_KEYBOARD_LL, KbdProc, GetModuleHandleW(nullptr), 0);
  if (!h) { ff::Log("[FPS] hak klawiatury nieudany (%lu), Ctrl+F9 nie zadziala", GetLastError()); return 0; }
  MSG m;
  while (GetMessageW(&m, nullptr, 0, 0) > 0) {}
  UnhookWindowsHookEx(h);
  return 0;
}

// Jedyna droga zmiany limitu z gry (Ctrl+F9 i menu ustawien): pamiec + ForagerFix.ini.
void SetMaxFps(int fps, const char* source) {
  if (fps != 30) fps = 60;
  g_maxFps = fps;
  ff::IniWriteInt(L"FPS", L"MaxFPS", fps);
  ff::Log("[FPS] %s -> MaxFPS=%d", source, fps);
}

// Opcja w menu ustawien gry: indeks 0 = 60, 1 = 30.
const char* MenuValueText(int i) { return i == 1 ? "30" : "60"; }
int MenuGet() { return g_maxFps.load() == 30 ? 1 : 0; }
void MenuSet(int i) {
  int fps = i == 1 ? 30 : 60;
  if (fps != g_maxFps.load()) SetMaxFps(fps, "menu");
}

void Tick() {
  HWND w = ff::GameWindow();
  if (g_titleUntil && GetTickCount() > g_titleUntil) {
    g_titleUntil = 0;
    if (w) SetWindowTextW(w, g_title);
  }
  if (g_hotkeyHit.exchange(false) && w) {
    int next = g_maxFps.load() == 60 ? 30 : 60;
    SetMaxFps(next, "Ctrl+F9");
    if (!g_titleUntil) GetWindowTextW(w, g_title, 256);
    wchar_t t[300];
    swprintf(t, 300, L"%ls  [FPS: %d]", g_title, next);
    SetWindowTextW(w, t);
    g_titleUntil = GetTickCount() + 2000;
  }
}
}  // namespace

void Fps_Init() {
  QueryPerformanceFrequency(&g_freq);
  g_timer = CreateWaitableTimerExW(nullptr, nullptr, CREATE_WAITABLE_TIMER_HIGH_RESOLUTION, TIMER_ALL_ACCESS);
  if (!g_timer) g_timer = CreateWaitableTimerExW(nullptr, nullptr, 0, TIMER_ALL_ACCESS);
  using TbpFn = UINT(WINAPI*)(UINT);  // 1 ms rozdzielczosci zegara systemu
  if (auto tbp = (TbpFn)GetProcAddress(ff::RealWinmm(), "timeBeginPeriod")) tbp(1);
  ReadConfig();
  ff::AddPrePresent(PrePresent);
  ff::AddPresentFilter(SkipFrame);
  ff::AddPostPresent(PostPresent);
  ff::AddConfigChanged(ReadConfig);
  ff::AddTick(Tick);
  ff::AddMenuOption({"fps", "fpsLimit", 2, MenuValueText, MenuGet, MenuSet});
  HookFpsCounter();
  if (HANDLE t = CreateThread(nullptr, 0, KbdThread, nullptr, 0, nullptr)) CloseHandle(t);
}
