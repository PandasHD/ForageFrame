// Author: Pandas
// Test tlumaczen (bez gry): wypisuje napisy moda dla kazdego jezyka (UTF-8, tabulatory)
// oraz jezyk odczytany z %LOCALAPPDATA%\Forager\config.txt. Uzywa go check_glyphs.ps1.
#include "../src/core/core.h"
#include <cstdio>
#include <cstring>

namespace ff {
void Log(const char*, ...) {}
}

int main(int argc, char** argv) {
  FILE* f = fopen(argc > 1 ? argv[1] : "lang_out.txt", "wb");
  if (!f) return 2;
  fprintf(f, "config\t%s\n", ff::GameLanguage());
  const char* langs[] = {"english", "polski", "german", "french", "spanish", "portuguese", "russian",
                         "turkish", "chinese", "chinese_traditional", "japanese", "korean", "thai"};
  for (const char* l : langs) {
    ff::SetGameLanguage(l);
    if (strcmp(ff::GameLanguage(), l) != 0) { fprintf(f, "ERR\t%s\n", l); continue; }
    fprintf(f, "%s\t%s\t%s\n", l, ff::Tr("borderless"), ff::Tr("fpsLimit"));
  }
  ff::SetGameLanguage("klingon");
  fprintf(f, "fallback\t%s\t%s\n", ff::GameLanguage(), ff::Tr("nieznany"));
  fclose(f);
  return 0;
}
