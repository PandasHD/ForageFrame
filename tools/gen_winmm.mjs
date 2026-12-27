// Author: Pandas
// Generuje stuby proxy winmm.dll (x86) z listy eksportów systemowej winmm.dll.
// Lista: tools/winmm_exports.txt ("ordinal nazwa", "-" = bez nazwy), z:
//   llvm-objdump -p C:\Windows\SysWOW64\winmm.dll
// Uruchom: node tools/gen_winmm.mjs
import { readFileSync, writeFileSync } from 'node:fs';

const rows = readFileSync(new URL('./winmm_exports.txt', import.meta.url), 'utf8')
  .split(/\r?\n/).filter(Boolean).map(l => {
    const [ord, name] = l.trim().split(/\s+/);
    return { ord: Number(ord), name: name === '-' ? null : name };
  });

let c = `// Author: Pandas
// PLIK GENEROWANY przez tools/gen_winmm.mjs - nie edytuj recznie.
#include <windows.h>
extern "C" {
FARPROC ff_winmm_ptrs[${rows.length}];
`;
rows.forEach((r, i) => {
  c += `__attribute__((naked)) void ff_stub_${i}(void) { __asm__("jmp *_ff_winmm_ptrs+${i * 4}"); }\n`;
});
c += `}\n\nstruct FfExport { WORD ord; const char* name; };\nstatic const FfExport ff_exports[${rows.length}] = {\n`;
c += rows.map(r => `  { ${r.ord}, ${r.name ? JSON.stringify(r.name) : 'nullptr'} },`).join('\n');
c += `\n};\n\n// Wypelnia tablice skokow adresami z prawdziwej winmm.dll.
void ff_winmm_resolve(HMODULE real) {
  for (int i = 0; i < ${rows.length}; ++i) {
    const FfExport& e = ff_exports[i];
    FARPROC p = e.name ? GetProcAddress(real, e.name) : nullptr;
    if (!p) p = GetProcAddress(real, MAKEINTRESOURCEA(e.ord));
    ff_winmm_ptrs[i] = p;
  }
}
`;
writeFileSync(new URL('../src/core/winmm_stubs.cpp', import.meta.url), c);

let def = '; Author: Pandas\nLIBRARY winmm.dll\nEXPORTS\n';
rows.forEach((r, i) => {
  def += r.name ? `  ${r.name}=ff_stub_${i} @${r.ord}\n` : `  ff_noname_${r.ord}=ff_stub_${i} @${r.ord} NONAME\n`;
});
writeFileSync(new URL('../src/core/winmm.def', import.meta.url), def);
console.log(`wygenerowano ${rows.length} eksportow`);
