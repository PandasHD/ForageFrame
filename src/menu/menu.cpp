// Author: Pandas
// Modul menu: opcje ForagerFix w menu ustawien gry (objConfigMenu).
// WLASCICIEL: Programista 2.
//
// Bez zmian w plikach gry: haki w pamieci na zdarzenia objConfigMenu (Create, Step,
// Draw GUI), skrypty gml_Script_Localize i gml_Script_HandleArrow oraz wpis
// window_set_fullscreen w tabeli funkcji, przez ktora kod gry ja wola.
//
// Pelny ekran ma 3 wartosci: Nie / Tak / Bez ramki.
// - Gra trzyma swoje 0/1 w liscie ustawien (global.options, pozycja 1) i w config.txt
//   i po kazdej zmianie wola window_set_fullscreen(0/1).
// - Trzeci stan to [Display] Mode w ForagerFix.ini: 1 + fullscreen = "Tak",
//   1 + borderless = "Bez ramki". Po odinstalowaniu moda "Bez ramki" = zwykly pelny ekran.
// - Gdy menu prosi o zmiane pelnego ekranu, wybieramy nastepny stan w kierunku
//   strzalki (Nie -> Tak -> Bez ramki -> Nie). Przejscie Tak <-> Bez ramki: gra chce
//   wylaczyc pelny ekran, a my zostawiamy go wlaczonym i przelaczamy tylko jego rodzaj.
// - Napis wartosci: gdy Draw pyta Localize("configYes") zaraz po "configFullscreen",
//   a stan to "bez ramki", podmieniamy wynik na Tr("borderless").
// - Limit FPS (opcja "fps" z rdzenia) zajmuje wiersz "Vsync", gdy [FPS] DisableVsync=1
//   (wtedy vsync gry i tak nie dziala). Opis przy CheckRowToggle.
#include "../core/core.h"
#include "../display/display.h"
#include "gm.h"
#include <cstring>
#include <map>
#include <string>

using namespace gm;

