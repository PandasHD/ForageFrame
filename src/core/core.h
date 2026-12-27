// Author: Pandas
// ForagerFix - wspolny rdzen (loader). Jedna DLL: winmm.dll (proxy) w folderze gry.
// Moduly (FPS, Display) korzystaja tylko z tego API.
#pragma once
#include <windows.h>
#include <dxgi.h>
#include <string>

namespace ff {

// Folder gry (tam gdzie Forager.exe i ForagerFix.ini).
const std::wstring& GameDir();

// Odczyt ForagerFix.ini (obok Forager.exe). Zawsze czyta aktualny plik z dysku.
int IniInt(const wchar_t* section, const wchar_t* key, int def);
std::wstring IniStr(const wchar_t* section, const wchar_t* key, const wchar_t* def);
void IniWriteInt(const wchar_t* section, const wchar_t* key, int value);

// Log do ForagerFix.log (obok gry). Format printf. Pisze przez Win32, nie przez stdio
// z CRT (bezpieczne takze podczas zamykania gry) - w modulach tez nie uzywaj fopen/fprintf.
void Log(const char* fmt, ...);
// Dopisuje bajty na koniec pliku (Win32, z blokada wspolna z Log).
void AppendFile(const wchar_t* path, const char* data, DWORD len);

// Prawdziwa winmm.dll (systemowa) - np. do timeBeginPeriod.
HMODULE RealWinmm();

// Okno gry (z IDXGISwapChain::GetDesc przy pierwszym Present); nullptr zanim gra zacznie rysowac.
HWND GameWindow();

// Haki Present. "pre" wolane PRZED oryginalnym Present (mozna zmienic syncInterval/flags),
// "post" PO nim. Wolane na watku renderujacym gry.
using PrePresentFn = void (*)(IDXGISwapChain* sc, UINT& syncInterval, UINT& flags);
using PostPresentFn = void (*)(IDXGISwapChain* sc);
void AddPrePresent(PrePresentFn fn);
void AddPostPresent(PostPresentFn fn);
// Filtr wolany po "pre": zwroc true, zeby tej klatki NIE pokazywac (Present nie trafia do
// DXGI, gra dostaje S_OK; "post" wtedy nie jest wolane). Uzywa go tryb 30 kl./s.
using PresentFilterFn = bool (*)(IDXGISwapChain* sc);
void AddPresentFilter(PresentFilterFn fn);

// Wolane, gdy ForagerFix.ini zmieni sie na dysku (sprawdzane co ~0,5 s, watek roboczy).
using ConfigChangedFn = void (*)();
void AddConfigChanged(ConfigChangedFn fn);

// Wolane co ~50 ms na watku roboczym (np. obsluga skrotow klawiszowych).
using TickFn = void (*)();
void AddTick(TickFn fn);

// ---- Opcje w menu ustawien gry ----
// Modul FPS/Display rejestruje opcje; modul menu (hak objConfigMenu) dopisuje je do
// menu gry, rysuje i zmienia. Wartosc zawsze czytana przez get() - jedno zrodlo prawdy.
struct MenuOption {
  const char* id;                      // np. "fps"
  const char* labelId;                 // klucz napisu dla Tr(), np. "fpsLimit"
  int count;                           // liczba wartosci (0..count-1)
  const char* (*valueText)(int index); // napis wartosci, UTF-8, w biezacym jezyku gry
  int (*get)();                        // biezaca wartosc (indeks)
  void (*set)(int index);              // zmiana wartosci (zapisuje tez ForagerFix.ini)
};
void AddMenuOption(const MenuOption& opt);
int MenuOptionCount();
const MenuOption* GetMenuOption(int i);  // nullptr poza zakresem

// ---- Tlumaczenia ----
// Jezyk gry: nazwa pliku z local\ bez .json ("english", "polski", "german", ...).
// SetGameLanguage ustawia modul menu po odczycie z gry; do tego czasu jezyk jest
// odczytany z %LOCALAPPDATA%\Forager\config.txt (zapas: english).
void SetGameLanguage(const char* lang);
const char* GameLanguage();
// Napis UTF-8 w biezacym jezyku gry; '*' = podzial linii jak w plikach gry.
// Klucze: "borderless" (wartosc Pelnego ekranu), "fpsLimit" (etykieta opcji FPS).
// Nieznany klucz -> zwraca sam klucz. Brak tlumaczenia -> angielski.
const char* Tr(const char* id);

}  // namespace ff

// Punkty wejscia modulow - wolane z watku roboczego, przed zalozeniem haka Present.
void Fps_Init();
void Display_Init();
void Menu_Init();  // src/menu; wolane tylko gdy build ma FF_HAS_MENU
