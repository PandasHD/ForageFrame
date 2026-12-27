// Author: Pandas
// Modul [Display] - API dla innych modulow (menu ustawien gry).
// WLASCICIEL: Programista 2.
#pragma once

// Tryb z [Display] Mode: 0 fullscreen, 1 borderless, 2 windowed.
int Display_GetMode();
// Zmienia tryb i zapisuje go w ForagerFix.ini. Okna nie rusza: dziala przy
// nastepnym wlaczeniu pelnego ekranu przez gre (window_set_fullscreen).
void Display_SetMode(int mode);
// Gra jest w pelnym ekranie: przelacza od razu jego rodzaj
// (0 = wylaczny pelny ekran DirectX, 1 = okno bez ramki) i zapisuje tryb.
// Wolac z watku gry. false = nie udalo sie.
bool Display_SwitchFullscreen(int mode);