namespace {

enum { FS_NO = 0, FS_YES = 1, FS_BORDERLESS = 2 };
enum { MODE_FULLSCREEN = 0, MODE_BORDERLESS = 1 };
const int kFsIndex = 1;  // pozycja "fullscreen" w liscie ustawien gry
const char* const kStateNames[] = {"Nie", "Tak", "Bez ramki"};

EventFn o_Create = nullptr, o_Step = nullptr, o_Draw = nullptr;
ScriptFn o_Localize = nullptr, o_HandleArrow = nullptr;
Builtin o_WindowSetFs = nullptr;

int g_inStep = 0, g_inDraw = 0;
double g_arrowDir = 0;   // ostatnio uzyta strzalka: -1 lewo, +1 prawo
int g_drawFs = FS_NO;    // stan Pelnego ekranu na czas rysowania
int g_known = -1;        // co gra ostatnio kazala oknu (0/1), -1 nieznane
std::string g_lang;
bool g_afterFsLabel = false;

RValue g_kOptions, g_kStartLanguage, g_kObjName;
RValue g_borderlessText;
std::string g_borderlessLang;

bool Debug() {
  static int d = -1;
  if (d < 0) d = ff::IniInt(L"Display", L"Debug", 0) != 0;
  return d == 1;
}

double OptionsList(CInstance* self) {
  RValue v = Call("variable_global_get", self, 1, &g_kOptions);
  double id = AsReal(v);
  Free(&v);
  return id;
}

bool FsOn(CInstance* self, double list) {
  RValue a[2] = {Real(list), Real(kFsIndex)};
  RValue v = Call("ds_list_find_value", self, 2, a);
  bool on = AsReal(v) != 0;
  Free(&v);
  return on;
}

void SetFsOn(CInstance* self, double list, bool on) {
  RValue a[3] = {Real(list), Real(kFsIndex), Real(on ? 1 : 0)};
  RValue v = Call("ds_list_set", self, 3, a);
  Free(&v);
}

int FsState(bool on, int mode) { return !on ? FS_NO : (mode == MODE_FULLSCREEN ? FS_YES : FS_BORDERLESS); }

// ---- Opcja FPS w wierszu "Vsync" ----
// Przy [FPS] DisableVsync=1 mod i tak wylacza vsync gry, wiec wiersz "Vsync" nic nie
// robi. Wtedy pokazujemy w nim opcje "fps" z rdzenia (Limit FPS: 60 / 30): zmiana
// wartosci wiersza wola opt->set, a wartosc vsync gry i display_reset zostaja bez zmian.
const int kVsyncIndex = 2;
const ff::MenuOption* g_rowOpt = nullptr;  // opcja w wierszu Vsync (nullptr = wiersz gry)
Builtin o_DisplayReset = nullptr;
int g_afterVsyncLabel = 0;

const ff::MenuOption* FindOption(const char* id) {
  for (int i = 0; i < ff::MenuOptionCount(); i++)
    if (const ff::MenuOption* o = ff::GetMenuOption(i))
      if (o->id && strcmp(o->id, id) == 0) return o;
  return nullptr;
}

double ListGet(CInstance* self, double list, int i) {
  RValue a[2] = {Real(list), Real(i)};
  RValue v = Call("ds_list_find_value", self, 2, a);
  double d = AsReal(v);
  Free(&v);
  return d;
}

void ListSet(CInstance* self, double list, int i, double val) {
  RValue a[3] = {Real(list), Real(i), Real(val)};
  RValue v = Call("ds_list_set", self, 3, a);
  Free(&v);
}

// Trwaly napis gry (cache po tekscie; runtime go nie zwalnia).
const RValue& GmText(const std::string& utf8) {
  static std::map<std::string, RValue> cache;
  auto it = cache.find(utf8);
  if (it != cache.end()) return it->second;
  std::string t = utf8;
  for (char& c : t)
    if (c == '*') c = '\n';
  return cache[utf8] = Str(t.c_str());
}

// Po zdarzeniu gry: jezeli gra przelaczyla wiersz Vsync, cofamy to i zmieniamy nasza opcje.
void CheckRowToggle(CInstance* self, double list, double before) {
  if (!g_rowOpt) return;
  double now = ListGet(self, list, kVsyncIndex);
  if (now == before) return;
  ListSet(self, list, kVsyncIndex, before);
  int n = g_rowOpt->count > 0 ? g_rowOpt->count : 1;
  int dir = g_arrowDir < 0 ? -1 : 1;
  int cur = g_rowOpt->get();
  int nx = ((cur + dir) % n + n) % n;
  g_rowOpt->set(nx);
  ff::Log("menu: %s %s -> %s", g_rowOpt->id, g_rowOpt->valueText(cur), g_rowOpt->valueText(nx));
}

void __cdecl h_DisplayReset(RValue& res, CInstance* self, CInstance* other, int argc, RValue* argv) {
  if (g_rowOpt && (g_inStep || g_inDraw)) {
    if (Debug()) ff::Log("menu: display_reset z menu pominiete (wiersz Vsync = %s)", g_rowOpt->id);
    return;
  }
  o_DisplayReset(res, self, other, argc, argv);
}

// window_set_fullscreen wolane przez kod gry.
void __cdecl h_WindowSetFs(RValue& res, CInstance* self, CInstance* other, int argc, RValue* argv) {
  bool want = argc >= 1 && argv && AsReal(argv[0]) != 0;
  bool inMenu = g_inStep || g_inDraw;
  if (!inMenu || g_known < 0 || (int)want == g_known) {
    o_WindowSetFs(res, self, other, argc, argv);
    if (inMenu) g_known = want;
    return;
  }
  int s = FsState(g_known != 0, Display_GetMode());
  int dir = g_arrowDir < 0 ? -1 : 1;
  int n = (s + dir + 3) % 3;
  ff::Log("menu: Pelny ekran %s -> %s (strzalka %+d)", kStateNames[s], kStateNames[n], dir);
  if (n != FS_NO) {
    int kind = n == FS_YES ? MODE_FULLSCREEN : MODE_BORDERLESS;
    if (want) {
      Display_SetMode(kind);  // gra zaraz wlaczy pelny ekran - juz w wybranym rodzaju
    } else {
      // Gra chce wylaczyc pelny ekran, a wybrano jego drugi rodzaj: zostaje wlaczony.
      double list = OptionsList(self);
      SetFsOn(self, list, true);
      if (Display_SwitchFullscreen(kind)) {
        g_known = 1;
        return;
      }
      SetFsOn(self, list, false);  // nie wyszlo: zwykle wylaczenie
    }
  }
  o_WindowSetFs(res, self, other, argc, argv);
  g_known = want;
}

void PatchWindowSetFs() {
  if (o_WindowSetFs) return;
  o_WindowSetFs = PatchBuiltinSlot("window_set_fullscreen", &h_WindowSetFs);
  if (Debug() || !o_WindowSetFs)
    ff::Log("menu: wpis window_set_fullscreen %s (%s)", o_WindowSetFs ? "podmieniony" : "jeszcze nieznany",
            g_patchInfo);
}

void PatchDisplayReset() {
  if (o_DisplayReset) return;
  o_DisplayReset = PatchBuiltinSlot("display_reset", &h_DisplayReset);
  if (Debug() || !o_DisplayReset)
    ff::Log("menu: wpis display_reset %s (%s)", o_DisplayReset ? "podmieniony" : "jeszcze nieznany", g_patchInfo);
}

void ObserveLanguage(CInstance* self) {
  RValue a[2] = {Real(OptionsList(self)), Real(0)};
  RValue v = Call("ds_list_find_value", self, 2, a);
  const char* l = AsStr(v);
  if (l && *l && g_lang != l) {
    g_lang = l;
    ff::SetGameLanguage(l);
    ff::Log("menu: jezyk gry: %s", l);
  }
  Free(&v);
}

void __cdecl h_Create(CInstance* self, CInstance* other) {
  o_Create(self, other);
  PatchWindowSetFs();
  PatchDisplayReset();
  g_rowOpt = ff::IniInt(L"FPS", L"DisableVsync", 1) != 0 && o_DisplayReset ? FindOption("fps") : nullptr;
  // Jezyk gry na starcie menu (zmienna instancji startLanguage).
  RValue a[2];
  a[0] = Call("asset_get_index", self, 1, &g_kObjName);
  a[1] = Real(0);
  RValue inst = Call("instance_find", self, 2, a);
  RValue b[2] = {inst, g_kStartLanguage};
  RValue lang = Call("variable_instance_get", self, 2, b);
  if (const char* l = AsStr(lang)) ff::SetGameLanguage(l);
  Free(&lang);
  double list = OptionsList(self);
  g_known = FsOn(self, list);
  if (Debug()) {
    RValue sz = Call("ds_list_size", self, 1, (a[0] = Real(list), a));
    int n = (int)AsReal(sz);
    for (int i = 0; i < n && i < 40; i++) {
      RValue c[2] = {Real(list), Real(i)};
      RValue v = Call("ds_list_find_value", self, 2, c);
      RValue s = Call("string", self, 1, &v);
      ff::Log("menu: options[%d] kind=%d = %s", i, v.kind & 0xFFFFFF, AsStr(s) ? AsStr(s) : "?");
      Free(&s);
      Free(&v);
    }
  }
}

void __cdecl h_Step(CInstance* self, CInstance* other) {
  double list = OptionsList(self);
  double vs = g_rowOpt ? ListGet(self, list, kVsyncIndex) : 0;
  g_inStep = 1;
  o_Step(self, other);
  CheckRowToggle(self, list, vs);
  g_inStep = 0;
  ObserveLanguage(self);
}

void __cdecl h_Draw(CInstance* self, CInstance* other) {
  double list = OptionsList(self);
  g_drawFs = FsState(FsOn(self, list), Display_GetMode());
  double vs = g_rowOpt ? ListGet(self, list, kVsyncIndex) : 0;
  g_afterFsLabel = false;
  g_afterVsyncLabel = 0;
  g_inDraw = 1;
  o_Draw(self, other);
  CheckRowToggle(self, list, vs);
  g_inDraw = 0;
}

const RValue& BorderlessText() {
  const char* lang = ff::GameLanguage();
  if (!g_borderlessText.s || g_borderlessLang != (lang ? lang : "")) {
    std::string t = ff::Tr("borderless");
    for (char& c : t)
      if (c == '*') c = '\n';
    g_borderlessText = Str(t.c_str());  // stary napis zostaje (zmiana jezyka - rzadko)
    g_borderlessLang = lang ? lang : "";
  }
  return g_borderlessText;
}

RValue* __cdecl h_Localize(CInstance* self, CInstance* other, RValue* ret, int argc, RValue** argv) {
  RValue* r = o_Localize(self, other, ret, argc, argv);
  if (!g_inDraw || argc < 1 || !argv || !argv[0] || !r) return r;
  const char* k = AsStr(*argv[0]);
  if (!k) return r;
  if (g_afterFsLabel) {
    g_afterFsLabel = false;
    if (g_drawFs == FS_BORDERLESS && strcmp(k, "configYes") == 0) {
      Free(r);
      *r = BorderlessText();
    }
  }
  if (strcmp(k, "configFullscreen") == 0) g_afterFsLabel = true;
  if (g_rowOpt) {
    if (g_afterVsyncLabel && (strcmp(k, "configYes") == 0 || strcmp(k, "configNo") == 0)) {
      g_afterVsyncLabel = 0;
      Free(r);
      *r = GmText(g_rowOpt->valueText(g_rowOpt->get()));
    } else if (strcmp(k, "configVsync") == 0) {
      g_afterVsyncLabel = 1;
      Free(r);
      *r = GmText(ff::Tr(g_rowOpt->labelId));
    }
  }
  return r;
}

// HandleArrow(wiersz?, kierunek): gra wola go przy nacisnieciu strzalki.
RValue* __cdecl h_HandleArrow(CInstance* self, CInstance* other, RValue* ret, int argc, RValue** argv) {
  RValue* r = o_HandleArrow(self, other, ret, argc, argv);
  if (!(g_inStep || g_inDraw) || argc < 2 || !argv || !argv[1]) return r;
  g_arrowDir = AsReal(*argv[1]);
  static int logged = 0;
  if (Debug() && logged < 40) {
    logged++;
    ff::Log("menu: HandleArrow(%g, %g) [%s]", argv[0] ? AsReal(*argv[0]) : 0.0, g_arrowDir,
            g_inStep ? "step" : "draw");
  }
  return r;
}

template <class T>
bool HookYY(const char* name, T detour, T* orig) {
  void* t = FindYYFunc(name);
  *orig = (T)Hook(t, (void*)detour);
  if (!*orig) ff::Log("menu: BLAD haka %s (%p)", name, t);
  return *orig != nullptr;
}

}  // namespace

