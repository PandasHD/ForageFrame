// Author: Pandas
// ForagerFix - tlumaczenia napisow moda w menu gry i rozpoznanie jezyka gry.
// Kazdy znak ponizej wystepuje juz w pliku local\<jezyk>.json gry (czcionki gry
// zawieraja tylko uzyte glify) - sprawdza to test\check_glyphs.ps1.
#include "core.h"
#include <atomic>
#include <cstring>
#include <string>

namespace {

struct Lang {
  const char* name;        // jak plik w local\ (bez .json)
  const char* borderless;  // trzecia wartosc opcji "Pelny ekran"
  const char* fpsLimit;    // etykieta opcji limitu FPS
};

// Kolejnosc: najpierw dluzsze nazwy z tym samym poczatkiem (chinese_traditional przed chinese).
const Lang kLangs[] = {
    {"english", "borderless", "fps limit:"},
    {"polski", "Bez ramki", "Limit FPS:"},
    {"german", "Randlos", "FPS-Limit:"},
    {"french", "sans*bordure", "limite*FPS :"},
    {"spanish", "sin*bordes", "l\xC3\xADmite*FPS:"},
    {"portuguese", "sem*bordas", "limite*FPS:"},
    {"russian", "\xD0\xB1\xD0\xB5\xD0\xB7*\xD1\x80\xD0\xB0\xD0\xBC\xD0\xBA\xD0\xB8",
     "\xD0\xBB\xD0\xB8\xD0\xBC\xD0\xB8\xD1\x82*FPS:"},
    {"turkish", "\xC3\xA7""er\xC3\xA7""evesiz", "FPS*s\xC4\xB1n\xC4\xB1r\xC4\xB1:"},
    {"chinese_traditional", "\xE7\x84\xA1\xE9\x82\x8A\xE5\x85\xA8\xE5\xB1\x8F",
     "\xE5\xB9\x80\xE7\x8E\x87\xE4\xB8\x8A\xE9\x99\x90\xEF\xBC\x9A"},
    {"chinese", "\xE6\x97\xA0\xE8\xBE\xB9\xE5\x85\xA8\xE5\xB1\x8F",
     "\xE5\xB8\xA7\xE7\x8E\x87\xE4\xB8\x8A\xE9\x99\x90\xEF\xBC\x9A"},
    {"japanese", "\xE3\x83\x9C\xE3\x83\xBC\xE3\x83\x80\xE3\x83\xBC\xE3\x83\xAC\xE3\x82\xB9",
     "FPS\xE4\xB8\x8A\xE9\x99\x90"},
    {"korean", "\xED\x85\x8C\xEB\x91\x90\xEB\xA6\xAC \xEC\x97\x86\xEC\x9D\x8C",
     "FPS \xEC\xA0\x9C\xED\x95\x9C:"},
    {"thai", "\xE0\xB9\x84\xE0\xB8\xA3\xE0\xB9\x89\xE0\xB8\x82\xE0\xB8\xAD\xE0\xB8\x9A",
     "\xE0\xB8\x88\xE0\xB8\xB3\xE0\xB8\x81\xE0\xB8\xB1\xE0\xB8\x94 FPS:"},
};
constexpr int kLangCount = sizeof(kLangs) / sizeof(kLangs[0]);

std::atomic<int> g_lang{-1};  // -1 = jeszcze nie rozpoznany

int FindLang(const char* name) {
  if (!name) return -1;
  for (int i = 0; i < kLangCount; i++)
    if (_stricmp(kLangs[i].name, name) == 0) return i;
  return -1;
}

std::string Hex(const std::string& s) {
  static const char d[] = "0123456789ABCDEF";
  std::string o;
  for (unsigned char c : s) { o += d[c >> 4]; o += d[c & 15]; }
  return o;
}

// config.txt gry: opcje to ds_map zserializowany do hex, osadzony w kolejnym hexie,
// wiec nazwa jezyka wystepuje tam jako hex(hex(nazwa)).
int LangFromConfig() {
  wchar_t path[MAX_PATH];
  DWORD n = GetEnvironmentVariableW(L"LOCALAPPDATA", path, MAX_PATH);
  if (!n || n >= MAX_PATH) return -1;
  std::wstring p = std::wstring(path) + L"\\Forager\\config.txt";
  HANDLE f = CreateFileW(p.c_str(), GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
                         nullptr, OPEN_EXISTING, 0, nullptr);
  if (f == INVALID_HANDLE_VALUE) return -1;
  std::string text;
  char buf[4096];
  DWORD got;
  while (ReadFile(f, buf, sizeof buf, &got, nullptr) && got) text.append(buf, got);
  CloseHandle(f);
  for (auto& c : text) c = (char)toupper((unsigned char)c);
  for (int i = 0; i < kLangCount; i++) {
    // nazwa w ds_map jest zakonczona zerem - unikamy pomylenia "chinese" z "chinese_traditional"
    if (text.find(Hex(Hex(std::string(kLangs[i].name) + '\0'))) != std::string::npos) return i;
  }
  for (int i = 0; i < kLangCount; i++)  // zapas: bez zera na koncu (dluzsze nazwy sa wczesniej)
    if (text.find(Hex(Hex(kLangs[i].name))) != std::string::npos) return i;
  return -1;
}

int CurLang() {
  int i = g_lang.load();
  if (i < 0) {
    i = LangFromConfig();
    if (i < 0) i = 0;
    g_lang = i;
    ff::Log("jezyk gry (z config.txt): %s", kLangs[i].name);
  }
  return i;
}

}  // namespace

namespace ff {

void SetGameLanguage(const char* lang) {
  int i = FindLang(lang);
  if (i < 0) {
    ff::Log("nieznany jezyk gry '%s' - napisy moda po angielsku", lang ? lang : "(null)");
    i = 0;
  }
  if (g_lang.exchange(i) != i) ff::Log("jezyk gry: %s", kLangs[i].name);
}

const char* GameLanguage() { return kLangs[CurLang()].name; }

const char* Tr(const char* id) {
  const Lang& l = kLangs[CurLang()];
  if (!strcmp(id, "borderless")) return l.borderless;
  if (!strcmp(id, "fpsLimit")) return l.fpsLimit;
  return id;
}

}  // namespace ff
