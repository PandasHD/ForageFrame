// Author: Pandas
// Dostep do runtime'u GameMakera (YYC, x86) z kodu natywnego.
// WLASCICIEL: Programista 2.
#pragma once
#include <windows.h>
#include <cstdint>

namespace gm {

// RValue GMS 2.3 (x86): 8 bajtow wartosci, flagi, rodzaj.
enum : int { K_REAL = 0, K_STRING = 1, K_ARRAY = 2, K_PTR = 3, K_UNDEF = 5, K_STRUCT = 6, K_INT32 = 7,
             K_INT64 = 10, K_BOOL = 13 };
struct RefString { const char* str; int refs; int size; };
#pragma pack(push, 4)
struct RValue {
  union { double real; int64_t i64; int32_t i32; void* ptr; RefString* s; };
  int flags;
  int kind;
};
#pragma pack(pop)
static_assert(sizeof(RValue) == 16, "RValue");

struct CInstance;  // nieprzezroczysty

// Wbudowana funkcja GML: void f(RValue& wynik, CInstance* self, CInstance* other, int argc, RValue* argv)
using Builtin = void(__cdecl*)(RValue& res, CInstance* self, CInstance* other, int argc, RValue* argv);
// Zdarzenie obiektu YYC: void f(CInstance* self, CInstance* other)
using EventFn = void(__cdecl*)(CInstance* self, CInstance* other);

bool Init();                               // znajduje obraz Forager.exe
Builtin FindBuiltin(const char* name);     // nullptr gdy brak
void* FindYYFunc(const char* name);        // "gml_Object_objConfigMenu_Step_0" -> adres
// Detour 5 bajtow (prolog 55 89 E5 53 57). Zwraca trampoline albo nullptr.
void* Hook(void* target, void* detour);
// Kod YYC wola wbudowane funkcje przez tabele { nazwa, funkcja, ... }. Podmienia wpis
// funkcji "name" na detour. Zwraca oryginal albo nullptr. Call() dalej wola oryginal.
Builtin PatchBuiltinSlot(const char* name, Builtin detour);
extern char g_patchInfo[128];  // opis ostatniej proby (do logu)

// Pomocnicze RValue
inline RValue Real(double d) { RValue r; r.i64 = 0; r.real = d; r.flags = 0; r.kind = K_REAL; return r; }
RValue Str(const char* utf8);              // trwaly napis (nie zwalniany)
inline RValue Undef() { RValue r; r.i64 = 0; r.flags = 0; r.kind = K_UNDEF; return r; }
double AsReal(const RValue& v);
const char* AsStr(const RValue& v);        // nullptr gdy nie napis

// Zwalnia napis/tablice w RValue funkcja runtime'u (gdy znaleziona) i ustawia undefined.
void Free(RValue* v);

// Wywolanie wbudowanej funkcji po nazwie (z pamiecia podreczna). ok=false gdy brak funkcji.
// Wynik bedacy napisem/tablica trzeba zwolnic przez Free().
RValue Call(const char* name, CInstance* self, int argc, RValue* argv, bool* ok = nullptr);

// Skrypt YYC (gml_Script_*): RValue* f(self, other, wynik, argc, RValue** argv)
using ScriptFn = RValue*(__cdecl*)(CInstance* self, CInstance* other, RValue* res, int argc, RValue** argv);

}  // namespace gm