void Menu_Init() {
  if (!ff::IniInt(L"General", L"Enabled", 1)) {
    ff::Log("menu: wylaczone w ForagerFix.ini");
    return;
  }
  if (!gm::Init()) {
    ff::Log("menu: BLAD - brak obrazu gry");
    return;
  }
  const char* need[] = {"variable_global_get", "ds_list_find_value", "ds_list_set", "window_set_fullscreen",
                        "variable_instance_get", "asset_get_index", "instance_find"};
  for (const char* n : need)
    if (!FindBuiltin(n)) {
      ff::Log("menu: BLAD - brak funkcji %s, opcje w menu wylaczone", n);
      return;
    }
  g_kOptions = Str("options");
  g_kStartLanguage = Str("startLanguage");
  g_kObjName = Str("objConfigMenu");
  // Najpierw sprawdzamy wszystkie cele, potem zakladamy haki (wszystko albo nic).
  const char* targets[] = {"gml_Object_objConfigMenu_Create_0", "gml_Object_objConfigMenu_Step_0",
                           "gml_Object_objConfigMenu_Draw_64", "gml_Script_Localize", "gml_Script_HandleArrow"};
  for (const char* t : targets) {
    const uint8_t* p = (const uint8_t*)FindYYFunc(t);
    static const uint8_t kProlog[5] = {0x55, 0x89, 0xE5, 0x53, 0x57};
    if (!p || memcmp(p, kProlog, 5) != 0) {
      ff::Log("menu: BLAD - nie znam %s w tej wersji gry, opcje w menu wylaczone", t);
      return;
    }
  }
  bool ok = HookYY("gml_Script_Localize", &h_Localize, &o_Localize) &&
            HookYY("gml_Script_HandleArrow", &h_HandleArrow, &o_HandleArrow) &&
            HookYY("gml_Object_objConfigMenu_Create_0", &h_Create, &o_Create) &&
            HookYY("gml_Object_objConfigMenu_Step_0", &h_Step, &o_Step) &&
            HookYY("gml_Object_objConfigMenu_Draw_64", &h_Draw, &o_Draw);
  // Wpis w tabeli wypelnia runtime przy starcie; gdy jeszcze pusty, probujemy w Create menu.
  if (ok) PatchWindowSetFs();
  ff::Log("menu: haki menu ustawien %s", ok ? "ok" : "BLAD");
}
