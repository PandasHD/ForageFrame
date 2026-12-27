// Author: Pandas
// Dostep do runtime'u GameMakera (YYC, x86) z kodu natywnego.
// WLASCICIEL: Programista 2.
//
// Jak to dziala:
// - Wbudowane funkcje GML runtime rejestruje przy starcie kodem
//   "push 0/usage; push argc; push <adres funkcji>; push <nazwa>; call Function_Add".
//   Szukamy w Forager.exe napisu z nazwa, potem instrukcji "push <nazwa>" i bierzemy
//   adres z poprzedzajacego "push imm32".
// - Skrypty i zdarzenia YYC sa w tabeli { const char* nazwa; void* funkcja; ... }.
// - Hak zdarzenia: skok w pierwszych 5 bajtach (prolog push ebp; mov ebp,esp; push ebx; push edi).
#include "gm.h"
#include <cstdio>
#include <cstring>
#include <cstdlib>

namespace gm {
namespace {
uint8_t* g_base = nullptr;
size_t g_size = 0;
uint8_t* g_text = nullptr;
size_t g_textSize = 0;

bool InText(uint32_t a) { return a >= (uint32_t)g_text && a < (uint32_t)(g_text + g_textSize); }

uint8_t* FindBytes(uint8_t* from, uint8_t* to, const void* pat, size_t n, size_t align = 1) {
  const uint8_t* p = (const uint8_t*)pat;
  for (uint8_t* q = from; q + n <= to; q += align) {
    if (q[0] == p[0] && memcmp(q, p, n) == 0) return q;
  }
  return nullptr;
}

// Adres napisu "name" zakonczonego zerem i poprzedzonego zerem.
uint32_t FindName(const char* name) {
  size_t n = strlen(name) + 1;
  uint8_t* q = g_base;
  uint8_t* end = g_base + g_size;
  while ((q = FindBytes(q, end, name, n)) != nullptr) {
    if (q > g_base && q[-1] == 0) return (uint32_t)q;
    q++;
  }
  return 0;
}

struct CacheEntry { const char* name; Builtin fn; };
CacheEntry g_cache[128];
int g_cacheN = 0;
}  // namespace

bool Init() {
  if (g_base) return true;
  HMODULE m = GetModuleHandleW(nullptr);
  auto dos = (IMAGE_DOS_HEADER*)m;
  auto nt = (IMAGE_NT_HEADERS*)((uint8_t*)m + dos->e_lfanew);
  g_base = (uint8_t*)m;
  g_size = nt->OptionalHeader.SizeOfImage;
  auto sec = IMAGE_FIRST_SECTION(nt);
  for (int i = 0; i < nt->FileHeader.NumberOfSections; i++) {
    if (memcmp(sec[i].Name, ".text", 5) == 0) {
      g_text = g_base + sec[i].VirtualAddress;
      g_textSize = sec[i].Misc.VirtualSize;
    }
  }
  // Ograniczamy przeszukiwanie do obszaru wszystkich sekcji z danymi w pliku.
  return g_text != nullptr;
}

Builtin FindBuiltin(const char* name) {
  for (int i = 0; i < g_cacheN; i++)
    if (strcmp(g_cache[i].name, name) == 0) return g_cache[i].fn;
  Builtin fn = nullptr;
  uint32_t s = FindName(name);
  if (s) {
    uint8_t pat[5] = {0x68};
    memcpy(pat + 1, &s, 4);
    uint8_t* q = g_text;
    uint8_t* end = g_text + g_textSize;
    while ((q = FindBytes(q, end, pat, 5)) != nullptr) {
      if (q - g_text >= 5 && q[-5] == 0x68) {
        uint32_t f;
        memcpy(&f, q - 4, 4);
        if (InText(f)) { fn = (Builtin)f; break; }
      }
      q++;
    }
  }
  if (g_cacheN < 128) g_cache[g_cacheN++] = {_strdup(name), fn};
  return fn;
}

void* FindYYFunc(const char* name) {
  // Ta sama nazwa moze wystepowac kilka razy (np. napis do komunikatow bledow);
  // sprawdzamy kazde wystapienie, az ktores jest w tabeli { nazwa, funkcja }.
  size_t n = strlen(name) + 1;
  uint8_t* end = g_base + g_size;
  for (uint8_t* sp = g_base; (sp = FindBytes(sp, end, name, n)) != nullptr; sp++) {
    uint32_t s = (uint32_t)sp;
    uint8_t* q = g_base;
    while ((q = FindBytes(q, end, &s, 4, 4)) != nullptr) {
      uint32_t f;
      memcpy(&f, q + 4, 4);
      if ((q < g_text || q >= g_text + g_textSize) && InText(f)) return (void*)f;
      q += 4;
    }
  }
  return nullptr;
}

char g_patchInfo[128] = "";

Builtin PatchBuiltinSlot(const char* name, Builtin detour) {
  Builtin fn = FindBuiltin(name);
  uint32_t s = FindName(name);
  if (!fn || !s) return nullptr;
  uint8_t* end = g_base + g_size;
  for (uint8_t* q = g_base; (q = FindBytes(q, end, &s, 4, 4)) != nullptr; q += 4) {
    if (q >= g_text && q < g_text + g_textSize) continue;
    uint32_t cur;
    memcpy(&cur, q + 4, 4);
    snprintf(g_patchInfo, sizeof(g_patchInfo), "nazwa %08X w %p, wpis %08X, funkcja %08X", s, (void*)q, cur,
             (uint32_t)fn);
    // Wpis wypelnia runtime numerem funkcji (0 = jeszcze nie). Kod gry wola funkcje przez
    // pomocnika: "imul eax,[ebp+18h],4Ch; mov edi,[ebp+14h]; add eax,[tablica]" -
    // tablica rekordow po 4Ch bajtow (nazwa, wskaznik funkcji, ...).
    if (cur == 0 || cur > 0x10000) return nullptr;
    static const uint8_t kPat[] = {0x6B, 0x45, 0x18, 0x4C, 0x8B, 0x7D, 0x14, 0x03, 0x05};
    uint8_t* h = FindBytes(g_text, g_text + g_textSize, kPat, sizeof(kPat));
    if (!h) return nullptr;
    uint32_t tabVar;
    memcpy(&tabVar, h + sizeof(kPat), 4);
    if (tabVar < (uint32_t)g_base || tabVar + 4 > (uint32_t)end) return nullptr;
    uint8_t* tab = *(uint8_t**)tabVar;
    if (!tab) return nullptr;
    uint8_t* rec = tab + cur * 0x4C;
    if (IsBadReadPtr(rec, 0x4C)) return nullptr;
    for (int off = 0; off + 4 <= 0x4C; off += 4) {
      void** slot = (void**)(rec + off);
      if (*slot != (void*)fn) continue;
      DWORD old;
      if (!VirtualProtect(slot, 4, PAGE_READWRITE, &old)) return nullptr;
      *slot = (void*)detour;
      VirtualProtect(slot, 4, old, &old);
      snprintf(g_patchInfo, sizeof(g_patchInfo), "funkcja nr %u, rekord %p+%d", cur, (void*)rec, off);
      return fn;
    }
    snprintf(g_patchInfo, sizeof(g_patchInfo), "funkcja nr %u - brak wskaznika w rekordzie %p", cur, (void*)rec);
    return nullptr;
  }
  return nullptr;
}

void* Hook(void* target, void* detour) {
  static const uint8_t kProlog[5] = {0x55, 0x89, 0xE5, 0x53, 0x57};
  uint8_t* t = (uint8_t*)target;
  if (!t || memcmp(t, kProlog, 5) != 0) return nullptr;
  uint8_t* tr = (uint8_t*)VirtualAlloc(nullptr, 16, MEM_COMMIT | MEM_RESERVE, PAGE_EXECUTE_READWRITE);
  if (!tr) return nullptr;
  memcpy(tr, t, 5);
  tr[5] = 0xE9;
  int32_t rel = (int32_t)((t + 5) - (tr + 10));
  memcpy(tr + 6, &rel, 4);
  DWORD old;
  if (!VirtualProtect(t, 5, PAGE_EXECUTE_READWRITE, &old)) return nullptr;
  uint8_t jmp[5] = {0xE9};
  rel = (int32_t)((uint8_t*)detour - (t + 5));
  memcpy(jmp + 1, &rel, 4);
  memcpy(t, jmp, 5);
  VirtualProtect(t, 5, old, &old);
  FlushInstructionCache(GetCurrentProcess(), t, 5);
  return tr;
}

RValue Str(const char* utf8) {
  auto rs = new RefString;
  size_t n = strlen(utf8);
  char* c = (char*)malloc(n + 1);
  memcpy(c, utf8, n + 1);
  rs->str = c;
  rs->refs = 1 << 28;  // nigdy nie zwalniany przez runtime
  rs->size = (int)n;
  RValue r;
  r.i64 = 0;
  r.s = rs;
  r.flags = 0;
  r.kind = K_STRING;
  return r;
}

double AsReal(const RValue& v) {
  switch (v.kind & 0xFFFFFF) {
    case K_REAL: return v.real;
    case K_INT32: return v.i32;
    case K_INT64: return (double)v.i64;
    case K_BOOL: return v.real;
    default: return 0;
  }
}

const char* AsStr(const RValue& v) {
  if ((v.kind & 0xFFFFFF) != K_STRING || !v.s) return nullptr;
  return v.s->str;
}

// FREE_RValue z runtime'u (zwalnia napis/tablice w RValue). Szukamy po bajtach poczatku funkcji.
static void(__cdecl* g_free)(RValue*) = nullptr;
static bool g_freeSearched = false;
void Free(RValue* v) {
  int k = v->kind & 0xFFFFFF;
  if (k < 1 || k > 4) return;
  if (!g_freeSearched) {
    g_freeSearched = true;
    static const uint8_t pat[] = {0x55, 0x89, 0xE5, 0x53, 0x57, 0x56, 0x83, 0xEC, 0x0C, 0x8B, 0x75, 0x08, 0xB8,
                                  0xFF, 0xFF, 0xFF, 0x00, 0x23, 0x46, 0x0C, 0x83, 0xF8, 0x01};
    if (g_text) g_free = (void(__cdecl*)(RValue*))FindBytes(g_text, g_text + g_textSize, pat, sizeof(pat), 16);
  }
  if (g_free) g_free(v);
  *v = Undef();
}

RValue Call(const char* name, CInstance* self, int argc, RValue* argv, bool* ok) {
  RValue r = Undef();
  Builtin f = FindBuiltin(name);
  if (ok) *ok = f != nullptr;
  if (f) f(r, self, self, argc, argv);
  return r;
}

}  // namespace gm
